#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace session_files {

[[nodiscard]] std::filesystem::path PdfDirectory(const std::filesystem::path& root, bool rootLayout);
[[nodiscard]] std::filesystem::path NoteDirectory(const std::filesystem::path& root, bool rootLayout);

struct OrganizationResult {
    int candidates = 0;
    int moved = 0;
    int renamedOnConflict = 0;
    int failed = 0;
    bool failureReported = false;
    std::vector<std::wstring> failures;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> movedPaths;
};

using FilePredicate = bool (*)(const std::filesystem::path&);
using FileMove = std::function<bool(const std::filesystem::path& source,
                                    const std::filesystem::path& destinationDirectory,
                                    std::filesystem::path* destination)>;

// The application supplies its file kinds and the existing move transaction.
// The transaction reports failures to the user and determines the final name.
[[nodiscard]] OrganizationResult Organize(const std::filesystem::path& sessionRoot,
                                          bool rootLayout, FilePredicate isNote,
                                          FilePredicate isPdfOrImage, const FileMove& moveFile);

} // namespace session_files
