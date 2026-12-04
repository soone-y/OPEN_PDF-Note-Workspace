#include "note_view/note_view_state.h"

namespace note_view {

void NoteViewState::ResetPresentation() {
    const auto binding = identity;
    *this = {};
    identity = binding;
}

NoteViewState* NoteViewStateStore::Find(HWND window) {
    auto it = states_.find(window);
    return it == states_.end() ? nullptr : &it->second;
}

NoteViewStateStore::EnsureResult NoteViewStateStore::Ensure(HWND window, note::NoteId noteId) {
    auto& state = states_[window];
    if (!state.identity.valid()) {
        state.identity = registry_.CreateView(noteId);
        return {state, false};
    }
    if (state.identity.note_id == noteId) return {state, false};

    const auto rebound = registry_.RebindView(state.identity.view_id, noteId);
    state.ResetPresentation();
    if (rebound) state.identity = *rebound;
    return {state, true};
}

note::ViewIdentity NoteViewStateStore::IdentityForWindow(HWND window) const {
    const auto it = states_.find(window);
    if (it == states_.end()) return {};
    return registry_.FindView(it->second.identity.view_id).value_or(note::ViewIdentity{});
}

bool NoteViewStateStore::IsActive(note::ViewId viewId) const {
    return viewId.valid() && viewId == active_;
}

std::vector<std::pair<HWND, note::NoteId>> NoteViewStateStore::WindowNotes() const {
    std::vector<std::pair<HWND, note::NoteId>> result;
    result.reserve(states_.size());
    for (const auto& [window, state] : states_) {
        result.emplace_back(window, state.identity.note_id);
    }
    return result;
}

void NoteViewStateStore::Activate(note::ViewId viewId) {
    active_ = viewId;
}

void NoteViewStateStore::Forget(HWND window) {
    const auto it = states_.find(window);
    if (it == states_.end()) return;
    const auto viewId = it->second.identity.view_id;
    if (viewId == active_) active_ = {};
    registry_.ForgetView(viewId);
    states_.erase(it);
}

void NoteViewStateStore::Remember(HWND window, const NoteViewState& state) {
    auto* current = Find(window);
    if (current && note::SameViewBinding(current->identity, state.identity)) *current = state;
}

} // namespace note_view
