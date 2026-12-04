#include "note_view/note_view_undo_state.h"

#include <utility>

namespace note_view {

void NoteUndoState::Park(HWND window, note::ViewIdentity identity) {
    if (!window || !identity.valid()) return;
    auto state = current_;
    if (state.expectedEdit.hEdit != window) state.expectedEdit = {};
    state.applyingUndoRedo = false;
    parked_.insert_or_assign(window, ParkedEditor{identity, std::move(state)});
}

bool NoteUndoState::Restore(HWND window, note::ViewIdentity identity) {
    const auto entry = parked_.find(window);
    if (entry == parked_.end() || !note::SameViewBinding(entry->second.identity, identity)) return false;
    auto restored = entry->second.state;
    current_ = std::move(restored);
    return true;
}

void NoteUndoState::Forget(HWND window) {
    parked_.erase(window);
    DiscardExpectedEdit(window);
}

void NoteUndoState::DiscardExpectedEdit(HWND window) {
    if (current_.expectedEdit.active && current_.expectedEdit.hEdit == window) {
        current_.expectedEdit = {};
    }
}

} // namespace note_view
