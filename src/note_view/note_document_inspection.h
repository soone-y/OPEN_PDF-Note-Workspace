#pragma once

#include "note/note_model.h"

#include <cstddef>
#include <string>

namespace note_view {

struct DocumentInspectionSelection {
    size_t caret = 0;
    size_t start = 0;
    size_t end = 0;
};

[[nodiscard]] const note::MathSpan* FindMathSpanForSelection(const note::NoteDocument& document,
                                                            size_t start, size_t end,
                                                            bool hasSelection);
[[nodiscard]] std::wstring BuildBottomAssistDocumentDetails(
    const note::NoteDocument* document, const note::NoteTextModel& textModel,
    size_t headingCount, DocumentInspectionSelection selection,
    bool plainTextRoute, bool englishUi);

} // namespace note_view
