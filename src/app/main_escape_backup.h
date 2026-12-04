#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct EscapeBackupPresence {
    bool hasPdfPositionBackup = false;
    bool hasLectureLastOpenBackup = false;
    bool hasSessionLastOpenBackup = false;
    bool hasSavedFileBackup = false;
};

// __pdf_note_workspace__/__backup__: saved-file backups and state-file copies.
std::filesystem::path BackupRootPath();
EscapeBackupPresence ScanEscapeBackupPresence();

namespace main_escape_backup {

[[nodiscard]] std::vector<std::filesystem::path> ListByPrefix(
    const std::filesystem::path& workspaceRoot, const std::wstring& expectedNamePrefix);
[[nodiscard]] bool DeleteSelected(const std::filesystem::path& workspaceRoot,
                                   const std::vector<std::filesystem::path>& paths,
                                   const std::filesystem::path& keepPath);
[[nodiscard]] bool MoveStateToBackup(const std::filesystem::path& workspaceRoot,
                                      const std::filesystem::path& source, const std::wstring& stamp,
                                      std::filesystem::path* outBackupPath);

enum class RestoreResult { Restored, SourceUnavailable, DestinationFailed };
[[nodiscard]] RestoreResult RestoreState(const std::filesystem::path& workspaceRoot,
                                          const std::filesystem::path& source,
                                          const std::filesystem::path& target,
                                          std::wstring* outError);

} // namespace main_escape_backup
