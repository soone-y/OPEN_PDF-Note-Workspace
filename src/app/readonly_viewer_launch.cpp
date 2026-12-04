#include "app/readonly_viewer_launch.h"

#include "core/app_core.h"
#include "core/localization.h"
#include "core/path_safety.h"
#include "core/ui_notify.h"
#include "core/windows_command_line.h"
#include "pdf_view/pdf_view.h"
#include "theme/readonly_viewer_theme.h"
#include "workspace/directory_hierarchy.h"
#include "workspace/navigation_paths.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <vector>

static constexpr const wchar_t* kReadOnlyViewerWindowClassName = L"PdfReadonlyViewerWindow";

struct ReadOnlyViewerCloseContext {
    int requested = 0;
};

static BOOL CALLBACK CloseReadOnlyViewerWindowEnumProc(HWND hwnd, LPARAM lParam) {
    auto* context = reinterpret_cast<ReadOnlyViewerCloseContext*>(lParam);
    if (!context || !hwnd) return TRUE;
    wchar_t className[128]{};
    if (GetClassNameW(hwnd, className, static_cast<int>(sizeof(className) / sizeof(className[0]))) <= 0) {
        return TRUE;
    }
    if (wcscmp(className, kReadOnlyViewerWindowClassName) != 0) return TRUE;
    if (PostMessageW(hwnd, WM_CLOSE, 0, 0)) {
        ++context->requested;
    }
    return TRUE;
}

static int RequestCloseAllReadOnlyViewerWindows() {
    ReadOnlyViewerCloseContext context{};
    EnumWindows(CloseReadOnlyViewerWindowEnumProc, reinterpret_cast<LPARAM>(&context));
    return context.requested;
}

void CloseAllReadOnlyViewerWindows(HWND owner) {
    const int count = RequestCloseAllReadOnlyViewerWindows();
    if (count <= 0) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.b9dd5145c6ff").c_str(),
                       SoftNoticeKind::Info);
        return;
    }
    ShowSoftNotice(owner, localization::Format(L"main.read_only.close_windows", {
        { L"COUNT", std::to_wstring(count) }
    }), SoftNoticeKind::Info);
}

static std::filesystem::path CurrentMainExecutableDir() {
    std::vector<wchar_t> buffer(512, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (len > 0 && len + 1 < buffer.size()) {
            return std::filesystem::path(std::wstring(buffer.data(), len)).parent_path();
        }
        if (len == 0 || buffer.size() >= 32768) return {};
        buffer.resize(buffer.size() * 2, L'\0');
    }
}

static std::filesystem::path FindReadOnlyViewerExecutable() {
    const std::filesystem::path exeDir = CurrentMainExecutableDir();
    if (exeDir.empty()) return {};

    const auto viewer = exeDir / L"readonly_viewer.exe";
    std::error_code ec;
    if (std::filesystem::is_regular_file(viewer, ec) && !ec) return viewer;
    return {};
}

static std::wstring BuildReadonlyViewerThemeParams() {
    const std::wstring inlineTheme = readonly_viewer::BuildInlineThemeSpec(g_theme);
    if (inlineTheme.empty()) return {};
    return L"--theme-inline " + QuoteWindowsCommandLineArg(inlineTheme);
}

static bool LaunchReadOnlyViewerWithParams(HWND owner, const std::wstring& params) {
    const std::filesystem::path viewer = FindReadOnlyViewerExecutable();
    const std::filesystem::path viewerDir = viewer.parent_path();
    if (viewer.empty() || viewerDir.empty()) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.235ee0cf5b9e").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    std::wstring commandLine = QuoteWindowsCommandLineArg(viewer.wstring());
    if (!params.empty()) {
        commandLine += L" ";
        commandLine += params;
    }
    std::wstring workingDir = viewerDir.wstring();
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWNORMAL;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(viewer.c_str(),
                        commandLine.data(),
                        nullptr,
                        nullptr,
                        FALSE,
                        0,
                        nullptr,
                        workingDir.empty() ? nullptr : workingDir.c_str(),
                        &si,
                        &pi)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.b31dd323b81d").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool LaunchReadOnlyViewerEmpty(HWND owner) {
    return LaunchReadOnlyViewerWithParams(owner, BuildReadonlyViewerThemeParams());
}

