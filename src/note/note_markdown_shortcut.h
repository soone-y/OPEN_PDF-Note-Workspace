#pragma once

#include "note/note_model.h"

#include <optional>

namespace note {

struct MarkdownInlineEdit {
    TextEdit edit;
    Span selection; // Relative to edit.inserted_text.
};

// Proposals use the caller's UTF-16 coordinates. The editor applies them.
[[nodiscard]] std::optional<MarkdownInlineEdit> BuildMarkdownBoldToggle(
    const NoteTextModel& model, Span selection);

// The selection must be ordered. Marker matching uses its text-clamped range.
[[nodiscard]] MarkdownInlineEdit BuildMarkdownInlineToggle(
    const std::wstring& text, Span selection,
    const std::wstring& prefix, const std::wstring& suffix);

} // namespace note
