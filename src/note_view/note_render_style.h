#pragma once

#include "note/note_model.h"

#include <windows.h>

#include <string>
#include <vector>

struct WorkspaceConfig;

namespace note_view {

struct StyleState;

struct LegacyMarkupStyleSettings {
    const WorkspaceConfig& config;
    COLORREF shortcutBackColor;
    COLORREF shortcutTextColor;
};

[[nodiscard]] std::vector<note::Span> CollectVisibleRawSlicesForNoteDocument(
    const std::wstring& text, note::Span span, int baseFontHeightPx,
    const LegacyMarkupStyleSettings& settings);

void ApplyNoteStyleSpanToStyle(const note::StyleSpan& source, int baseFontHeightPx, StyleState* style);

} // namespace note_view
