//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////

#ifndef RME_IO_SAVE_STAGING_H_
#define RME_IO_SAVE_STAGING_H_

#include <filesystem>
#include <string>
#include <vector>

// Collects every file of one save as a staged "<target>.tmp" next to its
// target. Nothing is replaced until CommitAll(), so a cancel or a failure in
// any stage leaves the previous generation untouched.
//
// The targets are recorded in a crash marker as they are staged. A process
// killed mid-save therefore leaves no orphan ".tmp": the next start removes
// them with RecoverFromCrashMarker().
class SaveStaging {
public:
	SaveStaging() = default;
	~SaveStaging();

	SaveStaging(const SaveStaging&) = delete;
	SaveStaging& operator=(const SaveStaging&) = delete;

	// Returns the staged path for target and records it in the crash marker.
	std::filesystem::path Stage(const std::filesystem::path& target);

	// Syncs and replaces every staged file. On failure the files already
	// replaced stay at the new generation (cross-file commit is not
	// transactional) and the remaining staged files are discarded.
	bool CommitAll(std::string& error);

	// Removes every staged file and clears the crash marker.
	void DiscardAll();

	// Startup recovery: removes the staged files recorded by a killed save.
	// Returns how many files were removed.
	static size_t RecoverFromCrashMarker();

private:
	struct StagedFile {
		std::filesystem::path target;
		std::filesystem::path temp;
	};

	std::vector<StagedFile> files_;
};

#endif
