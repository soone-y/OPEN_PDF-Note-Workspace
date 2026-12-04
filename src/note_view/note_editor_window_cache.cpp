#include "note_view/note_editor_window_cache.h"

#include "note/note_file_policy.h"
#include "note_view/note_view_state.h"

#include <algorithm>
#include <vector>

namespace note_view {

HWND NoteEditorWindowCache::Find(const std::wstring& notePath) {
    const std::wstring key = note::NoteNavigationPathKey(notePath);
    if (key.empty()) return nullptr;
    auto it = windows_.find(key);
    if (it == windows_.end()) return nullptr;
    const Entry cached = it->second;
    if (!IsWindow(cached.hEdit)) {
        Forget(cached.hEdit);
        windows_.erase(it);
        return nullptr;
    }
    const auto noteIdentity = identities_.FindPath(key);
    const note::ViewIdentity viewIdentity = views_.IdentityForWindow(cached.hEdit);
    if (!noteIdentity.has_value() || cached.noteId != noteIdentity->note_id ||
        !viewIdentity.valid() || viewIdentity.note_id != cached.noteId) {
        windows_.erase(it);
        return nullptr;
    }
    return cached.hEdit;
}

void NoteEditorWindowCache::Remember(const std::wstring& notePath, HWND hEdit) {
    const std::wstring key = note::NoteNavigationPathKey(notePath);
    if (key.empty() || !hEdit || !IsWindow(hEdit)) return;
    const note::ViewIdentity viewIdentity = views_.IdentityForWindow(hEdit);
    if (!viewIdentity.valid()) return;
    for (auto it = windows_.begin(); it != windows_.end(); ) {
        if (it->first != key && it->second.hEdit == hEdit) {
            it = windows_.erase(it);
        } else {
            ++it;
        }
    }
    windows_[key] = Entry{hEdit, viewIdentity.note_id};
}

void ParkNoteEditorWindow(HWND hEdit) {
    if (!hEdit || !IsWindow(hEdit)) return;
    HWND focused = GetFocus();
    if (focused == hEdit || IsChild(hEdit, focused)) {
        HWND owner = GetParent(hEdit);
        if (owner && IsWindow(owner)) SetFocus(owner);
    }
    EnableWindow(hEdit, FALSE);
    ShowWindow(hEdit, SW_HIDE);
    SetWindowPos(hEdit, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_HIDEWINDOW);
}

void NoteEditorWindowCache::ParkInactive(const HWND& activeEditor) {
    for (auto it = windows_.begin(); it != windows_.end(); ) {
        HWND hEdit = it->second.hEdit;
        if (!hEdit || !IsWindow(hEdit)) {
            Forget(hEdit);
            it = windows_.erase(it);
            continue;
        }
        if (hEdit != activeEditor) {
            ParkNoteEditorWindow(hEdit);
        }
        ++it;
    }
}

void NoteEditorWindowCache::DestroyInactive(HWND activeEditor) {
    std::vector<HWND> toDestroy;
    toDestroy.reserve(windows_.size());
    for (const auto& entry : windows_) {
        HWND hEdit = entry.second.hEdit;
        if (!hEdit || !IsWindow(hEdit) || hEdit == activeEditor) continue;
        if (std::find(toDestroy.begin(), toDestroy.end(), hEdit) == toDestroy.end()) {
            toDestroy.push_back(hEdit);
        }
    }
    windows_.clear();
    for (HWND hEdit : toDestroy) {
        Forget(hEdit);
        DestroyWindow(hEdit);
    }
}

void NoteEditorWindowCache::Forget(HWND window) {
    views_.Forget(window);
    forgetUndoHistory_(window);
}

} // namespace note_view
