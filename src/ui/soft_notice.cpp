#include "core/ui_notify.h"
#include "ui/soft_notice_appearance.h"

#include "app/startup_instance.h"
#include "core/fault_injection.h"
#include "theme/theme_calculation.h"
#include "ui/transient_display.h"
#include "ui/window_corners.h"

#include <algorithm>
#include <cwctype>

namespace {
static constexpr wchar_t kSoftNoticeClass[] = L"PdfWorkspaceSoftNotice";
// SoftNoticeProc timer ledger: 0x5E10 expires the current transient notice.
static constexpr UINT_PTR kSoftNoticeTimerId = 0x5E10;
static constexpr int kSoftNoticeMarginPx = 16;
static constexpr int kSoftNoticePaddingX = 12;
static constexpr int kSoftNoticePaddingY = 8;
static constexpr int kSoftNoticeMaxWidthPx = 420;
static constexpr int kSoftNoticeAnchorGapPx = 18;
static constexpr ULONGLONG kSoftNoticeRepeatSuppressMs = 4000;

struct SoftNoticeRepeatState {
    std::wstring message;
    SoftNoticeKind kind = SoftNoticeKind::Info;
    ULONGLONG lastShownTick = 0;
};

struct SoftNoticeState {
    HWND window = nullptr;
    HWND owner = nullptr;
    ULONGLONG deadline = 0;
    std::wstring text;
    SoftNoticeKind kind = SoftNoticeKind::Info;
    bool pressed = false;
    bool passive = false;
    SoftNoticeRepeatState lastShown;
};

SoftNoticeState g_notice;

static std::wstring NormalizeSoftNoticeText(const std::wstring& text) {
    std::wstring msg = text;
    msg.erase(std::remove(msg.begin(), msg.end(), L'\r'), msg.end());
    while (!msg.empty() && (msg.back() == L'\n' || iswspace(msg.back()))) msg.pop_back();
    return msg;
}

static HWND SoftNoticeRootOwner(HWND owner) {
    if (!owner) return nullptr;
    const HWND root = GetAncestor(owner, GA_ROOT);
    return root ? root : owner;
}

// Only track the immediately previous notice to cheaply suppress retry storms.
static bool ShouldSuppressRepeatedNotice(const std::wstring& message, SoftNoticeKind kind) {
    auto& state = g_notice.lastShown;
    const ULONGLONG now = GetTickCount64();
    if (state.kind == kind &&
        state.message == message &&
        state.lastShownTick != 0 &&
        now - state.lastShownTick < kSoftNoticeRepeatSuppressMs) {
        return true;
    }
    state.message = message;
    state.kind = kind;
    state.lastShownTick = now;
    return false;
}

static int DpiScaleY(HWND hWnd, int pxAt96Dpi) {
    HDC dc = GetDC(hWnd);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc) ReleaseDC(hWnd, dc);
    if (dpi <= 0) dpi = 96;
    return MulDiv(pxAt96Dpi, dpi, 96);
}

