#include "note/note_load_policy.h"

namespace note {

NoteLoadChoice ChooseNoteLoadSource(const NoteLoadFacts& facts) noexcept {
    if (!facts.stageResolved) return facts.diskReadable ? NoteLoadChoice::Disk : NoteLoadChoice::Unavailable;
    if (facts.diskReadable && facts.stageMatchesDisk) return NoteLoadChoice::DiscardRedundantStage;
    if (!facts.diskReadable || facts.cachedEditor || facts.stageCreatedInProcess) return NoteLoadChoice::Stage;
    return NoteLoadChoice::AskAboutStage;
}

bool IsStaleNoteLoad(bool targetsCurrentPath, bool reloadingMovedNote, bool usingStage,
                     std::uint64_t loadedRevision, std::uint64_t currentRevision) noexcept {
    return targetsCurrentPath && (!reloadingMovedNote || usingStage) && loadedRevision < currentRevision;
}

} // namespace note
