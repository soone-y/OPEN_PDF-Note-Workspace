#include "note/note_render_final_publication_passes.h"

namespace note {

NoteRenderFinalPublicationResult RunNoteRenderFinalPublicationPasses(
    bool& inProgress, bool& pending, NoteRenderFinalPublicationWork& work) {
    NoteRenderFinalPublicationResult result;
    if (inProgress) {
        pending = true;
        result.outcome = NoteRenderFinalPublicationOutcome::Reentered;
        return result;
    }

    for (int pass = 0; pass < kNoteRenderFinalMaxPublicationPasses; ++pass) {
        bool replayRequested = false;
        {
            pending = false;
            inProgress = true;
            struct ScopedFinalPublicationReset {
                bool& inProgress;
                ~ScopedFinalPublicationReset() { inProgress = false; }
            } publicationReset{inProgress};
            result.published = work.RunPass(pass == 0);
            replayRequested = pending;
        }
        if (!replayRequested) {
            result.outcome = NoteRenderFinalPublicationOutcome::Settled;
            return result;
        }
        work.OnReplay(pass, result.published);
    }

    pending = false;
    result.outcome = NoteRenderFinalPublicationOutcome::Exhausted;
    return result;
}

} // namespace note
