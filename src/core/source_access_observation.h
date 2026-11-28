#pragma once

#include <windows.h>
#include <winioctl.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// The one place that turns Windows oplock breaks on protected handles into
// "someone tried to delete or move this" notices: documents (PDF, notes,
// images), stage files and the workspace management/stage folders.
//
// Ownership: every handle is borrowed from its protection owner, which keeps
// denying destructive sharing whether or not observation works. The observer
// owns only its asynchronous requests and their events. An owner must call
// Remove before closing the handle; Remove returns only after the request
// has completed, so no I/O refers to a closed handle.
//
// Locking: the observer has its own lock and thread and never takes a
// protection registry lock. Breaks are acknowledged as soon as Windows
// reports them, even while an owner holds its registry lock during the app's
// own filesystem operation (for example deleting a stage file inside an
// observed folder). Observation is advisory: failures only lose notices.
namespace source_access {

enum class Kind : unsigned char { Document, StageFile, Folder };

// Classify a completed break (measured on NTFS):
// - delete, rename, move, replace or a share-denying open of the held item
//   reports the modes of that open (MODES_PROVIDED);
// - a rename or move of an ancestor folder removes only Handle caching;
// - permitted writes, and changes to a folder's children, remove Read
//   caching (RH -> none). Those are not attempts against the protection.
[[nodiscard]] constexpr bool IsBlockedAttempt(DWORD flags, DWORD original, DWORD next) noexcept {
    if (flags & REQUEST_OPLOCK_OUTPUT_FLAG_MODES_PROVIDED) return true;
    return (original & OPLOCK_LEVEL_CACHE_HANDLE) && !(next & OPLOCK_LEVEL_CACHE_HANDLE) &&
           (next & OPLOCK_LEVEL_CACHE_READ);
}

struct Notice {
    std::wstring path;
    Kind kind = Kind::Document;
};

class Observer {
public:
    using Id = std::uint64_t;
    using Callback = void (*)() noexcept;

    // Never destroyed: protection owners may release handles during static
    // destruction, and process exit ends the thread.
    static Observer& Instance() {
        static Observer* const instance = new Observer();
        return *instance;
    }
    Observer(const Observer&) = delete;
    Observer& operator=(const Observer&) = delete;

    // `handle` must be opened for overlapped I/O. Returns 0 when observation
    // cannot start; the caller's protection is unaffected.
    [[nodiscard]] Id Add(HANDLE handle, const std::wstring& path, Kind kind) noexcept {
        if (!handle || handle == INVALID_HANDLE_VALUE) return 0;
        try {
            auto entry = std::make_shared<Entry>();
            entry->handle = handle;
            entry->path = path;
            entry->kind = kind;
            entry->event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!entry->event) return 0;
            const std::lock_guard<std::mutex> lock(mutex_);
            if (!EnsureThreadLocked()) { CloseHandle(entry->event); return 0; }
            const Id id = ++lastId_;
            entries_.emplace(id, std::move(entry));
            SetEvent(wake_);
            return id;
        } catch (...) {
            return 0;
        }
    }

    void Remove(Id id) noexcept {
        if (!id) return;
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto found = entries_.find(id);
        if (found == entries_.end()) return;
        auto entry = found->second;
        entries_.erase(found);
        if (entry->pending != Pending::None) {
            (void)CancelIoEx(entry->handle, &entry->request);
            DWORD ignored = 0;
            (void)GetOverlappedResult(entry->handle, &entry->request, &ignored, TRUE);
            entry->pending = Pending::None;
        }
        entry->handle = INVALID_HANDLE_VALUE;
        // The thread may still be waiting on this event; it closes it.
        try { retired_.push_back(std::move(entry)); }
        catch (...) { /* the event leaks; no I/O refers to it */ }
        if (wake_) SetEvent(wake_);
    }

