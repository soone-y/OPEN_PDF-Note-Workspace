#include "ui/lists/local_path_actions.h"

#include "core/app_core.h"
#include "core/localization.h"
#include "core/path_safety.h"
#include "core/ui_notify.h"
#include "ui/core/main_window_api.h"
#include "ui/dialogs/dialogs.h"
#include "ui/lists/local_path_browser.h"
#include "workspace/list_label_batch.h"

#include <shlobj.h>

#include <cstring>
#include <utility>

static std::filesystem::path ExistingDialogDirectoryOrEmpty(const std::filesystem::path& candidate) {
    if (candidate.empty()) return {};
    std::error_code ec;
    if (std::filesystem::exists(candidate, ec) && !ec &&
        std::filesystem::is_directory(candidate, ec) && !ec) {
        return candidate;
    }
    ec.clear();
    if (std::filesystem::exists(candidate, ec) && !ec &&
        std::filesystem::is_regular_file(candidate, ec) && !ec) {
        std::filesystem::path parent = candidate.parent_path();
        ec.clear();
        if (!parent.empty() &&
            std::filesystem::exists(parent, ec) && !ec &&
            std::filesystem::is_directory(parent, ec) && !ec) {
            return parent;
        }
    }
    return {};
}

static std::filesystem::path DialogExeDirectory() {
    std::vector<wchar_t> exePath(512, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, exePath.data(), static_cast<DWORD>(exePath.size()));
        if (len > 0 && len + 1 < exePath.size()) {
            return std::filesystem::path(std::wstring(exePath.data(), len)).parent_path();
        }
        if (len == 0 || exePath.size() >= 32768) {
            std::error_code ec;
            auto cur = std::filesystem::current_path(ec);
            return ec ? std::filesystem::path{} : cur;
        }
        exePath.resize(exePath.size() * 2, L'\0');
    }
}

std::filesystem::path DialogWorkspaceInitialFolder() {
    if (auto workspace = ExistingDialogDirectoryOrEmpty(std::filesystem::path(g_workspaceRoot));
        !workspace.empty()) {
        return workspace;
    }
    return ExistingDialogDirectoryOrEmpty(DialogExeDirectory());
}

std::filesystem::path DialogWorkspaceSelectionInitialFolder() {
    const std::filesystem::path workspace(g_workspaceRoot);
    if (!workspace.empty()) {
        if (auto parent = ExistingDialogDirectoryOrEmpty(workspace.parent_path()); !parent.empty()) {
            return parent;
        }
    }
    return DialogWorkspaceInitialFolder();
}

static std::filesystem::path DialogKnownFolderInitialFolder(REFKNOWNFOLDERID folderId) {
    PWSTR rawPath = nullptr;
    // Resolve the registered location without shell verification/creation.
    // Reject network locations before any filesystem query.
    if (SUCCEEDED(SHGetKnownFolderPath(folderId, KF_FLAG_DONT_VERIFY, nullptr, &rawPath)) && rawPath) {
        const std::filesystem::path candidate(rawPath);
        CoTaskMemFree(rawPath);
        if (IsUncPath(candidate) || candidate.root_path().empty() ||
            GetDriveTypeW(candidate.root_path().c_str()) == DRIVE_REMOTE) return {};
        bool isReparse = false;
        if (!TryIsReparsePointNoFollow(candidate, isReparse) || isReparse) return {};
        return ExistingDialogDirectoryOrEmpty(candidate);
    }
    if (rawPath) CoTaskMemFree(rawPath);
    return {};
}

std::filesystem::path DialogDownloadsInitialFolder() {
    if (auto downloads = DialogKnownFolderInitialFolder(FOLDERID_Downloads);
        !downloads.empty()) {
        return downloads;
    }
    return DialogWorkspaceInitialFolder();
}

std::filesystem::path DialogDocumentsInitialFolder() {
    if (auto documents = DialogKnownFolderInitialFolder(FOLDERID_Documents);
        !documents.empty()) {
        return documents;
    }
    return DialogWorkspaceInitialFolder();
}

std::filesystem::path DialogContextInitialFolder() {
    if (auto session = ExistingDialogDirectoryOrEmpty(std::filesystem::path(g_currentSessionPath));
        !session.empty()) {
        return session;
    }
    if (auto lecture = ExistingDialogDirectoryOrEmpty(std::filesystem::path(g_currentLecturePath));
        !lecture.empty()) {
        return lecture;
    }
    return DialogWorkspaceInitialFolder();
}

static std::filesystem::path ResolveDialogInitialFolder(const std::filesystem::path& initial) {
    if (auto dir = ExistingDialogDirectoryOrEmpty(initial); !dir.empty()) {
        return dir;
    }
    return DialogContextInitialFolder();
}

