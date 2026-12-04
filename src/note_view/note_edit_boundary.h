#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "note/note_identity.h"

#include <string>
#include <string_view>

namespace note_view {

// One editor and note binding, captured before any native message is sent.
struct NoteEditBoundaryTarget {
    HWND editor;
    note::ViewIdentity binding;
    std::wstring path;

    [[nodiscard]] bool Matches(HWND currentEditor, note::ViewIdentity currentBinding,
                               std::wstring_view currentPath) const;
};

enum class EditPublication { None, Stage, ReviseAndStage };

[[nodiscard]] EditPublication ClassifyEditPublication(bool editorModified, bool kernelOutOfSync,
                                                       bool suppressed, bool alreadyDirty);

} // namespace note_view
