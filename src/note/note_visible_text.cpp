#include "note/note_visible_text.h"

#include "note/note_markdown_escape.h"

#include <algorithm>
#include <optional>

namespace note {
namespace {

bool IsLiteralEscapeLeadAt(std::wstring_view text, size_t pos) {
    return text.size() - pos >= 3 && text[pos] == L'!' && text[pos + 1] == L'/';
}

size_t SourceUnitLength(std::wstring_view raw, size_t pos, bool decodeMarkdownBackslashEscapes) {
    if (IsLiteralEscapeLeadAt(raw, pos)) return 3;
    if (decodeMarkdownBackslashEscapes && IsMarkdownBackslashEscapeAt(raw, pos)) return 2;
    return 1;
}

std::optional<size_t> InlineLinkLabelLength(std::wstring_view raw) {
    if (raw.size() < 4 || raw.front() != L'[' || raw.back() != L')') return std::nullopt;
    const size_t closeBracket = raw.find(L']');
    if (closeBracket == std::wstring_view::npos || closeBracket + 1 >= raw.size() ||
        raw[closeBracket + 1] != L'(') return std::nullopt;
    return closeBracket - 1;
}

} // namespace

std::wstring DecodeLiteralEscapes(std::wstring_view raw) {
    std::wstring out;
    out.reserve(raw.size());
    for (size_t pos = 0; pos < raw.size();) {
        const size_t length = SourceUnitLength(raw, pos, false);
        out.push_back(raw[pos + length - 1]);
        pos += length;
    }
    return out;
}

size_t VisibleCharsBeforeRawOffset(std::wstring_view raw, size_t rawOffset,
                                   bool decodeMarkdownBackslashEscapes) {
    rawOffset = std::min(rawOffset, raw.size());
    if (const auto labelLength = InlineLinkLabelLength(raw)) {
        return rawOffset <= 1 ? 0 : std::min(rawOffset - 1, *labelLength);
    }

    size_t visible = 0;
    for (size_t pos = 0; pos < rawOffset;) {
        const size_t length = SourceUnitLength(raw, pos, decodeMarkdownBackslashEscapes);
        if (length > rawOffset - pos) break;
        pos += length;
        ++visible;
    }
    return visible;
}

size_t RawOffsetForVisibleCharCount(std::wstring_view raw, size_t visibleCount,
                                    bool decodeMarkdownBackslashEscapes) {
    if (visibleCount == 0) return 0;
    if (const auto labelLength = InlineLinkLabelLength(raw)) {
        return 1 + std::min(visibleCount, *labelLength);
    }

    size_t pos = 0;
    while (pos < raw.size() && visibleCount > 0) {
        pos += SourceUnitLength(raw, pos, decodeMarkdownBackslashEscapes);
        --visibleCount;
    }
    return pos;
}

} // namespace note
