#pragma once

#include "note_view/note_render_line_store.h"
#include "note_view/note_render_style.h"

namespace note_view {

struct MarkdownFenceState {
    bool insideFence = false;
    wchar_t activeFenceMarker = 0;
    std::wstring activeFenceLanguage;
    bool insideCustomContainer = false;
    int activeCustomContainerFenceCount = 0;
    std::wstring activeCustomContainerKind;
};

using MathFormulaAvailable = bool (*)(const std::wstring&);

struct LegacyRenderLineContext {
    const note::NoteDocument& document;
    const RenderLineStore& lines;
    LegacyMarkupStyleSettings markupStyle;
    int baseFontHeightPx;
    bool texMathOnly;
    bool mathRenderActive;
    MathFormulaAvailable canRenderMathFormula;
};

[[nodiscard]] LineCache BuildLegacyRenderCacheLine(const std::wstring& text,
                                                   const std::wstring& rawLine,
                                                   NoteRenderLineInfo lineInfo,
                                                   const LegacyRenderLineContext& context,
                                                   MarkdownFenceState* fenceState);
[[nodiscard]] bool CanRenderTeXMathSpan(const note::MathSpan& mathSpan,
                                       bool mathRenderActive,
                                       MathFormulaAvailable available);
[[nodiscard]] bool LineCacheEquals(const LineCache& first, const LineCache& second);
[[nodiscard]] bool SegmentDecodesMarkdownBackslashEscapes(const LineCache& cache, const Segment& segment);
void SeedMarkdownFenceStateFromPreviousLine(const RenderLineStore& caches, size_t startLine,
                                            MarkdownFenceState* outState);

} // namespace note_view
