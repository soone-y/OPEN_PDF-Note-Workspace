#pragma once

#include "core/path_safety.h"
#include "core/source_access_observation.h"
#include <winternl.h>
#include <climits>
#include <cstring>
#include <cwctype>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <vector>
#include <thread>

// Shared by document ownership and atomic output, including standalone users of
// atomic_write.h. No file is created, changed, or recovered by this boundary.
namespace document_source_protection {
#if defined(PDF_NOTE_SOURCE_PROTECTION_TESTING)
using BeforeOpenHook = void (*)(const std::wstring&) noexcept;
inline std::atomic<BeforeOpenHook> beforeOpenForTesting{nullptr};
#endif
inline std::wstring Key(const std::filesystem::path& path) {
    // MinGW filesystem does not recognize an extended drive path as absolute.
    // Resolve its ordinary drive form so both spellings share one owner key.
    const auto& raw = path.native();
    const bool extendedDrive = raw.size() >= 7 && raw.compare(0, 4, L"\\\\?\\") == 0 &&
        raw[5] == L':' && raw[6] == L'\\';
    const std::filesystem::path local = extendedDrive ? std::filesystem::path(raw.substr(4)) : path;
    if (local.empty() || !local.is_absolute() || IsUncPath(local)) return {};
    std::error_code error;
    auto full = std::filesystem::weakly_canonical(local, error);
    if (error) full = local.lexically_normal();
    auto key = ToExtendedWin32PathIfAbsoluteLocal(full);
    for (auto& ch : key) ch = static_cast<wchar_t>(std::towlower(ch));
    return key;
}

// PDFs remain immutable while owned: deny WRITE as well as DELETE. Other
// documents retain external-write sharing (their reload workflow depends on it).
[[nodiscard]] inline DWORD SourceSharing(const std::wstring& path) {
    auto extension = std::filesystem::path(path).extension().wstring();
    for (auto& ch : extension) ch = static_cast<wchar_t>(std::towlower(ch));
    return extension == L".pdf" ? FILE_SHARE_READ : FILE_SHARE_READ | FILE_SHARE_WRITE;
}

// Open existing local files only. FILE_COMPLETE_IF_OPLOCKED returns a usable handle
// without waiting for the external oplock acknowledgement. We never read data
// through this handle. Do not fall back to a potentially blocking CreateFile.
[[nodiscard]] inline HANDLE OpenWithoutOplockWait(const std::wstring& path, DWORD* error,
                                                bool asynchronous = false) {
    using Create = decltype(&NtCreateFile);
    using MapError = decltype(&RtlNtStatusToDosError);
    const HMODULE module = GetModuleHandleW(L"ntdll.dll");
    const FARPROC createAddress = module ? GetProcAddress(module, "NtCreateFile") : nullptr;
    const FARPROC errorAddress = module ? GetProcAddress(module, "RtlNtStatusToDosError") : nullptr;
    Create create = nullptr;
    MapError mapError = nullptr;
    static_assert(sizeof(create) == sizeof(createAddress) && sizeof(mapError) == sizeof(errorAddress));
    std::memcpy(&create, &createAddress, sizeof(create));
    std::memcpy(&mapError, &errorAddress, sizeof(mapError));
    if (!create || !mapError) { *error = ERROR_CALL_NOT_IMPLEMENTED; return INVALID_HANDLE_VALUE; }
    if (path.size() < 7 || path.compare(0, 4, L"\\\\?\\") != 0 ||
        path[5] != L':' || path[6] != L'\\' || path.size() > USHRT_MAX / sizeof(wchar_t)) {
        *error = ERROR_BAD_PATHNAME; return INVALID_HANDLE_VALUE;
    }
    std::wstring nativePath;
    try { nativePath = path; }
    catch (...) { *error = ERROR_NOT_ENOUGH_MEMORY; return INVALID_HANDLE_VALUE; }
    nativePath[1] = L'?'; // \\?\C:\... -> \??\C:\...
    UNICODE_STRING name{};
    name.Buffer = nativePath.data();
    name.Length = name.MaximumLength = static_cast<USHORT>(nativePath.size() * sizeof(wchar_t));
    OBJECT_ATTRIBUTES attributes{};
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, nullptr, nullptr);
    IO_STATUS_BLOCK io{};
    HANDLE handle = nullptr;
    const NTSTATUS status = create(&handle, FILE_GENERIC_READ, &attributes, &io, nullptr,
        FILE_ATTRIBUTE_NORMAL, SourceSharing(path), FILE_OPEN,
        FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT | FILE_COMPLETE_IF_OPLOCKED |
            (asynchronous ? 0 : FILE_SYNCHRONOUS_IO_NONALERT),
        nullptr, 0);
    if (status < 0) { *error = mapError(status); return INVALID_HANDLE_VALUE; }
    if (!handle || handle == INVALID_HANDLE_VALUE) { *error = ERROR_INVALID_HANDLE; return INVALID_HANDLE_VALUE; }
    *error = ERROR_SUCCESS;
    return handle;
}

