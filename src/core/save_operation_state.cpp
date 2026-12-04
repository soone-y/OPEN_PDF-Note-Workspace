#include "core/save_operation_state.h"

#include <atomic>

namespace {
std::atomic<long> g_saveOperationCount{0};
std::atomic<std::uint64_t> g_editRevision{0};
std::atomic<bool> g_saveTransactionRunning{false};
std::atomic<bool> g_saveTransactionQueued{false};
} // namespace

void EnterSaveOperation() {
    g_saveOperationCount.fetch_add(1, std::memory_order_relaxed);
}

void LeaveSaveOperation() {
    long v = g_saveOperationCount.fetch_sub(1, std::memory_order_relaxed) - 1;
    if (v < 0) g_saveOperationCount.store(0, std::memory_order_relaxed);
}

bool IsSaveOperationInProgress() {
    return g_saveOperationCount.load(std::memory_order_relaxed) > 0;
}

void NotifyEditRevisionChanged() {
    g_editRevision.fetch_add(1, std::memory_order_relaxed);
}

std::uint64_t CurrentEditRevision() {
    return g_editRevision.load(std::memory_order_relaxed);
}

bool TryBeginSaveTransaction(std::uint64_t* outSnapshotRevision) {
    bool expected = false;
    if (!g_saveTransactionRunning.compare_exchange_strong(
            expected, true, std::memory_order_acq_rel, std::memory_order_relaxed)) {
        g_saveTransactionQueued.store(true, std::memory_order_release);
        if (outSnapshotRevision) {
            *outSnapshotRevision = g_editRevision.load(std::memory_order_relaxed);
        }
        return false;
    }
    g_saveTransactionQueued.store(false, std::memory_order_release);
    if (outSnapshotRevision) {
        *outSnapshotRevision = g_editRevision.load(std::memory_order_relaxed);
    }
    return true;
}

void RequestQueuedSaveTransaction() {
    g_saveTransactionQueued.store(true, std::memory_order_release);
}

bool ShouldRunQueuedSaveTransaction(std::uint64_t snapshotRevision) {
    if (g_saveTransactionQueued.exchange(false, std::memory_order_acq_rel)) {
        return true;
    }
    return g_editRevision.load(std::memory_order_relaxed) > snapshotRevision;
}

void EndSaveTransaction() {
    g_saveTransactionQueued.store(false, std::memory_order_release);
    g_saveTransactionRunning.store(false, std::memory_order_release);
}

bool IsSaveTransactionRunning() {
    return g_saveTransactionRunning.load(std::memory_order_acquire);
}
