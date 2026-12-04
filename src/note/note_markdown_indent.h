#pragma once

#include <cstddef>
#include <optional>
#include <string>

namespace note {

enum class MarkdownIndentDirection { Indent, Outdent };

// Offsets are in the same indexed text supplied by the editor.
struct MarkdownBlockEdit {
    size_t start;
    size_t end;
    std::wstring replacement;
};

struct MarkdownListTabEdit {
    MarkdownBlockEdit text;
    size_t caretInReplacement;
    bool completesMarker;
};

[[nodiscard]] std::optional<MarkdownBlockEdit> BuildMarkdownBlockIndentEdit(
    const std::wstring& text, size_t selectionStart, size_t selectionEnd,
    MarkdownIndentDirection direction);
[[nodiscard]] std::optional<MarkdownListTabEdit> BuildMarkdownListTabEdit(
    const std::wstring& text, size_t caret);

// Requires lineStart <= lineEnd <= text.size().
[[nodiscard]] size_t CountMarkdownOutdentChars(
    const std::wstring& text, size_t lineStart, size_t lineEnd);

} // namespace note