    // True while a request is armed for `id` (tests and diagnostics).
    [[nodiscard]] bool Watching(Id id) const noexcept {
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto found = entries_.find(id);
        return found != entries_.end() && found->second->pending == Pending::Request;
    }

    void SetCallback(Callback callback) noexcept { callback_.store(callback); }
    [[nodiscard]] bool HasNotice() const noexcept {
        const std::lock_guard<std::mutex> lock(noticeMutex_);
        return notice_.has_value();
    }
    // The latest attempt only: notices are guidance, not a log.
    [[nodiscard]] std::optional<Notice> TakeNotice() noexcept {
        const std::lock_guard<std::mutex> lock(noticeMutex_);
        auto notice = std::move(notice_);
        notice_.reset();
        return notice;
    }
    void DiscardNotice() noexcept { (void)TakeNotice(); }

private:
    enum class Pending { None, Request, Ack };
    struct Entry {
        HANDLE handle = INVALID_HANDLE_VALUE; // borrowed from the protection owner
        std::wstring path;
        Kind kind = Kind::Document;
        HANDLE event = nullptr;
        OVERLAPPED request{};
        REQUEST_OPLOCK_INPUT_BUFFER input{};
        REQUEST_OPLOCK_OUTPUT_BUFFER output{};
        Pending pending = Pending::None;
        bool needsAck = false;
        bool disabled = false;
        ULONGLONG nextAttempt = 0;
    };
    // A conflicting opener retries after its failure; re-arming at once would
    // report the same attempt twice and make it wait twice.
    static constexpr ULONGLONG kRearmDelayMs = 200;
    static constexpr ULONGLONG kRetryDelayMs = 1000;
    static constexpr DWORD kMaxWaitEntries = MAXIMUM_WAIT_OBJECTS - 1;

    Observer() = default;