struct Source {
    Source() = default;
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;
    std::wstring path;
    HANDLE handle = INVALID_HANDLE_VALUE;
    // Registered files are observed so a blocked delete or move can be
    // explained. Observation follows the handle: Close stops it first.
    bool observeAccess = false;
    source_access::Kind kind = source_access::Kind::Document;
    source_access::Observer::Id observation = 0;
    ~Source() { Close(); }
    void Close() noexcept {
        source_access::Observer::Instance().Remove(observation);
        observation = 0;
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
    }
    [[nodiscard]] bool Open(const std::wstring& path, bool allowMissing, DWORD* error) {
#if defined(PDF_NOTE_SOURCE_PROTECTION_TESTING)
        if (const auto hook = beforeOpenForTesting.load()) hook(path);
#endif
        handle = OpenWithoutOplockWait(path, error, observeAccess);
        if (handle == INVALID_HANDLE_VALUE) {
            if (allowMissing && (*error == ERROR_FILE_NOT_FOUND || *error == ERROR_PATH_NOT_FOUND)) {
                *error = ERROR_SUCCESS;
                return true;
            }
            return false;
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
            *error = ERROR_INVALID_DATA;
            Close();
            return false;
        }
        if (observeAccess) observation = source_access::Observer::Instance().Add(handle, path, kind);
        return true;
    }
};
inline std::recursive_mutex mutex;
inline std::map<std::wstring, std::shared_ptr<Source>> sources;
inline std::set<std::wstring> documentOwners;
// A checkpoint owns its original independently of the displayed document.
// Keys identify checkpoint files; values identify logical original paths.
inline std::map<std::wstring, std::wstring> stageOwners;
// Files that hold unintegrated edits (checkpoints, their meta, journals and
// note state). They are held like originals so a single file cannot be
// deleted while the app runs, but they are not documents: no owner relation.
// A blocked deletion gets its own notice (source_access::Kind::StageFile).
inline std::set<std::wstring> stageFiles;
inline std::condition_variable_any recoveryWake;
inline std::atomic<bool> pendingProtection{false};
inline std::atomic<bool> recoveryFailed{false};
inline std::atomic<HWND> notificationWindow{nullptr};
inline std::atomic<UINT> notificationMessage{0};
struct ProtectionNotice {
    std::wstring fileName;
    bool hasStagedEdits = false;
    source_access::Kind kind = source_access::Kind::Document;
};
class ProtectionNoticeCooldown {
public:
    [[nodiscard]] bool Allow(const std::wstring& source, bool staged, ULONGLONG now) {
        if (!lastSource_.empty() && now - lastTick_ < 30000 &&
            !(lastSource_ == source && hadStage_ != staged)) return false;
        lastSource_ = source;
        hadStage_ = staged;
        lastTick_ = now;
        return true;
    }
private:
    std::wstring lastSource_;
    bool hadStage_ = false;
    ULONGLONG lastTick_ = 0;
};
inline ProtectionNoticeCooldown noticeCooldown;