static void DrawSoftNoticeBackground(HDC hdc, const RECT& rc, COLORREF bg, COLORREF border) {
    HBRUSH br = CreateSolidBrush(bg);
    FillRect(hdc, &rc, br);
    DeleteObject(br);

    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
    Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

static void HideSoftNotice(bool resetRepeat) {
    if (!g_notice.window) return;
    g_notice.pressed = false;
    if (GetCapture() == g_notice.window) ReleaseCapture();
    KillTimer(g_notice.window, kSoftNoticeTimerId);
    g_notice.deadline = 0;
    if (resetRepeat) g_notice.lastShown = {};
    ShowWindow(g_notice.window, SW_HIDE);
}

static void GetSoftNoticeColors(const ui::SoftNoticeAppearance& appearance, SoftNoticeKind kind,
                               COLORREF& outBg, COLORREF& outBorder) {
    COLORREF accent = appearance.accent;
    switch (kind) {
    case SoftNoticeKind::Warning:
        accent = theme::LerpColor(appearance.accent, RGB(214, 144, 24), 0.75);
        break;
    case SoftNoticeKind::Error:
        accent = theme::LerpColor(appearance.accent, RGB(196, 64, 64), 0.85);
        break;
    case SoftNoticeKind::Info:
    default:
        break;
    }
    outBg = theme::LerpColor(appearance.background, accent, (kind == SoftNoticeKind::Info) ? 0.08 : 0.14);
    outBorder = theme::LerpColor(appearance.border, accent, (kind == SoftNoticeKind::Info) ? 0.20 : 0.42);
}

static LRESULT CALLBACK SoftNoticeProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return g_notice.passive ? HTTRANSPARENT : HTCLIENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (g_notice.passive) return 0;
        g_notice.pressed = true;
        SetCapture(hWnd);
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        if (g_notice.pressed) HideSoftNotice(true);
        return 0;
    case WM_CAPTURECHANGED:
        g_notice.pressed = false;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (wParam == kSoftNoticeTimerId) {
            // KillTimer does not remove queued WM_TIMER messages. An old
            // expiration must not hide a newly displayed notice.
            if (g_notice.deadline && GetTickCount64() < g_notice.deadline) return 0;
            HideSoftNotice(false);
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc{};
        GetClientRect(hWnd, &rc);

        const auto appearance = ui::CurrentSoftNoticeAppearance();
        COLORREF bg{}, border{};
        GetSoftNoticeColors(appearance, g_notice.kind, bg, border);

        DrawSoftNoticeBackground(hdc, rc, bg, border);

        RECT trc = rc;
        int padX = DpiScaleY(hWnd, kSoftNoticePaddingX);
        int padY = DpiScaleY(hWnd, kSoftNoticePaddingY);
        trc.left += padX;
        trc.right -= padX;
        trc.top += padY;
        trc.bottom -= padY;

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, appearance.text);
        HFONT old = nullptr;
        if (appearance.font) old = static_cast<HFONT>(SelectObject(hdc, appearance.font));
        DrawTextW(hdc, g_notice.text.c_str(), -1, &trc, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
        if (old) SelectObject(hdc, old);

        EndPaint(hWnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        if (g_notice.window == hWnd) {
            g_notice.window = nullptr;
            g_notice.owner = nullptr;
            g_notice.deadline = 0;
            g_notice.pressed = false;
            g_notice.lastShown = {};
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

static void EnsureSoftNoticeWindow(HWND ownerForZOrder) {
    if (g_notice.window && IsWindow(g_notice.window)) return;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = SoftNoticeProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kSoftNoticeClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
        registered = true;
    }

    g_notice.window = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kSoftNoticeClass,
        L"",
        WS_POPUP,
        0, 0, 10, 10,
        ownerForZOrder,
        nullptr,
        GetModuleHandleW(nullptr),
        nullptr);
    if (g_notice.window) {
        const HRESULT corners = ui::ApplyAuxiliaryWindowCorners(g_notice.window);
        (void)corners;
    }
}

static RECT SoftNoticeFallbackWorkRect() {
    return RECT{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
}

static RECT SoftNoticeWorkRectForRect(const RECT& rc) {
    HMONITOR monitor = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (monitor && GetMonitorInfoW(monitor, &mi)) {
        return mi.rcWork;
    }
    return SoftNoticeFallbackWorkRect();
}

static RECT SoftNoticeWorkRectForPoint(const POINT& pt) {
    HMONITOR monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (monitor && GetMonitorInfoW(monitor, &mi)) {
        return mi.rcWork;
    }
    return SoftNoticeFallbackWorkRect();
}

static bool TryGetSoftNoticeCursorPoint(HWND anchor, POINT* outPt) {
    if (!outPt) return false;
    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    if (anchor && IsWindow(anchor)) {
        RECT anchorRc{};
        if (GetWindowRect(anchor, &anchorRc) && !PtInRect(&anchorRc, pt)) {
            return false;
        }
    }
    *outPt = pt;
    return true;
}

static bool TryGetSoftNoticeFocusRect(HWND anchor, RECT* outRc) {
    if (!outRc) return false;

    HWND focus = nullptr;
    DWORD threadId = 0;
    if (anchor && IsWindow(anchor)) {
        threadId = GetWindowThreadProcessId(anchor, nullptr);
    }
    if (threadId != 0) {
        GUITHREADINFO info{};
        info.cbSize = sizeof(info);
        if (GetGUIThreadInfo(threadId, &info)) {
            focus = info.hwndFocus;
        }
    }
    if (!focus) {
        focus = GetFocus();
    }
    if (!focus || !IsWindow(focus) || !IsWindowVisible(focus)) return false;
    if (anchor && focus != anchor && !IsChild(anchor, focus)) return false;
    if (!GetWindowRect(focus, outRc)) return false;
    return (outRc->right > outRc->left && outRc->bottom > outRc->top);
}

static void ClampSoftNoticePosition(const RECT& workRc, int margin, int w, int h, int* x, int* y) {
    if (!x || !y) return;
    const int minX = static_cast<int>(workRc.left) + margin;
    const int minY = static_cast<int>(workRc.top) + margin;
    const int maxX = std::max(minX, static_cast<int>(workRc.right) - w - margin);
    const int maxY = std::max(minY, static_cast<int>(workRc.bottom) - h - margin);
    *x = std::clamp(*x, minX, maxX);
    *y = std::clamp(*y, minY, maxY);
}

static void PlaceSoftNoticeNearPoint(const POINT& pt, const RECT& workRc,
                                     int gap, int margin, int w, int h, int* outX, int* outY) {
    if (!outX || !outY) return;
    int x = pt.x + gap;
    int y = pt.y + gap;
    if (x + w + margin > static_cast<int>(workRc.right)) {
        x = pt.x - w - gap;
    }
    if (y + h + margin > static_cast<int>(workRc.bottom)) {
        y = pt.y - h - gap;
    }
    ClampSoftNoticePosition(workRc, margin, w, h, &x, &y);
    *outX = x;
    *outY = y;
}

static void PlaceSoftNoticeNearRect(const RECT& targetRc, const RECT& workRc,
                                    int gap, int margin, int w, int h, int* outX, int* outY) {
    if (!outX || !outY) return;
    int x = static_cast<int>(targetRc.left) + gap;
    int y = static_cast<int>(targetRc.bottom) + gap;
    if (x + w + margin > static_cast<int>(workRc.right)) {
        x = static_cast<int>(targetRc.right) - w - gap;
    }
    if (y + h + margin > static_cast<int>(workRc.bottom)) {
        y = static_cast<int>(targetRc.top) - h - gap;
    }
    ClampSoftNoticePosition(workRc, margin, w, h, &x, &y);
    *outX = x;
    *outY = y;
}

static void PlaceSoftNoticeBottomRight(const RECT& ownerRc, const RECT& workRc,
                                       int margin, int w, int h, int* outX, int* outY) {
    if (!outX || !outY) return;
    int x = static_cast<int>(ownerRc.right) - w - margin;
    int y = static_cast<int>(ownerRc.bottom) - h - margin;
    ClampSoftNoticePosition(workRc, margin, w, h, &x, &y);
    *outX = x;
    *outY = y;
}
static void ShowSoftNoticeImpl(HWND owner, const std::wstring& text, SoftNoticeKind kind, bool passive) {
    const std::wstring msg = NormalizeSoftNoticeText(text);
    if (msg.empty()) return;
    if (passive && g_notice.window && IsWindowVisible(g_notice.window) && !g_notice.passive) return;
    HWND anchor = owner ? owner : GetForegroundWindow();
    if (!anchor) anchor = GetActiveWindow();
    anchor = SoftNoticeRootOwner(anchor);
    if (g_notice.owner != anchor) g_notice.lastShown = {};
    if (ShouldSuppressRepeatedNotice(msg, kind)) return;

    EnsureSoftNoticeWindow(anchor);
    if (!g_notice.window) {
        g_notice.lastShown = {};
        return;
    }

    LONG_PTR exStyle = GetWindowLongPtrW(g_notice.window, GWL_EXSTYLE);
    exStyle = passive ? exStyle | WS_EX_LAYERED | WS_EX_TRANSPARENT
                      : exStyle & ~(WS_EX_LAYERED | WS_EX_TRANSPARENT);
    SetLastError(ERROR_SUCCESS);
    if ((!SetWindowLongPtrW(g_notice.window, GWL_EXSTYLE, exStyle) && GetLastError() != ERROR_SUCCESS) ||
        (passive && !SetLayeredWindowAttributes(g_notice.window, 0, 255, LWA_ALPHA))) {
        HideSoftNotice(true);
        return;
    }
    g_notice.passive = passive;

    g_notice.pressed = false;
    if (GetCapture() == g_notice.window) ReleaseCapture();
    g_notice.owner = anchor;
    g_notice.text = msg;
    g_notice.kind = kind;

    RECT ownerRc{};
    if (!anchor || (passive && (!IsWindowVisible(anchor) || IsIconic(anchor))) || !GetWindowRect(anchor, &ownerRc)) {
        ownerRc = SoftNoticeFallbackWorkRect();
    }

    HDC hdc = GetDC(g_notice.window);
    const auto appearance = ui::CurrentSoftNoticeAppearance();
    HFONT oldFont = nullptr;
    if (hdc && appearance.font) oldFont = static_cast<HFONT>(SelectObject(hdc, appearance.font));

    int padX = DpiScaleY(g_notice.window, kSoftNoticePaddingX);
    int padY = DpiScaleY(g_notice.window, kSoftNoticePaddingY);
    int margin = DpiScaleY(g_notice.window, kSoftNoticeMarginPx);
    int gap = DpiScaleY(g_notice.window, kSoftNoticeAnchorGapPx);
    int maxW = DpiScaleY(g_notice.window, kSoftNoticeMaxWidthPx);

    RECT calc{ 0, 0, maxW - padX * 2, 0 };
    DrawTextW(hdc, g_notice.text.c_str(), -1, &calc, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_CALCRECT);

    if (hdc && oldFont) SelectObject(hdc, oldFont);
    if (hdc) ReleaseDC(g_notice.window, hdc);

    int w = (calc.right - calc.left) + padX * 2;
    int h = (calc.bottom - calc.top) + padY * 2;
    w = std::max(w, DpiScaleY(g_notice.window, 140));
    h = std::max(h, DpiScaleY(g_notice.window, 32));

    int x = 0;
    int y = 0;
    POINT cursorPt{};
    RECT focusRc{};
    if (!passive && TryGetSoftNoticeCursorPoint(anchor, &cursorPt)) {
        RECT workRc = SoftNoticeWorkRectForPoint(cursorPt);
        PlaceSoftNoticeNearPoint(cursorPt, workRc, gap, margin, w, h, &x, &y);
    } else if (!passive && TryGetSoftNoticeFocusRect(anchor, &focusRc)) {
        RECT workRc = SoftNoticeWorkRectForRect(focusRc);
        PlaceSoftNoticeNearRect(focusRc, workRc, gap, margin, w, h, &x, &y);
    } else {
        RECT workRc = SoftNoticeWorkRectForRect(ownerRc);
        PlaceSoftNoticeBottomRight(ownerRc, workRc, margin, w, h, &x, &y);
    }

    KillTimer(g_notice.window, kSoftNoticeTimerId);
    const UINT duration = passive ? std::min<UINT>(6000, ui::TransientDisplayDurationMs(msg))
                                  : ui::TransientDisplayDurationMs(msg);
    g_notice.deadline = GetTickCount64() + duration;
    // Only the owned UI-test instance may emulate an OS timer allocation
    // failure. Use the real failure cleanup, never throw through a WindowProc.
    const bool failTimerForTest = IsUiAutomationEnabled() &&
        fault_injection::ShouldThrow(L"SoftNotice:SetTimer");
    if (failTimerForTest || !SetTimer(g_notice.window, kSoftNoticeTimerId, duration, nullptr)) {
        // Never leave an unbounded topmost notice when no expiry can be armed.
        HideSoftNotice(true);
        return;
    }
    SetWindowPos(g_notice.window, HWND_TOPMOST, x, y, w, h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
    InvalidateRect(g_notice.window, nullptr, TRUE);
    UpdateWindow(g_notice.window);
}

} // namespace

void ShowSoftNotice(HWND owner, const std::wstring& text, SoftNoticeKind kind) {
    ShowSoftNoticeImpl(owner, text, kind, false);
}

void ShowPassiveSoftNotice(HWND owner, const std::wstring& text) {
    ShowSoftNoticeImpl(owner, text, SoftNoticeKind::Info, true);
}

void DismissSoftNotice(HWND owner, const std::wstring& expectedText) {
    if (!g_notice.window || !IsWindow(g_notice.window)) return;
    if (g_notice.owner != SoftNoticeRootOwner(owner) ||
        g_notice.text != NormalizeSoftNoticeText(expectedText)) return;
    HideSoftNotice(true);
}
