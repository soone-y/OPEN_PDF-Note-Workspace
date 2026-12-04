#pragma once

#include "core/text_encoding.h"
#include "file_output/staged_note_restore_view_state.h"
#include "note/note_identity.h"
#include "note/note_load_policy.h"

#include <optional>
#include <string>

namespace note_snapshot { struct TextStorageSnapshot; }

namespace note {

struct NoteLoadCandidate {
    text_encoding::DecodedText decoded;
    SnapshotIdentity snapshot;
    bool needsIntegration;
    std::optional<file_output::StagedNoteRestoreViewState> restoreView;
};

struct NoteLoadCandidateResult {
    std::optional<NoteLoadCandidate> candidate;
    const wchar_t* errorTextId = nullptr;
};

[[nodiscard]] NoteLoadChoice ChooseNoteLoadSourceFromStorage(
    const note_snapshot::TextStorageSnapshot& storageSnapshot, bool hasCachedEditForTarget);
[[nodiscard]] NoteLoadCandidateResult PrepareNoteLoadCandidate(
    const std::wstring& path, const note_snapshot::TextStorageSnapshot& storageSnapshot,
    bool useStage);

} // namespace note
