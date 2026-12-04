#include "note_view/note_edit_boundary.h"

namespace note_view {

bool NoteEditBoundaryTarget::Matches(HWND currentEditor, note::ViewIdentity currentBinding,
                                     std::wstring_view currentPath) const {
    return editor == currentEditor && path == currentPath &&
           (note::SameViewBinding(binding, currentBinding) ||
            (!binding.valid() && !currentBinding.valid()));
}

EditPublication ClassifyEditPublication(bool editorModified, bool kernelOutOfSync,
                                        bool suppressed, bool alreadyDirty) {
    if (suppressed || (!editorModified && !kernelOutOfSync)) return EditPublication::None;
    return !alreadyDirty || kernelOutOfSync ? EditPublication::ReviseAndStage : EditPublication::Stage;
}

} // namespace note_view