inline void NotifyProtectionState() noexcept {
    const HWND window = notificationWindow.load();
    if (window) PostMessageW(window, notificationMessage.load(), 0, 0);
}
[[nodiscard]] inline bool HasStagedSourceLocked(const std::shared_ptr<Source>& source) {
    for (const auto& stage : stageOwners) {
        const auto owner = sources.find(stage.second);
        if (owner != sources.end() && owner->second == source) return true;
    }
    return false;
}
// The UI owner takes the latest blocked attempt reported by the observer and
// decides its guidance from the current registry. Files are explained only
// while they are still held; folders are held by workspace_write_lock.
[[nodiscard]] inline std::optional<ProtectionNotice> TakeProtectionNotice() {
    auto attempt = source_access::Observer::Instance().TakeNotice();
    if (!attempt) return std::nullopt;
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    ProtectionNotice notice;
    notice.kind = attempt->kind;
    notice.fileName = std::filesystem::path(attempt->path).filename().wstring();
    if (attempt->kind != source_access::Kind::Folder) {
        bool held = false;
        for (const auto& entry : sources) {
            if (entry.second->path != attempt->path || entry.second->handle == INVALID_HANDLE_VALUE) continue;
            held = true;
            notice.hasStagedEdits = HasStagedSourceLocked(entry.second);
            if (stageFiles.count(entry.first)) notice.kind = source_access::Kind::StageFile;
            break;
        }
        if (!held) return std::nullopt;
    }
    // One notice per 30 seconds across the app. A changed save/close instruction
    // for the same file may be shown immediately after Save Work.
    if (!noticeCooldown.Allow(attempt->path, notice.hasStagedEdits, GetTickCount64())) return std::nullopt;
    return notice;
}
// Called under the registry lock. Notifications carry no file data or pointers;
// only the UI owner interprets them, and it reads the current state again.
inline void UpdateProtectionStateLocked() {
    bool pending = false;
    for (const auto& entry : sources)
        pending = pending || entry.second->handle == INVALID_HANDLE_VALUE;
    if (pendingProtection.exchange(pending) != pending) NotifyProtectionState();
    recoveryWake.notify_all();
}
[[nodiscard]] inline bool HasPendingProtection() noexcept { return pendingProtection.load(); }
[[nodiscard]] inline bool HasRecoveryFailure() noexcept { return recoveryFailed.load(); }
// A checkpoint whose original no longer exists. Re-acquisition cannot succeed
// until the file returns, so the UI explains it instead of "re-acquiring".
struct MissingStagedOriginal { std::wstring original; std::wstring stage; };
[[nodiscard]] inline std::vector<MissingStagedOriginal> MissingStagedOriginals() {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    std::vector<MissingStagedOriginal> missing;
    for (const auto& stage : stageOwners) {
        const auto found = sources.find(stage.second);
        if (found == sources.end() || found->second->handle != INVALID_HANDLE_VALUE) continue;
        const auto& path = found->second->path;
        if (GetFileAttributesW(ToExtendedWin32PathIfAbsoluteLocal(path).c_str()) != INVALID_FILE_ATTRIBUTES)
            continue;
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) continue;
        bool listed = false;
        for (const auto& entry : missing) listed = listed || entry.original == path;
        if (!listed) missing.push_back({path, stage.first});
    }
    return missing;
}
inline void SetNotificationWindow(HWND window, UINT message) noexcept {
    if (!window) notificationWindow.store(nullptr);
    notificationMessage.store(message);
    notificationWindow.store(window);
    source_access::Observer::Instance().SetCallback(window ? NotifyProtectionState : nullptr);
    if (window && source_access::Observer::Instance().HasNotice()) NotifyProtectionState();
}

