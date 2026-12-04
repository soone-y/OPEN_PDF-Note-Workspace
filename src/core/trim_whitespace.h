#pragma once

#include <cwctype>
#include <string>

inline std::wstring TrimWhitespace(const std::wstring& s) {
    auto isSpace = [](wchar_t c) { return std::iswspace(c) != 0; };
    size_t start = 0;
    while (start < s.size() && isSpace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && isSpace(s[end - 1])) --end;
    return s.substr(start, end - start);
}
