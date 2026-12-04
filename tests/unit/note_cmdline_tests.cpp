#include "note/note_cmdline.h"

#include <cstdio>
#include <deque>
#include <random>
#include <string>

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

// History behavior as it was in note_view_shared.cppinc (deque + index),
// returning what the edit control would show after each key.
struct OldHistory {
    std::deque<std::wstring> h;
    int index = -1;
    void Record(const std::wstring& pat) {
        if (!pat.empty()) {
            if (h.empty() || h.front() != pat) {
                h.push_front(pat);
                if (h.size() > 10) h.pop_back();
            }
        }
    }
    // returns: 0 no change, 1 set text + caret end, 2 set empty text
    int Key(bool up, std::wstring* shown) {
        if (h.empty()) return 0;
        if (up) {
            if (index + 1 < static_cast<int>(h.size())) {
                ++index;
                *shown = h[static_cast<size_t>(index)];
                return 1;
            }
            return 0;
        }
        if (index >= 0) {
            --index;
            if (index == -1) { shown->clear(); return 2; }
            *shown = h[static_cast<size_t>(index)];
            return 1;
        }
        return 0;
    }
};
} // namespace

int main() {
    using namespace note_cmdline;

    Check(ClampBuffer(std::wstring(200, L'x')).size() == kMaxBufferLength && ClampBuffer(L"ab") == L"ab",
          "buffer keeps at most 180 code units");

    History history;
    history.Record(L"");
    history.Record(L"one");
    history.Record(L"one");
    history.Record(L"two");
    Check(history.entries().size() == 2 && history.entries().front() == L"two", "empty and repeated entries are not added");
    for (int i = 0; i < 20; ++i) history.Record(L"e" + std::to_wstring(i));
    Check(history.entries().size() == kMaxHistoryEntries && history.entries().front() == L"e19" &&
          history.entries().back() == L"e10", "history keeps the newest ten");
    Check(!history.Newer().has_value(), "Down before browsing changes nothing");
    auto up = history.Older();
    Check(up && up->text == L"e19" && up->caret_to_end && history.browse_index() == 0, "Up shows the newest entry");
    for (int i = 0; i < 9; ++i) (void)history.Older();
    Check(!history.Older().has_value() && history.browse_index() == 9, "Up stops at the oldest entry");
    for (int i = 0; i < 9; ++i) (void)history.Newer();
    auto fresh = history.Newer();
    Check(fresh && fresh->text.empty() && !fresh->caret_to_end && history.browse_index() == -1,
          "Down past the newest entry returns to an empty line");
    (void)history.Older();
    history.ResetBrowse();
    Check(history.browse_index() == -1, "reset returns to the fresh position");
    History empty;
    Check(!empty.Older() && !empty.Newer(), "no history: Up and Down change nothing");

    Check(ParseExCommand(L"w").kind == ExCommandKind::Write && ParseExCommand(L"wq").kind == ExCommandKind::WriteQuit &&
          ParseExCommand(L"q").kind == ExCommandKind::Quit && ParseExCommand(L"q!").kind == ExCommandKind::QuitForce,
          "write and quit commands");
    const ExCommand line = ParseExCommand(L"042");
    Check(line.kind == ExCommandKind::LineNumber && line.line_digits == L"042", "digits are a line number");
    Check(ParseExCommand(L"").kind == ExCommandKind::Other && ParseExCommand(L"x").kind == ExCommandKind::Other &&
          ParseExCommand(L"s/a").kind == ExCommandKind::Other && ParseExCommand(L"12a").kind == ExCommandKind::Other,
          "other text is ignored (s/ needs four characters)");
    const ExCommand sub = ParseExCommand(L"s/a/b/");
    Check(sub.kind == ExCommandKind::Substitute && sub.well_formed && sub.search == L"a" && sub.replace == L"b" &&
          !sub.replace_all, "s/a/b/ replaces once");
    const ExCommand all = ParseExCommand(L"%s/foo/bar/g");
    Check(all.well_formed && all.search == L"foo" && all.replace == L"bar" && all.replace_all, "%s///g replaces all");
    const ExCommand open = ParseExCommand(L"s/foo/bar");
    Check(open.well_formed && open.replace == L"bar" && !open.replace_all, "missing closing delimiter keeps the rest");
    const ExCommand bad = ParseExCommand(L"s/foo");
    Check(bad.kind == ExCommandKind::Substitute && !bad.well_formed, "no delimiter after the pattern does nothing");

    std::wstring text = L"aaa";
    Check(ApplySubstitution(&text, L"a", L"b", false) && text == L"baa", "replace the first occurrence");
    text = L"aaa";
    Check(ApplySubstitution(&text, L"a", L"aa", true) && text == L"aaaaaa", "replace all scans past each replacement");
    text = L"abc";
    Check(!ApplySubstitution(&text, L"x", L"y", true) && text == L"abc", "no match leaves the text");
    Check(!ApplySubstitution(&text, L"", L"y", true) && !ApplySubstitution(nullptr, L"a", L"b", true),
          "empty pattern or no text changes nothing");

    Check(FlashDeadline(1000, 1500) == 2500 && FlashDeadline(1000, 10) == 1100, "flash lasts at least 100 ms");
    Check(FlashDeadline(0xFFFFFF00u, 1500) == 0xFFFFFF00u + 1500u, "deadline wraps like GetTickCount");
    Check(FlashVisible(L"m", 2500, 2000) && !FlashVisible(L"m", 2500, 2500) && !FlashVisible(L"", 2500, 2000) &&
          !FlashVisible(L"m", 0, 2000), "flash is visible only before its deadline");
    Check(FlashVisible(L"m", 0x00000050u, 0xFFFFFFF0u), "visibility survives tick wrap-around");

    // History must make the same decisions as the old deque + index on random use.
    std::mt19937 rng(20261129);
    bool same = true;
    for (int run = 0; run < 2000 && same; ++run) {
        OldHistory old;
        History now;
        for (int op = 0; op < 60; ++op) {
            const int kind = static_cast<int>(rng() % 4);
            if (kind == 0) {
                const std::wstring entry = rng() % 5 == 0 ? std::wstring{} : L"p" + std::to_wstring(rng() % 14);
                old.Record(entry);
                now.Record(entry);
            } else if (kind == 3) {
                old.index = -1;
                now.ResetBrowse();
            } else {
                std::wstring shown;
                const int r = old.Key(kind == 1, &shown);
                const auto step = kind == 1 ? now.Older() : now.Newer();
                same = same && ((r == 0) == !step.has_value());
                if (step) same = same && step->text == shown && step->caret_to_end == (r == 1);
            }
            same = same && old.index == now.browse_index() && old.h == now.entries();
        }
    }
    Check(same, "history matches the old deque and index over 2000 random runs");

    std::printf("%s note command line: %d checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
