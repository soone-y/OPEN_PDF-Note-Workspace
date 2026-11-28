#pragma once

#include <windows.h>

#include <filesystem>
#include <string>

// Registers the active workspace path for this window. Multiple windows may
// register the same canonical workspace path; destructive shared operations
// must use WorkspaceOperationLock below.
[[nodiscard]] bool AcquireWorkspaceWriteLock(const std::filesystem::path& workspaceRoot,
                                             std::wstring* outError);

void ReleaseWorkspaceWriteLock();

// While a workspace is active, its management root and the stage folders
// (__unsaved__ and the folders directly below it) stay open without delete
// sharing. Deleting, renaming or moving those folders, or the workspace that
// holds them, then fails with "in use" instead of losing unsaved work. The
// files already in those stage folders are held too (document_source_protection
// AcquireStageFile); files written later are held by the stage writers.
// Pins are dropped when the workspace lock is released or moves to another
// root. Missing folders are skipped; a folder created later is pinned by
// PinWorkspaceManagementFolder. Failure to pin never blocks saving.
void PinWorkspaceManagementFolders();
// Pins `dir` and its ancestors up to the management root when `dir` is the
// management root or lies in the stage tree of the active workspace.
void PinWorkspaceManagementFolder(const std::filesystem::path& dir);

class WorkspaceOperationLock {
public:
    WorkspaceOperationLock(const std::filesystem::path& workspaceRoot, std::wstring* outError);
    ~WorkspaceOperationLock();

    WorkspaceOperationLock(const WorkspaceOperationLock&) = delete;
    WorkspaceOperationLock& operator=(const WorkspaceOperationLock&) = delete;

    [[nodiscard]] bool acquired() const { return handle_ != nullptr; }

private:
    HANDLE handle_ = nullptr;
};

// An opened PDF, image, or note is exclusively owned by one application
// process. Unlike the workspace lock, this permits independent workspaces
// while preventing two windows from editing the same source file. A retained
// read handle also denies external deletion/rename. Annotation and note checkpoints
// retain that protection independently after close or switching, until their
// integration/discard removes the last checkpoint or the process exits.
// App-owned atomic replacement/move temporarily suspends only its target's
// physical handle, then reacquires it before returning or retrying.
// A failed reacquisition is retried by the process-owned recovery worker;
// the UI exposes pending protection separately from completed file movement.
class DocumentOpenLockCandidate {
public:
    DocumentOpenLockCandidate(const std::filesystem::path& path, std::wstring* outError);
    ~DocumentOpenLockCandidate();

    DocumentOpenLockCandidate(const DocumentOpenLockCandidate&) = delete;
    DocumentOpenLockCandidate& operator=(const DocumentOpenLockCandidate&) = delete;

    [[nodiscard]] bool acquired() const { return acquired_; }

    // Keep the target lock after a successful open, then release the file
    // that was previously displayed (unless it is the same canonical file).
    void CommitReplacing(const std::filesystem::path& previousPath);

private:
    std::wstring key_;
    bool acquired_ = false;
    bool newlyAcquired_ = false;
};

// Suppresses only the user-facing conflict notice while a startup-driven open
// is attempted. The document lock itself remains mandatory.
class ScopedDocumentOpenLockNoticeSuppression {
public:
    ScopedDocumentOpenLockNoticeSuppression();
    ~ScopedDocumentOpenLockNoticeSuppression();

    ScopedDocumentOpenLockNoticeSuppression(const ScopedDocumentOpenLockNoticeSuppression&) = delete;
    ScopedDocumentOpenLockNoticeSuppression& operator=(const ScopedDocumentOpenLockNoticeSuppression&) = delete;

    [[nodiscard]] bool sawSuppressedConflict() const;

private:
    unsigned long long conflictSequenceAtEntry_ = 0;
};

[[nodiscard]] bool ShouldNotifyDocumentOpenLockFailure();
// Startup-driven document opens must not enter a nested password dialog loop.
[[nodiscard]] bool ShouldPromptForPdfPassword();
[[nodiscard]] bool IsDocumentOpenLockTransitionActive();
void ReleaseDocumentOpenLock(const std::filesystem::path& path);
void ReleaseAllDocumentOpenLocks();
