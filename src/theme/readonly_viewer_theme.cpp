#include "theme/readonly_viewer_theme.h"

#include "core/theme_types.h"

#include <cwchar>

static std::wstring ColorToReadonlyThemeHex(COLORREF color) {
    wchar_t buf[8]{};
    swprintf(buf, 8, L"#%02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
    return buf;
}

std::wstring readonly_viewer::BuildInlineThemeSpec(const ThemeColors& theme) {
    std::wstring spec;
    auto add = [&](const wchar_t* key, COLORREF value) {
        if (!spec.empty()) spec += L";";
        spec += key;
        spec += L"=";
        spec += ColorToReadonlyThemeHex(value);
    };
    add(L"windowBg", theme.windowBg);
    add(L"windowText", theme.windowText);
    add(L"panelBg", theme.panelBg);
    add(L"panelText", theme.panelText);
    add(L"menuBg", theme.menuBg);
    add(L"menuText", theme.menuText);
    add(L"menuSelBg", theme.menuSelBg);
    add(L"menuSelText", theme.menuSelText);
    add(L"toolbarBg", theme.toolbarBg);
    add(L"toolbarText", theme.toolbarText);
    add(L"buttonBg", theme.buttonBg);
    add(L"buttonText", theme.buttonText);
    add(L"buttonBorder", theme.buttonBorder);
    add(L"buttonHot", theme.buttonHot);
    add(L"buttonPressed", theme.buttonPressed);
    add(L"splitterBg", theme.splitterBg);
    add(L"splitterLine", theme.splitterLine);
    add(L"pdfBg", theme.pdfBg);
    add(L"pdfPageBg", theme.pdfPageBg);
    add(L"noteBg", theme.noteBg);
    add(L"noteText", theme.noteText);
    add(L"selectionBg", theme.selectionBg);
    add(L"selectionText", theme.selectionText);
    add(L"accent", theme.accent);
    return spec;
}