// Process-owned worker: it never writes, moves or creates a file. Retry only
// registered originals, including their remapped physical paths. Destruction
// joins the worker before the registry/mutex globals are destroyed.
class RecoveryWorker {
public:
    RecoveryWorker() : thread_([this] { Run(); }) {}
    ~RecoveryWorker() {
        { const std::lock_guard<std::recursive_mutex> lock(mutex); stopping_ = true; }
        recoveryWake.notify_all();
        thread_.join();
    }
    RecoveryWorker(const RecoveryWorker&) = delete;
    RecoveryWorker& operator=(const RecoveryWorker&) = delete;
private:
    void Run() noexcept {
        try {
            std::unique_lock<std::recursive_mutex> lock(mutex);
            while (!stopping_) {
                recoveryWake.wait(lock, [this] { return stopping_ || HasPendingProtection(); });
                if (stopping_) break;
                recoveryWake.wait_for(lock, std::chrono::milliseconds(100), [this] { return stopping_; });
                if (stopping_) break;
                for (const auto& entry : sources) {
                    if (entry.second->handle == INVALID_HANDLE_VALUE) {
                        DWORD error = 0;
                        (void)entry.second->Open(entry.second->path, false, &error);
                    }
                }
                UpdateProtectionStateLocked();
            }
        } catch (...) {
            recoveryFailed.store(true);
            NotifyProtectionState();
        }
    }
    bool stopping_ = false;
    std::thread thread_;
};
[[nodiscard]] inline bool EnsureRecoveryWorker(DWORD* error) {
    try { static RecoveryWorker worker; }
    catch (...) { *error = ERROR_NOT_ENOUGH_MEMORY; return false; }
    if (HasRecoveryFailure()) { *error = ERROR_GEN_FAILURE; return false; }
    return true;
}

// The document owner calls Acquire before loading. Closing a display releases
// only that ownership; checkpoints keep their original protected independently.
[[nodiscard]] inline bool Acquire(const std::filesystem::path& path, DWORD* error) {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    const auto key = Key(path);
    if (key.empty()) { *error = ERROR_BAD_PATHNAME; return false; }
    if (!EnsureRecoveryWorker(error)) return false;
    for (const auto& entry : sources) {
        if (entry.second->path == key) {
            // A checkpoint-only registration can be pending because an external
            // writer/delete handle was already present. It must not turn a new
            // document open into an unprotected success. Missing originals keep
            // the existing stage-recovery open behavior.
            if (entry.second->handle == INVALID_HANDLE_VALUE &&
                !documentOwners.count(entry.first) &&
                !entry.second->Open(key, true, error)) return false;
            // An existing owner can follow its completed move while recovery
            // is pending. This does not admit an unrelated, unprotectable open.
            sources[key] = entry.second;
            documentOwners.insert(key);
            UpdateProtectionStateLocked();
            return true;
        }
    }
    auto source = std::make_shared<Source>();
    source->observeAccess = true;
    if (!source->Open(key, true, error)) return false;
    source->path = key;
    sources[key] = std::move(source);
    documentOwners.insert(key);
    UpdateProtectionStateLocked();
    return true;
}
inline void RemoveSourceIfUnownedLocked(const std::wstring& key) {
    if (documentOwners.count(key) || stageFiles.count(key)) return;
    for (const auto& stage : stageOwners) if (stage.second == key) return;
    sources.erase(key);
}

