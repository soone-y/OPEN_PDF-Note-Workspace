#include "ui/theme_presentation.h"

#include "core/app_core.h"
#include "core/preview_trace.h"
#include "theme/theme_calculation.h"
#include "ui/themed_push_buttons.h"
#include "ui/window_corners.h"

#include <richedit.h>

#include <algorithm>
#include <iterator>

HBRUSH g_hThemeWindowBrush = nullptr;
HBRUSH g_hThemePanelBrush = nullptr;
HBRUSH g_hThemeNoteBrush = nullptr;
HBRUSH g_hThemeToolbarBrush = nullptr;
HBRUSH g_hThemeMenuBrush = nullptr;

namespace ui {

void RebuildThemeBrushes() {
    ClearThemeBrushes();
    g_hThemeWindowBrush = CreateSolidBrush(g_theme.windowBg);
    g_hThemePanelBrush = CreateSolidBrush(g_theme.panelBg);
    g_hThemeNoteBrush = CreateSolidBrush(g_noteBgColor);
    g_hThemeToolbarBrush = CreateSolidBrush(g_theme.toolbarBg);
    g_hThemeMenuBrush = CreateSolidBrush(g_theme.menuBg);
}

void RebuildNoteThemeBrush() {
    if (g_hThemeNoteBrush) DeleteObject(g_hThemeNoteBrush);
    g_hThemeNoteBrush = CreateSolidBrush(g_noteBgColor);
}

void ClearThemeBrushes() {
    if (g_hThemeWindowBrush) DeleteObject(g_hThemeWindowBrush);
    if (g_hThemePanelBrush) DeleteObject(g_hThemePanelBrush);
    if (g_hThemeNoteBrush) DeleteObject(g_hThemeNoteBrush);
    if (g_hThemeToolbarBrush) DeleteObject(g_hThemeToolbarBrush);
    if (g_hThemeMenuBrush) DeleteObject(g_hThemeMenuBrush);
    g_hThemeWindowBrush = nullptr;
    g_hThemePanelBrush = nullptr;
    g_hThemeNoteBrush = nullptr;
    g_hThemeToolbarBrush = nullptr;
    g_hThemeMenuBrush = nullptr;
}

} // namespace ui

static void ApplyMenuThemeRecursive(HMENU menu) {
    if (!menu) return;
    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND;
    mi.hbrBack = g_hThemeMenuBrush ? g_hThemeMenuBrush : GetSysColorBrush(COLOR_MENU);
    SetMenuInfo(menu, &mi);

    int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_SUBMENU;
        if (!GetMenuItemInfoW(menu, i, TRUE, &mii)) continue;
        if (mii.hSubMenu) ApplyMenuThemeRecursive(mii.hSubMenu);
    }
}

namespace {
using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);

static SetWindowThemeFn ResolveSetWindowTheme() {
    static HMODULE s_uxtheme = nullptr;
    static SetWindowThemeFn s_fn = nullptr;
    static bool s_tried = false;
    if (s_tried) return s_fn;
    s_tried = true;
    s_uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!s_uxtheme) return nullptr;
    s_fn = reinterpret_cast<SetWindowThemeFn>(GetProcAddress(s_uxtheme, "SetWindowTheme"));
    return s_fn;
}

static double ColorLuminance(COLORREF c) {
    return 0.299 * GetRValue(c) + 0.587 * GetGValue(c) + 0.114 * GetBValue(c);
}

static bool ThemeWantsDarkScrollbars() {
    // Use a conservative threshold; only flip to dark controls on clearly dark themes.
    return ColorLuminance(g_theme.panelBg) < 120.0;
}