static int ReadonlyViewerInitialPageForPath(const std::wstring& path) {
    if (path.empty() || CurrentLogicalPdfPath().empty()) return 1;
    if (NormalizePathKey(path) != NormalizePathKey(CurrentLogicalPdfPath())) return 1;
    const int pageIndex = PageAtCurrentView();
    return std::max(1, pageIndex + 1);
}

bool LaunchReadOnlyViewerForPdfAt(HWND owner,
                                  const std::wstring& pdfPath,
                                  int pageIndex,
                                  double yPt,
                                  bool hasY) {
    if (pdfPath.empty()) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.7c387df4ecdb").c_str(),
                       SoftNoticeKind::Info);
        return false;
    }
    std::filesystem::path path(pdfPath);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec || !std::filesystem::is_regular_file(path, ec) || ec) {
        ShowSoftNotice(owner, localization::Format(L"main.pdf.not_found", {{L"PATH", pdfPath}}),
                       SoftNoticeKind::Warning);
        return false;
    }
    if (!IsPdfFile(path)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.8fecbc9016f4").c_str(),
                       SoftNoticeKind::Info);
        return false;
    }
    std::filesystem::path launchPath = CanonicalOrSelf(path);
    if (launchPath.empty()) launchPath = path;
    const std::wstring launchPdfPath = launchPath.wstring();

    const int pageOneBased = (pageIndex >= 0) ? (pageIndex + 1)
                                             : ReadonlyViewerInitialPageForPath(launchPdfPath);
    std::wstring params = L"--pdf " + QuoteWindowsCommandLineArg(launchPdfPath);
    params += L" --page " + std::to_wstring(std::max(1, pageOneBased));
    if (hasY && std::isfinite(yPt)) {
        params += L" --pdf-y-pt " + std::to_wstring(std::clamp(yPt, -50000.0, 50000.0));
    }
    params += L" --annotations ";
    params += g_showAnnots ? L"on" : L"off";
    const std::wstring themeParams = BuildReadonlyViewerThemeParams();
    if (!themeParams.empty()) {
        params += L" ";
        params += themeParams;
    }
    return LaunchReadOnlyViewerWithParams(owner, params);
}

bool LaunchReadOnlyViewerForFolder(HWND owner, const std::wstring& folderPath) {
    if (folderPath.empty()) return false;
    std::error_code ec;
    const std::filesystem::path folder = CanonicalOrSelf(std::filesystem::path(folderPath));
    if (folder.empty() || !std::filesystem::is_directory(folder, ec) || ec ||
        folder.wstring().rfind(L"\\\\", 0) == 0) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.6537951f6941").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    std::wstring params = L"--folder " + QuoteWindowsCommandLineArg(folder.wstring());
    const std::wstring themeParams = BuildReadonlyViewerThemeParams();
    if (!themeParams.empty()) params += L" " + themeParams;
    return LaunchReadOnlyViewerWithParams(owner, params);
}

bool LaunchReadOnlyViewerForFile(HWND owner, const std::wstring& filePath) {
    const std::filesystem::path path = CanonicalOrSelf(std::filesystem::path(filePath));
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec) || ec) return false;
    if (IsClropFilePath(path)) {
        SilentDialogOptions dialog;
        dialog.title = localization::Text(L"main.ui.13c4241e46e2").c_str();
        dialog.message = localization::Text(L"main.ui.136fea9879a5").c_str();
        dialog.kind = SoftNoticeKind::Info;
        dialog.buttons = SilentDialogButtons::YesNo;
        dialog.yesLabel = localization::Text(L"main.ui.c2220f9e1483").c_str();
        dialog.noLabel = localization::Text(L"main.ui.3672b0b92134").c_str();
        dialog.defaultResult = SilentDialogResult::No;
        dialog.escapeResult = SilentDialogResult::No;
        if (ShowSilentDialog(owner, dialog) != SilentDialogResult::Yes) return false;
    }
    std::wstring params = L"--open " + QuoteWindowsCommandLineArg(path.wstring());
    const std::wstring themeParams = BuildReadonlyViewerThemeParams();
    if (!themeParams.empty()) params += L" " + themeParams;
    return LaunchReadOnlyViewerWithParams(owner, params);
}

bool LaunchReadOnlyViewerForPair(HWND owner,
                                 const std::filesystem::path& pdf,
                                 const std::filesystem::path& clrop) {
    return LaunchReadOnlyViewerWithParams(owner, L"--pair-preview " + QuoteWindowsCommandLineArg(pdf.wstring()) +
                                                   L" " + QuoteWindowsCommandLineArg(clrop.wstring()));
}
