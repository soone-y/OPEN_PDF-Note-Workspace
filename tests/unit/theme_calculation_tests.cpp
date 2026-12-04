#include "theme/built_in_theme.h"
#include "theme/theme_calculation.h"

#include <iostream>
#include <stdexcept>

namespace {

int checks = 0;

void Check(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void CheckToneVariants() {
    ThemeColors base;
    base.name = L"custom-identifier";
    base.nameJp = L"custom-label";
    base.windowBg = RGB(20, 30, 40);
    base.windowText = RGB(9, 9, 9);
    base.panelBg = RGB(250, 240, 230);
    base.pdfPageBg = RGB(223, 217, 201);
    base.accent = RGB(63, 127, 191);

    for (const auto* tone : {L"", L"Pure", L"unknown", L" guard "}) {
        Check(theme::NormalizeToneVariant(tone) == L"pure", "keep default or unknown tone pure");
        const auto pure = theme::ApplyToneVariant(base, tone);
        Check(pure.windowBg == base.windowBg && pure.windowText == base.windowText &&
              pure.pdfPageBg == base.pdfPageBg, "pure tone keeps input colors");
    }
    for (const auto* tone : {L"Guard", L"tone_guard", L"toneguard"}) {
        Check(theme::NormalizeToneVariant(tone) == L"guard", "keep guard aliases");
        const auto guarded = theme::ApplyToneVariant(base, tone);
        Check(guarded.windowBg == base.windowBg && guarded.windowText == RGB(242, 242, 242) &&
              guarded.panelText == RGB(20, 20, 20), "guard changes text contrast without recoloring surfaces");
    }
    for (const auto* tone : {L"Emphasis", L"ACCENT", L"tone_emphasis", L"toneemphasis"}) {
        Check(theme::NormalizeToneVariant(tone) == L"emphasis", "keep emphasis aliases");
        const auto emphasis = theme::ApplyToneVariant(base, tone);
        Check(emphasis.windowBg == base.windowBg && emphasis.toolbarBg != base.toolbarBg &&
              emphasis.accent == base.accent, "emphasis changes interaction surfaces");
    }
    const auto white = theme::ApplyToneVariant(base, L"WHITE");
    Check(white.windowBg == RGB(232, 233, 234) && white.pdfPageBg == RGB(255, 255, 255) &&
          white.pdfBg == base.pdfBg, "white transforms the window and PDF page");
    const auto black = theme::ApplyToneVariant(base, L"Black");
    Check(black.accent == RGB(111, 159, 207) && black.pdfPageBg == base.pdfPageBg &&
          black.windowText == RGB(242, 242, 242), "black brightens the accent and keeps the PDF page");
    Check(white.name == base.name && black.nameJp == base.nameJp &&
          base.windowBg == RGB(20, 30, 40), "preserve identifiers and input values");
}

void CheckCatalog() {
    ThemeColors custom;
    custom.name = L"theme_006633";
    custom.nameJp = L"Localized name";
    const std::vector<ThemeColors> catalog{custom, custom};
    Check(theme::FindThemeById({}, custom.name) == nullptr, "empty catalog");
    Check(theme::FindThemeById(catalog, custom.name) == &catalog.front(), "borrow the first exact ID");
    Check(theme::FindThemeById(catalog, L"THEME_006633") == nullptr, "ID comparison stays case-sensitive");
    Check(theme::FindThemeById(catalog, custom.nameJp) == nullptr, "display label is not an ID");
    Check(theme::BuiltInThemeOrDefault(L"unknown").name == theme::kDefaultBuiltInThemeId,
          "built-in fallback retains its default ID");
}

} // namespace

int main() {
    try {
        Check(theme::LerpColor(RGB(0, 10, 20), RGB(255, 11, 1), 0.5) == RGB(128, 11, 11),
              "interpolate and round each RGB channel");
        Check(theme::LerpColor(RGB(40, 10, 200), RGB(100, 0, 255), 2.0) == RGB(160, 0, 255),
              "clamp extrapolated RGB channels");
        CheckToneVariants();
        CheckCatalog();
        std::cout << "PASS theme calculation: " << checks << " checks\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL theme calculation check " << checks << ": " << error.what() << '\n';
        return 1;
    }
}
