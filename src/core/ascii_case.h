#pragma once

#include <cwchar>
#include <string>

namespace ascii_case {

inline std::wstring ToLowerAscii(const std::wstring& s) {
    std::wstring out = s;
    for (auto& ch : out) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return out;
}

inline wchar_t ToLowerAsciiChar(wchar_t ch) {
    if (ch >= L'A' && ch <= L'Z') return static_cast<wchar_t>(ch - L'A' + L'a');
    return ch;
}

inline bool StartsWithAsciiNoCase(const std::wstring& s, const wchar_t* prefix) {
    size_t len = wcslen(prefix);
    if (s.size() < len) return false;
    for (size_t i = 0; i < len; ++i) {
        if (ToLowerAsciiChar(s[i]) != ToLowerAsciiChar(prefix[i])) return false;
    }
    return true;
}

inline bool EndsWithAsciiNoCase(const std::wstring& s, const wchar_t* suffix) {
    size_t len = wcslen(suffix);
    if (s.size() < len) return false;
    size_t start = s.size() - len;
    for (size_t i = 0; i < len; ++i) {
        if (ToLowerAsciiChar(s[start + i]) != ToLowerAsciiChar(suffix[i])) return false;
    }
    return true;
}

} // namespace ascii_case
