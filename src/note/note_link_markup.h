#pragma once

#include <cstddef>
#include <optional>
#include <string>

namespace note {

struct MarkupTagTokenHit {
    size_t open = 0;
    size_t close = 0;
    bool closing = false;
};

[[nodiscard]] std::optional<MarkupTagTokenHit> FindMarkupTagTokenAtPos(const std::wstring& text, size_t pos);
[[nodiscard]] bool IsInsertPosInsideMarkupTagToken(const std::wstring& text, size_t pos);
[[nodiscard]] size_t NormalizeInsertPosForEditControlText(const std::wstring& text, size_t pos);
[[nodiscard]] size_t NormalizeInsertPosOutsideMarkupTagToken(const std::wstring& text, size_t pos);
[[nodiscard]] bool IsLinkTokenBoundaryForInsert(wchar_t ch);
[[nodiscard]] bool UpsertLinkAttributeInsideMarkupTag(const std::wstring& tokenContent,
                                                      const std::wstring& linkId,
                                                      std::wstring* outContent);
[[nodiscard]] bool IsMathOpeningTagTokenContent(const std::wstring& rawContent);

} // namespace note
