#pragma once

#include <cstdint>

void EnterSaveOperation();
void LeaveSaveOperation();
bool IsSaveOperationInProgress();

void NotifyEditRevisionChanged();
std::uint64_t CurrentEditRevision();

// Called by the save orchestrator. A failed begin requests another pass from
// the active transaction. A successful begin and end bracket its lifetime.
bool TryBeginSaveTransaction(std::uint64_t* outSnapshotRevision);
void RequestQueuedSaveTransaction();
bool ShouldRunQueuedSaveTransaction(std::uint64_t snapshotRevision);
void EndSaveTransaction();
bool IsSaveTransactionRunning();

struct SaveOperationGuard {
    SaveOperationGuard() { EnterSaveOperation(); }
    ~SaveOperationGuard() { LeaveSaveOperation(); }
    SaveOperationGuard(const SaveOperationGuard&) = delete;
    SaveOperationGuard& operator=(const SaveOperationGuard&) = delete;
};
