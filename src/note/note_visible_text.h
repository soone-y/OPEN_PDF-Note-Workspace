#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace note {

[[nodiscard]] std::wstring DecodeLiteralEscapes(std::wstring_view raw);

// Offsets and counts are UTF-16 code units in the Windows note view. An
// offset inside an escape is before its displayed unit. For a rendered
// inline link, positions after the label count only the label.
[[nodiscard]] size_t VisibleCharsBeforeRawOffset(std::wstring_view raw, size_t rawOffset,
                                                bool decodeMarkdownBackslashEscapes);
[[nodiscard]] size_t RawOffsetForVisibleCharCount(std::wstring_view raw, size_t visibleCount,
                                                 bool decodeMarkdownBackslashEscapes);

} // namespace note
