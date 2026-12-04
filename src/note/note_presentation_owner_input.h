#pragma once

#include "note/note_model.h"
#include "note/note_presentation_owner_plan.h"
#include "note/note_text_core.h"

#include <optional>

namespace note {

// Editor facts the Win32 note view samples for one frame. This module never
// reads HWNDs, focus or view globals; the caller decides each fact.
struct NotePresentationEditorFacts {
    // The note editor has focus (in Vim Normal mode, its owner window counts).
    bool focused = false;
    bool vim_normal = false;
    bool vim_visual = false;
    bool vim_caret_line_raw_text_visible = false;
    // Structured display is held while a note opens or a clicked link is shown.
    bool opening_structured_hold = false;
    bool link_render_grace = false;
    bool link_insertion = false;
    // Ctrl rendered selection is in progress or present.
    bool ctrl_render_selection = false;
};

// Builds the owner-plan input from the canonical selection, caret and IME
// state. Outside IME the selection's first and last lines (or the caret line
// for an empty selection) are requested raw when the focused editor owns the
// caret; in Vim Normal mode only the caret line is, and only when it shows raw
// text. During IME preedit the IME line is always requested raw, and the
// caret line comes from the IME anchor, never from the virtual caret, which can
// exceed the committed length at EOF. Returns false when a line cannot be
// resolved or the requested range leaves the document; *out is then unchanged.
[[nodiscard]] bool BuildNotePresentationOwnerInput(const NoteTextCore& textCore,
                                                   bool isImePreedit,
                                                   const std::optional<LineIndex>& imeLine,
                                                   Span selection,
                                                   Utf16CodeUnitOffset caret,
                                                   const NotePresentationEditorFacts& facts,
                                                   NotePresentationOwnerInput* out) noexcept;

} // namespace note