// Register only an existing checkpoint's original. Missing/unavailable originals
// remain pending for the existing read-only recovery worker: never recreate them
// or write a checkpoint into the original. Return protection separately from
// checkpoint persistence, which has already succeeded at the caller boundary.
[[nodiscard]] inline bool RetainStage(const std::filesystem::path& stage,
                                     const std::filesystem::path& original,
                                     DWORD* error) {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    const auto stageKey = Key(stage), key = Key(original);
    if (stageKey.empty() || key.empty()) { *error = ERROR_BAD_PATHNAME; return false; }
    const bool workerReady = EnsureRecoveryWorker(error);
    const auto previous = stageOwners.find(stageKey);
    const std::wstring previousKey = previous == stageOwners.end() ? std::wstring{} : previous->second;
    auto found = sources.find(key);
    if (found == sources.end()) {
        std::shared_ptr<Source> source;
        for (const auto& entry : sources)
            if (entry.second->path == key) { source = entry.second; break; }
        if (!source) {
            source = std::make_shared<Source>();
            source->observeAccess = true;
            source->path = key;
            (void)source->Open(key, false, error);
        }
        found = sources.emplace(key, std::move(source)).first;
    }
    stageOwners[stageKey] = key;
    if (!previousKey.empty() && previousKey != key) RemoveSourceIfUnownedLocked(previousKey);
    UpdateProtectionStateLocked();
    const bool protectedNow = found->second->handle != INVALID_HANDLE_VALUE;
    if (workerReady) *error = protectedNow ? ERROR_SUCCESS : ERROR_IO_PENDING;
    return workerReady && protectedNow;
}
inline void ReleaseStage(const std::filesystem::path& stage) {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    const auto found = stageOwners.find(Key(stage));
    if (found == stageOwners.end()) return;
    const auto key = found->second;
    stageOwners.erase(found);
    RemoveSourceIfUnownedLocked(key);
    UpdateProtectionStateLocked();
}
inline void Release(const std::filesystem::path& path) {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    const auto key = Key(path);
    documentOwners.erase(key);
    RemoveSourceIfUnownedLocked(key);
    UpdateProtectionStateLocked();
}
inline void ReleaseAll() {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    sources.clear();
    documentOwners.clear();
    stageOwners.clear();
    stageFiles.clear();
    source_access::Observer::Instance().DiscardNotice();
    noticeCooldown = {};
    UpdateProtectionStateLocked();
}

// Windows share restrictions also apply to this process. Suspend only the
// app-owned handles for one replacement/rename syscall sequence, restore them
// before retry waits or returning. Failed reacquisition remains registered for
// process-owned recovery; file mutation and protection are separate outcomes.
// Stage, backup, and the existing transaction recovery remain the data owners.
class Mutation {
public:
    Mutation(const std::filesystem::path& from, const std::filesystem::path& to, bool subtree = false)
        : lock_(mutex) {
        if (sources.empty()) return;
        const auto fromKey = Key(from), toKey = Key(to);
        if (fromKey.empty() || toKey.empty()) { error_ = ERROR_BAD_PATHNAME; return; }
        for (const auto& entry : sources) {
            const auto& path = entry.second->path;
            const bool child = subtree && path.size() > fromKey.size() &&
                path.compare(0, fromKey.size(), fromKey) == 0 && path[fromKey.size()] == L'\\';
            bool duplicate = false;
            for (const auto& prior : entries_) if (prior.source == entry.second) duplicate = true;
            if (!duplicate && (path == fromKey || child)) {
                entries_.push_back({path, toKey + path.substr(fromKey.size()), entry.second});
            }
        }
        for (auto& entry : entries_) {
            entry.source->Close();
        }
    }
    ~Mutation() { if (!finished_) { DWORD ignored = 0; (void)Finish(false, &ignored); } }
    Mutation(const Mutation&) = delete;
    Mutation& operator=(const Mutation&) = delete;
    [[nodiscard]] bool ready() const { return error_ == ERROR_SUCCESS; }
    [[nodiscard]] DWORD error() const { return error_; }
    [[nodiscard]] bool Finish(bool changed, DWORD* error) {
        if (finished_) { *error = ERROR_INVALID_STATE; return false; }
        finished_ = true;
        bool ok = ready();
        *error = error_;
        for (auto& entry : entries_) {
            const auto& target = changed ? entry.to : entry.from;
            DWORD openError = 0;
            if (!entry.source->Open(target, false, &openError)) { ok = false; *error = openError; }
            // The map key stays with the logical document owner until close.
            // A successful reopen can share this same handle at its new path.
            if (changed) entry.source->path.swap(entry.to);
        }
        UpdateProtectionStateLocked();
        lock_.unlock();
        return ok;
    }
    // Call only after a verified deletion has completed. Failure restores the
    // original handles; success retires their registrations without recreating
    // the deleted file or scheduling recovery for an intentionally removed path.
    [[nodiscard]] bool FinishRemoval(bool removed, DWORD* error) {
        if (!removed) return Finish(false, error);
        if (finished_) { *error = ERROR_INVALID_STATE; return false; }
        if (!ready()) return Finish(false, error);
        finished_ = true;
        *error = ERROR_SUCCESS;
        for (const auto& entry : entries_) {
            for (auto it = sources.begin(); it != sources.end();) {
                if (it->second == entry.source) {
                    documentOwners.erase(it->first);
                    stageFiles.erase(it->first);
                    for (auto stage = stageOwners.begin(); stage != stageOwners.end();) {
                        if (stage->second == it->first) stage = stageOwners.erase(stage);
                        else ++stage;
                    }
                    it = sources.erase(it);
                }
                else ++it;
            }
        }
        UpdateProtectionStateLocked();
        lock_.unlock();
        return true;
    }
private:
    struct Entry { std::wstring from, to; std::shared_ptr<Source> source; };
    std::unique_lock<std::recursive_mutex> lock_;
    std::vector<Entry> entries_;
    DWORD error_ = ERROR_SUCCESS;
    bool finished_ = false;
};

