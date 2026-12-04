#include "ui/office_conversion_progress.h"

#include "core/app_core.h"
#include "core/localization.h"
#include "workspace/workspace_actions.h"

#include <commctrl.h>

namespace {

struct OfficeConversionProgressState {
    bool active = false;
    bool cancelRequested = false;
    bool closeOwnerAfterEnd = false;
    size_t current = 0;
    size_t total = 0;
    std::wstring fileName;
    ULONGLONG startedTick = 0;
    ULONGLONG lastRefreshTick = 0;
    bool finishingProcessTree = false;
    DWORD activeProcessCount = 0;
    HWND owner = nullptr;
    HWND window = nullptr;
    HWND label = nullptr;
    HWND progress = nullptr;
    HWND cancelButton = nullptr;
    bool ownerWasEnabled = false;
};

OfficeConversionProgressState s_officeConversionProgress;

} // namespace

bool IsOfficeConversionProgressActive() {
    return s_officeConversionProgress.active;
}

HWND GetOfficeConversionProgressWindow() {
    return s_officeConversionProgress.window;
}

std::wstring BuildOfficeConversionProgressStatusText() {
    if (!s_officeConversionProgress.active) return L"";

    const ULONGLONG now = GetTickCount64();
    const ULONGLONG started = s_officeConversionProgress.startedTick ? s_officeConversionProgress.startedTick : now;
    const unsigned long long elapsedSec = static_cast<unsigned long long>((now - started) / 1000);

    const bool finishing = s_officeConversionProgress.finishingProcessTree;
    std::wstring text = finishing
        ? (localization::Text(L"main.ui.1dbc3c466305").c_str())
        : (localization::Text(L"main.ui.abea31ab6b6f").c_str());
    size_t current = s_officeConversionProgress.current;
    size_t total = s_officeConversionProgress.total;
    if (total > 0) {
        if (current == 0) current = 1;
        text += std::to_wstring(current) + L"/" + std::to_wstring(total);
    } else {
        text += L"-";
    }
    if (!s_officeConversionProgress.fileName.empty()) {
        text += L" ";
        std::wstring fileName = s_officeConversionProgress.fileName;
        constexpr size_t kMaxProgressFileNameChars = 28;
        if (fileName.size() > kMaxProgressFileNameChars) {
            fileName = fileName.substr(0, kMaxProgressFileNameChars - 3) + L"...";
        }
        text += fileName;
    }
    text += L" ";
    text += std::to_wstring(elapsedSec);
    text += localization::Text(L"main.ui.ca7fc6a1fcc2").c_str();
    if (finishing) {
        text += localization::Text(L"main.ui.9734090a5c25").c_str();
        if (s_officeConversionProgress.activeProcessCount > 0) {
            text += L" (" + std::to_wstring(s_officeConversionProgress.activeProcessCount) +
                    (localization::Text(L"main.ui.146f796dfc46").c_str());
        }
    }
    return text;
}

static void RefreshOfficeConversionProgressWindowText() {
    if (!s_officeConversionProgress.label) return;
    std::wstring text = BuildOfficeConversionProgressStatusText();
    text += localization::Text(L"main.ui.418b815fd3bc").c_str();
    SetWindowTextW(s_officeConversionProgress.label, text.c_str());
}

void RequestOfficeConversionCancel(bool closeOwnerAfterEnd) {
    if (!s_officeConversionProgress.active) return;
    s_officeConversionProgress.cancelRequested = true;
    s_officeConversionProgress.closeOwnerAfterEnd =
        s_officeConversionProgress.closeOwnerAfterEnd || closeOwnerAfterEnd;
    CancelOfficeConversionJobsForExit();
    if (s_officeConversionProgress.cancelButton) {
        EnableWindow(s_officeConversionProgress.cancelButton, FALSE);
        SetWindowTextW(s_officeConversionProgress.cancelButton,
                       localization::Text(L"main.ui.eccfe8f6b569").c_str());
    }
    if (s_officeConversionProgress.label) {
        SetWindowTextW(s_officeConversionProgress.label,
                       localization::Text(L"main.ui.561271a5877f").c_str());
    }
}

bool IsOfficeConversionCancelRequested() {
    return s_officeConversionProgress.active && s_officeConversionProgress.cancelRequested;
}

