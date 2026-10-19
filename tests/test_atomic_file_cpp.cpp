#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "util/atomic_file.cpp"

namespace {
	namespace fs = std::filesystem;

	std::string ReadAll(const fs::path& path) {
		std::ifstream in(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}

	void WriteAll(const fs::path& path, const std::string& data) {
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		out.write(data.data(), static_cast<std::streamsize>(data.size()));
	}

	void Check(bool condition, const char* message) {
		if (!condition) {
			std::cerr << "FAILED: " << message << "\n";
			std::exit(1);
		}
	}

	void TestCommitReplacesCanonical() {
		const fs::path dir = fs::temp_directory_path() / "opencode" / "p1-atomic-test" / "commit";
		fs::remove_all(dir);
		fs::create_directories(dir);

		const fs::path target = dir / "world.otbm";
		WriteAll(target, "previous-generation");
		const fs::path temp = AtomicFile::TempPathFor(target);
		WriteAll(temp, "new-generation");

		std::string error;
		Check(AtomicFile::Commit(temp, target, error), "Commit should succeed");
		Check(ReadAll(target) == "new-generation", "canonical must hold the new bytes");
		Check(!fs::exists(temp), "staged file must be gone after commit");
		std::cout << "[ok] commit replaces the canonical file\n";
	}

	void TestMissingStageLeavesCanonical() {
		const fs::path dir = fs::temp_directory_path() / "opencode" / "p1-atomic-test" / "missing";
		fs::remove_all(dir);
		fs::create_directories(dir);

		const fs::path target = dir / "world.otbm";
		WriteAll(target, "previous-generation");

		std::string error;
		Check(!AtomicFile::Commit(dir / "does-not-exist.tmp", target, error), "Commit must fail without a staged file");
		Check(!error.empty(), "failure must name the path");
		Check(ReadAll(target) == "previous-generation", "canonical must stay on the previous generation");
		std::cout << "[ok] missing stage leaves the canonical file untouched\n";
	}

	void TestLockedTargetKeepsCanonical() {
#if defined(_WIN32)
		const fs::path dir = fs::temp_directory_path() / "opencode" / "p1-atomic-test" / "locked";
		fs::remove_all(dir);
		fs::create_directories(dir);

		const fs::path target = dir / "world.otbm";
		WriteAll(target, "previous-generation");
		const fs::path temp = AtomicFile::TempPathFor(target);
		WriteAll(temp, "new-generation");

		// Hold the canonical file without FILE_SHARE_DELETE: MoveFileExW must
		// fail, and the caller must still see the previous generation.
		const HANDLE lock = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		Check(lock != INVALID_HANDLE_VALUE, "could not lock the canonical file");

		std::string error;
		const bool replaced = AtomicFile::Commit(temp, target, error);
		CloseHandle(lock);

		Check(!replaced, "Commit must fail while the canonical file is locked");
		Check(!error.empty(), "failure must name the path");
		Check(ReadAll(target) == "previous-generation", "canonical must stay on the previous generation");
		Check(!fs::exists(temp), "failed commit must not leave an orphan .tmp");
		std::cout << "[ok] locked canonical file survives a failed replace\n";
#else
		std::cout << "[skip] locked-target test is Windows-only\n";
#endif
	}
}

int main() {
	TestCommitReplacesCanonical();
	TestMissingStageLeavesCanonical();
	TestLockedTargetKeepsCanonical();
	std::cout << "atomic file tests passed\n";
	return 0;
}
