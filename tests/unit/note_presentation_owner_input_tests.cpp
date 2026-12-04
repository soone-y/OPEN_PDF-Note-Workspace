#include "note/note_presentation_owner_input.h"

#include <cstdio>
#include <string>

namespace {
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

bool Requested(const note::NotePresentationOwnerInput& input, size_t first, size_t lastExclusive) {
    return input.requested_editor_lines.size() == 1 &&
           input.requested_editor_lines[0].first.value == first &&
           input.requested_editor_lines[0].last_exclusive.value == lastExclusive;
}
} // namespace

int main() {
    using namespace note;
    // Lines: 0 "one" [0,3]  1 "two" [4,7]  2 "three" [8,13]
    NoteTextCore core;
    core.Reset({3}, {}, L"one\ntwo\nthree", 1, 1);
    Check(core.valid() && core.logical_line_count() == 3, "fixture has three lines");

    NotePresentationEditorFacts focused;
    focused.focused = true;
    NotePresentationOwnerInput out;

    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{5}, {5}}, {5}, focused, &out) &&
          out.render_active && out.editor_text_core_current && !out.ime_preedit &&
          out.visible_lines.first.value == 0 && out.visible_lines.last_exclusive.value == 3 &&
          out.caret_line == 1 && Requested(out, 1, 2), "focused caret requests its own line raw");
    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{1}, {8}}, {8}, focused, &out) &&
          Requested(out, 0, 2) && out.caret_line == 2, "selection end is exclusive; caret line is separate");
    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{1}, {9}}, {1}, focused, &out) &&
          Requested(out, 0, 3) && out.caret_line == 0, "selection reaching into the last line requests it");

    NotePresentationEditorFacts unfocused;
    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{5}, {5}}, {5}, unfocused, &out) &&
          out.requested_editor_lines.empty() && out.caret_line == 1, "unfocused editor stays structured");
    for (int blocker = 0; blocker < 4; ++blocker) {
        NotePresentationEditorFacts held = focused;
        if (blocker == 0) held.opening_structured_hold = true;
        if (blocker == 1) held.link_render_grace = true;
        if (blocker == 2) held.link_insertion = true;
        if (blocker == 3) held.ctrl_render_selection = true;
        Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{5}, {5}}, {5}, held, &out) &&
              out.requested_editor_lines.empty(), "holds, link states and Ctrl selection keep structure");
    }

    NotePresentationEditorFacts vim = focused;
    vim.vim_normal = true;
    vim.vim_caret_line_raw_text_visible = true;
    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{1}, {9}}, {5}, vim, &out) &&
          Requested(out, 1, 2), "Vim Normal requests only the caret line");
    vim.vim_caret_line_raw_text_visible = false;
    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{5}, {5}}, {5}, vim, &out) &&
          out.requested_editor_lines.empty(), "Vim Normal without raw caret text stays structured");
    vim.vim_caret_line_raw_text_visible = true;
    vim.vim_visual = true;
    Check(BuildNotePresentationOwnerInput(core, false, std::nullopt, {{5}, {5}}, {5}, vim, &out) &&
          out.requested_editor_lines.empty(), "Vim Visual stays structured");

    Check(BuildNotePresentationOwnerInput(core, true, LineIndex{2}, {{0}, {0}}, {99}, unfocused, &out) &&
          out.ime_preedit && out.ime_preedit_can_reuse_committed_layout && out.caret_line == 2 &&
          Requested(out, 2, 3), "IME at EOF uses its anchor line, not the virtual caret");

    NotePresentationOwnerInput kept;
    kept.caret_line = 4242;
    Check(!BuildNotePresentationOwnerInput(core, true, std::nullopt, {{0}, {0}}, {0}, focused, &kept) &&
          kept.caret_line == 4242, "IME without an anchor line fails and leaves the output");
    Check(!BuildNotePresentationOwnerInput(core, true, LineIndex{3}, {{0}, {0}}, {0}, focused, &kept) &&
          kept.caret_line == 4242, "an IME line past the document fails");
    Check(!BuildNotePresentationOwnerInput(core, false, std::nullopt, {{0}, {0}}, {0}, focused, nullptr),
          "null output fails");
    NoteTextCore empty;
    Check(!BuildNotePresentationOwnerInput(empty, false, std::nullopt, {{0}, {0}}, {0}, focused, &kept),
          "an uninitialized text core fails");

    std::printf("%s note presentation owner input: %d checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
