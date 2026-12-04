#pragma once

namespace note {

// Control of the final note-frame publication passes for one note view, in one
// place: synchronous re-entry, replay after a geometry change, and the pass
// limit. The work itself (measuring, publishing, Win32 paint, caret and IME
// sync, withdrawing a frame) stays with the caller.
//
// A pass can synchronously trigger another publication request (a scrollbar
// appearing changes the client size). That nested request must not publish
// while the outer pass still owns its DC and scroll update, so it is coalesced
// and replayed from the final geometry. Scrollbar visibility settles at most
// once per axis, so three passes bound a stable control; an unstable one falls
// back to native paint rather than holding the UI thread.
inline constexpr int kNoteRenderFinalMaxPublicationPasses = 3;

enum class NoteRenderFinalPublicationOutcome {
    // A publication was already running; this request was recorded for replay.
    Reentered,
    // A pass finished without requesting a replay. See published.
    Settled,
    // Every pass requested a replay; the caller must fall back to native paint.
    Exhausted,
};

struct NoteRenderFinalPublicationResult {
    NoteRenderFinalPublicationOutcome outcome = NoteRenderFinalPublicationOutcome::Settled;
    bool published = false;  // result of the last pass that ran
};

class NoteRenderFinalPublicationWork {
public:
    // One measure-and-publish pass. The accepted edit belongs to the first pass
    // only; later passes replay from the current geometry.
    virtual bool RunPass(bool firstPass) = 0;
    // A pass asked for a replay (diagnostics only).
    virtual void OnReplay(int pass, bool published) = 0;

protected:
    ~NoteRenderFinalPublicationWork() = default;
};

// inProgress and pending are the view's own flags. They are only borrowed for
// this call, and inProgress is cleared again even if a pass throws.
[[nodiscard]] NoteRenderFinalPublicationResult RunNoteRenderFinalPublicationPasses(
    bool& inProgress, bool& pending, NoteRenderFinalPublicationWork& work);

} // namespace note
