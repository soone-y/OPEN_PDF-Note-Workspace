#include "note/note_markdown_indent.h"

#include "note/note_auto_bullet.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace note {

size_t CountMarkdownOutdentChars(const std::wstring& text, size_t lineStart, size_t lineEnd) {
    if (lineStart >= lineEnd) return 0;
    if (IsMarkdownListLine(text, lineStart, lineEnd)) {
        if (text[lineStart] == L'\t') return 1;
        size_t leadingSpaces = 0;
        while (lineStart + leadingSpaces < lineEnd && text[lineStart + leadingSpaces] == L' ') {
            ++leadingSpaces;
        }
        // Shift+Tab removes the same single level that list Tab adds.
        return std::min<size_t>(2, leadingSpaces);
    }
    if (text[lineStart] == L'\t') return 1;
    size_t removed = 0;
    while (lineStart + removed < lineEnd && removed < 4 && text[lineStart + removed] == L' ') {
        ++removed;
    }
    return removed;
}

std::optional<MarkdownBlockEdit> BuildMarkdownBlockIndentEdit(
    const std::wstring& text, size_t selectionStart, size_t selectionEnd,
    MarkdownIndentDirection direction) {
    if (selectionStart > selectionEnd) std::swap(selectionStart, selectionEnd);
    const size_t safeStart = std::min(selectionStart, text.size());
    size_t safeEnd = std::min(selectionEnd, text.size());
    if (safeEnd > safeStart && (text[safeEnd - 1] == L'\r' || text[safeEnd - 1] == L'\n')) --safeEnd;
    const size_t blockStart = FindNoteLineStart(text, safeStart);
    const size_t blockEnd = FindNoteLineEnd(text, safeEnd);
    if (blockStart > blockEnd) return std::nullopt;

    const bool indent = direction == MarkdownIndentDirection::Indent;
    MarkdownBlockEdit edit{blockStart, blockEnd, {}};
    edit.replacement.reserve(blockEnd - blockStart + (indent ? 8 : 0));
    for (size_t lineStart = blockStart; lineStart <= blockEnd;) {
        const size_t lineEnd = std::min(FindNoteLineEnd(text, lineStart), blockEnd);
        size_t contentStart = lineStart;
        if (indent) {
            // List items move one semantic level. Other lines use four spaces.
            edit.replacement += IsMarkdownListLine(text, lineStart, lineEnd) ? L"  " : L"    ";
        } else {
            contentStart += CountMarkdownOutdentChars(text, lineStart, lineEnd);
        }
        edit.replacement.append(text, contentStart, lineEnd - contentStart);
        if (lineEnd >= blockEnd) break;
        edit.replacement.push_back(text[lineEnd]);
        lineStart = lineEnd + 1;
    }
    return edit;
}

std::optional<MarkdownListTabEdit> BuildMarkdownListTabEdit(const std::wstring& text, size_t caret) {
    caret = std::min(caret, text.size());
    const size_t lineStart = FindNoteLineStart(text, caret);
    const size_t lineEnd = FindNoteLineEnd(text, caret);
    size_t marker = lineStart;
    while (marker < lineEnd && IsNoteBulletIndentChar(text[marker])) ++marker;
    if (marker >= lineEnd) return std::nullopt;

    size_t afterMarker = marker;
    bool incompleteMarker = false;
    if (IsMarkdownBulletMarker(text[marker])) {
        afterMarker = marker + 1;
        incompleteMarker = afterMarker == lineEnd && caret == afterMarker;
    } else if (IsMarkdownOrderedListDigit(text[marker])) {
        while (afterMarker < lineEnd && IsMarkdownOrderedListDigit(text[afterMarker])) ++afterMarker;
        if (afterMarker < lineEnd && (text[afterMarker] == L'.' || text[afterMarker] == L')')) {
            ++afterMarker;
            incompleteMarker = afterMarker == lineEnd && caret == afterMarker;
        }
    }
    if (incompleteMarker) return MarkdownListTabEdit{{caret, caret, L" "}, 1, true};
    if (!IsMarkdownListLine(text, lineStart, lineEnd)) return std::nullopt;

    // Four leading spaces can instead become a code block in CommonMark.
    constexpr std::wstring_view kNestedListIndent = L"  ";
    std::wstring replacement(kNestedListIndent);
    replacement.append(text, lineStart, lineEnd - lineStart);
    const size_t caretInReplacement = caret - lineStart + kNestedListIndent.size();
    return MarkdownListTabEdit{{lineStart, lineEnd, std::move(replacement)}, caretInReplacement, false};
}

} // namespace note