static void ApplyThemedWindowChrome(HWND hWnd) {
    if (!hWnd) return;
    auto fn = ResolveSetWindowTheme();
    if (!fn) return;
    const bool dark = ThemeWantsDarkScrollbars();
    fn(hWnd, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
}

static bool ClassNameEquals(HWND hWnd, const wchar_t* target) {
    if (!hWnd || !target) return false;
    wchar_t name[64]{};
    if (!GetClassNameW(hWnd, name, static_cast<int>(std::size(name)))) return false;
    return _wcsicmp(name, target) == 0;
}

static bool ShouldThemeControlChrome(HWND hWnd) {
    if (!hWnd) return false;

    // Prevent uxtheme/comctl32 DrawTextW crash: ComboBox does not support DarkMode_Explorer theme.
    if (ClassNameEquals(hWnd, L"ComboBox")) return false;

    const LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    if ((style & (WS_VSCROLL | WS_HSCROLL)) != 0) return true;
    // Common controls whose scrollbars/chrome tend to clash with custom themes.
    if (ClassNameEquals(hWnd, L"Edit")) return true;
    if (ClassNameEquals(hWnd, L"ListBox")) return true;
    if (ClassNameEquals(hWnd, L"ComboLBox")) return true;
    if (ClassNameEquals(hWnd, L"SysListView32")) return true;
    if (ClassNameEquals(hWnd, L"SysTreeView32")) return true;
    return false;
}

static BOOL CALLBACK EnumChildApplyChrome(HWND hWnd, LPARAM) {
    if (ShouldThemeControlChrome(hWnd)) ApplyThemedWindowChrome(hWnd);
    return TRUE;
}

static void ApplyThemedChromeRecursive(HWND root) {
    if (!root) return;
    if (ShouldThemeControlChrome(root)) ApplyThemedWindowChrome(root);
    EnumChildWindows(root, EnumChildApplyChrome, 0);
}

static BOOL CALLBACK EnumThreadThemeChanged(HWND hWnd, LPARAM lParam) {
    HWND exclude = reinterpret_cast<HWND>(lParam);
    if (hWnd && hWnd != exclude) {
        PostMessageW(hWnd, WM_THEMECHANGED, 0, 0);
    }
    return TRUE;
}

static void BroadcastThemeChangedToThreadWindows(HWND exclude) {
    EnumThreadWindows(GetCurrentThreadId(), EnumThreadThemeChanged, reinterpret_cast<LPARAM>(exclude));
}
} // namespace

