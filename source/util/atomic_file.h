//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#ifndef RME_UTIL_ATOMIC_FILE_H_
#define RME_UTIL_ATOMIC_FILE_H_

#include <filesystem>
#include <string>

// Stages a save next to its target and swaps it in atomically. The staged file
// lives in the same directory as the target, so the replace never crosses a
// volume and the canonical file is either the previous or the new generation.
class AtomicFile {
public:
	// Suffix of the staged file. Kept short and predictable because the crash
	// marker records the targets and startup removes "<target>.tmp".
	static constexpr const char* kTempSuffix = ".tmp";

	static std::filesystem::path TempPathFor(const std::filesystem::path& target);

	// Conversions for paths stored or passed as UTF-8 (crash marker, map names).
	static std::filesystem::path FromUtf8(const std::string& text);
	static std::string ToUtf8(const std::filesystem::path& path);

	// Flushes the staged file to stable storage: fsync on POSIX, _commit on
	// Windows. Must be called after the writer has closed its handle.
	static bool SyncToDisk(const std::filesystem::path& path, std::string& error);

	// Moves temp over target atomically:
	//   Windows  MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)
	//   POSIX    rename() + fsync of the parent directory
	static bool Replace(const std::filesystem::path& temp, const std::filesystem::path& target, std::string& error);

	// SyncToDisk + Replace. On failure the staged file is removed and target is
	// left untouched; error names both paths.
	static bool Commit(const std::filesystem::path& temp, const std::filesystem::path& target, std::string& error);

	// Best-effort removal of a staged file.
	static void Discard(const std::filesystem::path& path);
};

#endif
