#pragma once

#include "note/note_render_final_gdi_measurement_provider.h"
#include "note/note_render_final_presentation_interaction.h"
#include "note/note_render_final_presentation_snapshot.h"
#include "note/note_render_final_transaction.h"
#include "note/note_source_line_map.h"
#include "note/note_text_core.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

// Caret placement follows what the user sees: words wrap whole, a click right
// of a wrapped row keeps the caret on that row, a vertical move into a row
// that turns raw re-resolves its column on the raw row, a syntax-only row is
// reported for re-resolution, and Home/End can address one visual row.
namespace note_caret_navigation_test {

using Frame = std::shared_ptr<const note::NoteRenderFinalPresentationSnapshot>;
using Result = note::NoteRenderFinalPresentationInteractionResult;

struct Fixture {
    note::NoteTextCore core;
    note::NoteRenderFinalCompleteBuildInput input;
    std::shared_ptr<const note::NoteRenderFinalPublication> publication;
    note::NoteRenderFinalGdiMeasurementProvider* provider = nullptr;

    bool Build(HDC, note::NoteRenderFinalGdiMeasurementProvider& gdi, const std::wstring& text,
               uint32_t width, bool wrap) {
        provider = &gdi;
        core.Reset(note::NoteId{1040}, note::NoteMetadata{L"caret.md", L"caret"}, text, 470, 3);
        input.content_kind = note::NoteContentKind::Markdown;
        input.layout_key = {width, 96, 96, 7, 4, 8, wrap};
        input.owner_input.render_active = true;
        input.owner_input.editor_text_core_current = true;
        input.owner_input.visible_lines = {{0}, {core.logical_line_count()}};
        return note::NoteRenderFinalTransaction::BuildComplete(core, input, gdi, &publication) ==
            note::NoteRenderFinalCompleteBuildResult::Built;
    }
    // The caret row (and any atomic block around it) is raw, as in the editor.
    bool FrameWithCaretOn(size_t row, Frame* out) const {
        auto owner = input.owner_input;
        owner.requested_editor_lines = {{{row}, {row + 1}}};
        owner.caret_line = row;
        return note::NoteRenderFinalPresentationSnapshot::Build(core, publication, owner, *provider, out) ==
            note::NoteRenderFinalPresentationSnapshotBuildResult::Built;
    }
    size_t LineStart(size_t row) const {
        const auto line = note::NoteSourceLineMap::LineAt(core.source_line_map(), {row});
        return line ? line->start.value : 0;
    }
};

// Fragments of one logical line in the given frame, ordered by source.
inline bool LineFragments(const Frame& frame, size_t row,
                          std::vector<note::NoteRenderRunPlacementFragment>* out) {
    out->clear();
    note::NoteRenderLinePlacement placement;
    if (frame->SurfaceAt({row}) == note::NoteRenderFinalSurfaceKind::RawPaint) {
        note::NoteRenderFinalRawLineSurface raw;
        if (!frame->ResolveRawLine({row}, &raw)) return false;
        placement = raw.placement;
    } else if (!frame->structural_publication()->placement()->ResolveLine({row}, &placement)) {
        return false;
    }
    for (const auto& run : placement.runs) {
        for (const auto& fragment : run.fragments) out->push_back(fragment);
    }
    return !out->empty();
}

// Offsets where a new visual row starts within logical line `row`.
inline std::vector<size_t> WrapStarts(const Frame& frame, size_t row) {
    std::vector<note::NoteRenderRunPlacementFragment> fragments;
    std::vector<size_t> starts;
    if (!LineFragments(frame, row, &fragments)) return starts;
    for (size_t i = 1; i < fragments.size(); ++i) {
        if (fragments[i].top_offset_px > fragments[i - 1].top_offset_px) {
            starts.push_back(fragments[i].source_span.start.value);
        }
    }
    return starts;
}

inline void Check(bool& ok, bool condition, const char* label) {
    if (!condition) std::cerr << "caret navigation: " << label << '\n';
    ok = ok && condition;
}

inline bool Run(HDC dc) {
    bool ok = true;
    note::NoteRenderFinalGdiMeasurementProvider gdi(dc);
    const std::wstring wrapped = L"alpha beta gamma delta epsilon zeta eta theta iota kappa\nshort";

    // 1. Latin words wrap whole on structured and raw rows; text without
    //    spaces and a word wider than the row still wrap.
    {
        Fixture f;
        Check(ok, f.Build(dc, gdi, wrapped, 160, true), "wrap fixture builds");
        for (const size_t caretRow : {size_t{0}, size_t{1}}) {
            Frame frame;
            Check(ok, f.FrameWithCaretOn(caretRow, &frame), "wrap frame builds");
            if (!frame) continue;
            const auto starts = WrapStarts(frame, 0);
            Check(ok, starts.size() >= 2, "long line wraps into several rows");
            for (const size_t start : starts) {
                Check(ok, start > 0 && wrapped[start - 1] == L' ', "a visual row starts at a word");
            }
        }
        for (const wchar_t* text : {L"日本語の文章を折り返して表示するための十分に長い一行です。さらに続きます。",
                                    L"abcdefghijklmnopqrstuvwxyzabcdefghijklmnop"}) {
            Fixture g;
            Frame frame;
            Check(ok, g.Build(dc, gdi, text, 160, true) && g.FrameWithCaretOn(0, &frame) &&
                          !WrapStarts(frame, 0).empty(),
                  "text without a space still wraps between characters");
        }
    }

    // 2. A click right of a wrapped row keeps the caret on that row.
    {
        Fixture f;
        Frame frame;
        if (f.Build(dc, gdi, wrapped, 160, true) && f.FrameWithCaretOn(1, &frame)) {
            std::vector<note::NoteRenderRunPlacementFragment> fragments;
            Check(ok, LineFragments(frame, 0, &fragments), "wrapped row fragments");
            const auto layout = note::NoteRenderLineLayoutMap::LineAt(frame->line_layouts(), {0});
            const auto first = fragments.empty() ? note::NoteRenderRunPlacementFragment{} : fragments.front();
            note::NoteRenderFinalHit hit;
            const uint64_t y = layout ? layout->top_px + first.top_offset_px + first.height_px / 2 : 0;
            Check(ok, layout && note::HitTestNoteRenderFinalPresentation(*frame, 158, y, &hit) == Result::Resolved &&
                          hit.caret_affinity == note::NoteRenderFinalCaretAffinity::BeforeVisualWrap,
                  "hit right of a wrapped row is before the wrap");
            note::NoteRenderFinalCaretGeometry before, after;
            Check(ok, note::ResolveNoteRenderFinalPresentationCaret(*frame, hit.source_offset,
                          note::NoteRenderFinalCaretAffinity::BeforeVisualWrap, &before) == Result::Resolved &&
                          note::ResolveNoteRenderFinalPresentationCaret(*frame, hit.source_offset,
                          note::NoteRenderFinalCaretAffinity::AfterVisualWrap, &after) == Result::Resolved &&
                          layout && before.top_px == layout->top_px + first.top_offset_px &&
                          after.top_px > before.top_px && before.x_px > after.x_px,
                  "before-wrap caret is drawn at the end of the clicked row");
            Check(ok, note::HitTestNoteRenderFinalPresentation(*frame, 30, y, &hit) == Result::Resolved &&
                          hit.caret_affinity == note::NoteRenderFinalCaretAffinity::AfterVisualWrap &&
                          !hit.syntax_only_row,
                  "hit inside a row keeps the ordinary affinity");
        }
    }

    // 3. Home/End address one visual row of a wrapped raw line.
    {
        Fixture f;
        Frame frame;
        if (f.Build(dc, gdi, wrapped, 160, true) && f.FrameWithCaretOn(0, &frame)) {
            const auto starts = WrapStarts(frame, 0);
            if (starts.size() >= 2) {
                note::NoteRenderFinalVisualRow row;
                Check(ok, note::ResolveNoteRenderFinalPresentationVisualRow(*frame, {starts[0] + 2},
                              note::NoteRenderFinalCaretAffinity::AfterVisualWrap, &row) == Result::Resolved &&
                              row.start.value == starts[0] && row.end.value == starts[1] &&
                              !row.first_row && !row.last_row,
                      "visual row inside a wrapped line");
                Check(ok, note::ResolveNoteRenderFinalPresentationVisualRow(*frame, {starts[0]},
                              note::NoteRenderFinalCaretAffinity::BeforeVisualWrap, &row) == Result::Resolved &&
                              row.first_row && row.start.value == 0 && row.end.value == starts[0],
                      "a before-wrap caret belongs to the earlier row");
                Check(ok, note::ResolveNoteRenderFinalPresentationVisualRow(*frame, {starts[0]},
                              note::NoteRenderFinalCaretAffinity::AfterVisualWrap, &row) == Result::Resolved &&
                              !row.first_row && row.start.value == starts[0],
                      "an after-wrap caret belongs to the following row");
            }
        }
    }

    // 4. Vertical entry into a structured row is re-resolved on the raw row.
    {
        struct Entry { const wchar_t* text; size_t targetRow; size_t column; size_t minimum; size_t maximum; };
        const Entry entries[] = {
            // Column 0 of the next row lands before the revealed "# ".
            {L"prefix text\n# Heading text\ntail tail tail", 1, 0, 12, 12},
            {L"prefix text\n- item one two\ntail tail tail", 1, 0, 12, 12},
            // A fence row has no structured text; column 5 reaches its end.
            {L"prefix\n```\ncode line here\n```\ntail tail tail", 3, 5, 27, 29},
        };
        for (const auto& entry : entries) {
            Fixture f;
            Frame frame, raw;
            if (!f.Build(dc, gdi, entry.text, 640, false)) { Check(ok, false, "entry fixture builds"); continue; }
            const size_t tail = f.core.logical_line_count() - 1;
            const size_t origin = f.LineStart(tail) + entry.column;
            note::NoteRenderFinalCaretGeometry caret;
            note::NoteRenderFinalVerticalMoveResult moved;
            const bool movedOk = f.FrameWithCaretOn(tail, &frame) &&
                note::ResolveNoteRenderFinalPresentationCaret(*frame, {origin}, &caret) == Result::Resolved &&
                note::MoveNoteRenderFinalPresentationVerticalWithResult(*frame, {origin}, caret.x_px,
                    note::NoteRenderFinalVerticalMove::Up, 1, &moved) == Result::Resolved;
            Check(ok, movedOk && moved.entered_structured_row && !moved.block_math_end &&
                          moved.line_index.value == entry.targetRow,
                  "vertical move reports entering a structured row");
            note::Utf16CodeUnitOffset refined;
            note::NoteRenderFinalCaretAffinity affinity;
            Check(ok, movedOk && f.FrameWithCaretOn(entry.targetRow, &raw) &&
                          raw->SurfaceAt({entry.targetRow}) == note::NoteRenderFinalSurfaceKind::RawPaint &&
                          note::ResolveNoteRenderFinalPresentationRowEntry(*raw, {entry.targetRow}, true,
                              caret.x_px, &refined, &affinity) == Result::Resolved &&
                          refined.value >= entry.minimum && refined.value <= entry.maximum,
                  "raw row entry keeps the visual column");
        }
        Fixture math;
        Frame frame;
        note::NoteRenderFinalVerticalMoveResult moved;
        Check(ok, math.Build(dc, gdi, L"prefix\n$$x^2+y$$\ntail tail tail", 640, false) &&
                      math.FrameWithCaretOn(2, &frame) &&
                      note::MoveNoteRenderFinalPresentationVerticalWithResult(*frame, {math.LineStart(2)}, 8,
                          note::NoteRenderFinalVerticalMove::Up, 1, &moved) == Result::Resolved &&
                      moved.block_math_end && moved.offset.value == 16,
              "display math keeps its after-block entry");
    }

    // 5. A fence row is reported as syntax-only; a code row is not.
    {
        Fixture f;
        Frame frame;
        if (f.Build(dc, gdi, L"prefix\n```\ncode line here\n```\ntail tail tail", 640, false) &&
            f.FrameWithCaretOn(4, &frame)) {
            const auto fence = note::NoteRenderLineLayoutMap::LineAt(frame->line_layouts(), {1});
            const auto code = note::NoteRenderLineLayoutMap::LineAt(frame->line_layouts(), {2});
            note::NoteRenderFinalHit hit;
            Check(ok, fence && note::HitTestNoteRenderFinalPresentation(*frame, 30,
                          (fence->top_px + fence->bottom_px) / 2, &hit) == Result::Resolved &&
                          hit.syntax_only_row,
                  "fence row is syntax-only");
            Check(ok, code && note::HitTestNoteRenderFinalPresentation(*frame, 30,
                          (code->top_px + code->bottom_px) / 2, &hit) == Result::Resolved &&
                          !hit.syntax_only_row,
                  "code row is not syntax-only");
        }
    }
    return ok;
}

} // namespace note_caret_navigation_test
