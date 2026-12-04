#include "note_view/note_render_style.h"

#include "core/app_core.h"
#include "core/ascii_case.h"
#include "core/font_list.h"
#include "note_view/note_render_line_store.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <initializer_list>
#include <utility>

namespace note_view {
namespace {

using ascii_case::EndsWithAsciiNoCase;
using ascii_case::StartsWithAsciiNoCase;
using ascii_case::ToLowerAscii;

struct TagStyle {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool hasTextColor = false;
    ColorSpec textColor;
    bool hasBackColor = false;
    ColorSpec backColor;
    bool hasIndent = false;
    int indent = 0;
    HorizontalAnchor anchor = HorizontalAnchor::None;
    int anchorOffsetChars = 0;
    int headingLevel = 0;
    bool hasLink = false;
    std::wstring linkId;
    bool linkAccent = false;
    bool linkUnderline = false;
    bool hasFontSize = false;
    int fontSizePx = 0;
    bool hasFontFace = false;
    std::wstring fontFace;
    bool hasLineHeight = false;
    int lineHeightPermille = 0;
};

static bool ParseHexColor(const std::wstring& value, COLORREF& out) {
    std::wstring v = value;
    if (v.rfind(L"0x", 0) == 0 || v.rfind(L"0X", 0) == 0) v = v.substr(2);
    if (!v.empty() && v[0] == L'#') v = v.substr(1);
    if (v.size() != 6) return false;
    auto hex = [](wchar_t ch) -> int {
        if (ch >= L'0' && ch <= L'9') return ch - L'0';
        if (ch >= L'a' && ch <= L'f') return 10 + (ch - L'a');
        if (ch >= L'A' && ch <= L'F') return 10 + (ch - L'A');
        return -1;
    };
    int r1 = hex(v[0]), r2 = hex(v[1]);
    int g1 = hex(v[2]), g2 = hex(v[3]);
    int b1 = hex(v[4]), b2 = hex(v[5]);
    if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) return false;
    int r = r1 * 16 + r2;
    int g = g1 * 16 + g2;
    int b = b1 * 16 + b2;
    out = RGB(r, g, b);
    return true;
}

static bool ParseColorSpec(const std::wstring& value, ColorSpec& out) {
    std::wstring v = ToLowerAscii(value);
    if (v == L"hicont" || v == L"hi-contrast" || v == L"highcontrast" || v == L"high-contrast") {
        out.mode = ColorMode::HiContrast;
        return true;
    }
    COLORREF c{};
    if (ParseHexColor(value, c)) {
        out.mode = ColorMode::Explicit;
        out.color = c;
        return true;
    }
    return false;
}

static int ParseHeadingKey(const std::wstring& key) {
    if (key.size() < 2) return 0;
    if (key[0] != L'h') return 0;
    int level = 0;
    for (size_t i = 1; i < key.size(); ++i) {
        wchar_t ch = key[i];
        if (ch < L'0' || ch > L'9') return 0;
        level = level * 10 + (ch - L'0');
    }
    return level;
}

static int ParseHashHeadingCloseSelector(const std::wstring& selector) {
    if (selector.empty()) return 0;
    int level = 0;
    for (wchar_t ch : selector) {
        if (ch != L'#') return 0;
        if (level < 1000) ++level;
    }
    return level;
}

static void AddUniqueCloseAlias(std::vector<std::wstring>* aliases, const std::wstring& alias) {
    if (!aliases || alias.empty()) return;
    if (std::find(aliases->begin(), aliases->end(), alias) != aliases->end()) return;
    aliases->push_back(alias);
}

static void AddUniqueCloseAlias(std::vector<std::wstring>* aliases, const wchar_t* alias) {
    if (!aliases || !alias || !*alias) return;
    AddUniqueCloseAlias(aliases, std::wstring(alias));
}

static bool TryParseMarkupTag(const std::wstring& text,
                              size_t openPos,
                              size_t limit,
                              size_t* outTagEnd,
                              std::wstring* outContent) {
    if (outTagEnd) *outTagEnd = std::wstring::npos;
    if (outContent) outContent->clear();
    if (openPos >= text.size() || openPos >= limit || text[openPos] != L'<') return false;
    size_t tagEnd = text.find(L'>', openPos + 1);
    if (tagEnd == std::wstring::npos || tagEnd >= limit) return false;
    if (outTagEnd) *outTagEnd = tagEnd;
    if (outContent) *outContent = text.substr(openPos + 1, tagEnd - (openPos + 1));
    return true;
}

static bool ParseClosingTagSelector(const std::wstring& content, std::wstring* outSelector) {
    if (outSelector) outSelector->clear();
    size_t trim = 0;
    while (trim < content.size() && iswspace(content[trim])) ++trim;
    if (trim >= content.size() || content[trim] != L'/') return false;
    ++trim;
    while (trim < content.size() && iswspace(content[trim])) ++trim;
    size_t start = trim;
    while (trim < content.size() && !iswspace(content[trim]) && content[trim] != L',' && content[trim] != L'=') {
        ++trim;
    }
    if (outSelector && trim > start) {
        *outSelector = ToLowerAscii(content.substr(start, trim - start));
    }
    return true;
}



static bool ParseUserCustomTagIndex(const std::wstring& keyLower, int* outIndex) {
    if (outIndex) *outIndex = -1;
    if (keyLower.empty() || keyLower[0] != L'c') return false;
    if (keyLower.size() == 1) return false;
    int index = 0;
    for (size_t i = 1; i < keyLower.size(); ++i) {
        wchar_t ch = keyLower[i];
        if (ch < L'0' || ch > L'9') return false;
        index = index * 10 + (ch - L'0');
        if (index > 9999) return false;
    }
    if (index <= 0) return false;
    if (outIndex) *outIndex = index;
    return true;
}

static int CustomTagStyleMaskForIndex(const WorkspaceConfig& config, int tagIndex) {
    if (tagIndex <= 0) {
        int mask = 0;
        if (config.noteCustomTagBold) mask |= kNoteCustomTagStyleBold;
        if (config.noteCustomTagItalic) mask |= kNoteCustomTagStyleItalic;
        if (config.noteCustomTagUnderline) mask |= kNoteCustomTagStyleUnderline;
        if (config.noteCustomTagStrike) mask |= kNoteCustomTagStyleStrike;
        if (config.noteCustomTagBackColor) mask |= kNoteCustomTagStyleBackColor;
        if (config.noteCustomTagTextColor) mask |= kNoteCustomTagStyleTextColor;
        return mask;
    }
    if (tagIndex <= kNoteCustomTagPresetCount) {
        int slot = tagIndex - 1;
        return config.noteCustomTagPresetMasks[static_cast<size_t>(slot)] & kNoteCustomTagStyleAllMask;
    }
    return 0;
}

static std::wstring TrimWhitespaceCopy(const std::wstring& value) {
    return TrimWhitespace(value);
}

static bool ParseHorizontalAnchorSpec(const std::wstring& value,
                                      HorizontalAnchor* outAnchor,
                                      int* outOffsetChars) {
    if (outAnchor) *outAnchor = HorizontalAnchor::None;
    if (outOffsetChars) *outOffsetChars = 0;
    std::wstring v = ToLowerAscii(TrimWhitespaceCopy(value));
    if (v.empty()) return false;

    HorizontalAnchor anchor = HorizontalAnchor::None;
    size_t prefixLen = 0;
    if (StartsWithAsciiNoCase(v, L"left")) {
        anchor = HorizontalAnchor::Left;
        prefixLen = 4;
    } else if (StartsWithAsciiNoCase(v, L"center")) {
        anchor = HorizontalAnchor::Center;
        prefixLen = 6;
    } else if (StartsWithAsciiNoCase(v, L"right")) {
        anchor = HorizontalAnchor::Right;
        prefixLen = 5;
    } else {
        return false;
    }

    int offsetChars = 0;
    std::wstring suffix = TrimWhitespaceCopy(v.substr(prefixLen));
    if (!suffix.empty()) {
        wchar_t* end = nullptr;
        long parsed = wcstol(suffix.c_str(), &end, 10);
        if (end == suffix.c_str() || *end != L'\0') return false;
        offsetChars = static_cast<int>(parsed);
    }

    if (outAnchor) *outAnchor = anchor;
    if (outOffsetChars) *outOffsetChars = offsetChars;
    return true;
}

static bool ParseTagContent(const std::wstring& attrs,
                            TagStyle& style,
                            const StyleState* currentStyle,
                            int baseFontHeightPx,
                            const LegacyMarkupStyleSettings& settings,
                            std::vector<std::wstring>* outCloseAliases = nullptr) {
    style = TagStyle{};
    if (outCloseAliases) outCloseAliases->clear();
    bool recognized = false;
    size_t i = 0;
    constexpr int kLineHeightBasePermille = 1000;
    constexpr int kLineHeightUnitPermille = 100;   // 1 unit = 0.1 line
    constexpr int kDefaultLineHeightUnits = 5;     // <m> => +0.5 line total margin
    constexpr double kMaxLineHeightUnits = 60.0;   // up to +6.0 line margin
    constexpr int kMinFontSizePx = 6;
    constexpr int kMaxFontSizePx = 256;
    const int currentLineHeightPermille =
        (currentStyle && currentStyle->hasLineHeight) ? std::max(1000, currentStyle->lineHeightPermille) : 1000;
    const int currentFontSizePx =
        (currentStyle && currentStyle->hasFontSize) ? std::max(0, currentStyle->fontSizePx) : 0;
    if (baseFontHeightPx <= 0) {
        baseFontHeightPx = kMinFontSizePx;
    }
    auto setLineHeight = [&](const std::wstring& v, bool* has, int* outPermille) -> bool {
        if (v.empty()) return false;
        wchar_t* end = nullptr;
        double units = wcstod(v.c_str(), &end);
        if (end == v.c_str() || *end != L'\0') return false;
        if (units < 0.0) return false;
        units = std::clamp(units, 0.0, kMaxLineHeightUnits);
        *outPermille = kLineHeightBasePermille +
                       static_cast<int>(std::lround(units * static_cast<double>(kLineHeightUnitPermille)));
        *has = true;
        return true;
    };
    auto setLineHeightRelative = [&](const std::wstring& v, bool* has, int* outPermille) -> bool {
        std::wstring vv = TrimWhitespace(v);
        if (vv.empty()) return false;
        wchar_t* end = nullptr;
        double deltaUnits = wcstod(vv.c_str(), &end);
        if (end == vv.c_str() || *end != L'\0') return false;
        double baseUnits =
            static_cast<double>(currentLineHeightPermille - kLineHeightBasePermille) / kLineHeightUnitPermille;
        if (baseUnits < 0.0) baseUnits = 0.0;
        double units = baseUnits + deltaUnits;
        units = std::clamp(units, 0.0, kMaxLineHeightUnits);
        *outPermille = kLineHeightBasePermille +
                       static_cast<int>(std::lround(units * static_cast<double>(kLineHeightUnitPermille)));
        *has = true;
        return true;
    };
    auto setFontSizePx = [&](const std::wstring& v, bool* has, int* outPx) -> bool {
        if (v.empty()) return false;
        std::wstring vv = ToLowerAscii(v);
        if (EndsWithAsciiNoCase(vv, L"px")) {
            vv = vv.substr(0, vv.size() - 2);
        }
        wchar_t* end = nullptr;
        double px = wcstod(vv.c_str(), &end);
        if (end == vv.c_str() || *end != L'\0') return false;
        if (!(px > 0.0)) return false;
        int ipx = static_cast<int>(std::lround(px));
        ipx = std::clamp(ipx, kMinFontSizePx, kMaxFontSizePx);
        *outPx = ipx;
        *has = true;
        return true;
    };
    auto setFontSizePxRelative = [&](const std::wstring& v, bool* has, int* outPx) -> bool {
        if (v.empty()) return false;
        std::wstring vv = ToLowerAscii(TrimWhitespace(v));
        if (EndsWithAsciiNoCase(vv, L"px")) {
            vv = vv.substr(0, vv.size() - 2);
        }
        wchar_t* end = nullptr;
        double px = wcstod(vv.c_str(), &end);
        if (end == vv.c_str() || *end != L'\0') return false;
        int deltaPx = static_cast<int>(std::lround(px));
        int basePx = (currentFontSizePx > 0) ? currentFontSizePx : baseFontHeightPx;
        int targetPx = basePx + deltaPx;
        targetPx = std::clamp(targetPx, kMinFontSizePx, kMaxFontSizePx);
        *outPx = targetPx;
        *has = true;
        return true;
    };
    auto setFontFace = [&](const std::wstring& v, bool* has, std::wstring* outFace) -> bool {
        std::wstring face = TrimWhitespace(v);
        if (face.empty()) return false;
        // Normalize common display names to face names where possible.
        face = ResolveFontFaceName(face);
        if (face.empty()) return false;
        *outFace = std::move(face);
        *has = true;
        return true;
    };
    auto setColor = [&](const std::wstring& v, bool* has, ColorSpec* out) {
        ColorSpec c{};
        if (ParseColorSpec(v, c)) {
            *out = c;
            *has = true;
        }
    };
    auto setIndent = [&](const std::wstring& v, bool* has, int* out) {
        if (v.empty()) return false;
        wchar_t* end = nullptr;
        long val = wcstol(v.c_str(), &end, 10);
        if (end == v.c_str() || *end != L'\0') return false;
        *out = static_cast<int>(val);
        *has = true;
        return true;
    };
    auto parseBool = [&](const std::wstring& v, bool* out) -> bool {
        std::wstring lv = ToLowerAscii(v);
        if (lv == L"1" || lv == L"true" || lv == L"on" || lv == L"yes") { *out = true; return true; }
        if (lv == L"0" || lv == L"false" || lv == L"off" || lv == L"no") { *out = false; return true; }
        return false;
    };
    auto addAliases = [&](std::initializer_list<const wchar_t*> names) {
        for (const wchar_t* name : names) {
            AddUniqueCloseAlias(outCloseAliases, name);
        }
    };
    while (i < attrs.size()) {
        while (i < attrs.size() && (iswspace(attrs[i]) || attrs[i] == L',')) ++i;
        if (i >= attrs.size()) break;
        size_t keyStart = i;
        while (i < attrs.size() && !iswspace(attrs[i]) && attrs[i] != L'=' && attrs[i] != L',') ++i;
        std::wstring key = attrs.substr(keyStart, i - keyStart);
        if (key.empty()) { ++i; continue; }
        std::optional<std::wstring> value;
        if (i < attrs.size() && attrs[i] == L'=') {
            ++i;
            while (i < attrs.size() && iswspace(attrs[i])) ++i;
            if (i < attrs.size() && (attrs[i] == L'\"' || attrs[i] == L'\'')) {
                wchar_t quote = attrs[i++];
                size_t valStart = i;
                while (i < attrs.size() && attrs[i] != quote) ++i;
                value = attrs.substr(valStart, i - valStart);
                if (i < attrs.size() && attrs[i] == quote) ++i;
            } else {
                size_t valStart = i;
                while (i < attrs.size() && !iswspace(attrs[i]) && attrs[i] != L',') ++i;
                value = attrs.substr(valStart, i - valStart);
            }
        }
        if (!value && key.size() >= 2 && (key[1] == L'+' || key[1] == L'-')) {
            wchar_t head = key[0];
            if (head == L'm' || head == L'M' || head == L's' || head == L'S') {
                value = key.substr(1);
                key = key.substr(0, 1);
            }
        }
        std::wstring k = ToLowerAscii(key);
        if (!value) {
            int heading = ParseHeadingKey(k);
            if (heading > 0) {
                style.headingLevel = (style.headingLevel == 0) ? heading : std::min(style.headingLevel, heading);
                recognized = true;
                AddUniqueCloseAlias(outCloseAliases, k);
            }
            else {
                int customTagIndex = -1;
                if (!ParseUserCustomTagIndex(k, &customTagIndex)) {
                    customTagIndex = -1;
                }
                if (customTagIndex >= 0) {
                    int mask = CustomTagStyleMaskForIndex(settings.config, customTagIndex);
                    if (mask & kNoteCustomTagStyleBold) style.bold = true;
                    if (mask & kNoteCustomTagStyleItalic) style.italic = true;
                    if (mask & kNoteCustomTagStyleUnderline) style.underline = true;
                    if (mask & kNoteCustomTagStyleStrike) style.strike = true;
                    if (mask & kNoteCustomTagStyleBackColor) {
                        style.hasBackColor = true;
                        style.backColor.mode = ColorMode::Explicit;
                        style.backColor.color = settings.shortcutBackColor;
                    }
                    if (mask & kNoteCustomTagStyleTextColor) {
                        style.hasTextColor = true;
                        style.textColor.mode = ColorMode::Explicit;
                        style.textColor.color = settings.shortcutTextColor;
                    }
                    recognized = true;
                    AddUniqueCloseAlias(outCloseAliases, k);
                }
                else if (k == L"b") { style.bold = true; recognized = true; addAliases({L"b"}); }
                else if (k == L"i") { style.italic = true; recognized = true; addAliases({L"i"}); }
                else if (k == L"u") { style.underline = true; recognized = true; addAliases({L"u"}); }
                else if (k == L"x") { style.strike = true; recognized = true; addAliases({L"x"}); }
                else if (k == L"la" || k == L"linkaccent") {
                    style.linkAccent = true;
                    recognized = true;
                    addAliases({L"la", L"linkaccent"});
                }
                else if (k == L"lu" || k == L"linkunderline") {
                    style.linkUnderline = true;
                    recognized = true;
                    addAliases({L"lu", L"linkunderline"});
                }
                else if (k == L"m") {
                    style.hasLineHeight = true;
                    style.lineHeightPermille = kLineHeightBasePermille +
                                               kDefaultLineHeightUnits * kLineHeightUnitPermille;
                    recognized = true;
                    addAliases({L"m"});
                }
            }
        } else {
            const std::wstring& v = *value;
            int heading = ParseHeadingKey(k);
            if (heading > 0) {
                style.headingLevel = (style.headingLevel == 0) ? heading : std::min(style.headingLevel, heading);
                recognized = true;
                AddUniqueCloseAlias(outCloseAliases, k);
            } else if (k == L"char" || k == L"c") {
                setColor(v, &style.hasTextColor, &style.textColor);
                recognized = true;
                addAliases({L"char", L"c"});
            } else if (k == L"back" || k == L"b") {
                setColor(v, &style.hasBackColor, &style.backColor);
                recognized = true;
                addAliases({L"back", L"b"});
            } else if (k == L"d") {
                HorizontalAnchor anchor = HorizontalAnchor::None;
                int anchorOffsetChars = 0;
                if (ParseHorizontalAnchorSpec(v, &anchor, &anchorOffsetChars)) {
                    style.anchor = anchor;
                    style.anchorOffsetChars = anchorOffsetChars;
                    recognized = true;
                    addAliases({L"d"});
                } else if (setIndent(v, &style.hasIndent, &style.indent)) {
                    recognized = true;
                    addAliases({L"d"});
                }
            } else if (k == L"l" || k == L"link") {
                style.linkId = v;
                style.hasLink = !style.linkId.empty();
                recognized = style.hasLink;
                if (recognized) addAliases({L"l", L"link"});
            } else if (k == L"m") {
                std::wstring vv = TrimWhitespace(v);
                if (!vv.empty() && (vv[0] == L'+' || vv[0] == L'-')) {
                    if (setLineHeightRelative(vv, &style.hasLineHeight, &style.lineHeightPermille)) {
                        recognized = true;
                        addAliases({L"m"});
                    }
                } else if (setLineHeight(v, &style.hasLineHeight, &style.lineHeightPermille)) {
                    recognized = true;
                    addAliases({L"m"});
                }
            } else if (k == L"s" || k == L"fs" || k == L"size") {
                std::wstring vv = TrimWhitespace(v);
                if (!vv.empty() && (vv[0] == L'+' || vv[0] == L'-')) {
                    if (setFontSizePxRelative(vv, &style.hasFontSize, &style.fontSizePx)) {
                        recognized = true;
                        addAliases({L"s", L"fs", L"size"});
                    }
                } else if (setFontSizePx(v, &style.hasFontSize, &style.fontSizePx)) {
                    recognized = true;
                    addAliases({L"s", L"fs", L"size"});
                }
            } else if (k == L"font" || k == L"f") {
                if (setFontFace(v, &style.hasFontFace, &style.fontFace)) {
                    recognized = true;
                    addAliases({L"font", L"f"});
                }
            } else if (k == L"la" || k == L"linkaccent") {
                if (parseBool(v, &style.linkAccent)) {
                    recognized = true;
                    addAliases({L"la", L"linkaccent"});
                }
            } else if (k == L"lu" || k == L"linkunderline") {
                if (parseBool(v, &style.linkUnderline)) {
                    recognized = true;
                    addAliases({L"lu", L"linkunderline"});
                }
            } else if (k == L"i") {
                style.italic = true;
                recognized = true;
                addAliases({L"i"});
            } else if (k == L"u") {
                style.underline = true;
                recognized = true;
                addAliases({L"u"});
            } else if (k == L"x") {
                style.strike = true;
                recognized = true;
                addAliases({L"x"});
            }
        }
    }
    return recognized;
}

static bool IsLegacyStyleCloseSelector(const std::wstring& selector) {
    if (selector.empty()) return true;
    if (ParseHeadingKey(selector) > 0) return true;
    if (ParseHashHeadingCloseSelector(selector) > 0) return true;
    int customTagIndex = -1;
    if (ParseUserCustomTagIndex(selector, &customTagIndex) && customTagIndex >= 0) {
        return true;
    }
    static const wchar_t* const kSelectors[] = {
        L"b", L"bold", L"strong",
        L"i", L"italic", L"em",
        L"u", L"underline",
        L"x", L"strike", L"del",
        L"char", L"c",
        L"back",
        L"font", L"f",
        L"s", L"fs", L"size",
        L"m",
        L"d",
        L"l", L"link",
        L"la", L"linkaccent",
        L"lu", L"linkunderline",
    };
    for (const wchar_t* candidate : kSelectors) {
        if (selector == candidate) return true;
    }
    return false;
}

static bool IsLegacyStyleTagAt(const std::wstring& text,
                               size_t pos,
                               size_t limit,
                               int baseFontHeightPx,
                               const LegacyMarkupStyleSettings& settings,
                               size_t* outTagEndExclusive) {
    if (outTagEndExclusive) *outTagEndExclusive = std::wstring::npos;
    size_t tagEnd = std::wstring::npos;
    std::wstring content;
    if (!TryParseMarkupTag(text, pos, limit, &tagEnd, &content)) {
        return false;
    }

    const std::wstring trimmed = TrimWhitespaceCopy(content);
    if (trimmed == L"/") {
        if (outTagEndExclusive) *outTagEndExclusive = tagEnd + 1;
        return true;
    }

    std::wstring selector;
    if (ParseClosingTagSelector(content, &selector) && IsLegacyStyleCloseSelector(selector)) {
        if (outTagEndExclusive) *outTagEndExclusive = tagEnd + 1;
        return true;
    }

    TagStyle style;
    std::vector<std::wstring> closeAliases;
    if (ParseTagContent(content, style, nullptr, baseFontHeightPx, settings, &closeAliases)) {
        if (outTagEndExclusive) *outTagEndExclusive = tagEnd + 1;
        return true;
    }
    return false;
}

} // namespace

