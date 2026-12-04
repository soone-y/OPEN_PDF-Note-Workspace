#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

// Rules of the note's Vim-style command line ("/", "?", ":"), without Win32.
// The note view keeps the edit control, focus and IME handling, the search
// call, and what each accepted command does to the editor or the app.
namespace note_cmdline {

inline constexpr size_t kMaxBufferLength = 180;
inline constexpr size_t kMaxHistoryEntries = 10;

// The command line keeps at most kMaxBufferLength UTF-16 code units.
[[nodiscard]] std::wstring ClampBuffer(std::wstring text);

// Accepted entries, newest first, plus the Up/Down browsing position.
class History {
public:
    // Records an accepted entry: empty text and a repeat of the newest entry
    // are not added; the oldest entry is dropped past kMaxHistoryEntries.
    void Record(const std::wstring& entry);
    // Back to the fresh (not browsing) position.
    void ResetBrowse() noexcept { index_ = -1; }

    struct Step {
        std::wstring text;        // what the command line shows now
        bool caret_to_end = false;
    };
    // Up: one older entry. No change at the oldest entry or with no history.
    [[nodiscard]] std::optional<Step> Older();
    // Down: one newer entry, or the empty fresh line after the newest one.
    // No change when not browsing or with no history.
    [[nodiscard]] std::optional<Step> Newer();

    [[nodiscard]] const std::deque<std::wstring>& entries() const noexcept { return entries_; }
    [[nodiscard]] int browse_index() const noexcept { return index_; }

private:
    std::deque<std::wstring> entries_;
    int index_ = -1;
};

enum class ExCommandKind {
    Write,        // w
    WriteQuit,    // wq
    Quit,         // q
    QuitForce,    // q!
    LineNumber,   // digits only; line_digits holds them (1-based, unparsed)
    Substitute,   // s/... or %s/...
    Other,        // anything else: ignored
};

struct ExCommand {
    ExCommandKind kind = ExCommandKind::Other;
    std::wstring line_digits;
    // Substitute only. well_formed is false when the pattern has no closing
    // delimiter; such a command does nothing.
    bool well_formed = false;
    std::wstring search;
    std::wstring replace;
    bool replace_all = false;  // trailing "g" after the replacement's closing delimiter
};

// cmd is the ":" command text with surrounding whitespace already trimmed.
[[nodiscard]] ExCommand ParseExCommand(const std::wstring& cmd);

// Replaces the first (or every) occurrence of search in text, scanning past
// each replacement. Returns whether anything changed. Empty search: no change.
[[nodiscard]] bool ApplySubstitution(std::wstring* text, const std::wstring& search,
                                     const std::wstring& replace, bool replaceAll);

// Flash messages are shown for at least 100 ms. Tick arithmetic wraps like
// GetTickCount.
[[nodiscard]] std::uint32_t FlashDeadline(std::uint32_t nowTick, int durationMs) noexcept;
[[nodiscard]] bool FlashVisible(const std::wstring& message, std::uint32_t deadlineTick,
                                std::uint32_t nowTick) noexcept;

} // namespace note_cmdline
