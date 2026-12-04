#include "note/note_input_assist.h"

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <cwctype>

namespace note {
namespace {

std::wstring ColorHex(uint32_t rgb) {
    constexpr wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring hex(6, L'0');
    for (size_t position = hex.size(); position > 0; --position) {
        hex[position - 1] = digits[rgb & 0x0f];
        rgb >>= 4;
    }
    return hex;
}

void RemoveInputSpaces(std::wstring& text, bool includeFullwidth) {
    text.erase(std::remove_if(text.begin(), text.end(), [includeFullwidth](wchar_t character) {
        return std::iswspace(character) || (includeFullwidth && character == L'\x3000');
    }), text.end());
}

} // namespace

InputAssistFormat BuildInputAssistFormat(InputAssistFormattingInput input) {
    InputAssistFormat format;
    format.heading_level = input.heading_level;
    format.bold = input.bold;
    format.italic = input.italic;
    format.strike = input.strike;
    auto& attributes = format.attributes;
    if (input.background_rgb) attributes.push_back(L"back=" + ColorHex(*input.background_rgb));
    if (input.text_rgb) {
        const bool shortKey = input.text_color_key.size() == 1 &&
            std::towlower(input.text_color_key.front()) == L'c';
        attributes.push_back((shortKey ? L"c=" : L"char=") + ColorHex(*input.text_rgb));
    }
    if (input.underline) attributes.push_back(L"u");
    if (!input.link_id.empty()) {
        attributes.push_back(L"l=" + input.link_id);
        if (input.decorated_link) {
            attributes.push_back(L"la");
            attributes.push_back(L"lu");
        }
    }

    RemoveInputSpaces(input.indent, false);
    if (!input.indent.empty()) {
        wchar_t* end = nullptr;
        const long value = std::wcstol(input.indent.c_str(), &end, 10);
        if (end != input.indent.c_str()) attributes.push_back(L"d=" + std::to_wstring(value));
    }

    RemoveInputSpaces(input.margin, true);
    if (!input.margin.empty()) {
        wchar_t* end = nullptr;
        const double value = std::wcstod(input.margin.c_str(), &end);
        if (end != input.margin.c_str() && end && *end == L'\0' && value >= 0.0)
            attributes.push_back(L"m=" + input.margin);
    }

    RemoveInputSpaces(input.font_size, false);
    if (!input.font_size.empty()) {
        wchar_t* end = nullptr;
        const long value = std::wcstol(input.font_size.c_str(), &end, 10);
        if (end != input.font_size.c_str() && value > 0)
            attributes.push_back(L"s=" + std::to_wstring(value));
    }
    return format;
}

std::wstring BuildInputAssistSnippet(
    std::wstring_view body, const InputAssistFormat& format) {
    std::wstring opening;
    if (!format.attributes.empty()) {
        opening = L"<";
        for (const auto& attribute : format.attributes) {
            if (opening.size() > 1) opening += L", ";
            opening += attribute;
        }
        opening += L">";
    }
    std::wstring delimiter;
    if (format.strike) delimiter += L"~~";
    if (format.bold) delimiter += L"**";
    if (format.italic) delimiter += L"*";
    std::wstring closing;
    if (format.italic) closing += L"*";
    if (format.bold) closing += L"**";
    if (format.strike) closing += L"~~";

    std::wstring result;
    size_t start = 0;
    while (start < body.size()) {
        const size_t found = body.find_first_of(L"\r\n", start);
        const size_t end = found == std::wstring_view::npos ? body.size() : found;
        size_t first = start;
        size_t last = end;
        const auto space = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\x3000'; };
        while (first < last && space(body[first])) ++first;
        while (last > first && space(body[last - 1])) --last;
        if (first < last && format.heading_level > 0) {
            result.append(static_cast<size_t>(std::clamp(format.heading_level, 1, 6)), L'#');
            result += L' ';
        }
        result.append(body.substr(start, first - start));
        if (first < last) {
            result += opening + delimiter;
            result.append(body.substr(first, last - first));
            result += closing;
            if (!opening.empty()) result += L"</>";
        }
        result.append(body.substr(last, end - last));
        if (found == std::wstring_view::npos) break;
        result += body[found];
        start = found + 1;
        if (body[found] == L'\r' && start < body.size() && body[start] == L'\n') {
            result += body[start++];
        }
    }
    return result;
}

// Block snippets must remain separate from the surrounding paragraph. Read
// only the adjacent native characters in the UI; no full-note copy is needed.
std::wstring FrameInputAssistBlock(
    std::wstring text, wchar_t before, wchar_t after) {
    const auto boundary = [](wchar_t ch) { return ch == 0 || ch == L'\r' || ch == L'\n'; };
    if (!boundary(before)) text.insert(0, L"\r\n");
    if (!boundary(after) && !text.empty() && !boundary(text.back())) text += L"\r\n";
    return text;
}

} // namespace note