// Hold an existing stage file. A file that is already registered (also as a
// document) keeps its single handle. Missing files are not registered, so the
// recovery worker never waits for a stage file that was legitimately removed.
[[nodiscard]] inline bool AcquireStageFile(const std::filesystem::path& path, DWORD* error) {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    const auto key = Key(path);
    if (key.empty()) { *error = ERROR_BAD_PATHNAME; return false; }
    if (!EnsureRecoveryWorker(error)) return false;
    *error = ERROR_SUCCESS;
    if (sources.count(key)) { stageFiles.insert(key); return true; }
    for (const auto& entry : sources) {
        if (entry.second->path == key) { stageFiles.insert(key); return true; }
    }
    auto source = std::make_shared<Source>();
    source->observeAccess = true;
    source->kind = source_access::Kind::StageFile;
    if (!source->Open(key, false, error)) return false;
    source->path = key;
    sources[key] = std::move(source);
    stageFiles.insert(key);
    UpdateProtectionStateLocked();
    return true;
}
// Drop every stage-file hold (workspace switch). Documents and checkpoint
// originals keep their own registrations.
inline void ReleaseAllStageFiles() {
    const std::lock_guard<std::recursive_mutex> lock(mutex);
    const auto keys = stageFiles;
    stageFiles.clear();
    for (const auto& key : keys) RemoveSourceIfUnownedLocked(key);
    UpdateProtectionStateLocked();
}
// The app's own removal of a stage file: suspend the hold, delete, then
// retire the registration, or restore the hold if the deletion failed.
inline bool RemoveStageFile(const std::filesystem::path& path, std::error_code& ec) {
    ec.clear();
    Mutation mutation(path, path);
    if (!mutation.ready()) {
        ec.assign(static_cast<int>(mutation.error()), std::system_category());
        return false;
    }
    const bool removed = std::filesystem::remove(path, ec);
    DWORD ignored = 0;
    (void)mutation.FinishRemoval(!ec, &ignored);
    return removed;
}

struct RenameResult {
    std::error_code operationError;
    DWORD protectionError = ERROR_SUCCESS;
    bool moved = false;
};
[[nodiscard]] inline RenameResult Rename(const std::filesystem::path& from, const std::filesystem::path& to) {
    RenameResult result;
    Mutation mutation(from, to, true);
    if (!mutation.ready()) {
        result.operationError.assign(mutation.error(), std::system_category());
        return result;
    }
    std::error_code ec;
    std::filesystem::rename(from, to, ec);
    result.operationError = ec;
    result.moved = !ec;
    (void)mutation.Finish(result.moved, &result.protectionError);
    return result;
}
} // namespace document_source_protection
