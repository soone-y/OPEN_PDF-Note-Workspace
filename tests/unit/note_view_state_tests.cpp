#include "note_view/note_edit_boundary.h"
#include "note_view/note_view_state.h"
#include "note_view/note_view_undo_state.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>

static void Require(bool condition, const char* detail) {
    if (condition) return;
    std::cerr << detail << '\n';
    std::exit(1);
}

static void CheckUndoViewIsolation(HWND editor, HWND other, note::ViewIdentity identity) {
    note_view::NoteUndoState undo;
    note::NoteTextPieceSequence text;
    Require(text.Reset(L"draft") == note::NoteTextPieceSequenceMutationResult::Applied,
            "immutable text fixture");
    auto& active = undo.Current();
    const auto snapshot = text.TakeSnapshot();
    active.snapshot = snapshot;
    active.snapshotReady = true;
    active.windowTextLength = 5;
    active.windowTextLengthReady = true;
    active.expectedEdit.hEdit = editor;
    active.expectedEdit.active = true;
    active.applyingUndoRedo = true;
    undo.Park(editor, identity);
    active = {};
    Require(undo.Restore(editor, identity) && active.snapshotReady &&
                text.MatchesSnapshot(active.snapshot) &&
                active.windowTextLengthReady && active.windowTextLength == 5,
            "parked editor no longer shares its exact immutable snapshot");
    Require(active.expectedEdit.active && active.expectedEdit.hEdit == editor && !active.applyingUndoRedo,
            "parked editor lost its own ticket or retained a transient replay guard");
    undo.DiscardExpectedEdit(other);
    Require(active.expectedEdit.active, "discarding another editor's ticket affected the active editor");
    auto rebound = identity;
    ++rebound.binding_revision;
    Require(!undo.Restore(editor, rebound) && active.expectedEdit.active,
            "new binding restored old history or changed the current ticket");
    auto recycled = identity;
    ++recycled.view_id.value;
    Require(!undo.Restore(editor, recycled), "reused HWND restored an unrelated editor's history");
    undo.Park(other, recycled);
    Require(undo.Restore(other, recycled) && !active.expectedEdit.active,
            "parked state copied a different editor's pending input");
    undo.Forget(editor);
    Require(!undo.Restore(editor, identity), "destroyed editor retained parked history");
}

static void CheckEditBoundary(HWND editor, HWND other, note::ViewIdentity identity) {
    const note_view::NoteEditBoundaryTarget target{editor, identity, L"draft.md"};
    auto rebound = identity;
    ++rebound.binding_revision;
    Require(target.Matches(editor, identity, L"draft.md"), "unchanged edit target rejected");
    Require(!target.Matches(other, identity, L"draft.md"), "edit accepted another editor");
    Require(!target.Matches(editor, rebound, L"draft.md"), "edit accepted a later binding");
    Require(!target.Matches(editor, identity, L"moved.md"), "edit accepted a renamed destination");
    Require(!target.Matches(editor, {}, L"draft.md"), "edit accepted a withdrawn binding");

    using note_view::ClassifyEditPublication;
    using note_view::EditPublication;
    Require(ClassifyEditPublication(false, false, false, false) == EditPublication::None,
            "unchanged editor requested staging");
    Require(ClassifyEditPublication(true, false, false, true) == EditPublication::Stage,
            "already-dirty synchronized editor advanced revision again");
    Require(ClassifyEditPublication(false, true, false, true) == EditPublication::ReviseAndStage &&
                ClassifyEditPublication(true, false, false, false) == EditPublication::ReviseAndStage,
            "first dirty transition or model reconciliation did not publish a revision");
    Require(ClassifyEditPublication(true, true, true, false) == EditPublication::None,
            "suppressed edit published");
}

int main() {
    note::NoteIdentityRegistry registry;
    note_view::NoteViewStateStore states(registry);
    const auto firstNote = registry.ResolvePath(L"first.md").note_id;
    const auto secondNote = registry.ResolvePath(L"second.md").note_id;
    // Only map keys. This test creates no real windows.
    const auto editor = reinterpret_cast<HWND>(1);
    const auto parked = reinterpret_cast<HWND>(2);

    Require(!states.Find(editor) && !states.IdentityForWindow(editor).valid(), "lookup created a view");
    auto first = states.Ensure(editor, firstNote);
    Require(first.state.identity.valid() && !first.resetContext, "initial binding");
    states.Activate(first.state.identity.view_id);
    first.state.rawFirstVisibleLine = 13;
    first.state.sourceSnapshot.note_id = firstNote;
    first.state.sourceSnapshot.content_revision = 7;
    states.Remember(editor, first.state);
    auto same = states.Ensure(editor, firstNote);
    Require(note::SameViewBinding(first.state.identity, same.state.identity) && !same.resetContext,
            "same note changed the binding");
    Require(same.state.rawFirstVisibleLine == 13 && same.state.sourceSnapshot.content_revision == 7,
            "same note discarded presentation");

    const auto parkedState = states.Ensure(parked, secondNote);
    const auto windows = states.WindowNotes();
    Require(windows.size() == 2 &&
                std::find(windows.begin(), windows.end(), std::make_pair(parked, secondNote)) != windows.end(),
            "parked view omitted from enumeration");
    states.Forget(parked);
    Require(states.IsActive(first.state.identity.view_id) &&
                !registry.FindView(parkedState.state.identity.view_id),
            "forgetting a parked view changed the active view or left a registry entry");

    const auto next = states.Ensure(editor, secondNote);
    Require(next.resetContext && next.state.identity.note_id == secondNote &&
                next.state.identity.view_id == first.state.identity.view_id,
            "changing notes replaced the view identity");
    Require(!next.state.sourceSnapshot.valid() && next.state.rawFirstVisibleLine == 0,
            "new binding retained old presentation");
    const auto back = states.Ensure(editor, firstNote);
    Require(back.state.identity.binding_revision > first.state.identity.binding_revision,
            "returning to a note reused an old binding revision");
    states.Remember(editor, first.state);
    Require(states.Find(editor)->rawFirstVisibleLine == 0 &&
                !states.Find(editor)->sourceSnapshot.valid(),
            "stale capture overwrote a later binding of the same note");

    states.Forget(editor);
    states.Remember(editor, back.state);
    Require(!states.Find(editor) && !states.IsActive(first.state.identity.view_id) &&
                !registry.FindView(first.state.identity.view_id),
            "destroyed view was recreated or not removed");
    const auto reused = states.Ensure(editor, firstNote);
    states.Remember(editor, first.state);
    Require(reused.state.identity.view_id != first.state.identity.view_id &&
                states.Find(editor)->rawFirstVisibleLine == 0,
            "a recycled HWND accepted presentation from the old view");
    CheckUndoViewIsolation(editor, parked, reused.state.identity);
    CheckEditBoundary(editor, parked, reused.state.identity);
    std::cout << "PASS note view presentation, undo transport and edit boundary: 29 checks\n";
}