    bool EnsureThreadLocked() {
        if (failed_) return false;
        if (started_) return true;
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!wake_) return false;
        thread_ = std::thread([this] { Run(); });
        thread_.detach();
        started_ = true;
        return true;
    }

    void Queue(const Entry& entry) noexcept {
        try {
            const std::lock_guard<std::mutex> lock(noticeMutex_);
            notice_ = Notice{entry.path, entry.kind};
        } catch (...) {
            return;
        }
        if (const auto callback = callback_.load()) callback();
    }

    // A request the file system rejects outright (FAT, some network shares)
    // disables that entry; other failures retry later.
    void Submit(Entry& entry, Pending kind, ULONGLONG now) noexcept {
        ResetEvent(entry.event);
        entry.request = {};
        entry.request.hEvent = entry.event;
        entry.input = {};
        entry.input.StructureVersion = REQUEST_OPLOCK_CURRENT_VERSION;
        entry.input.StructureLength = sizeof(entry.input);
        entry.input.RequestedOplockLevel = kind == Pending::Request
            ? OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE : 0;
        entry.input.Flags = kind == Pending::Request
            ? REQUEST_OPLOCK_INPUT_FLAG_REQUEST : REQUEST_OPLOCK_INPUT_FLAG_ACK;
        entry.output = {};
        DWORD ignored = 0;
        if (DeviceIoControl(entry.handle, FSCTL_REQUEST_OPLOCK, &entry.input, sizeof(entry.input),
                &entry.output, sizeof(entry.output), &ignored, &entry.request)) {
            // A request can be broken before DeviceIoControl returns; an
            // acknowledgment can finish at once. Both complete via Step.
            entry.pending = kind;
            SetEvent(entry.event);
            return;
        }
        const DWORD error = GetLastError();
        if (error == ERROR_IO_PENDING) { entry.pending = kind; return; }
        entry.nextAttempt = now + kRetryDelayMs;
        if (kind == Pending::Request && (error == ERROR_INVALID_FUNCTION ||
            error == ERROR_NOT_SUPPORTED || error == ERROR_INVALID_PARAMETER)) entry.disabled = true;
    }

    void Step(Entry& entry, ULONGLONG now) noexcept {
        if (entry.disabled) return;
        if (entry.pending != Pending::None) {
            if (WaitForSingleObject(entry.event, 0) != WAIT_OBJECT_0) return;
            const Pending completed = entry.pending;
            entry.pending = Pending::None;
            DWORD ignored = 0;
            const bool ok = GetOverlappedResult(entry.handle, &entry.request, &ignored, FALSE) != FALSE;
            if (completed == Pending::Ack) {
                entry.nextAttempt = now + (ok ? kRearmDelayMs : kRetryDelayMs);
            } else if (!ok) {
                entry.nextAttempt = now + kRetryDelayMs;
            } else {
                if (IsBlockedAttempt(entry.output.Flags, entry.output.OriginalOplockLevel,
                                     entry.output.NewOplockLevel)) Queue(entry);
                entry.needsAck = (entry.output.Flags & REQUEST_OPLOCK_OUTPUT_FLAG_ACK_REQUIRED) != 0;
                entry.nextAttempt = entry.needsAck ? now : now + kRearmDelayMs;
            }
        }
        if (entry.pending != Pending::None || now < entry.nextAttempt) return;
        if (entry.needsAck) {
            // The opener waits for this; never delay it.
            entry.needsAck = false;
            Submit(entry, Pending::Ack, now);
        } else {
            Submit(entry, Pending::Request, now);
        }
    }

    void Run() noexcept {
        std::vector<std::shared_ptr<Entry>> waiting;
        std::vector<HANDLE> handles;
        std::size_t rotation = 0;
        try {
            std::unique_lock<std::mutex> lock(mutex_);
            for (;;) {
                for (auto& retired : retired_) if (retired->event) CloseHandle(retired->event);
                retired_.clear();
                const ULONGLONG now = GetTickCount64();
                ULONGLONG wakeAt = now + 60000;
                waiting.clear();
                for (auto& [id, entry] : entries_) {
                    Step(*entry, now);
                    if (entry->disabled) continue;
                    if (entry->pending != Pending::None) waiting.push_back(entry);
                    else wakeAt = (std::min)(wakeAt, entry->nextAttempt);
                }
                handles.assign(1, wake_);
                DWORD timeout = static_cast<DWORD>(wakeAt > now ? wakeAt - now : 0);
                if (waiting.size() > kMaxWaitEntries) {
                    // More than one wait can watch: rotate a window and poll
                    // the rest briefly so every acknowledgment stays prompt.
                    rotation %= waiting.size();
                    for (DWORD i = 0; i < kMaxWaitEntries; ++i)
                        handles.push_back(waiting[(rotation + i) % waiting.size()]->event);
                    rotation += kMaxWaitEntries;
                    timeout = (std::min)(timeout, static_cast<DWORD>(10));
                } else {
                    for (const auto& entry : waiting) handles.push_back(entry->event);
                }
                lock.unlock();
                (void)WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, timeout);
                lock.lock();
                waiting.clear();
            }
        } catch (...) {
            // Stop observing rather than leave a break unacknowledged.
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& [id, entry] : entries_) {
                if (entry->pending == Pending::None) continue;
                (void)CancelIoEx(entry->handle, &entry->request);
                DWORD ignored = 0;
                (void)GetOverlappedResult(entry->handle, &entry->request, &ignored, TRUE);
                entry->pending = Pending::None;
                entry->disabled = true;
            }
            failed_ = true;
        }
    }

    mutable std::mutex mutex_;
    std::map<Id, std::shared_ptr<Entry>> entries_;
    std::vector<std::shared_ptr<Entry>> retired_;
    Id lastId_ = 0;
    HANDLE wake_ = nullptr;
    bool started_ = false;
    bool failed_ = false;
    std::thread thread_;

    mutable std::mutex noticeMutex_;
    std::optional<Notice> notice_;
    std::atomic<Callback> callback_{nullptr};
};

} // namespace source_access
