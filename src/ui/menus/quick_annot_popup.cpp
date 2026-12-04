#include "ui/menus/quick_annot_popup.h"

#include "core/app_core.h"
#include "ui/annot_tool_presentation.h"
#include "core/localization.h"
#include "theme/theme_calculation.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <string>
#include <utility>
#include <vector>

static POINT g_prevMouseMoveScreenPt{};
static DWORD g_prevMouseMoveTick = 0;
static HWND g_prevMouseMoveHwnd = nullptr;
static POINT g_recentMouseMoveScreenPt{};
static DWORD g_recentMouseMoveTick = 0;
static HWND g_recentMouseMoveHwnd = nullptr;
static HWND g_quickAnnotPrimedHwnd = nullptr;
static DWORD g_quickAnnotPrimedTick = 0;
static HWND g_quickAnnotMenuActiveHwnd = nullptr;
static HWND g_suppressedQuickAnnotContextHwnd = nullptr;
static DWORD g_suppressedQuickAnnotContextTick = 0;
static constexpr wchar_t kQuickAnnotPopupClassName[] = L"ClroQuickAnnotPopup";

struct QuickAnnotPopupItem {
    int command = 0;
    RECT rc{};
    bool enabled = true;
    bool active = false;
    std::wstring label;
};

struct QuickAnnotPopupState {
    HWND popupHwnd = nullptr;
    HWND hostHwnd = nullptr;
    std::vector<QuickAnnotPopupItem> items;
    int hotIndex = -1;
};

static QuickAnnotPopupState g_quickAnnotPopup;
static bool g_quickAnnotPopupClosing = false;

static std::wstring NormalizeQuickAnnotPopupPlacement(const std::wstring& value) {
    std::wstring v = value;
    std::transform(v.begin(), v.end(), v.begin(), ::towlower);
    if (v == L"boundary") return L"boundary";
    if (v == L"up") return L"up";
    if (v == L"down") return L"down";
    return L"auto";
}

static LRESULT CALLBACK QuickAnnotPopupProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static bool EnsureQuickAnnotPopupClass() {
    static bool s_registered = false;
    if (s_registered) return true;
    WNDCLASSW wc{};
    wc.lpfnWndProc = QuickAnnotPopupProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kQuickAnnotPopupClassName;
    wc.hbrBackground = nullptr;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    s_registered = true;
    return true;
}

