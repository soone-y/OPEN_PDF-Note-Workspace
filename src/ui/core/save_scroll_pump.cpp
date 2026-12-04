#include "ui/core/save_scroll_pump.h"

#include "core/app_core.h"
#include "ui/core/wheel_routing.h"

#include <windowsx.h>

static bool IsSameWindowOrChild(HWND hwnd, HWND root) {
    return hwnd && root && (hwnd == root || IsChild(root, hwnd));
}

static bool IsSaveScrollTarget(HWND hwnd) {
    if (!hwnd) return false;
    const HWND roots[] = {
        g_hPdfView,
        g_hNoteEdit,
        g_hLectureList,
        g_hSessionList,
        g_hPdfList,
        g_hNoteList,
        g_hAnnotList,
        g_hAnnotSummary,
        g_hBottomNote,
        g_hBottomMath,
        g_hBottomRight,
    };
    for (HWND root : roots) {
        if (IsSameWindowOrChild(hwnd, root)) return true;
    }
    return false;
}

static bool IsSavePumpPaintTarget(HWND hwnd, HWND owner) {
    HWND root = owner ? owner : g_hMainWnd;
    return IsSameWindowOrChild(hwnd, root) || IsSaveScrollTarget(hwnd);
}

static HWND SavePumpWheelTarget(const MSG& msg) {
    if (msg.message != WM_MOUSEWHEEL && msg.message != WM_MOUSEHWHEEL) return nullptr;
    POINT screenPt{ GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
    if (screenPt.x == 0 && screenPt.y == 0) {
        DWORD pos = GetMessagePos();
        screenPt.x = GET_X_LPARAM(pos);
        screenPt.y = GET_Y_LPARAM(pos);
    }
    HWND underCursor = WindowFromPoint(screenPt);
    if (IsSaveScrollTarget(underCursor)) return underCursor;
    return IsSaveScrollTarget(msg.hwnd) ? msg.hwnd : nullptr;
}

static bool IsSavePumpAllowedMessage(const MSG& msg, HWND owner) {
    switch (msg.message) {
    case WM_VSCROLL:
    case WM_HSCROLL:
        return IsSaveScrollTarget(msg.hwnd);
    case WM_PAINT:
    case WM_NCPAINT:
    case WM_ERASEBKGND:
        return IsSavePumpPaintTarget(msg.hwnd, owner);
    case kMsgPdfVirtualRenderComplete:
        return msg.hwnd == g_hPdfView;
    default:
        return false;
    }
}

void PumpSaveScrollMessages(HWND owner) {
    if (!IsSaveTransactionRunning()) return;
    MSG msg{};
    int processed = 0;
    while (processed < 32 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        if (RouteWheelToComboListIfNeeded(msg)) {
            ++processed;
            continue;
        }
        if (HWND wheelTarget = SavePumpWheelTarget(msg)) {
            SendMessageW(wheelTarget, msg.message, msg.wParam, msg.lParam);
            ++processed;
            continue;
        }
        if (IsSavePumpAllowedMessage(msg, owner)) {
            DispatchMessageW(&msg);
        }
        ++processed;
    }
}
