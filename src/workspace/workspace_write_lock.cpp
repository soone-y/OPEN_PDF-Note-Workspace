#include "workspace/workspace_write_lock.h"
#include "core/document_source_protection.h"
#include "core/localization.h"
#include "core/workspace_layout.h"

#include <windows.h>

#include <cstdint>
#include <cwctype>
#include <unordered_map>
#include <vector>

namespace {

std::wstring g_workspaceWriteLockKey;
std::filesystem::path g_workspaceWriteLockRoot;
// Each pin is also observed so a blocked delete or move of the folder (or of
// a folder that contains it) is explained by the shared protection notice.
struct ManagementFolderPin {
    HANDLE handle = INVALID_HANDLE_VALUE;
    source_access::Observer::Id observation = 0;
};
std::unordered_map<std::wstring, ManagementFolderPin> g_managementFolderPins;
std::unordered_map<std::wstring, HANDLE> g_documentOpenLocks;
int g_documentOpenLockTransitionDepth = 0;
thread_local int g_documentOpenLockNoticeSuppressionDepth = 0;
thread_local unsigned long long g_suppressedDocumentOpenLockConflictSequence = 0;

std::wstring NormalizeWorkspaceWriteLockKey(const std::filesystem::path& root) {
    if (root.empty()) return {};

    std::error_code ec;
    std::filesystem::path normalized = std::filesystem::weakly_canonical(root, ec);
    if (ec || normalized.empty()) {
        ec.clear();
        normalized = std::filesystem::absolute(root, ec);
    }
    if (ec || normalized.empty()) return {};

    std::wstring key = normalized.lexically_normal().wstring();
    for (wchar_t& ch : key) {
        ch = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
    }
    return key;
}

std::uint64_t WorkspaceWriteLockHash(const std::wstring& value) {
    std::uint64_t hash = 14695981039346656037ull;
    for (wchar_t ch : value) {
        const std::uint16_t codeUnit = static_cast<std::uint16_t>(ch);
        hash ^= static_cast<std::uint8_t>(codeUnit & 0xffu);
        hash *= 1099511628211ull;
        hash ^= static_cast<std::uint8_t>(codeUnit >> 8u);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::wstring WorkspaceWriteLockName(const std::wstring& key) {
    wchar_t hash[17]{};
    swprintf_s(hash, L"%016llx", static_cast<unsigned long long>(WorkspaceWriteLockHash(key)));
    return L"Local\\PdfNoteWorkspaceWriteLock_" + std::wstring(hash);
}

std::wstring NormalizeDocumentOpenLockKey(const std::filesystem::path& path) {
    // Do not admit new document path spellings before note/stage identity and
    // editor caches support them. Native extended paths remain valid for the
    // internal replacement boundary, and ordinary-path mutex names stay intact.
    if (path.empty() || !path.is_absolute() || IsUncPath(path)) return {};
    return NormalizeWorkspaceWriteLockKey(path);
}

std::wstring DocumentOpenLockName(const std::wstring& key) {
    wchar_t hash[17]{};
    swprintf_s(hash, L"%016llx", static_cast<unsigned long long>(WorkspaceWriteLockHash(key)));
    return L"Local\\PdfNoteDocumentOpenLock_" + std::wstring(hash);
}

void ReleaseDocumentOpenLockByKey(const std::wstring& key) {
    const auto found = g_documentOpenLocks.find(key);
    if (found == g_documentOpenLocks.end()) return;
    document_source_protection::Release(std::filesystem::path(key));
    ReleaseMutex(found->second);
    CloseHandle(found->second);
    g_documentOpenLocks.erase(found);
}

void ReleaseManagementFolderPins() {
    document_source_protection::ReleaseAllStageFiles();
    for (const auto& [key, pin] : g_managementFolderPins) {
        source_access::Observer::Instance().Remove(pin.observation);
        CloseHandle(pin.handle);
    }
    g_managementFolderPins.clear();
}

std::wstring FolderPinKey(const std::filesystem::path& dir) {
    std::wstring key = dir.lexically_normal().wstring();
    while (key.size() > 3 && (key.back() == L'\\' || key.back() == L'/')) key.pop_back();
    for (wchar_t& ch : key) {
        if (ch == L'/') ch = L'\\';
        ch = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
    }
    return key;
}

// Sharing is enforced only for handles with data access, so the pin holds
// FILE_LIST_DIRECTORY (an attribute-only handle would not stop a rename).
// Read and write sharing stay open: the app's own file writes, deletes and
// child renames inside are unaffected. Only openers that need DELETE on this
// folder (delete, rename, move, Recycle Bin) are refused.
void PinFolder(const std::filesystem::path& dir) {
    const std::wstring key = FolderPinKey(dir);
    if (key.empty() || g_managementFolderPins.count(key)) return;
    const std::wstring native = ToExtendedWin32PathIfAbsoluteLocal(dir);
    HANDLE handle = CreateFileW(native.c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT |
                                    FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info) ||
        !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        CloseHandle(handle);
        return;
    }
    ManagementFolderPin pin;
    pin.handle = handle;
    pin.observation = source_access::Observer::Instance().Add(handle, native, source_access::Kind::Folder);
    g_managementFolderPins.emplace(key, pin);
}

bool IsPinnableLocalRoot(const std::filesystem::path& root) {
    return !root.empty() && root.is_absolute() && !IsUncPath(root);
}

}  // namespace

void PinWorkspaceManagementFolders() {
    if (!IsPinnableLocalRoot(g_workspaceWriteLockRoot)) return;
    const auto managed = workspace_layout::Root(g_workspaceWriteLockRoot);
    const auto stage = workspace_layout::Unsaved(g_workspaceWriteLockRoot);
    PinFolder(managed);
    PinFolder(stage);
    std::error_code ec;
    for (std::filesystem::directory_iterator it(stage, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code typeEc;
        if (!it->is_directory(typeEc) || typeEc || it->is_symlink(typeEc)) continue;
        PinFolder(it->path());
        // Checkpoints left by an earlier run are held like new ones, so a
        // single file cannot be deleted before it is integrated.
        std::error_code fileEc;
        for (std::filesystem::directory_iterator file(it->path(), fileEc), fileEnd;
             !fileEc && file != fileEnd; file.increment(fileEc)) {
            std::error_code kindEc;
            if (!file->is_regular_file(kindEc) || kindEc || file->is_symlink(kindEc)) continue;
            DWORD error = ERROR_SUCCESS;
            (void)document_source_protection::AcquireStageFile(file->path(), &error);
        }
    }
}

void PinWorkspaceManagementFolder(const std::filesystem::path& dir) {
    if (!IsPinnableLocalRoot(g_workspaceWriteLockRoot) || dir.empty()) return;
    const std::wstring managed = FolderPinKey(workspace_layout::Root(g_workspaceWriteLockRoot));
    const std::wstring stage = FolderPinKey(workspace_layout::Unsaved(g_workspaceWriteLockRoot));
    const std::wstring target = FolderPinKey(dir);
    const auto within = [&](const std::wstring& base) {
        return target == base ||
               (target.size() > base.size() && target.compare(0, base.size(), base) == 0 &&
                target[base.size()] == L'\\');
    };
    if (target != managed && !within(stage)) return;
    // Pin outermost first so a folder is never held while its parent is free.
    std::vector<std::filesystem::path> chain;
    for (auto p = dir.lexically_normal(); !p.empty(); p = p.parent_path()) {
        chain.push_back(p);
        if (FolderPinKey(p) == managed || p == p.parent_path()) break;
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) PinFolder(*it);
}

bool AcquireWorkspaceWriteLock(const std::filesystem::path& workspaceRoot,
                               std::wstring* outError) {
    if (outError) outError->clear();

    const std::wstring key = NormalizeWorkspaceWriteLockKey(workspaceRoot);
    if (key.empty()) {
        if (outError) *outError = L"ワークスペースのパスを正規化できません。";
        return false;
    }
    if (key != g_workspaceWriteLockKey) ReleaseManagementFolderPins();
    g_workspaceWriteLockKey = key;
    g_workspaceWriteLockRoot = workspaceRoot;
    return true;
}

void ReleaseWorkspaceWriteLock() {
    ReleaseManagementFolderPins();
    g_workspaceWriteLockKey.clear();
    g_workspaceWriteLockRoot.clear();
}

WorkspaceOperationLock::WorkspaceOperationLock(const std::filesystem::path& workspaceRoot,
                                               std::wstring* outError) {
    if (outError) outError->clear();
    const std::wstring key = NormalizeWorkspaceWriteLockKey(workspaceRoot);
    if (key.empty()) {
        if (outError) *outError = L"ワークスペースのパスを正規化できません。";
        return;
    }

    const std::wstring name = WorkspaceWriteLockName(key);
    HANDLE candidate = CreateMutexW(nullptr, TRUE, name.c_str());
    if (!candidate) {
        if (outError) *outError = L"ワークスペース操作の排他を作成できません。";
        return;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(candidate);
        if (outError) *outError = L"このワークスペースでは別の共有操作が進行中です。";
        return;
    }
    handle_ = candidate;
}

WorkspaceOperationLock::~WorkspaceOperationLock() {
    if (!handle_) return;
    ReleaseMutex(handle_);
    CloseHandle(handle_);
    handle_ = nullptr;
}

DocumentOpenLockCandidate::DocumentOpenLockCandidate(const std::filesystem::path& path,
                                                     std::wstring* outError) {
    if (outError) outError->clear();
    key_ = NormalizeDocumentOpenLockKey(path);
    if (key_.empty()) {
        if (outError) *outError = L"開くファイルのパスを正規化できません。";
        return;
    }

    ++g_documentOpenLockTransitionDepth;
    if (g_documentOpenLocks.find(key_) != g_documentOpenLocks.end()) {
        DWORD error = 0;
        if (!document_source_protection::Acquire(path, &error)) {
            if (outError) *outError = localization::Format(L"workspace.source_protection_failed",
                {{L"code", std::to_wstring(error)}});
            --g_documentOpenLockTransitionDepth;
            return;
        }
        acquired_ = true;
        return;
    }

    const std::wstring name = DocumentOpenLockName(key_);
    HANDLE candidate = CreateMutexW(nullptr, TRUE, name.c_str());
    if (!candidate) {
        if (outError) *outError = L"ファイル排他を作成できません。";
        --g_documentOpenLockTransitionDepth;
        return;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(candidate);
        if (g_documentOpenLockNoticeSuppressionDepth > 0) {
            ++g_suppressedDocumentOpenLockConflictSequence;
        }
        if (outError) *outError = L"このファイルは別の PDF Note Workspace ウィンドウで開かれています。";
        --g_documentOpenLockTransitionDepth;
        return;
    }

    DWORD protectionError = 0;
    if (!document_source_protection::Acquire(path, &protectionError)) {
        ReleaseMutex(candidate);
        CloseHandle(candidate);
        if (outError) *outError = localization::Format(L"workspace.source_protection_failed",
            {{L"code", std::to_wstring(protectionError)}});
        --g_documentOpenLockTransitionDepth;
        return;
    }
    g_documentOpenLocks.emplace(key_, candidate);
    acquired_ = true;
    newlyAcquired_ = true;
}

DocumentOpenLockCandidate::~DocumentOpenLockCandidate() {
    if (g_documentOpenLockTransitionDepth > 0) --g_documentOpenLockTransitionDepth;
    if (newlyAcquired_) ReleaseDocumentOpenLockByKey(key_);
}

void DocumentOpenLockCandidate::CommitReplacing(const std::filesystem::path& previousPath) {
    if (!acquired_) return;
    const std::wstring previousKey = NormalizeDocumentOpenLockKey(previousPath);
    if (!previousKey.empty() && previousKey != key_) {
        ReleaseDocumentOpenLockByKey(previousKey);
    }
    newlyAcquired_ = false;
}

ScopedDocumentOpenLockNoticeSuppression::ScopedDocumentOpenLockNoticeSuppression() {
    conflictSequenceAtEntry_ = g_suppressedDocumentOpenLockConflictSequence;
    ++g_documentOpenLockNoticeSuppressionDepth;
}

ScopedDocumentOpenLockNoticeSuppression::~ScopedDocumentOpenLockNoticeSuppression() {
    if (g_documentOpenLockNoticeSuppressionDepth > 0) {
        --g_documentOpenLockNoticeSuppressionDepth;
    }
}

bool ScopedDocumentOpenLockNoticeSuppression::sawSuppressedConflict() const {
    return g_suppressedDocumentOpenLockConflictSequence != conflictSequenceAtEntry_;
}

bool ShouldNotifyDocumentOpenLockFailure() {
    return g_documentOpenLockNoticeSuppressionDepth == 0;
}

bool ShouldPromptForPdfPassword() {
    return g_documentOpenLockNoticeSuppressionDepth == 0;
}

bool IsDocumentOpenLockTransitionActive() {
    return g_documentOpenLockTransitionDepth > 0;
}

void ReleaseDocumentOpenLock(const std::filesystem::path& path) {
    ReleaseDocumentOpenLockByKey(NormalizeDocumentOpenLockKey(path));
}

void ReleaseAllDocumentOpenLocks() {
    document_source_protection::ReleaseAll();
    for (const auto& [key, handle] : g_documentOpenLocks) {
        ReleaseMutex(handle);
        CloseHandle(handle);
    }
    g_documentOpenLocks.clear();
}
