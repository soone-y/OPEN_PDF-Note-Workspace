#pragma once

#include <cstddef>
#include <string>

inline std::wstring QuoteWindowsCommandLineArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    std::size_t slashCount = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++slashCount;
            continue;
        }
        if (ch == L'"') {
            out.append(slashCount * 2 + 1, L'\\');
            out.push_back(ch);
            slashCount = 0;
            continue;
        }
        out.append(slashCount, L'\\');
        slashCount = 0;
        out.push_back(ch);
    }
    out.append(slashCount * 2, L'\\');
    out.push_back(L'"');
    return out;
}
