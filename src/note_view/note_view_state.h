#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "note/note_identity.h"

#include <unordered_map>
#include <utility>
#include <vector>

namespace note_view {

struct NoteViewState {
    note::ViewIdentity identity{};
    note::SnapshotIdentity sourceSnapshot{};
    int renderScrollX = 0;
    DWORD normalCaret = 0;
    bool normalVisualMode = false;
    size_t normalVisualAnchor = 0;
    int normalPreferredX = -1;
    int rawFirstVisibleLine = 0;

    void ResetPresentation();
};

// UI-thread-owned view records. The identity registry remains the source of
// truth for NoteId and ViewId allocation and path aliases.
class NoteViewStateStore {
public:
    explicit NoteViewStateStore(note::NoteIdentityRegistry& registry) : registry_(registry) {}
    NoteViewStateStore(const NoteViewStateStore&) = delete;
    NoteViewStateStore& operator=(const NoteViewStateStore&) = delete;

    struct EnsureResult {
        NoteViewState state;
        bool resetContext;
    };

    // Borrow only while no call can dispatch window messages or forget the view.
    [[nodiscard]] NoteViewState* Find(HWND window);
    [[nodiscard]] EnsureResult Ensure(HWND window, note::NoteId noteId);
    [[nodiscard]] note::ViewIdentity IdentityForWindow(HWND window) const;
    [[nodiscard]] bool IsActive(note::ViewId viewId) const;
    [[nodiscard]] std::vector<std::pair<HWND, note::NoteId>> WindowNotes() const;
    void Activate(note::ViewId viewId);
    void Forget(HWND window);

    // Publish a captured copy only while it still belongs to the same binding.
    void Remember(HWND window, const NoteViewState& state);

private:
    note::NoteIdentityRegistry& registry_;
    note::ViewId active_{};
    std::unordered_map<HWND, NoteViewState> states_;
};

} // namespace note_view
