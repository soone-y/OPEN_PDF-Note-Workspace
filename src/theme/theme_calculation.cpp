#include "theme/theme_calculation.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace theme {

COLORREF LerpColor(COLORREF a, COLORREF b, double t) {
    int ar = GetRValue(a), ag = GetGValue(a), ab = GetBValue(a);
    int br = GetRValue(b), bg = GetGValue(b), bb = GetBValue(b);
    int r = static_cast<int>(std::lround(ar + (br - ar) * t));
    int g = static_cast<int>(std::lround(ag + (bg - ag) * t));
    int b2 = static_cast<int>(std::lround(ab + (bb - ab) * t));
    return RGB(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b2, 0, 255));
}

namespace {

double ThemeRelativeLuminance(COLORREF c) {
    auto channel = [](int value) {
        const double s = static_cast<double>(value) / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(GetRValue(c)) +
           0.7152 * channel(GetGValue(c)) +
           0.0722 * channel(GetBValue(c));
}

double ThemeContrastRatio(COLORREF a, COLORREF b) {
    const double la = ThemeRelativeLuminance(a);
    const double lb = ThemeRelativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

COLORREF ThemeVariantTextForBg(COLORREF bg) {
    const COLORREF dark = RGB(20, 20, 20);
    const COLORREF light = RGB(242, 242, 242);
    return ThemeContrastRatio(bg, light) >= ThemeContrastRatio(bg, dark) ? light : dark;
}

} // namespace

std::wstring NormalizeToneVariant(const std::wstring& value) {
    std::wstring v = value;
    std::transform(v.begin(), v.end(), v.begin(), ::towlower);
    if (v == L"pure") return L"pure";
    if (v == L"guard" || v == L"tone_guard" || v == L"toneguard") return L"guard";
    if (v == L"emphasis" || v == L"accent" || v == L"tone_emphasis" || v == L"toneemphasis") return L"emphasis";
    if (v == L"white") return L"white";
    if (v == L"black") return L"black";
    return L"pure";
}

ThemeColors ApplyToneVariant(const ThemeColors& base, const std::wstring& toneVariantRaw) {
    std::wstring toneVariant = NormalizeToneVariant(toneVariantRaw);
    if (toneVariant == L"pure") return base;

    ThemeColors t = base;
    const COLORREF white = RGB(255, 255, 255);
    const COLORREF black = RGB(18, 18, 18);
    COLORREF accent = base.accent;

    if (toneVariant == L"guard") {
        // Keep the theme's surfaces and accent, but guard text readability.
        t.windowText = ThemeVariantTextForBg(t.windowBg);
        t.panelText = ThemeVariantTextForBg(t.panelBg);
        t.menuText = ThemeVariantTextForBg(t.menuBg);
        t.menuSelText = ThemeVariantTextForBg(t.menuSelBg);
        t.toolbarText = ThemeVariantTextForBg(t.toolbarBg);
        t.buttonText = ThemeVariantTextForBg(t.buttonBg);
        t.noteText = ThemeVariantTextForBg(t.noteBg);
        t.selectionText = ThemeVariantTextForBg(t.selectionBg);
        return t;
    } else if (toneVariant == L"emphasis") {
        // Reuse the theme accent across interaction surfaces without recoloring the whole UI.
        t.toolbarBg = LerpColor(t.toolbarBg, accent, 0.06);
        t.menuSelBg = LerpColor(t.menuBg, accent, 0.30);
        t.buttonHot = LerpColor(t.buttonBg, accent, 0.18);
        t.buttonPressed = LerpColor(t.buttonBg, accent, 0.28);
        t.selectionBg = LerpColor(t.panelBg, accent, 0.28);
        t.buttonBorder = LerpColor(t.buttonBorder, accent, 0.34);
        t.splitterLine = LerpColor(t.splitterLine, accent, 0.34);

        t.toolbarText = ThemeVariantTextForBg(t.toolbarBg);
        t.menuSelText = ThemeVariantTextForBg(t.menuSelBg);
        t.selectionText = ThemeVariantTextForBg(t.selectionBg);
        return t;
    } else if (toneVariant == L"white") {
        // Pull most surfaces toward white, keep accent for highlights.
        t.windowBg = LerpColor(base.windowBg, white, 0.90);
        t.panelBg  = LerpColor(base.panelBg,  white, 0.92);
        t.menuBg   = LerpColor(base.menuBg,   white, 0.92);
        t.toolbarBg = LerpColor(base.toolbarBg, white, 0.90);
        t.buttonBg  = LerpColor(base.buttonBg,  white, 0.92);

        COLORREF accentLite = LerpColor(white, accent, 0.18);
        COLORREF accentLite2 = LerpColor(white, accent, 0.24);
        t.menuSelBg = LerpColor(t.menuBg, accentLite2, 0.70);
        t.buttonHot = LerpColor(t.buttonBg, accentLite, 0.60);
        t.buttonPressed = LerpColor(t.buttonBg, accentLite2, 0.70);
        t.selectionBg = LerpColor(white, accent, 0.22);

        t.splitterBg = LerpColor(base.splitterBg, white, 0.90);
        t.pdfBg = base.pdfBg;
        t.pdfPageBg = white;
        t.noteBg = LerpColor(base.noteBg, white, 0.95);

        // Borders/lines
        t.buttonBorder = LerpColor(RGB(170, 170, 170), accent, 0.06);
        t.splitterLine = LerpColor(RGB(175, 175, 175), accent, 0.06);
    } else if (toneVariant == L"black") {
        // Dark surfaces; slightly brighten accent for readability.
        accent = LerpColor(accent, white, 0.25);
        t.accent = accent;

        t.windowBg = LerpColor(black, accent, 0.05);
        t.panelBg  = LerpColor(RGB(26, 26, 26), accent, 0.06);
        t.menuBg   = LerpColor(RGB(22, 22, 22), accent, 0.06);
        t.toolbarBg = LerpColor(RGB(24, 24, 24), accent, 0.06);
        t.buttonBg  = LerpColor(RGB(36, 36, 36), accent, 0.06);

        t.menuSelBg = LerpColor(t.menuBg, accent, 0.28);
        t.buttonHot = LerpColor(t.buttonBg, accent, 0.18);
        t.buttonPressed = LerpColor(t.buttonBg, accent, 0.26);
        t.selectionBg = LerpColor(t.panelBg, accent, 0.30);

        t.splitterBg = LerpColor(RGB(28, 28, 28), accent, 0.05);
        t.pdfBg = base.pdfBg;
        // Keep page background from base (PDF pages are typically white).
        t.pdfPageBg = base.pdfPageBg;
        t.noteBg = LerpColor(RGB(28, 28, 28), accent, 0.04);

        t.buttonBorder = LerpColor(t.buttonBg, white, 0.20);
        t.splitterLine = LerpColor(t.splitterBg, white, 0.18);
    }

    // Text colors (ensure readability on the transformed backgrounds).
    t.windowText = ThemeVariantTextForBg(t.windowBg);
    t.panelText = ThemeVariantTextForBg(t.panelBg);
    t.menuText = ThemeVariantTextForBg(t.menuBg);
    t.menuSelText = ThemeVariantTextForBg(t.menuSelBg);
    t.toolbarText = ThemeVariantTextForBg(t.toolbarBg);
    t.buttonText = ThemeVariantTextForBg(t.buttonBg);
    t.noteText = ThemeVariantTextForBg(t.noteBg);
    t.selectionText = ThemeVariantTextForBg(t.selectionBg);
    return t;
}

} // namespace theme
