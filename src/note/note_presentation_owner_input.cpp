#include "note/note_presentation_owner_input.h"

#include "note/note_source_line_map.h"

#include <algorithm>
#include <utility>

namespace note {
namespace {

std::optional<LineIndex> LineAtOffset(const NoteTextCore& textCore, Utf16CodeUnitOffset offset) noexcept {
    const auto line = NoteSourceLineMap::FindByOffset(textCore.source_line_map(), offset);
    return line.has_value() ? std::optional<LineIndex>(line->line_index) : std::nullopt;
}

} // namespace

bool BuildNotePresentationOwnerInput(const NoteTextCore& textCore,
                                     bool isImePreedit,
                                     const std::optional<LineIndex>& imeLine,
                                     Span selection,
                                     Utf16CodeUnitOffset caret,
                                     const NotePresentationEditorFacts& facts,
                                     NotePresentationOwnerInput* out) noexcept {
    if (!out || !textCore.valid() || textCore.logical_line_count() == 0) return false;
    NotePresentationOwnerInput input;
    input.render_active = true;
    input.editor_text_core_current = true;
    input.ime_preedit = isImePreedit;
    input.ime_preedit_can_reuse_committed_layout = isImePreedit;
    input.visible_lines = {{0}, {textCore.logical_line_count()}};

    std::optional<LineIndex> firstLine;
    std::optional<LineIndex> lastLine;
    if (isImePreedit) {
        firstLine = imeLine;
        lastLine = imeLine;
    } else {
        firstLine = LineAtOffset(textCore, selection.start);
        const Utf16CodeUnitOffset selectionLast =
            selection.end > selection.start ? Utf16CodeUnitOffset{selection.end.value - 1} : caret;
        lastLine = LineAtOffset(textCore, selectionLast);
    }
    // IME caret coordinates include transient text and can exceed the
    // committed source length at EOF. Its canonical anchor already owns a
    // logical row; never reinterpret the virtual caret as a source offset.
    const std::optional<LineIndex> caretLine = isImePreedit ? imeLine : LineAtOffset(textCore, caret);
    if (!firstLine.has_value() || !lastLine.has_value() || !caretLine.has_value()) return false;
    input.caret_line = caretLine->value;

    bool requestRaw = false;
    if (isImePreedit) {
        requestRaw = true;
    } else if (facts.focused && !facts.opening_structured_hold && !facts.link_render_grace &&
               !facts.link_insertion && !facts.ctrl_render_selection) {
        if (facts.vim_normal) {
            requestRaw = !facts.vim_visual && facts.vim_caret_line_raw_text_visible;
            firstLine = caretLine;
            lastLine = caretLine;
        } else {
            requestRaw = true;
        }
    }
    if (requestRaw) {
        const size_t first = std::min(firstLine->value, lastLine->value);
        const size_t last = std::max(firstLine->value, lastLine->value);
        if (last >= textCore.logical_line_count()) return false;
        input.requested_editor_lines.push_back({{first}, {last + 1}});
    }
    *out = std::move(input);
    return true;
}

} // namespace note
