#include "ui/menus/main_menu_owner_draw.h"

#include "core/app_core.h"
#include "theme/theme_calculation.h"

#include <algorithm>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

struct MenuItemData {
    std::wstring text;
    bool separator = false;
    bool topLevel = false;
    bool rightJustify = false;
};

using MenuItems = std::vector<std::unique_ptr<MenuItemData>>;
// SetMenu can redraw while both the outgoing and incoming menus still exist.
std::unordered_map<HMENU, MenuItems> menuItemData;

MenuItemData* RegisterMenuItemData(MenuItems& items, std::wstring text,
                                   bool separator, bool topLevel, bool rightJustify) {
    auto data = std::make_unique<MenuItemData>();
    data->text = std::move(text);
    data->separator = separator;
    data->topLevel = topLevel;
    data->rightJustify = rightJustify;
    MenuItemData* raw = data.get();
    items.push_back(std::move(data));
    return raw;
}

std::wstring GetMenuItemTextByPos(HMENU menu, int pos) {
    int len = GetMenuStringW(menu, static_cast<UINT>(pos), nullptr, 0, MF_BYPOSITION);
    if (len <= 0) return L"";
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    int copied = GetMenuStringW(menu, static_cast<UINT>(pos), text.data(), len + 1, MF_BYPOSITION);
    if (copied < 0) copied = 0;
    text.resize(static_cast<size_t>(copied));
    return text;
}

void ApplyMenuTheme(HMENU menu) {
    if (!menu) return;
    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND;
    mi.hbrBack = g_hThemeMenuBrush ? g_hThemeMenuBrush : GetSysColorBrush(COLOR_MENU);
    SetMenuInfo(menu, &mi);
}

void ApplyOwnerDrawToMenuTree(HMENU menu, bool topLevel, MenuItems& items) {
    if (!menu) return;
    ApplyMenuTheme(menu);
    int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_FTYPE | MIIM_SUBMENU | MIIM_STATE;
        if (!GetMenuItemInfoW(menu, i, TRUE, &mii)) continue;
        bool separator = (mii.fType & MFT_SEPARATOR) != 0;
        std::wstring text = separator ? L"" : GetMenuItemTextByPos(menu, i);
        bool rightJustify = (mii.fType & MFT_RIGHTJUSTIFY) != 0;
        MenuItemData* data = RegisterMenuItemData(items, std::move(text), separator, topLevel, rightJustify);
        mii.fMask = MIIM_FTYPE | MIIM_DATA;
        mii.fType |= MFT_OWNERDRAW;
        mii.dwItemData = reinterpret_cast<ULONG_PTR>(data);
        SetMenuItemInfoW(menu, i, TRUE, &mii);
        if (mii.hSubMenu) {
            ApplyOwnerDrawToMenuTree(mii.hSubMenu, false, items);
        }
    }
}

} // namespace

void ApplyMenuOwnerDraw(HMENU menu) {
    if (!menu) return;
    auto [it, inserted] = menuItemData.try_emplace(menu);
    if (inserted) ApplyOwnerDrawToMenuTree(menu, true, it->second);
}

void DestroyMainMenuBar(HMENU menu) {
    if (menu && DestroyMenu(menu)) {
        menuItemData.erase(menu);
    }
}

bool AttachMainMenuBar(HWND owner, HMENU menu) {
    if (!menu) return false;
    if (!SetMenu(owner, menu)) {
        DestroyMainMenuBar(menu);
        return false;
    }
    g_hMainMenu = menu;
    return true;
}

void UpdateMenuItemText(HMENU menu, UINT id, const std::wstring& text) {
    if (!menu) return;
    MENUITEMINFOW mii{};
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_DATA;
    if (!GetMenuItemInfoW(menu, id, FALSE, &mii)) return;
    auto* data = reinterpret_cast<MenuItemData*>(mii.dwItemData);
    if (data) data->text = text;

    // Keep the underlying menu string in sync so DrawMenuBar can remeasure
    // right-justified owner-drawn items when the status text length changes.
    MENUITEMINFOW textInfo{};
    textInfo.cbSize = sizeof(textInfo);
    textInfo.fMask = MIIM_STRING;
    textInfo.dwTypeData = const_cast<LPWSTR>(text.c_str());
    textInfo.cch = static_cast<UINT>(text.size());
    SetMenuItemInfoW(menu, id, FALSE, &textInfo);
}