static local_path_browser::Host MainLocalPathBrowserHost() {
    return {
        g_hInst,
        g_config.useNativeFileDialogs,
        ResolveDialogInitialFolder,
        DialogKnownFolderInitialFolder,
        MainDialogOwner,
        PlaceOwnedPopupAtAppTopLeft,
        ShouldSkipImeMessageInLoop,
        [] { return g_hThemeWindowBrush; },
        ApplyThemeToDialog,
        ThemeCtlColorPanel,
        DrawThemeButton,
        [] {
            g_config.useNativeFileDialogs = true;
            if (!g_workspaceRoot.empty()) SaveWorkspaceConfig(g_workspaceRoot, g_config);
        },
        CopyPathToClipboard
    };
}

std::optional<std::wstring> PromptExistingLocalPath(
    HWND owner, const std::filesystem::path& initial, const std::wstring& title,
    bool requireDirectory, const std::filesystem::path& highlightPath,
    const std::wstring& confirmLabel) {
    auto picked = local_path_browser::PromptExistingPaths(
        MainLocalPathBrowserHost(), owner, initial, title, requireDirectory,
        /*allowMultiple=*/false, highlightPath, confirmLabel);
    if (picked.empty()) return std::nullopt;
    return std::move(picked.front());
}

std::optional<std::wstring> PromptExistingLocalPathAppFirst(
    HWND owner, const std::filesystem::path& initial, const std::wstring& title,
    bool requireDirectory, const std::wstring& confirmLabel) {
    return PromptExistingLocalPath(owner, initial, title, requireDirectory, {}, confirmLabel);
}

std::vector<std::wstring> PromptExistingLocalFolders(
    HWND owner, const std::filesystem::path& initial, const std::wstring& title,
    bool allowMultiple, const std::wstring& confirmLabel) {
    return local_path_browser::PromptExistingPaths(
        MainLocalPathBrowserHost(), owner, initial, title, /*requireDirectory=*/true,
        allowMultiple, {}, confirmLabel);
}

SavePathPromptSelection PromptSavePath(
    HWND owner, const std::wstring& title, const std::filesystem::path& directory,
    const std::wstring& defaultName, const std::wstring& defaultExtension) {
    return local_path_browser::PromptSavePath(
        MainLocalPathBrowserHost(), owner, title, directory, defaultName, defaultExtension);
}

std::optional<std::wstring> PickFileUnder(HWND owner,
                                                 const std::filesystem::path& initial,
                                                 const std::wstring& title,
                                                 const std::wstring& confirmLabel) {
    return PromptExistingLocalPath(owner, initial, title, /*requireDirectory=*/false, {}, confirmLabel);
}

std::vector<std::wstring> PickFilesUnder(HWND owner,
                                                const std::filesystem::path& initial,
                                                const std::wstring& title,
                                                const std::wstring& confirmLabel,
                                                bool importFileTools) {
    return local_path_browser::PromptExistingPaths(
        MainLocalPathBrowserHost(), owner, initial, title, /*requireDirectory=*/false,
        /*allowMultiple=*/true, {}, confirmLabel, importFileTools);
}

std::vector<std::wstring> PickOfficeFilesUnder(HWND owner,
                                                      const std::filesystem::path& initial,
                                                      const std::wstring& title,
                                                      const std::wstring& confirmLabel) {
    return PickFilesUnder(owner, initial, title, confirmLabel);
}

bool SetMainClipboardUnicodeText(HWND owner, const std::wstring& text) {
    HWND clipOwner = owner ? owner : g_hMainWnd;
    if (!OpenClipboard(clipOwner)) return false;
    EmptyClipboard();

    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hmem) {
        CloseClipboard();
        return false;
    }

    void* dst = GlobalLock(hmem);
    if (!dst) {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }
    memcpy(dst, text.c_str(), bytes);
    GlobalUnlock(hmem);

    if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool CopyPathToClipboard(HWND owner, const std::wstring& path) {
    if (path.empty()) return false;
    if (!SetMainClipboardUnicodeText(owner, path)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.ed39c29a1bfa").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    ShowSoftNotice(owner,
                   localization::Text(L"main.ui.350e40bdd203").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

bool CopyItemNameToClipboard(HWND owner, const std::filesystem::path& path) {
    const auto name = workspace_display::FilenameOrPath(path);
    if (name.empty()) return false;
    const bool copied = SetMainClipboardUnicodeText(owner, name);
    ShowSoftNotice(owner, localization::Text(copied ? L"workspace.context.name_copied"
                                                   : L"workspace.context.name_copy_failed"),
                   copied ? SoftNoticeKind::Info : SoftNoticeKind::Warning);
    return copied;
}