void ApplyThemeToUI(HWND owner) {
    if (g_hNoteEdit) {
        SendMessageW(g_hNoteEdit, EM_SETBKGNDCOLOR, 0, g_noteBgColor);
        InvalidateRect(g_hNoteEdit, nullptr, FALSE);
    }
    if (g_hPdfToolbar) InvalidateRect(g_hPdfToolbar, nullptr, FALSE);
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
    if (g_hBottomMath) InvalidateRect(g_hBottomMath, nullptr, FALSE);
    if (g_hAnnotList) InvalidateRect(g_hAnnotList, nullptr, TRUE);
    if (g_hPdfView) InvalidateRect(g_hPdfView, nullptr, TRUE);
    if (owner) {
        EnsureOwnerDrawUi(owner);
        if (g_config.ownerDrawUi) {
            HMENU menu = GetMenu(owner);
            if (menu) ApplyMenuThemeRecursive(menu);
            if (g_hMainMenu && g_hMainMenu != menu) ApplyMenuThemeRecursive(g_hMainMenu);
        }
        DrawMenuBar(owner);
        RedrawWindow(owner, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
        ApplyThemedChromeRecursive(owner);
        BroadcastThemeChangedToThreadWindows(owner);
    } else {
        // Best-effort: keep child control chrome consistent even before the main window exists.
        ApplyThemedWindowChrome(g_hNoteEdit);
        ApplyThemedWindowChrome(g_hLectureList);
        ApplyThemedWindowChrome(g_hSessionList);
        ApplyThemedWindowChrome(g_hPdfList);
        ApplyThemedWindowChrome(g_hNoteList);
        ApplyThemedWindowChrome(g_hAnnotList);
    }
    // Chrome and owner-draw changes are now complete. Flush the composited
    // toolbar subtree together instead of leaving its controls to later paints.
    if (g_hPdfToolbar) {
        RedrawWindow(g_hPdfToolbar, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

LRESULT ThemeCtlColorPanel(HWND ctl, HDC hdc) {
    (void)ctl;
    if (!hdc) return 0;
    COLORREF text = g_theme.panelText;
    COLORREF back = g_theme.panelBg;
    HBRUSH br = g_hThemePanelBrush ? g_hThemePanelBrush : GetSysColorBrush(COLOR_WINDOW);
    SetTextColor(hdc, text);
    SetBkColor(hdc, back);
    return reinterpret_cast<LRESULT>(br);
}

void ApplyThemeToButtons(HWND root) {
    if (!root) return;
    if (!ui::themed_push_buttons::Apply(root, g_config.ownerDrawUi, DrawThemeButton)) {
        preview_trace::Append(L"ThemeButtons", L"push-button theme registration failed");
    }
}

void ApplyThemeToDialog(HWND hWnd) {
    if (!hWnd) return;
    const HRESULT cornerResult = ui::ApplyAuxiliaryWindowCorners(hWnd);
    (void)cornerResult;
    ApplyThemeToButtons(hWnd);
    ApplyThemedChromeRecursive(hWnd);
    RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
}

namespace {
static COLORREF DisabledTextColor(COLORREF text, COLORREF back) {
    return theme::LerpColor(text, back, 0.5);
}

static bool ButtonIsRadio(LONG_PTR style) {
    const LONG_PTR type = (style & BS_TYPEMASK);
    return type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
}

static bool ButtonIsCheckbox(LONG_PTR style) {
    const LONG_PTR type = (style & BS_TYPEMASK);
    return type == BS_CHECKBOX || type == BS_AUTOCHECKBOX;
}

static bool ButtonIsKnownCheckbox(HWND hWnd) {
    return hWnd == g_hAnnotShow ||
           hWnd == g_hChkTextReadableBackground ||
           hWnd == g_hChkTextAutoWrap ||
           hWnd == g_hChkTextVertical ||
           hWnd == g_hChkPanMouseWheelZoom ||
           hWnd == g_hChkShortcutHeading1 ||
           hWnd == g_hChkShortcutBack ||
           hWnd == g_hChkShortcutChar ||
           hWnd == g_hChkShortcutBold ||
           hWnd == g_hChkShortcutItalic ||
           hWnd == g_hChkShortcutStrike ||
           hWnd == g_hChkShortcutUnderline ||
           hWnd == g_hChkShortcutLinkDecor;
}

static bool ToolModeUsesPaletteColor(ToolMode mode) {
    switch (mode) {
    case ToolMode::TextBox:
    case ToolMode::MarkerLine:
    case ToolMode::MarkerArrow:
    case ToolMode::MarkerWave:
    case ToolMode::Line:
    case ToolMode::Arrow:
    case ToolMode::Wave:
    case ToolMode::Freehand:
    case ToolMode::MarkerFree:
    case ToolMode::MarkerText:
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerTextColor:
    case ToolMode::Shape:
        return true;
    default:
        return false;
    }
}

static bool ColorIsDark(COLORREF c) {
    return ColorLuminance(c) < 180.0;
}

static int ToolModeToCommand(ToolMode mode) {
    switch (mode) {
    case ToolMode::Select:     return ID_TOOL_MODE_SELECT;
    case ToolMode::Pan:        return ID_TOOL_MODE_PAN;
    case ToolMode::Magnifier:  return ID_TOOL_MODE_MAGNIFIER;
    case ToolMode::MarkerText: return ID_TOOL_MODE_MARKER_TEXT;
    case ToolMode::MarkerTextUnderline: return ID_TOOL_MODE_MARKER_UNDERLINE;
    case ToolMode::MarkerTextColor: return ID_TOOL_MODE_MARKER_TEXT_COLOR;
    case ToolMode::MarkerFree: return ID_TOOL_MODE_MARKER_FREE;
    case ToolMode::MarkerLine: return ID_TOOL_MODE_MARKER_LINE;
    case ToolMode::MarkerArrow:return ID_TOOL_MODE_MARKER_ARROW;
    case ToolMode::MarkerWave: return ID_TOOL_MODE_MARKER_WAVE;
    case ToolMode::TextBox:    return ID_TOOL_MODE_TEXT;
    case ToolMode::Line:       return ID_TOOL_MODE_LINE;
    case ToolMode::Arrow:      return ID_TOOL_MODE_ARROW;
    case ToolMode::Wave:       return ID_TOOL_MODE_WAVE;
    case ToolMode::Freehand:   return ID_TOOL_MODE_FREEHAND;
    case ToolMode::Shape:      return ID_TOOL_MODE_SHAPE;
    case ToolMode::Eraser:     return ID_TOOL_MODE_ERASER;
    default:                   return 0;
    }
}
} // namespace

bool DrawThemeButton(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->CtlType != ODT_BUTTON || !dis->hwndItem) return false;
    HWND hWnd = dis->hwndItem;
    RECT targetRc = dis->rcItem;
    const int width = targetRc.right - targetRc.left;
    const int height = targetRc.bottom - targetRc.top;
    HDC paintDc = dis->hDC;
    RECT rc = targetRc;
    HDC memDc = nullptr;
    HBITMAP memBmp = nullptr;
    HGDIOBJ oldBmp = nullptr;
    if (width > 0 && height > 0) {
        memDc = CreateCompatibleDC(dis->hDC);
        if (memDc) {
            memBmp = CreateCompatibleBitmap(dis->hDC, width, height);
            if (memBmp) {
                oldBmp = SelectObject(memDc, memBmp);
                paintDc = memDc;
                rc = RECT{ 0, 0, width, height };
            } else {
                DeleteDC(memDc);
                memDc = nullptr;
            }
        }
    }

    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    bool isRadio = ButtonIsRadio(style);
    bool isCheckbox = ButtonIsCheckbox(style);
    if (!isCheckbox && ButtonIsKnownCheckbox(hWnd)) {
        isCheckbox = true;
    }
    bool isPushlike = (style & BS_PUSHLIKE) != 0;
    int checkState = static_cast<int>(SendMessageW(hWnd, BM_GETCHECK, 0, 0));
    bool checked = (checkState == BST_CHECKED || checkState == BST_INDETERMINATE);
    bool isToggle = isRadio || isCheckbox || checked;
    int id = GetDlgCtrlID(hWnd);
    if (id == ID_TOOL_FONT_SIZE_SLOT_A || id == ID_TOOL_FONT_SIZE_SLOT_B) {
        // BS_OWNERDRAW has no native radio check state. Theme drawing must
        // follow the same preset model as size application and live previews.
        isRadio = true;
        checked = (id == ID_TOOL_FONT_SIZE_SLOT_B ? 1 : 0) ==
                  std::clamp(g_textFontActiveSizeSlot, 0, 1);
        isToggle = true;
    }
    bool isModeToggle = (id == ID_TOOL_MODE_SELECT ||
                         id == ID_TOOL_MODE_PAN ||
                         id == ID_TOOL_MODE_MAGNIFIER ||
                         id == ID_TOOL_MODE_MARKER_TEXT ||
                         id == ID_TOOL_MODE_MARKER_TEXT_COLOR ||
                         id == ID_TOOL_MODE_MARKER_FREE ||
                         id == ID_TOOL_MODE_MARKER_LINE ||
                         id == ID_TOOL_MODE_MARKER_ARROW ||
                         id == ID_TOOL_MODE_MARKER_WAVE ||
                         id == ID_TOOL_MODE_TEXT ||
                         id == ID_TOOL_MODE_LINE ||
                         id == ID_TOOL_MODE_ARROW ||
                         id == ID_TOOL_MODE_WAVE ||
                         id == ID_TOOL_MODE_FREEHAND ||
                         id == ID_TOOL_MODE_SHAPE ||
                         id == ID_TOOL_MODE_ERASER);
    bool isActiveMode = false;
    if (isModeToggle) {
        if (id == ID_TOOL_MODE_MARKER_TEXT) {
            isActiveMode = IsMarkerGroupMode(g_toolMode);
        } else if (id == ID_TOOL_MODE_FREEHAND) {
            isActiveMode = IsPenGroupMode(g_toolMode);
        } else if (id == ID_TOOL_MODE_SHAPE) {
            isActiveMode = IsShapeGroupMode(g_toolMode);
        } else {
            isActiveMode = (id == ToolModeToCommand(g_toolMode));
        }
    }

    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    COLORREF bg = g_theme.buttonBg;
    COLORREF text = g_theme.buttonText;
    if (pressed) {
        bg = g_theme.buttonPressed;
    } else if (isActiveMode) {
        if (ToolModeUsesPaletteColor(g_toolMode)) {
            COLORREF sel = ToolColorForMode(g_toolMode);
            bg = theme::LerpColor(sel, g_theme.buttonBg, 0.45);
            text = ColorIsDark(bg) ? RGB(255, 255, 255) : RGB(0, 0, 0);
        } else {
            bg = theme::LerpColor(g_theme.buttonHot, g_theme.buttonBg, 0.35);
            text = g_theme.buttonText;
        }
    } else if (!isModeToggle && checked) {
        bg = g_theme.selectionBg;
        text = g_theme.selectionText;
    } else if (id == ID_TOOL_COLOR_CUSTOM && g_activeColor == g_paletteCustomColor) {
        bg = theme::LerpColor(g_activeColor, g_theme.buttonBg, 0.45);
        text = ColorIsDark(bg) ? RGB(255, 255, 255) : RGB(0, 0, 0);
    }
    if (disabled) {
        text = DisabledTextColor(text, bg);
    }

    HBRUSH br = CreateSolidBrush(bg);
    FillRect(paintDc, &rc, br);
    DeleteObject(br);

    HPEN borderPen = CreatePen(PS_SOLID, 1, g_theme.buttonBorder);
    HGDIOBJ oldPen = SelectObject(paintDc, borderPen);
    HGDIOBJ oldBrush = SelectObject(paintDc, GetStockObject(HOLLOW_BRUSH));
    Rectangle(paintDc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(paintDc, oldBrush);
    SelectObject(paintDc, oldPen);
    DeleteObject(borderPen);

    std::wstring label;
    wchar_t buf[256]{};
    int len = GetWindowTextW(hWnd, buf, static_cast<int>(std::size(buf) - 1));
    if (len > 0) {
        buf[std::min<int>(len, static_cast<int>(std::size(buf) - 1))] = L'\0';
        label.assign(buf);
    }

    SetBkMode(paintDc, TRANSPARENT);
    SetTextColor(paintDc, text);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(hWnd, WM_GETFONT, 0, 0));
    HFONT oldFont = font ? static_cast<HFONT>(SelectObject(paintDc, font)) : nullptr;

    RECT textRc = rc;
    const bool showIndicator = isToggle && !isModeToggle && !isPushlike;
    if (showIndicator) {
        int boxSize = 12;
        int boxLeft = rc.left + 6;
        int boxTop = rc.top + (rc.bottom - rc.top - boxSize) / 2;
        RECT boxRc{ boxLeft, boxTop, boxLeft + boxSize, boxTop + boxSize };
        HBRUSH boxBr = CreateSolidBrush(g_theme.panelBg);
        HBRUSH boxFillOld = static_cast<HBRUSH>(SelectObject(paintDc, boxBr));
        if (isRadio) {
            HPEN pen = CreatePen(PS_SOLID, 1, g_theme.buttonBorder);
            HGDIOBJ oldPen = SelectObject(paintDc, pen);
            Ellipse(paintDc, boxRc.left, boxRc.top, boxRc.right, boxRc.bottom);
            SelectObject(paintDc, oldPen);
            DeleteObject(pen);
        } else {
            FillRect(paintDc, &boxRc, boxBr);
            HBRUSH boxFrame = CreateSolidBrush(g_theme.buttonBorder);
            FrameRect(paintDc, &boxRc, boxFrame);
            DeleteObject(boxFrame);
        }
        SelectObject(paintDc, boxFillOld);
        DeleteObject(boxBr);
        if (checked) {
            if (isRadio) {
                HBRUSH dot = CreateSolidBrush(g_theme.buttonText);
                RECT dotRc{ boxLeft + 3, boxTop + 3, boxLeft + boxSize - 3, boxTop + boxSize - 3 };
                HBRUSH oldDot = static_cast<HBRUSH>(SelectObject(paintDc, dot));
                Ellipse(paintDc, dotRc.left, dotRc.top, dotRc.right, dotRc.bottom);
                SelectObject(paintDc, oldDot);
                DeleteObject(dot);
            } else {
                HPEN mark = CreatePen(PS_SOLID, 2, g_theme.buttonText);
                HGDIOBJ old = SelectObject(paintDc, mark);
                MoveToEx(paintDc, boxLeft + 2, boxTop + boxSize / 2, nullptr);
                LineTo(paintDc, boxLeft + boxSize / 2 - 1, boxTop + boxSize - 3);
                LineTo(paintDc, boxLeft + boxSize - 2, boxTop + 3);
                SelectObject(paintDc, old);
                DeleteObject(mark);
            }
        }
        textRc.left = boxLeft + boxSize + 8;
        DrawTextW(paintDc, label.c_str(), -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else {
        DrawTextW(paintDc, label.c_str(), -1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    if (dis->itemState & ODS_FOCUS) {
        RECT focusRc = rc;
        InflateRect(&focusRc, -3, -3);
        DrawFocusRect(paintDc, &focusRc);
    }
    if (memDc && memBmp) {
        BitBlt(dis->hDC, targetRc.left, targetRc.top, width, height, memDc, 0, 0, SRCCOPY);
    }
    if (oldFont) {
        SelectObject(paintDc, oldFont);
    }
    if (memDc) {
        if (oldBmp) SelectObject(memDc, oldBmp);
        if (memBmp) DeleteObject(memBmp);
        DeleteDC(memDc);
    }
    return true;
}