static int HitTestQuickAnnotPopupItem(const POINT& clientPt) {
    for (size_t i = 0; i < g_quickAnnotPopup.items.size(); ++i) {
        const auto& item = g_quickAnnotPopup.items[i];
        if (PtInRect(&item.rc, clientPt)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

static void ResetQuickAnnotPopupOnly() {
    g_quickAnnotPopup.popupHwnd = nullptr;
    g_quickAnnotPopup.hostHwnd = nullptr;
    g_quickAnnotPopup.items.clear();
    g_quickAnnotPopup.hotIndex = -1;
}

static void CloseQuickAnnotPopup(bool commitSelection) {
    HWND popup = g_quickAnnotPopup.popupHwnd;
    if (!popup) {
        ResetQuickAnnotPopupOnly();
        return;
    }

    int selected = (commitSelection && g_quickAnnotPopup.hotIndex >= 0 &&
                    g_quickAnnotPopup.hotIndex < static_cast<int>(g_quickAnnotPopup.items.size()))
                       ? g_quickAnnotPopup.hotIndex
                       : -1;
    HWND host = g_quickAnnotPopup.hostHwnd;
    int chosenCommand = 0;
    bool chosenEnabled = false;
    if (selected >= 0) {
        const auto& item = g_quickAnnotPopup.items[static_cast<size_t>(selected)];
        chosenCommand = item.command;
        chosenEnabled = item.enabled;
    }

    g_quickAnnotPopupClosing = true;
    if (g_quickAnnotMenuActiveHwnd == host) {
        g_quickAnnotMenuActiveHwnd = nullptr;
    }
    ResetQuickAnnotPopupOnly();
    if (GetCapture() == popup) {
        ReleaseCapture();
    }
    DestroyWindow(popup);
    g_quickAnnotPopupClosing = false;

    if (selected >= 0 && chosenEnabled) {
        if (chosenCommand != 0) {
            HWND target = g_hMainWnd ? g_hMainWnd : (host ? GetParent(host) : nullptr);
            if (target) {
                SendMessageW(target, WM_COMMAND, MAKEWPARAM(chosenCommand, kAnnotContextMenuCommandCode), reinterpret_cast<LPARAM>(host));
            }
        }
    }
}

static SIZE MeasureQuickAnnotPopup(HWND host, std::vector<QuickAnnotPopupItem>& items) {
    const int itemH = 24;
    const int padX = 10;
    const int padY = 6;
    const int minW = 120;
    SIZE out{ minW, padY * 2 };

    HDC hdc = GetDC(host ? host : g_hMainWnd);
    HFONT font = g_hUIFont ? g_hUIFont : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    HFONT old = hdc && font ? static_cast<HFONT>(SelectObject(hdc, font)) : nullptr;
    int maxTextW = 0;
    for (auto& item : items) {
        SIZE textSize{};
        if (hdc && !item.label.empty()) {
            GetTextExtentPoint32W(hdc, item.label.c_str(), static_cast<int>(item.label.size()), &textSize);
        }
        maxTextW = std::max(maxTextW, static_cast<int>(textSize.cx));
    }
    if (hdc && old) SelectObject(hdc, old);
    if (hdc) ReleaseDC(host ? host : g_hMainWnd, hdc);

    out.cx = std::max(minW, maxTextW + padX * 2);
    out.cy = std::max(0, static_cast<int>(items.size()) * itemH + padY * 2);

    int y = padY;
    for (auto& item : items) {
        item.rc = RECT{ 0, y, out.cx, y + itemH };
        y += itemH;
    }
    return out;
}

static std::wstring QuickAnnotFormatPt(double pt) {
    wchar_t buf[32]{};
    swprintf_s(buf, L"%.1f", pt);
    std::wstring s = buf;
    if (s.size() >= 2 && s.substr(s.size() - 2) == L".0") s.resize(s.size() - 2);
    return s;
}

static std::wstring QuickAnnotPtLabel(const wchar_t* label, double pt) {
    return std::wstring(label) + L" (" + QuickAnnotFormatPt(pt) + L"pt)";
}

static std::wstring QuickAnnotAlphaLabel(const wchar_t* label, double alpha) {
    int pct = static_cast<int>(std::llround(std::clamp(alpha, 0.0, 1.0) * 100.0));
    return std::wstring(label) + L" (" + std::to_wstring(pct) + L"%)";
}

static void AddQuickAnnotContextOptions(std::vector<QuickAnnotPopupItem>& items) {
    auto addItem = [&](int command, const std::wstring& label, bool active) {
        QuickAnnotPopupItem item{};
        item.command = command;
        item.enabled = true;
        item.active = active;
        item.label = label;
        items.push_back(std::move(item));
    };

    if (ToolbarHasFontOptions(g_toolMode)) {
        static constexpr int kFontPt10[] = { 100, 120, 140, 160, 180, 200, 240, 280, 320 };
        const int currentPt10 = static_cast<int>(std::llround(std::clamp(g_textFontPt, 6.0, 96.0) * 10.0));
        for (int i = 0; i < static_cast<int>(std::size(kFontPt10)); ++i) {
            const double pt = static_cast<double>(kFontPt10[i]) / 10.0;
            addItem(ID_ANNOT_CONTEXT_FONT_SIZE_BASE + i,
                    std::wstring(localization::Text(L"core.app.403156da627f")) + QuickAnnotFormatPt(pt) + L"pt",
                    std::abs(currentPt10 - kFontPt10[i]) <= 1);
        }
    }

    if (ToolbarHasWidthOptions(g_toolMode)) {
        int widthPt10[4]{ 15, 25, 40, 60 };
        int widthCount = g_toolMode == ToolMode::Arrow ? 4 : 3;
        if (g_toolMode == ToolMode::MarkerFree ||
            g_toolMode == ToolMode::MarkerLine ||
            g_toolMode == ToolMode::MarkerArrow ||
            g_toolMode == ToolMode::MarkerWave) {
            widthPt10[0] = 60;
            widthPt10[1] = 80;
            widthPt10[2] = 100;
        } else if (g_toolMode == ToolMode::MarkerText ||
                   g_toolMode == ToolMode::MarkerTextUnderline) {
            widthPt10[0] = 20;
            widthPt10[1] = 40;
            widthPt10[2] = 60;
        } else if (g_toolMode == ToolMode::Eraser) {
            widthPt10[0] = 20;
            widthPt10[1] = 40;
            widthPt10[2] = 80;
        }
        static constexpr const wchar_t* labelIds[] = {
            L"core.annotation.width.thin", L"core.annotation.width.medium",
            L"core.annotation.width.thick", L"core.annotation.width.extra_thick" };
        const int currentPt10 = static_cast<int>(std::llround(ToolWidthPtForMode(g_toolMode) * 10.0));
        for (int i = 0; i < widthCount; ++i) {
            const double pt = static_cast<double>(widthPt10[i]) / 10.0;
            const std::wstring label = localization::Text(labelIds[i]);
            addItem(ID_ANNOT_CONTEXT_WIDTH_BASE + i,
                    QuickAnnotPtLabel(label.c_str(), pt),
                    std::abs(currentPt10 - widthPt10[i]) <= 1);
        }
    }

    if (ToolbarHasMarkerAlphaOptions(g_toolMode)) {
        static constexpr const wchar_t* labelIds[] = {
            L"core.annotation.opacity.light", L"core.annotation.opacity.standard",
            L"core.annotation.opacity.dark", L"core.annotation.opacity.maximum" };
        const double current = ToolAlphaForMode(g_toolMode);
        const int count = ToolAlphaOptionCountForMode(g_toolMode,g_shapeKind);
        for (int i = 0; i < count; ++i) {
            const double alpha = ToolAlphaOptionValueForMode(g_toolMode, i,g_shapeKind);
            const std::wstring label = localization::Text(labelIds[i]);
            addItem(ID_ANNOT_CONTEXT_ALPHA_BASE + i,
                    QuickAnnotAlphaLabel(label.c_str(), alpha),
                    std::abs(current - alpha) < 0.01);
        }
    }
}

static POINT ResolveQuickAnnotPopupOrigin(HWND host, const POINT& anchorClient, const SIZE& popupSize) {
    POINT anchorScreen = anchorClient;
    ClientToScreen(host, &anchorScreen);

    RECT clientRc{};
    GetClientRect(host, &clientRc);
    POINT topLeft{ clientRc.left, clientRc.top };
    POINT bottomRight{ clientRc.right, clientRc.bottom };
    ClientToScreen(host, &topLeft);
    ClientToScreen(host, &bottomRight);
    RECT hostScreen{ topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };

    const int margin = 6;
    const int popupW = static_cast<int>(popupSize.cx);
    const int popupH = static_cast<int>(popupSize.cy);
    const int baseSideGap = std::clamp(popupW / 6, 14, 26);
    const int baseVerticalGap = std::clamp(popupH / 10, 10, 18);
    int x = anchorScreen.x + baseSideGap;
    int y = anchorScreen.y + baseVerticalGap;

    std::wstring placement = NormalizeQuickAnnotPopupPlacement(g_config.quickAnnotPopupPlacement);
    int dx = 0;
    int dy = 0;
    int moveMag = 0;
    int extraLead = 0;
    if (g_recentMouseMoveHwnd == host && g_prevMouseMoveHwnd == host) {
        dx = g_recentMouseMoveScreenPt.x - g_prevMouseMoveScreenPt.x;
        dy = g_recentMouseMoveScreenPt.y - g_prevMouseMoveScreenPt.y;
        moveMag = std::max(std::abs(dx), std::abs(dy)) + std::min(std::abs(dx), std::abs(dy)) / 2;
        if (g_recentMouseMoveTick != 0 && g_prevMouseMoveTick != 0 && g_recentMouseMoveTick >= g_prevMouseMoveTick) {
            DWORD dt = std::max<DWORD>(1, g_recentMouseMoveTick - g_prevMouseMoveTick);
            int speedLead = std::clamp((moveMag * 12) / static_cast<int>(dt) - 1, 0, 9);
            int distanceLead = std::clamp(moveMag / 5, 0, 6);
            extraLead = std::min(10, speedLead + distanceLead / 2);
        }
    }
    const int horizontalLead = std::clamp(extraLead + moveMag / 10, 0, std::max(4, popupW / 8));
    const int verticalLead = std::clamp(extraLead / 2 + moveMag / 14, 0, std::max(3, popupH / 10));
    const int forwardLead = std::clamp(extraLead + moveMag / 8, 0, std::max(6, std::min(popupW, popupH) / 6));
    const int centeredX = anchorScreen.x - popupW / 4;

    auto placeAbove = [&]() {
        int xBias = (dx > 0) ? horizontalLead : ((dx < 0) ? -horizontalLead : 0);
        x = centeredX + xBias;
        y = anchorScreen.y - popupH - baseVerticalGap - ((dy < 0) ? extraLead : verticalLead);
    };
    auto placeBelow = [&]() {
        int xBias = (dx > 0) ? horizontalLead : ((dx < 0) ? -horizontalLead : 0);
        x = centeredX + xBias;
        y = anchorScreen.y + baseVerticalGap + ((dy > 0) ? extraLead : verticalLead);
    };

    if (placement == L"up") {
        placeAbove();
    } else if (placement == L"down") {
        placeBelow();
    } else if (placement == L"boundary") {
        if (anchorClient.y >= (clientRc.bottom - clientRc.top) / 2) placeAbove();
        else placeBelow();
    } else {
        const int absDx = std::abs(dx);
        const int absDy = std::abs(dy);
        if (absDx == 0 && absDy == 0) {
            placeBelow();
        } else {
            const bool horizontalDominant = (absDx > absDy * 11 / 10);
            const bool verticalDominant = (absDy > absDx * 11 / 10);
            if (horizontalDominant) {
                int sideGap = baseSideGap + forwardLead;
                x = anchorScreen.x + ((dx >= 0) ? sideGap : (-popupW - sideGap));
                int yBias = 0;
                if (dy > 0) yBias = verticalLead;
                else if (dy < 0) yBias = -verticalLead;
                y = anchorScreen.y - popupH / 2 + yBias;
            } else if (verticalDominant) {
                if (dy < 0) placeAbove();
                else placeBelow();
            } else {
                // Diagonal motion: keep the popup in the actual travel direction and
                // bias the perpendicular axis just enough to keep the path natural.
                int sideGap = baseSideGap + forwardLead / 2;
                int verticalGap = baseVerticalGap + forwardLead / 2;
                x = anchorScreen.x + ((dx >= 0) ? sideGap : (-popupW - sideGap));
                y = anchorScreen.y + ((dy >= 0) ? verticalGap : (-popupH - verticalGap));
                x += (dx >= 0) ? horizontalLead / 2 : -horizontalLead / 2;
            }
        }
    }

    if (y < hostScreen.top + margin) {
        int downY = anchorScreen.y + margin;
        if (downY + popupSize.cy <= hostScreen.bottom - margin) {
            y = downY;
        }
    } else if (y + popupSize.cy > hostScreen.bottom - margin) {
        int upY = anchorScreen.y - popupSize.cy - margin;
        if (upY >= hostScreen.top + margin) {
            y = upY;
        }
    }

    int minX = static_cast<int>(hostScreen.left) + margin;
    int maxX = std::max(minX, static_cast<int>(hostScreen.right) - static_cast<int>(popupSize.cx) - margin);
    int minY = static_cast<int>(hostScreen.top) + margin;
    int maxY = std::max(minY, static_cast<int>(hostScreen.bottom) - static_cast<int>(popupSize.cy) - margin);
    x = std::clamp(x, minX, maxX);
    y = std::clamp(y, minY, maxY);
    return POINT{ x, y };
}

void RecordRecentMouseMove(HWND host, const POINT* clientPt) {
    if (!host || !clientPt) return;
    POINT pt = *clientPt;
    ClientToScreen(host, &pt);
    g_prevMouseMoveScreenPt = g_recentMouseMoveScreenPt;
    g_prevMouseMoveTick = g_recentMouseMoveTick;
    g_prevMouseMoveHwnd = g_recentMouseMoveHwnd;
    g_recentMouseMoveScreenPt = pt;
    g_recentMouseMoveTick = GetTickCount();
    g_recentMouseMoveHwnd = host;
}

static bool ShouldUseQuickAnnotPressDrag(HWND host, const POINT* clientPt, bool allowWithoutCtrl) {
    if (!host || !clientPt) return false;
    const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (allowWithoutCtrl) {
        g_quickAnnotPrimedHwnd = host;
        g_quickAnnotPrimedTick = GetTickCount();
        return true;
    }
    if (!allowWithoutCtrl && !ctrlDown) {
        g_quickAnnotPrimedHwnd = nullptr;
        g_quickAnnotPrimedTick = 0;
        return false;
    }
    DWORD now = GetTickCount();
    if (g_recentMouseMoveHwnd == host && g_recentMouseMoveTick != 0) {
        DWORD dtRecent = now - g_recentMouseMoveTick;
        if (dtRecent <= 220) {
            POINT clickScreen = *clientPt;
            ClientToScreen(host, &clickScreen);
            bool movedEnough = false;
            if (g_prevMouseMoveHwnd == host && g_prevMouseMoveTick != 0) {
                int recentDx = g_recentMouseMoveScreenPt.x - g_prevMouseMoveScreenPt.x;
                int recentDy = g_recentMouseMoveScreenPt.y - g_prevMouseMoveScreenPt.y;
                int recentDist2 = recentDx * recentDx + recentDy * recentDy;
                int clickDx = clickScreen.x - g_recentMouseMoveScreenPt.x;
                int clickDy = clickScreen.y - g_recentMouseMoveScreenPt.y;
                int clickDist2 = clickDx * clickDx + clickDy * clickDy;
                movedEnough = (std::max(recentDist2, clickDist2) >= (1 * 1));
            } else {
                // First move after focus/idle: if a move event was just observed, prefer the
                // press-drag path rather than forcing a second move sample first.
                movedEnough = true;
            }
            if (movedEnough) {
                g_quickAnnotPrimedHwnd = host;
                g_quickAnnotPrimedTick = now;
                return true;
            }
        }
    }
    if (g_quickAnnotPrimedHwnd == host && g_quickAnnotPrimedTick != 0 &&
        (now - g_quickAnnotPrimedTick) <= 1500) {
        g_quickAnnotPrimedTick = now;
        return true;
    }
    return false;
}

static void SuppressNextQuickAnnotContextMenu(HWND host) {
    g_suppressedQuickAnnotContextHwnd = host;
    g_suppressedQuickAnnotContextTick = GetTickCount();
}

static bool ConsumeSuppressedQuickAnnotContextMenu(HWND host) {
    if (!host || host != g_suppressedQuickAnnotContextHwnd) return false;
    DWORD now = GetTickCount();
    bool hit = (g_suppressedQuickAnnotContextTick != 0 &&
                (now - g_suppressedQuickAnnotContextTick) <= 300);
    g_suppressedQuickAnnotContextHwnd = nullptr;
    g_suppressedQuickAnnotContextTick = 0;
    return hit;
}

static void ResetQuickAnnotMenuSession(HWND host, bool clearSuppressed) {
    if (!host) return;
    if (g_quickAnnotPopup.popupHwnd && g_quickAnnotPopup.hostHwnd == host) {
        CloseQuickAnnotPopup(false);
    }
    if (g_quickAnnotMenuActiveHwnd == host) {
        g_quickAnnotMenuActiveHwnd = nullptr;
    }
    if (g_quickAnnotPrimedHwnd == host) {
        g_quickAnnotPrimedHwnd = nullptr;
        g_quickAnnotPrimedTick = 0;
    }
    if (clearSuppressed && g_suppressedQuickAnnotContextHwnd == host) {
        g_suppressedQuickAnnotContextHwnd = nullptr;
        g_suppressedQuickAnnotContextTick = 0;
    }
}

static bool ShowQuickAnnotToolMenu(HWND host, const POINT* clientPt, bool includeOptions) {
    if (!host) return false;
    if (g_quickAnnotMenuActiveHwnd) {
        ResetQuickAnnotMenuSession(g_quickAnnotMenuActiveHwnd, false);
    }
    ResetQuickAnnotMenuSession(host, false);
    if (!EnsureQuickAnnotPopupClass()) return false;
    std::vector<QuickAnnotPopupItem> items;
    for (AnnotToolFamily family : AnnotToolFamilyUiOrder()) {
        AnnotToolUiState state = AnnotToolFamilyUiStateFor(family);
        if (state == AnnotToolUiState::Hidden) continue;
        int command = AnnotToolFamilyCommand(family);
        if (command == 0) continue;
        QuickAnnotPopupItem item{};
        item.command = command;
        item.enabled = (state != AnnotToolUiState::Disabled);
        item.active = (AnnotToolFamilyForMode(g_toolMode) == family);
        item.label = AnnotToolFamilyLabel(family);
        items.push_back(std::move(item));
    }
    if (includeOptions) {
        AddQuickAnnotContextOptions(items);
    }
    if (items.empty()) return false;

    POINT anchorClient{};
    if (clientPt) {
        anchorClient = *clientPt;
    }
    SIZE popupSize = MeasureQuickAnnotPopup(host, items);
    POINT origin = ResolveQuickAnnotPopupOrigin(host, anchorClient, popupSize);

    HWND popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                 kQuickAnnotPopupClassName, L"",
                                 WS_POPUP | WS_BORDER,
                                 origin.x, origin.y, popupSize.cx, popupSize.cy,
                                 host, nullptr, g_hInst, nullptr);
    if (!popup) return false;

    g_quickAnnotMenuActiveHwnd = host;
    g_quickAnnotPopup.popupHwnd = popup;
    g_quickAnnotPopup.hostHwnd = host;
    g_quickAnnotPopup.items = std::move(items);
    g_quickAnnotPopup.hotIndex = -1;

    ShowWindow(popup, SW_SHOWNOACTIVATE);
    UpdateWindow(popup);
    SetCapture(popup);

    POINT screenPt{};
    GetCursorPos(&screenPt);
    ScreenToClient(popup, &screenPt);
    int hit = HitTestQuickAnnotPopupItem(screenPt);
    if (hit != g_quickAnnotPopup.hotIndex) {
        g_quickAnnotPopup.hotIndex = hit;
        InvalidateRect(popup, nullptr, FALSE);
    }
    return true;
}

static LRESULT CALLBACK QuickAnnotPopupProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE: {
        POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int hit = HitTestQuickAnnotPopupItem(pt);
        if (hit != g_quickAnnotPopup.hotIndex) {
            g_quickAnnotPopup.hotIndex = hit;
            InvalidateRect(hWnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        CloseQuickAnnotPopup(true);
        return 0;
    case WM_CAPTURECHANGED:
        if (!g_quickAnnotPopupClosing && g_quickAnnotPopup.popupHwnd == hWnd) {
            CloseQuickAnnotPopup(false);
        }
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            CloseQuickAnnotPopup(false);
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc{};
        GetClientRect(hWnd, &rc);
        HBRUSH bg = g_hThemeToolbarBrush ? g_hThemeToolbarBrush : CreateSolidBrush(g_theme.toolbarBg);
        FillRect(hdc, &rc, bg);
        if (!g_hThemeToolbarBrush && bg) DeleteObject(bg);

        HFONT font = g_hUIFont ? g_hUIFont : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        HFONT old = font ? static_cast<HFONT>(SelectObject(hdc, font)) : nullptr;
        SetBkMode(hdc, TRANSPARENT);

        for (size_t i = 0; i < g_quickAnnotPopup.items.size(); ++i) {
            const auto& item = g_quickAnnotPopup.items[i];
            RECT itemRc = item.rc;
            bool hot = (static_cast<int>(i) == g_quickAnnotPopup.hotIndex);
            bool active = item.active;

            COLORREF fill = g_theme.toolbarBg;
            if (hot) fill = theme::LerpColor(g_theme.accent, g_theme.toolbarBg, 0.22);
            else if (active) fill = theme::LerpColor(g_theme.accent, g_theme.toolbarBg, 0.12);
            HBRUSH itemBrush = CreateSolidBrush(fill);
            FillRect(hdc, &itemRc, itemBrush);
            DeleteObject(itemBrush);

            COLORREF textColor = item.enabled ? g_theme.toolbarText : theme::LerpColor(g_theme.toolbarText, g_theme.toolbarBg, 0.55);
            SetTextColor(hdc, textColor);

            RECT textRc = itemRc;
            textRc.left += 10;
            textRc.right -= 8;
            DrawTextW(hdc, item.label.c_str(), -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        if (old) SelectObject(hdc, old);
        EndPaint(hWnd, &ps);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

bool HandleQuickAnnotRightButtonDown(HWND host, const POINT* clientPt, bool allowWithoutCtrl) {
    if (!host || !clientPt) return false;
    ResetQuickAnnotMenuSession(host, true);
    if (!allowWithoutCtrl && (GetKeyState(VK_CONTROL) & 0x8000) == 0) {
        return false;
    }
    bool pressDrag = ShouldUseQuickAnnotPressDrag(host, clientPt, allowWithoutCtrl);
    if (!pressDrag) return false;
    SuppressNextQuickAnnotContextMenu(host);
    return ShowQuickAnnotToolMenu(host, clientPt, false);
}

bool HandleQuickAnnotContextMenu(HWND host, const POINT* screenPt, bool allowWithoutCtrl) {
    if (!host) return false;
    if (ConsumeSuppressedQuickAnnotContextMenu(host)) {
        return true;
    }
    if (!allowWithoutCtrl && (GetKeyState(VK_CONTROL) & 0x8000) == 0) {
        ResetQuickAnnotMenuSession(host, false);
        return false;
    }
    ResetQuickAnnotMenuSession(host, false);

    POINT pt{};
    if (screenPt) {
        pt = *screenPt;
        if (pt.x == -1 && pt.y == -1) {
            GetCursorPos(&pt);
        }
    } else {
        GetCursorPos(&pt);
    }
    POINT clientPt = pt;
    ScreenToClient(host, &clientPt);
    return ShowQuickAnnotToolMenu(host, &clientPt, false);
}
