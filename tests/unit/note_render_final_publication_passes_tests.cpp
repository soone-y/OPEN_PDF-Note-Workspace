#include "note/note_render_final_publication_passes.h"

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

// Old RefreshFinalNoteRenderFrame loop (d64fb8f9..0467141c) on the same script,
// reduced to the decisions it made. Returns outcome, published, pass count.
struct OldResult { int outcome; bool published; int passes; std::vector<bool> firstFlags; bool pendingAfter; };
OldResult OldLoop(const std::vector<bool>& replays, const std::vector<bool>& publishes) {
    OldResult r{1, false, 0, {}, false};
    bool inProgress = false, pending = false;
    bool hasEdit = true;
    bool published = false;
    for (int pass = 0; pass < 3; ++pass) {
        bool replayRequested = false;
        {
            pending = false;
            inProgress = true;
            r.firstFlags.push_back(hasEdit);
            published = publishes[pass];
            if (replays[pass]) pending = true;
            replayRequested = pending;
            inProgress = false;
        }
        ++r.passes;
        if (replayRequested) { hasEdit = false; continue; }
        r.outcome = 1; r.published = published; r.pendingAfter = pending; return r;
    }
    pending = false;
    (void)inProgress;  // kept to mirror the old flag handling
    r.outcome = 2; r.published = published; r.pendingAfter = pending;
    return r;
}

struct ScriptedWork final : note::NoteRenderFinalPublicationWork {
    bool& inProgress;
    bool& pending;
    std::vector<bool> replays;    // request a nested publication during pass i
    std::vector<bool> publishes;  // pass i publishes
    std::vector<bool> firstFlags;
    std::vector<int> replayed;
    int passes = 0;
    bool throwOnPass = false;
    note::NoteRenderFinalPublicationOutcome nestedOutcome = note::NoteRenderFinalPublicationOutcome::Settled;
    ScriptedWork(bool& p, bool& q) : inProgress(p), pending(q) {}
    bool RunPass(bool firstPass) override {
        const int pass = passes++;
        firstFlags.push_back(firstPass);
        if (throwOnPass) throw std::runtime_error("pass failed");
        if (pass < static_cast<int>(replays.size()) && replays[pass]) {
            // Win32 sends WM_SIZE synchronously; the view publishes again.
            ScriptedWork nested(inProgress, pending);
            nestedOutcome = note::RunNoteRenderFinalPublicationPasses(inProgress, pending, nested).outcome;
            if (nested.passes != 0) return false;  // nested work must never run
        }
        return pass < static_cast<int>(publishes.size()) && publishes[pass];
    }
    void OnReplay(int pass, bool) override { replayed.push_back(pass); }
};
} // namespace

int main() {
    using note::NoteRenderFinalPublicationOutcome;
    using note::RunNoteRenderFinalPublicationPasses;

    {
        bool inProgress = false, pending = false;
        ScriptedWork work(inProgress, pending);
        work.publishes = {true};
        const auto r = RunNoteRenderFinalPublicationPasses(inProgress, pending, work);
        Check(r.outcome == NoteRenderFinalPublicationOutcome::Settled && r.published && work.passes == 1 &&
              work.firstFlags == std::vector<bool>{true} && !inProgress && !pending, "one stable pass settles");
    }
    {
        bool inProgress = false, pending = false;
        ScriptedWork work(inProgress, pending);
        work.replays = {true, false};
        work.publishes = {true, true};
        const auto r = RunNoteRenderFinalPublicationPasses(inProgress, pending, work);
        Check(work.nestedOutcome == NoteRenderFinalPublicationOutcome::Reentered, "nested request is reentry");
        Check(r.outcome == NoteRenderFinalPublicationOutcome::Settled && r.published && work.passes == 2 &&
              work.firstFlags == (std::vector<bool>{true, false}) && work.replayed == std::vector<int>{0},
              "reentry is coalesced into one replay without the accepted edit");
    }
    {
        bool inProgress = false, pending = false;
        ScriptedWork work(inProgress, pending);
        work.replays = {true, true, true};
        work.publishes = {true, true, true};
        const auto r = RunNoteRenderFinalPublicationPasses(inProgress, pending, work);
        Check(r.outcome == NoteRenderFinalPublicationOutcome::Exhausted && work.passes == 3 &&
              work.replayed == (std::vector<int>{0, 1, 2}) && !pending && !inProgress,
              "three replays exhaust the limit and clear the pending request");
    }
    {
        bool inProgress = true, pending = false;
        ScriptedWork work(inProgress, pending);
        const auto r = RunNoteRenderFinalPublicationPasses(inProgress, pending, work);
        Check(r.outcome == NoteRenderFinalPublicationOutcome::Reentered && pending && inProgress && work.passes == 0,
              "a running publication records the request and runs nothing");
    }
    {
        bool inProgress = false, pending = false;
        ScriptedWork work(inProgress, pending);
        work.throwOnPass = true;
        bool threw = false;
        try {
            (void)RunNoteRenderFinalPublicationPasses(inProgress, pending, work);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        Check(threw && !inProgress, "a throwing pass still clears the in-progress flag");
    }
    {
        // Same decisions as the old loop for every replay/publish script.
        int compared = 0;
        bool same = true;
        for (unsigned bits = 0; bits < 64; ++bits) {
            const std::vector<bool> replays = {bool(bits & 1), bool(bits & 2), bool(bits & 4)};
            const std::vector<bool> publishes = {bool(bits & 8), bool(bits & 16), bool(bits & 32)};
            const OldResult old = OldLoop(replays, publishes);
            bool inProgress = false, pending = false;
            ScriptedWork work(inProgress, pending);
            work.replays = replays;
            work.publishes = publishes;
            const auto r = RunNoteRenderFinalPublicationPasses(inProgress, pending, work);
            const int outcome = r.outcome == NoteRenderFinalPublicationOutcome::Exhausted ? 2 : 1;
            same = same && outcome == old.outcome && r.published == old.published && work.passes == old.passes &&
                   work.firstFlags == old.firstFlags && pending == old.pendingAfter && !inProgress;
            ++compared;
        }
        Check(same && compared == 64, "all 64 replay/publish scripts match the old loop");
    }

    std::printf("%s final publication passes: %d checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
