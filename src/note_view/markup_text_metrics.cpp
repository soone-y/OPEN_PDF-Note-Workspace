#include "note_view/markup_text_metrics.h"

#include "core/app_core.h"

#include <algorithm>
#include <cwchar>

namespace note_view {
namespace {

std::wstring ResolveNoteRenderBaseFace() {
    if (g_config.noteFontCustomization == 0) {
        return L"Segoe UI";
    }
    std::wstring face = g_noteRenderFontName;
    if (face.empty()) face = g_noteFontName;
    if (face.empty()) face = GetDefaultFontFaceName();

    if (g_config.noteFontCustomization == 1) {
        if (face == L"Meiryo" || face == L"Meiryo UI" ||
            face == L"Yu Gothic" || face == L"Yu Gothic UI" ||
            face == L"MS Gothic" || face == L"MS PGothic" || face == L"MS Mincho") {
            return L"Arial";
        }
    }
    return face;
}

std::wstring ResolveNoteRenderJpFace() {
    if (g_config.noteFontCustomization == 0) {
        return L"Meiryo UI";
    }
    if (g_config.noteFontCustomization == 1) {
        std::wstring face = g_noteRenderFontName;
        if (face.empty()) face = g_noteFontName;
        if (face.empty()) face = GetDefaultFontFaceName();
        if (face == L"Arial" || face == L"Segoe UI" || face == L"Tahoma" ||
            face == L"Verdana" || face == L"Times New Roman" ||
            face == L"Consolas" || face == L"Courier New") {
            return L"Meiryo";
        }
        return face;
    }
    std::wstring face = g_noteRenderJpFontName;
    if (face.empty()) face = ResolveNoteRenderBaseFace();
    return face;
}

} // namespace

bool IsJapaneseRenderChar(wchar_t ch) {
    if (ch >= L'0' && ch <= L'9') {
        return (g_config.noteFontDigitTarget == 1);
    }
    return (ch >= 0x3000 && ch <= 0x30FF) ||
           (ch >= 0x3400 && ch <= 0x4DBF) ||
           (ch >= 0x4E00 && ch <= 0x9FFF) ||
           (ch >= 0xF900 && ch <= 0xFAFF) ||
           (ch >= 0xFF00 && ch <= 0xFFEF);
}

void MarkupFontProvider::Initialize(HDC hdc, HFONT preferred) {
    if (!hdc) return;
    baseFont = preferred ? preferred : g_hUIFont;
    if (!baseFont) return;
    HFONT old = static_cast<HFONT>(SelectObject(hdc, baseFont));
    TEXTMETRICW tm{};
    if (GetTextMetricsW(hdc, &tm)) {
        baseMetrics = tm;
    }
    baseAscent = baseMetrics.tmAscent;
    SIZE spaceSz{};
    if (GetTextExtentPoint32W(hdc, L" ", 1, &spaceSz)) {
        spaceWidth = spaceSz.cx;
    } else {
        spaceWidth = baseMetrics.tmAveCharWidth;
    }
    if (spaceWidth < 0) spaceWidth = 0;
    if (GetObjectW(baseFont, sizeof(baseLf), &baseLf)) {
        hasBaseLf = true;
        jpLf = baseLf;

        std::wstring baseFace = ResolveNoteRenderBaseFace();
        std::wstring jpFace = ResolveNoteRenderJpFace();

        wcsncpy_s(baseLf.lfFaceName, baseFace.c_str(), _TRUNCATE);
        wcsncpy_s(jpLf.lfFaceName, jpFace.c_str(), _TRUNCATE);
        hasJpLf = true;
    }
    SelectObject(hdc, old);
}

HFONT MarkupFontProvider::Acquire(HDC hdc,
                                  bool bold,
                                  bool italic,
                                  int extraPx,
                                  TEXTMETRICW* out,
                                  bool japanese,
                                  const std::wstring* fontFaceOverride) {
    if (!baseFont) {
        if (out) *out = TEXTMETRICW{};
        return nullptr;
    }
    FontKey key{};
    key.bold = bold;
    key.italic = italic;
    key.japanese = japanese;
    key.extraPx = extraPx;
    if (fontFaceOverride && !fontFaceOverride->empty()) {
        key.fontFace = *fontFaceOverride;
    }
    for (auto& entry : cache) {
        if (entry.key.bold == key.bold &&
            entry.key.italic == key.italic &&
            entry.key.japanese == key.japanese &&
            entry.key.extraPx == key.extraPx &&
            entry.key.fontFace == key.fontFace) {
            if (out) *out = entry.metrics;
            return entry.font;
        }
    }
    if (!hasBaseLf || (japanese && !hasJpLf)) {
        if (out) *out = baseMetrics;
        return baseFont;
    }
    LOGFONTW lf = japanese ? jpLf : baseLf;
    if (!key.fontFace.empty()) {
        wcsncpy_s(lf.lfFaceName, key.fontFace.c_str(), _TRUNCATE);
    }
    if (bold) lf.lfWeight = FW_BOLD;
    if (italic) lf.lfItalic = TRUE;
    if (extraPx != 0) {
        if (lf.lfHeight < 0) {
            int h = lf.lfHeight - extraPx;
            if (h >= -1) h = -1;
            lf.lfHeight = h;
        } else if (lf.lfHeight > 0) {
            int h = lf.lfHeight + extraPx;
            if (h <= 1) h = 1;
            lf.lfHeight = h;
        }
    }
    HFONT font = CreateFontIndirectW(&lf);
    if (!font) {
        if (out) *out = baseMetrics;
        return baseFont;
    }
    HFONT old = static_cast<HFONT>(SelectObject(hdc, font));
    TEXTMETRICW metrics{};
    if (!GetTextMetricsW(hdc, &metrics)) metrics = baseMetrics;
    SelectObject(hdc, old);
    cache.push_back(FontEntry{ key, font, metrics });
    if (out) *out = metrics;
    return font;
}

MarkupFontProvider::~MarkupFontProvider() {
    for (auto& entry : cache) {
        if (entry.font && entry.font != baseFont) {
            DeleteObject(entry.font);
        }
    }
}

std::wstring MarkupFontProvider::BaseFace() const {
    if (hasBaseLf && baseLf.lfFaceName[0] != L'\0') {
        return baseLf.lfFaceName;
    }
    return ResolveNoteRenderBaseFace();
}

std::wstring MarkupFontProvider::JapaneseFace() const {
    if (hasJpLf && jpLf.lfFaceName[0] != L'\0') {
        return jpLf.lfFaceName;
    }
    return ResolveNoteRenderJpFace();
}

std::wstring ExpandNoteTabsForDisplay(std::wstring_view text) {
    std::wstring display;
    display.reserve(text.size() + kNoteTabDisplaySpaces);
    for (const wchar_t ch : text) {
        if (ch == L'\t') display.append(kNoteTabDisplaySpaces, L' ');
        else display.push_back(ch);
    }
    return display;
}

int MeasureStyledSegmentTextWidth(HDC hdc,
                                  MarkupFontProvider& fonts,
                                  const std::wstring& text,
                                  bool bold,
                                  bool italic,
                                  int extraPx,
                                  const std::wstring* fontFaceOverride,
                                  std::vector<int>* prefix) {
    if (prefix) {
        prefix->assign(text.size(), 0);
    }
    if (!hdc || text.empty()) return 0;

    int total = 0;
    size_t runStart = 0;
    while (runStart < text.size()) {
        bool jp = IsJapaneseRenderChar(text[runStart]);
        size_t runEnd = runStart + 1;
        while (runEnd < text.size() && IsJapaneseRenderChar(text[runEnd]) == jp) {
            ++runEnd;
        }

        HFONT runFont = fonts.Acquire(hdc, bold, italic, extraPx, nullptr, jp, fontFaceOverride);
        HFONT oldFont = runFont ? static_cast<HFONT>(SelectObject(hdc, runFont)) : nullptr;
        const int runLen = static_cast<int>(runEnd - runStart);
        const std::wstring_view sourceRun(text.data() + runStart, static_cast<size_t>(runLen));
        const bool hasTab = sourceRun.find(L'\t') != std::wstring_view::npos;
        std::wstring expandedRun;
        const std::wstring_view displayRun = hasTab
            ? std::wstring_view(expandedRun = ExpandNoteTabsForDisplay(sourceRun))
            : sourceRun;
        int runWidth = 0;
        if (prefix) {
            SIZE runSize{};
            std::vector<int> dx(displayRun.size(), 0);
            int fit = 0;
            bool ok = GetTextExtentExPointW(hdc, displayRun.data(), static_cast<int>(displayRun.size()), 0x7FFFFFFF,
                                            &fit, dx.data(), &runSize) != 0;
            if (!ok || fit <= 0) {
                for (size_t i = 0; i < displayRun.size(); ++i) {
                    SIZE sz{};
                    if (GetTextExtentPoint32W(hdc, displayRun.data(), static_cast<int>(i + 1), &sz)) {
                        dx[i] = sz.cx;
                    } else if (i > 0) {
                        dx[i] = dx[i - 1];
                    }
                }
            } else if (fit < static_cast<int>(displayRun.size())) {
                for (size_t i = static_cast<size_t>(fit); i < displayRun.size(); ++i) {
                    dx[i] = runSize.cx;
                }
            }
            runWidth = dx.empty() ? 0 : dx.back();
            size_t displayEnd = 0;
            for (int i = 0; i < runLen; ++i) {
                displayEnd += (text[runStart + static_cast<size_t>(i)] == L'\t')
                    ? kNoteTabDisplaySpaces
                    : 1;
                (*prefix)[runStart + static_cast<size_t>(i)] = total + dx[displayEnd - 1];
            }
        } else {
            SIZE runSize{};
            if (GetTextExtentPoint32W(hdc, displayRun.data(), static_cast<int>(displayRun.size()), &runSize)) {
                runWidth = runSize.cx;
            }
        }
        total += runWidth;
        if (oldFont) SelectObject(hdc, oldFont);
        runStart = runEnd;
    }
    return total;
}


// The logical x origin is shared by every rendered line, but the first glyph's
// left side bearing can differ between regular and bold fonts.  Without
// compensating for that difference, a line beginning with **2.** can look a
// pixel left or right of a neighbouring unstyled line despite the same layout
// origin.  Align its inked left edge to the regular-font equivalent instead.
int FirstGlyphLeftBearingAlignmentPx(HDC hdc,
                                     MarkupFontProvider& fonts,
                                     const std::wstring& text,
                                     bool bold,
                                     bool italic,
                                     int extraPx,
                                     const std::wstring* fontFaceOverride) {
    if (!hdc || !bold || text.empty()) return 0;

    const wchar_t first = text.front();
    if (first >= 0xD800 && first <= 0xDFFF) return 0;

    const bool japanese = IsJapaneseRenderChar(first);
    HFONT regularFont = fonts.Acquire(hdc, false, italic, extraPx, nullptr, japanese, fontFaceOverride);
    HFONT boldFont = fonts.Acquire(hdc, true, italic, extraPx, nullptr, japanese, fontFaceOverride);
    if (!regularFont || !boldFont) return 0;

    ABC regular{};
    ABC boldMetrics{};
    HFONT original = static_cast<HFONT>(GetCurrentObject(hdc, OBJ_FONT));
    SelectObject(hdc, regularFont);
    const bool hasRegular = GetCharABCWidthsW(hdc, first, first, &regular) != 0;
    SelectObject(hdc, boldFont);
    const bool hasBold = GetCharABCWidthsW(hdc, first, first, &boldMetrics) != 0;
    if (original) SelectObject(hdc, original);
    if (!hasRegular || !hasBold) return 0;

    // A positive bold side bearing means that the bold ink begins to the right;
    // this subtraction is then negative and shifts it left.  The opposite
    // font-metric difference is handled symmetrically.
    const int alignment = static_cast<int>(regular.abcA - boldMetrics.abcA);
    // A large difference indicates an unusual fallback font rather than the
    // small optical shift this correction is intended to address.
    return std::clamp(alignment, -2, 2);
}

} // namespace note_view
