#pragma once

#include <windows.h>

#include "note/note_identity.h"

#include <string>
#include <unordered_map>

namespace note_view {

class NoteViewStateStore;

void ParkNoteEditorWindow(HWND window);

// Tracks reusable editor windows. The view and undo owners keep their own records.
class NoteEditorWindowCache {
public:
    NoteEditorWindowCache(const note::NoteIdentityRegistry& identities,
                          NoteViewStateStore& views,
                          void (*forgetUndoHistory)(HWND))
        : identities_(identities), views_(views), forgetUndoHistory_(forgetUndoHistory) {}
    NoteEditorWindowCache(const NoteEditorWindowCache&) = delete;
    NoteEditorWindowCache& operator=(const NoteEditorWindowCache&) = delete;

    [[nodiscard]] HWND Find(const std::wstring& notePath);
    void Remember(const std::wstring& notePath, HWND window);
    void ParkInactive(const HWND& activeEditor);
    void DestroyInactive(HWND activeEditor);

private:
    struct Entry {
        HWND hEdit = nullptr;
        note::NoteId noteId{};
    };

    void Forget(HWND window);

    const note::NoteIdentityRegistry& identities_;
    NoteViewStateStore& views_;
    void (*forgetUndoHistory_)(HWND);
    std::unordered_map<std::wstring, Entry> windows_;
};

} // namespace note_view
