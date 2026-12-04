#pragma once

#include <string>

// Record formats for "what was open last": the restart record and the
// per-session history. Both are pure string conversions; file I/O, record-path
// conversion, caches and the decision of what to open stay with main.
//
// Restart state is independent of per-session file history. An empty path
// means that display was closed, never "choose a file from history".
namespace startup_last_open {
struct Target {
    std::wstring lecturePath;
    std::wstring sessionPath;
    std::wstring pdfPath;
    std::wstring notePath;
};

// Field escaping shared by both records: backslash, tab, CR and LF are
// escaped. Unescape keeps an unknown escape and a trailing backslash as
// written.
[[nodiscard]] std::wstring Escape(const std::wstring& value);
[[nodiscard]] std::wstring Unescape(const std::wstring& value);

// Restart record: "v2" and four fields, ending in LF. Closing both files also
// clears the directory restore target.
[[nodiscard]] std::wstring Serialize(Target target);

// Accepts exactly the "v2" form without its line terminator. Rejects legacy or
// malformed records and embedded CR, LF or NUL. On failure *out is unchanged.
[[nodiscard]] bool Parse(const std::wstring& line, Target* out);

// Per-session history line: session key, PDF and note, ending in LF. The
// values are record paths; converting them from and to workspace paths is the
// caller's job.
struct SessionEntry {
    std::wstring key;
    std::wstring pdfPath;
    std::wstring notePath;
};

[[nodiscard]] std::wstring SerializeSessionEntry(const SessionEntry& entry);

// Accepts three or more tab-separated fields; extra fields are ignored, as the
// history file has always allowed. Fails on fewer fields or an empty key. On
// failure *out is unchanged.
[[nodiscard]] bool ParseSessionEntry(const std::wstring& line, SessionEntry* out);
} // namespace startup_last_open