bool MeasureThemedMenuItem(MEASUREITEMSTRUCT* mi) {
    if (!mi || mi->CtlType != ODT_MENU) return false;
    auto* data = reinterpret_cast<MenuItemData*>(mi->itemData);
    if (!data) return false;
    if (data->separator) {
        mi->itemHeight = 6;
        mi->itemWidth = 1;
        return true;
    }
    auto menuBarPadX = []() -> int {
        // Approximate native menu-bar padding; keep it compact.
        int edge = GetSystemMetrics(SM_CXEDGE);
        int pad = 8 + std::max(0, edge);
        return std::clamp(pad, 8, 14);
    };
    auto menuBarPadY = []() -> int {
        int edge = GetSystemMetrics(SM_CYEDGE);
        int pad = 4 + std::max(0, edge);
        return std::clamp(pad, 4, 10);
    };
    HDC hdc = GetDC(nullptr);
    if (!hdc) return false;
    HFONT old = g_hUIFont ? static_cast<HFONT>(SelectObject(hdc, g_hUIFont)) : nullptr;
    SIZE sz{};
    if (!data->text.empty()) {
        // Keep measurement consistent with DrawTextW (notably '&' prefix handling).
        RECT calc{ 0, 0, 0, 0 };
        const UINT flags = DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_CALCRECT;
        DrawTextW(hdc, data->text.c_str(), -1, &calc, flags);
        sz.cx = std::max<LONG>(0, calc.right - calc.left);
        sz.cy = std::max<LONG>(0, calc.bottom - calc.top);
    }
    if (old) SelectObject(hdc, old);
    ReleaseDC(nullptr, hdc);

    int padX = data->topLevel ? menuBarPadX() : 28;
    int padY = data->topLevel ? menuBarPadY() : 4;
    UINT height = static_cast<UINT>(sz.cy + padY * 2);
    if (data->topLevel) {
        int sysH = GetSystemMetrics(SM_CYMENUSIZE);
        if (sysH > 0) height = std::max<UINT>(height, static_cast<UINT>(sysH));
    }
    mi->itemHeight = height;
    mi->itemWidth = static_cast<UINT>(sz.cx + padX * 2);
    return true;
}

bool DrawThemedMenuItem(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->CtlType != ODT_MENU) return false;
    auto* data = reinterpret_cast<MenuItemData*>(dis->itemData);
    if (!data) return false;
    RECT rc = dis->rcItem;
    HDC hdc = dis->hDC;
    if (data->separator) {
        int y = (rc.top + rc.bottom) / 2;
        HPEN pen = CreatePen(PS_SOLID, 1, g_theme.splitterLine);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, rc.left + 6, y, nullptr);
        LineTo(hdc, rc.right - 6, y);
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
        return true;
    }

    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    COLORREF back = selected ? g_theme.menuSelBg : g_theme.menuBg;
    COLORREF text = selected ? g_theme.menuSelText : g_theme.menuText;
    if (disabled) {
        text = theme::LerpColor(text, back, 0.5);
    }
    HBRUSH br = CreateSolidBrush(back);
    FillRect(hdc, &rc, br);
    DeleteObject(br);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text);
    HFONT old = g_hUIFont ? static_cast<HFONT>(SelectObject(hdc, g_hUIFont)) : nullptr;

    RECT textRc = rc;
    auto menuBarPadX = []() -> int {
        int edge = GetSystemMetrics(SM_CXEDGE);
        int pad = 8 + std::max(0, edge);
        return std::clamp(pad, 8, 14);
    };
    if (!data->topLevel) {
        textRc.left += 20;
        if (dis->itemState & ODS_CHECKED) {
            RECT box{ rc.left + 6, rc.top + (rc.bottom - rc.top - 10) / 2,
                      rc.left + 16, rc.top + (rc.bottom - rc.top - 10) / 2 + 10 };
            HBRUSH boxFrame = CreateSolidBrush(g_theme.menuText);
            FrameRect(hdc, &box, boxFrame);
            DeleteObject(boxFrame);
            HPEN mark = CreatePen(PS_SOLID, 2, text);
            HGDIOBJ oldPen = SelectObject(hdc, mark);
            MoveToEx(hdc, box.left + 2, box.top + 5, nullptr);
            LineTo(hdc, box.left + 5, box.bottom - 2);
            LineTo(hdc, box.right - 2, box.top + 2);
            SelectObject(hdc, oldPen);
            DeleteObject(mark);
        }
    }
    UINT flags = DT_SINGLELINE | DT_VCENTER | DT_LEFT;
    if (data->topLevel) {
        int padX = menuBarPadX();
        textRc.left += padX;
        textRc.right -= padX;
        // Center-align top-level menu-bar items for a more native look.
        // (MFT_RIGHTJUSTIFY controls the item's position; keep right-justified items left-aligned for readability.)
        flags = DT_SINGLELINE | DT_VCENTER | (data->rightJustify ? DT_LEFT : DT_CENTER);
    }
    DrawTextW(hdc, data->text.c_str(), -1, &textRc, flags);
    if (old) SelectObject(hdc, old);
    return true;
}