std::vector<note::Span> CollectVisibleRawSlicesForNoteDocument(const std::wstring& text, note::Span span,
                                                               int baseFontHeightPx,
                                                               const LegacyMarkupStyleSettings& settings) {
    std::vector<note::Span> out;
    const size_t start = std::min(span.start.value, text.size());
    const size_t end = std::min(span.end.value, text.size());
    if (end <= start) return out;

    size_t cursor = start;
    size_t chunkStart = start;
    while (cursor < end) {
        if (text[cursor] == L'<') {
            size_t tagEndExclusive = std::wstring::npos;
            if (IsLegacyStyleTagAt(text, cursor, end, baseFontHeightPx, settings, &tagEndExclusive)) {
                if (cursor > chunkStart) {
                    out.push_back(note::Span{{chunkStart}, {cursor}});
                }
                cursor = std::min(tagEndExclusive, end);
                chunkStart = cursor;
                continue;
            }
        }
        ++cursor;
    }

    if (chunkStart < end) {
        out.push_back(note::Span{{chunkStart}, {end}});
    }
    return out;
}

void ApplyNoteStyleSpanToStyle(const note::StyleSpan& source,
                                      int baseFontHeightPx,
                                      StyleState* style) {
    if (!style) return;

    constexpr int kLineHeightBasePermille = 1000;
    constexpr int kLineHeightUnitPermille = 100;
    constexpr double kMaxLineHeightUnits = 60.0;
    constexpr int kMinFontSizePx = 6;
    constexpr int kMaxFontSizePx = 256;
    if (baseFontHeightPx <= 0) {
        baseFontHeightPx = kMinFontSizePx;
    }

    auto trimValue = [&]() {
        return TrimWhitespaceCopy(source.value);
    };
    auto parseLongValue = [](const std::wstring& value, int* out) -> bool {
        if (!out) return false;
        wchar_t* end = nullptr;
        long parsed = wcstol(value.c_str(), &end, 10);
        if (end == value.c_str() || *end != L'\0') return false;
        *out = static_cast<int>(parsed);
        return true;
    };
    auto setLineHeightValue = [&](const std::wstring& value) -> bool {
        wchar_t* end = nullptr;
        double units = wcstod(value.c_str(), &end);
        if (end == value.c_str() || *end != L'\0') return false;
        if (units < 0.0) return false;
        units = std::clamp(units, 0.0, kMaxLineHeightUnits);
        style->hasLineHeight = true;
        style->lineHeightPermille = kLineHeightBasePermille +
                                    static_cast<int>(std::lround(units * static_cast<double>(kLineHeightUnitPermille)));
        return true;
    };
    auto setLineHeightRelative = [&](const std::wstring& value) -> bool {
        wchar_t* end = nullptr;
        double deltaUnits = wcstod(value.c_str(), &end);
        if (end == value.c_str() || *end != L'\0') return false;
        double baseUnits = style->hasLineHeight
            ? static_cast<double>(std::max(1000, style->lineHeightPermille) - kLineHeightBasePermille) / kLineHeightUnitPermille
            : 0.0;
        double units = std::clamp(baseUnits + deltaUnits, 0.0, kMaxLineHeightUnits);
        style->hasLineHeight = true;
        style->lineHeightPermille = kLineHeightBasePermille +
                                    static_cast<int>(std::lround(units * static_cast<double>(kLineHeightUnitPermille)));
        return true;
    };
    auto setFontSizeValue = [&](std::wstring value) -> bool {
        value = ToLowerAscii(value);
        if (EndsWithAsciiNoCase(value, L"px")) {
            value = value.substr(0, value.size() - 2);
        }
        wchar_t* end = nullptr;
        double px = wcstod(value.c_str(), &end);
        if (end == value.c_str() || *end != L'\0') return false;
        if (!(px > 0.0)) return false;
        style->hasFontSize = true;
        style->fontSizePx = std::clamp(static_cast<int>(std::lround(px)), kMinFontSizePx, kMaxFontSizePx);
        return true;
    };
    auto setFontSizeRelative = [&](std::wstring value) -> bool {
        value = ToLowerAscii(TrimWhitespaceCopy(value));
        if (EndsWithAsciiNoCase(value, L"px")) {
            value = value.substr(0, value.size() - 2);
        }
        wchar_t* end = nullptr;
        double px = wcstod(value.c_str(), &end);
        if (end == value.c_str() || *end != L'\0') return false;
        const int basePx = style->hasFontSize ? style->fontSizePx : baseFontHeightPx;
        style->hasFontSize = true;
        style->fontSizePx = std::clamp(basePx + static_cast<int>(std::lround(px)), kMinFontSizePx, kMaxFontSizePx);
        return true;
    };

    const std::wstring value = trimValue();
    switch (source.kind) {
    case note::StyleKind::Underline:
        style->underline = true;
        break;
    case note::StyleKind::TextColor: {
        ColorSpec spec{};
        if (ParseColorSpec(value, spec)) {
            style->text = spec;
        }
        break;
    }
    case note::StyleKind::BackgroundColor: {
        ColorSpec spec{};
        if (ParseColorSpec(value, spec)) {
            style->back = spec;
        }
        break;
    }
    case note::StyleKind::FontFamily: {
        std::wstring face = ResolveFontFaceName(value);
        if (!face.empty()) {
            style->hasFontFace = true;
            style->fontFace = std::move(face);
        }
        break;
    }
    case note::StyleKind::FontSize:
        if (!value.empty() && (value[0] == L'+' || value[0] == L'-')) {
            setFontSizeRelative(value);
        } else {
            setFontSizeValue(value);
        }
        break;
    case note::StyleKind::LineHeight:
        if (!value.empty() && (value[0] == L'+' || value[0] == L'-')) {
            setLineHeightRelative(value);
        } else {
            setLineHeightValue(value);
        }
        break;
    case note::StyleKind::Indent: {
        int indent = 0;
        if (parseLongValue(value, &indent)) {
            style->indent = indent;
        }
        break;
    }
    case note::StyleKind::Anchor: {
        HorizontalAnchor anchor = HorizontalAnchor::None;
        int offsetChars = 0;
        if (ParseHorizontalAnchorSpec(value, &anchor, &offsetChars)) {
            style->anchor = anchor;
            style->anchorOffsetChars = offsetChars;
        }
        break;
    }
    case note::StyleKind::LinkId: {
        style->linkId = value;
        break;
    }
    case note::StyleKind::LinkAccent:
        style->linkAccent = true;
        break;
    case note::StyleKind::LinkUnderline:
        style->linkUnderline = true;
        break;
    case note::StyleKind::Bold:
        style->bold = true;
        break;
    case note::StyleKind::Italic:
        style->italic = true;
        break;
    case note::StyleKind::Strike:
        style->strike = true;
        break;
    default:
        break;
    }
}

} // namespace note_view
