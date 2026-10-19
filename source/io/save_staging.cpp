//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#include "io/save_staging.h"

#include "util/atomic_file.h"
#include "util/file_system.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <string_view>
#include <spdlog/spdlog.h>

#if defined(_WIN32)
	#include <windows.h>
#else
	#include <cerrno>
	#include <csignal>
	#include <unistd.h>
#endif

namespace {
	// One marker per process, next to the legacy ".saving.txt" (which records
	// "~" rollback files, not staged saves). The PID keeps a second instance
	// from treating a live save's staged files as garbage.
	constexpr const char* kCrashMarkerPrefix = ".saving-tmp.";
	constexpr const char* kCrashMarkerSuffix = ".txt";
	constexpr const char* kLegacyCrashMarker = ".saving-tmp.txt";

	unsigned long CurrentProcessId() {
#if defined(_WIN32)
		return static_cast<unsigned long>(::GetCurrentProcessId());
#else
		return static_cast<unsigned long>(::getpid());
#endif
	}

	std::filesystem::path CrashMarkerPath() {
		std::filesystem::path path(FileSystem::GetLocalDataDirectory().ToStdWstring());
		path /= std::string(kCrashMarkerPrefix) + std::to_string(CurrentProcessId()) + kCrashMarkerSuffix;
		return path;
	}

	bool ProcessIsAlive(unsigned long pid) {
#if defined(_WIN32)
		const HANDLE process = ::OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
		if (!process) {
			// Access denied means it exists; an invalid PID means it is gone.
			return ::GetLastError() == ERROR_ACCESS_DENIED;
		}
		const DWORD state = ::WaitForSingleObject(process, 0);
		::CloseHandle(process);
		return state != WAIT_OBJECT_0;
#else
		if (pid == 0) {
			return false;
		}
		return ::kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
#endif
	}

	std::optional<unsigned long> PidFromMarker(const std::string& name) {
		const std::string_view prefix = kCrashMarkerPrefix;
		const std::string_view suffix = kCrashMarkerSuffix;
		if (!name.starts_with(prefix) || !name.ends_with(suffix) || name.size() <= prefix.size() + suffix.size()) {
			return std::nullopt;
		}

		const std::string digits = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
		const bool all_digits = std::ranges::all_of(digits, [](unsigned char ch) {
			return std::isdigit(ch) != 0;
		});
		if (!all_digits) {
			return std::nullopt;
		}

		try {
			return std::stoul(digits);
		} catch (const std::exception&) {
			return std::nullopt;
		}
	}

	void RecordStagedTarget(const std::filesystem::path& target) {
		const std::filesystem::path marker = CrashMarkerPath();
		std::ofstream out(marker, std::ios::out | std::ios::app);
		if (!out) {
			spdlog::warn("SaveStaging: could not write the staged-file marker '{}'", AtomicFile::ToUtf8(marker));
			return;
		}
		const std::string utf8 = AtomicFile::ToUtf8(target);
		out.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
		out << '\n';
	}

	void ClearCrashMarker() {
		std::error_code ec;
		std::filesystem::remove(CrashMarkerPath(), ec);
	}

	size_t RecoverMarker(const std::filesystem::path& marker) {
		std::ifstream in(marker, std::ios::in);
		if (!in) {
			return 0;
		}

		size_t removed = 0;
		std::string line;
		while (std::getline(in, line)) {
			if (line.empty()) {
				continue;
			}
			const std::filesystem::path temp = AtomicFile::TempPathFor(AtomicFile::FromUtf8(line));
			std::error_code ec;
			if (std::filesystem::exists(temp, ec)) {
				std::filesystem::remove(temp, ec);
				if (!ec) {
					++removed;
				}
			}
		}
		in.close();

		std::error_code ec;
		std::filesystem::remove(marker, ec);
		return removed;
	}
}

SaveStaging::~SaveStaging() {
	DiscardAll();
}

std::filesystem::path SaveStaging::Stage(const std::filesystem::path& target) {
	const auto existing = std::ranges::find_if(files_, [&target](const StagedFile& file) {
		return file.target == target;
	});
	if (existing != files_.end()) {
		return existing->temp;
	}

	std::filesystem::path temp = AtomicFile::TempPathFor(target);
	// A staged file from a previous attempt can never be part of this one.
	AtomicFile::Discard(temp);
	RecordStagedTarget(target);

	files_.push_back({ target, temp });
	return temp;
}

bool SaveStaging::CommitAll(std::string& error) {
	// The OTBM is staged first, so replacing in reverse order commits the
	// sidecars first and the canonical map last. If a sidecar replace fails,
	// the map keeps the previous generation. The commit is still one atomic
	// replace per file; a kill between two replaces is the documented
	// cross-file window (a transactional commit across files is a non-goal).
	for (size_t i = files_.size(); i-- > 0;) {
		const StagedFile& file = files_[i];
		if (AtomicFile::Commit(file.temp, file.target, error)) {
			continue;
		}

		spdlog::error("SaveStaging: {}", error);
		for (size_t pending = 0; pending < i; ++pending) {
			AtomicFile::Discard(files_[pending].temp);
		}
		ClearCrashMarker();
		return false;
	}

	ClearCrashMarker();
	files_.clear();
	return true;
}

void SaveStaging::DiscardAll() {
	for (const StagedFile& file : files_) {
		AtomicFile::Discard(file.temp);
	}
	if (!files_.empty()) {
		ClearCrashMarker();
	}
	files_.clear();
}

size_t SaveStaging::RecoverFromCrashMarker() {
	const std::filesystem::path directory(FileSystem::GetLocalDataDirectory().ToStdWstring());
	size_t removed = 0;

	std::error_code iterator_ec;
	for (const auto& entry : std::filesystem::directory_iterator(directory, iterator_ec)) {
		std::error_code entry_ec;
		if (!entry.is_regular_file(entry_ec) || entry_ec) {
			continue;
		}

		const std::string name = AtomicFile::ToUtf8(entry.path().filename());
		if (name == kLegacyCrashMarker) {
			// Written by older builds: no PID to check, recover it as before.
			removed += RecoverMarker(entry.path());
			continue;
		}

		const std::optional<unsigned long> pid = PidFromMarker(name);
		if (!pid || *pid == CurrentProcessId() || ProcessIsAlive(*pid)) {
			continue;
		}
		removed += RecoverMarker(entry.path());
	}

	if (removed > 0) {
		spdlog::info("SaveStaging: removed {} staged file(s) left by an interrupted save", removed);
	}
	return removed;
}