static LRESULT CALLBACK OfficeConversionProgressProc(HWND hWnd, UINT msg,
                                                     WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        s_officeConversionProgress.window = hWnd;
        s_officeConversionProgress.label = CreateWindowExW(
            0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
            18, 16, 474, 48, hWnd, nullptr, g_hInst, nullptr);
        s_officeConversionProgress.progress = CreateWindowExW(
            0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
            18, 72, 474, 18, hWnd, nullptr, g_hInst, nullptr);
        s_officeConversionProgress.cancelButton = CreateWindowExW(
            0, L"BUTTON", localization::Text(L"main.ui.469c960d152d").c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            392, 104, 100, 30, hWnd, reinterpret_cast<HMENU>(IDCANCEL), g_hInst, nullptr);
        SetUIFont(s_officeConversionProgress.label);
        SetUIFont(s_officeConversionProgress.cancelButton);
        if (s_officeConversionProgress.progress) {
            SendMessageW(s_officeConversionProgress.progress, PBM_SETMARQUEE, TRUE, 40);
        }
        RefreshOfficeConversionProgressWindowText();
        ApplyThemeToDialog(hWnd);
        SetFocus(s_officeConversionProgress.cancelButton);
        return 0;
    }
    case WM_THEMECHANGED:
        ApplyThemeToDialog(hWnd);
        return 0;
    case WM_ERASEBKGND: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        HBRUSH bg = g_hThemeWindowBrush
            ? g_hThemeWindowBrush
            : reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        FillRect(hdc, &rc, bg);
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return ThemeCtlColorPanel(reinterpret_cast<HWND>(lParam),
                                  reinterpret_cast<HDC>(wParam));
    case WM_DRAWITEM:
        if (DrawThemeButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lParam))) return TRUE;
        break;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            RequestOfficeConversionCancel();
            return 0;
        }
        break;
    case WM_CLOSE:
        RequestOfficeConversionCancel();
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static bool ShowOfficeConversionProgressWindow(HWND owner) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = OfficeConversionProgressProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"PdfNoteOfficeConversionProgress";
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    s_officeConversionProgress.owner = owner ? owner : g_hMainWnd;
    HWND dialogOwner = s_officeConversionProgress.owner;
    // This is deliberately a modeless progress window.  LibreOffice conversion
    // runs in background workers, so editing and saving in the main window must
    // remain available while a conversion is in flight.
    s_officeConversionProgress.ownerWasEnabled = false;

    constexpr int width = 530;
    constexpr int height = 180;
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    RECT ownerRect{};
    if (dialogOwner && GetWindowRect(dialogOwner, &ownerRect)) {
        x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
        y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
    }
    HWND window = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
        wc.lpszClassName,
        localization::Text(L"main.ui.ea91551e7c9f").c_str(),
        WS_CAPTION | WS_POPUPWINDOW | WS_VISIBLE,
        x, y, width, height, dialogOwner, nullptr, g_hInst, nullptr);
    if (!window) {
        s_officeConversionProgress.ownerWasEnabled = false;
        return false;
    }
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    return true;
}

void UpdateOfficeConversionProgress(HWND owner, size_t current, size_t total,
                                           const std::filesystem::path& source) {
    const ULONGLONG now = GetTickCount64();
    const bool wasActive = s_officeConversionProgress.active;
    s_officeConversionProgress.active = true;
    s_officeConversionProgress.current = current;
    s_officeConversionProgress.total = total;
    s_officeConversionProgress.fileName = source.filename().wstring();
    s_officeConversionProgress.finishingProcessTree = false;
    s_officeConversionProgress.activeProcessCount = 0;
    if (!wasActive || s_officeConversionProgress.startedTick == 0) {
        s_officeConversionProgress.startedTick = now;
    }
    s_officeConversionProgress.lastRefreshTick = now;
    if (!wasActive && !ShowOfficeConversionProgressWindow(owner)) {
        s_officeConversionProgress.cancelRequested = true;
    }
    RefreshOfficeConversionProgressWindowText();
    RefreshStatusDisplay(owner ? owner : g_hMainWnd);
}

void BeginOfficeConversionProgress(HWND owner, size_t total,
                                          const std::filesystem::path& source) {
    s_officeConversionProgress = OfficeConversionProgressState{};
    UpdateOfficeConversionProgress(owner, total > 0 ? 1 : 0, total, source);
}

void PulseOfficeConversionProgress(HWND owner) {
    if (!s_officeConversionProgress.active) return;
    const ULONGLONG now = GetTickCount64();
    if (now - s_officeConversionProgress.lastRefreshTick < 1000) return;
    s_officeConversionProgress.lastRefreshTick = now;
    RefreshOfficeConversionProgressWindowText();
    RefreshStatusDisplay(owner ? owner : g_hMainWnd);
}

void EndOfficeConversionProgress(HWND owner) {
    if (!s_officeConversionProgress.active) return;
    HWND window = s_officeConversionProgress.window;
    HWND dialogOwner = s_officeConversionProgress.owner;
    const bool ownerWasEnabled = s_officeConversionProgress.ownerWasEnabled;
    const bool closeOwnerAfterEnd = s_officeConversionProgress.closeOwnerAfterEnd;
    if (window) DestroyWindow(window);
    if (dialogOwner && ownerWasEnabled) {
        EnableWindow(dialogOwner, TRUE);
        SetActiveWindow(dialogOwner);
    }
    s_officeConversionProgress = OfficeConversionProgressState{};
    RefreshStatusDisplay(owner ? owner : g_hMainWnd);
    if (closeOwnerAfterEnd && dialogOwner) {
        PostMessageW(dialogOwner, WM_CLOSE, 0, 0);
    }
}
