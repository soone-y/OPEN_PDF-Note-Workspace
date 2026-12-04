#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "note/note_history.h"
#include "note/note_identity.h"

#include <unordered_map>

namespace note_view {

struct NoteUndoEntry {
    note::TextEdit edit;
    std::wstring deletedText;
    // These are canonical history coordinates.  Never compare them to an
    // EM_GETSEL result directly.
    note::NoteTextSelection beforeSelection{};
    note::NoteTextSelection afterSelection{};
    // These are RichEdit transport coordinates used only to prove that the
    // native operation accepted the reserved ticket.
    DWORD expectedEditorSelStart = 0;
    DWORD expectedEditorSelEnd = 0;
    DWORD editorEditStart = 0;
    DWORD editorEditEnd = 0;
    size_t expectedWindowTextLength = 0;
    bool hasExpectedWindowTextLength = false;
    bool forceHistoryBoundary = false;
};

struct ExpectedNoteTextEdit {
    HWND hEdit = nullptr;
    NoteUndoEntry entry;
    bool active = false;
};

// Shares the immutable root with the text core. A parked editor keeps
// transport metadata; canonical text and the Undo journal stay with the kernel.
struct NoteUndoEditorState {
    note::NoteTextPieceSequence::Snapshot snapshot;
    ExpectedNoteTextEdit expectedEdit;
    size_t windowTextLength = 0;
    bool snapshotReady = false;
    bool windowTextLengthReady = false;
    bool applyingUndoRedo = false;
};

class NoteUndoState {
public:
    [[nodiscard]] NoteUndoEditorState& Current() { return current_; }
    void Park(HWND window, note::ViewIdentity identity);
    [[nodiscard]] bool Restore(HWND window, note::ViewIdentity identity);
    void Forget(HWND window);
    void DiscardExpectedEdit(HWND window);

private:
    struct ParkedEditor {
        note::ViewIdentity identity;
        NoteUndoEditorState state;
    };

    NoteUndoEditorState current_;
    std::unordered_map<HWND, ParkedEditor> parked_;
};

} // namespace note_view
