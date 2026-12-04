#include "note_view/note_visible_word_motion.h"

#include <cwctype>

namespace note_view {
namespace {

std::size_t FindVisibleUnitIndexAfterCaret(const std::vector<NoteVisibleUnit>& units,
                                           std::size_t caretRaw) {
    std::size_t index = 0;
    while (index < units.size() && units[index].afterRaw <= caretRaw) ++index;
    return index;
}

std::optional<std::size_t> MoveForward(const std::vector<NoteVisibleUnit>& units,
                                       std::size_t caretRaw, std::size_t finalRaw) {
    std::size_t index = FindVisibleUnitIndexAfterCaret(units, caretRaw);
    if (index == units.size()) {
        if (caretRaw < finalRaw) return finalRaw;
        return std::nullopt;
    }
    while (index < units.size() && !units[index].separator) ++index;
    while (index < units.size() && units[index].separator) ++index;
    return index < units.size() ? units[index].beforeRaw : finalRaw;
}

std::optional<std::size_t> MoveBackward(const std::vector<NoteVisibleUnit>& units,
                                        std::size_t caretRaw) {
    std::size_t index = units.size();
    while (index > 0 && units[index - 1].afterRaw > caretRaw) --index;
    while (index > 0 && units[index - 1].separator) --index;
    if (index == 0) return std::nullopt;
    --index;
    while (index > 0 && !units[index - 1].separator) --index;
    return units[index].beforeRaw;
}

std::optional<std::size_t> MoveToEnd(const std::vector<NoteVisibleUnit>& units,
                                     std::size_t caretRaw, std::size_t finalRaw) {
    std::size_t index = FindVisibleUnitIndexAfterCaret(units, caretRaw);
    while (index < units.size() && units[index].separator) ++index;
    if (index == units.size()) {
        if (caretRaw < finalRaw) return finalRaw;
        return std::nullopt;
    }
    while (index + 1 < units.size() && !units[index + 1].separator) ++index;
    return units[index].afterRaw;
}

} // namespace

bool IsVisibleWordSeparator(wchar_t ch) {
    if (std::iswspace(ch)) return true;
    switch (ch) {
    case L',':
    case L'.':
    case L':':
    case L';':
    case L'!':
    case L'?':
    case L'/':
    case L'\\':
    case L'|':
    case L'-':
    case L'+':
    case L'=':
    case L'*':
    case L'&':
    case L'^':
    case L'%':
    case L'$':
    case L'#':
    case L'@':
    case L'~':
    case L'`':
    case L'"':
    case L'\'':
    case L'(':
    case L')':
    case L'[':
    case L']':
    case L'{':
    case L'}':
    case L'<':
    case L'>':
    case L'、':
    case L'。':
    case L'，':
    case L'．':
    case L'：':
    case L'；':
    case L'！':
    case L'？':
    case L'（':
    case L'）':
    case L'［':
    case L'］':
    case L'｛':
    case L'｝':
    case L'「':
    case L'」':
    case L'『':
    case L'』':
    case L'【':
    case L'】':
    case L'〈':
    case L'〉':
    case L'《':
    case L'》':
    case L'・':
    case L'…':
    case L'ー':
    case L'は':
    case L'が':
    case L'を':
    case L'に':
    case L'へ':
    case L'と':
    case L'で':
    case L'の':
    case L'や':
    case L'も':
    case L'か':
    case L'ね':
    case L'よ':
    case L'わ':
    case L'ぞ':
    case L'さ':
    case L'な':
        return true;
    default:
        return false;
    }
}

std::optional<std::size_t> ResolveVisibleWordMotion(
    const std::vector<NoteVisibleUnit>& units, std::size_t caretRaw,
    std::size_t finalRaw, VisibleWordMotion motion) {
    std::optional<std::size_t> next;
    switch (motion) {
    case VisibleWordMotion::Forward: next = MoveForward(units, caretRaw, finalRaw); break;
    case VisibleWordMotion::Backward: next = MoveBackward(units, caretRaw); break;
    case VisibleWordMotion::End: next = MoveToEnd(units, caretRaw, finalRaw); break;
    }
    if (next && *next == caretRaw) return std::nullopt;
    return next;
}

} // namespace note_view
