#include "note/note_link_markup.h"

#include "core/ascii_case.h"
#include "core/trim_whitespace.h"
#include "workspace/navigation_paths.h"

#include <algorithm>
#include <cwctype>
#include <utility>

namespace note {
namespace {

static bool IsLiteralEscapedMarkupCharAt(const std::wstring& text, size_t pos) {
    return pos >= 2 && text[pos - 2] == L'!' && text[pos - 1] == L'/';
}

static bool IsMarkupTagIdentifier(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t ch : s) {
        if (!(iswalnum(ch) || ch == L'_' || ch == L'-')) return false;
    }
    return true;
}

static bool IsRecognizedMarkupTagKey(const std::wstring& keyLower) {
    // Distinguish legacy markup from literal angle-bracketed text.
    // Headings accept any numeric level like "h1", "h2", "h3", ...
    if (keyLower.size() >= 2 && keyLower[0] == L'h') {
        bool allDigits = true;
        for (size_t i = 1; i < keyLower.size(); ++i) {
            wchar_t ch = keyLower[i];
            if (ch < L'0' || ch > L'9') { allDigits = false; break; }
        }
        if (allDigits) return true;
    }
    if (keyLower == L"c") return true;
    if (keyLower.size() >= 2 && keyLower[0] == L'c') {
        bool allDigits = true;
        for (size_t i = 1; i < keyLower.size(); ++i) {
            wchar_t ch = keyLower[i];
            if (ch < L'0' || ch > L'9') { allDigits = false; break; }
        }
        if (allDigits) return true;
    }
    return keyLower == L"b" ||
           keyLower == L"i" ||
           keyLower == L"u" ||
           keyLower == L"x" ||
           keyLower == L"d" ||
           keyLower == L"m" ||
           keyLower == L"s" ||
           keyLower == L"fs" ||
           keyLower == L"size" ||
           keyLower == L"char" ||
           keyLower == L"back" ||
           keyLower == L"l" ||
           keyLower == L"link" ||
           keyLower == L"la" ||
           keyLower == L"linkaccent" ||
           keyLower == L"lu" ||
           keyLower == L"linkunderline" ||
           keyLower == L"font" ||
           keyLower == L"f" ||
           keyLower == L"math";
}

struct TagAttribute {
    std::wstring key;
    size_t valueStart = 0;
    size_t valueEnd = 0;
    bool hasValue = false;
};

std::optional<TagAttribute> ReadTagAttribute(const std::wstring& content, size_t& cursor) {
    while (cursor < content.size()) {
        while (cursor < content.size() && (iswspace(content[cursor]) || content[cursor] == L',')) ++cursor;
        if (cursor == content.size()) break;
        const size_t keyStart = cursor;
        while (cursor < content.size() && !iswspace(content[cursor]) &&
               content[cursor] != L'=' && content[cursor] != L',') {
            ++cursor;
        }
        if (cursor == keyStart) {
            ++cursor;
            continue;
        }

        TagAttribute attr{content.substr(keyStart, cursor - keyStart)};
        while (cursor < content.size() && iswspace(content[cursor])) ++cursor;
        if (cursor == content.size() || content[cursor] != L'=') return attr;
        ++cursor;
        while (cursor < content.size() && iswspace(content[cursor])) ++cursor;

        attr.hasValue = true;
        if (cursor < content.size() && (content[cursor] == L'"' || content[cursor] == L'\'')) {
            const wchar_t quote = content[cursor++];
            attr.valueStart = cursor;
            while (cursor < content.size() && content[cursor] != quote) ++cursor;
            attr.valueEnd = cursor;
            if (cursor < content.size()) ++cursor;
        } else {
            attr.valueStart = cursor;
            while (cursor < content.size() && !iswspace(content[cursor]) && content[cursor] != L',') ++cursor;
            attr.valueEnd = cursor;
        }
        return attr;
    }
    return std::nullopt;
}

bool IsMathTagName(const std::wstring& content) {
    const std::wstring lower = ToLowerAscii(content);
    if (lower.rfind(L"math", 0) != 0) return false;
    if (lower.size() == 4) return true;
    return iswspace(lower[4]) || lower[4] == L',';
}

static bool IsLikelyMarkupTagTokenContent(const std::wstring& rawContent, bool* outClosing = nullptr) {
    if (outClosing) *outClosing = false;

    std::wstring content = TrimWhitespace(rawContent);
    if (content.empty()) return false;
    if (content.find(L'<') != std::wstring::npos || content.find(L'>') != std::wstring::npos) return false;
    if (content.find(L'\r') != std::wstring::npos || content.find(L'\n') != std::wstring::npos) return false;

    if (content[0] == L'/') {
        if (outClosing) *outClosing = true;
        std::wstring rest = TrimWhitespace(content.substr(1));
        if (rest.empty()) return true; // </>
        if (rest.find(L'=') != std::wstring::npos || rest.find(L',') != std::wstring::npos) return false;
        return IsMarkupTagIdentifier(rest);
    }

    if (IsMathTagName(content)) return true;
    size_t cursor = 0;
    while (const auto attr = ReadTagAttribute(content, cursor)) {
        if (IsRecognizedMarkupTagKey(ToLowerAscii(attr->key))) return true;
    }
    return false;
}

static bool IsHighSurrogateW(wchar_t ch) {
    return (ch >= 0xD800 && ch <= 0xDBFF);
}

static bool IsLowSurrogateW(wchar_t ch) {
    return (ch >= 0xDC00 && ch <= 0xDFFF);
}

static bool IsSafeLinkIdForMarkupAttr(const std::wstring& linkId) {
    if (linkId.empty()) return false;
    for (wchar_t ch : linkId) {
        if (iswspace(ch)) return false;
        if (ch == L',' || ch == L'<' || ch == L'>' || ch == L'\"' || ch == L'\'' || ch == L'=') return false;
    }
    return true;
}

} // namespace

std::optional<MarkupTagTokenHit> FindMarkupTagTokenAtPos(const std::wstring& text, size_t pos) {
    if (text.empty()) return std::nullopt;
    pos = std::min(pos, text.size());

    // NOTE: pos is an insertion index (like EM_GETSEL), so it can point directly at '<'.
    // Use rfind that includes pos so nested tags on the same line don't hide the token at pos.
    const size_t scan = std::min(pos, text.size() - 1);
    size_t open = text.rfind(L'<', scan);
    while (open != std::wstring::npos && IsLiteralEscapedMarkupCharAt(text, open)) {
        if (open == 0) return std::nullopt;
        open = text.rfind(L'<', open - 1);
    }
    if (open == std::wstring::npos) return std::nullopt;

    size_t close = text.find(L'>', open + 1);
    if (close == std::wstring::npos) return std::nullopt;

    if (pos < open || pos > close) return std::nullopt;

    const std::wstring tokenContent = text.substr(open + 1, close - open - 1);
    bool closing = false;
    if (!IsLikelyMarkupTagTokenContent(tokenContent, &closing)) {
        return std::nullopt;
    }

    return MarkupTagTokenHit{open, close, closing};
}

bool IsInsertPosInsideMarkupTagToken(const std::wstring& text, size_t pos) {
    if (auto token = FindMarkupTagTokenAtPos(text, pos)) {
        // pos == token->open means insertion is before '<' (safe). Inside means splitting "<...>" content.
        return pos > token->open;
    }
    return false;
}

size_t NormalizeInsertPosForEditControlText(const std::wstring& text, size_t pos) {
    pos = std::min(pos, text.size());
    // Keep CRLF together.
    if (pos > 0 && pos < text.size() && text[pos - 1] == L'\r' && text[pos] == L'\n') {
        pos -= 1;
    }
    // Avoid splitting surrogate pairs (defensive: edit controls should not place caret here, but we normalize anyway).
    if (pos > 0 && pos < text.size() && IsHighSurrogateW(text[pos - 1]) && IsLowSurrogateW(text[pos])) {
        pos = std::min(text.size(), pos + 1);
    }
    return pos;
}

size_t NormalizeInsertPosOutsideMarkupTagToken(const std::wstring& text, size_t pos) {
    if (auto token = FindMarkupTagTokenAtPos(text, pos)) {
        // NOTE:
        // - For opening tags, prefer inserting *after* the tag token so the insertion stays within its scope.
        // - For closing tags, prefer inserting *before* the tag token so we don't unexpectedly jump outside.
        if (token->closing) {
            return std::min(text.size(), token->open);
        }
        return std::min(text.size(), token->close + 1);
    }
    return std::min(pos, text.size());
}

bool IsLinkTokenBoundaryForInsert(wchar_t ch) {
    return iswspace(ch) || ch == L',' || ch == L';' || ch == L'(' || ch == L')' ||
           ch == L'[' || ch == L']' || ch == L'<' || ch == L'>';
}

bool UpsertLinkAttributeInsideMarkupTag(const std::wstring& tokenContent,
                                               const std::wstring& linkId,
                                               std::wstring* outContent) {
    if (!outContent) return false;
    if (!IsSafeLinkIdForMarkupAttr(linkId)) return false;
    size_t nonSpace = 0;
    while (nonSpace < tokenContent.size() && iswspace(tokenContent[nonSpace])) ++nonSpace;
    if (nonSpace < tokenContent.size() && tokenContent[nonSpace] == L'/') return false;

    size_t cursor = 0;
    while (const auto attr = ReadTagAttribute(tokenContent, cursor)) {
        if (!attr->hasValue) continue;
        const auto key = ascii_case::ToLowerAscii(attr->key);
        if (key == L"l" || key == L"link") {
            std::wstring updated = tokenContent;
            updated.replace(attr->valueStart, attr->valueEnd - attr->valueStart, linkId);
            *outContent = std::move(updated);
            return true;
        }
    }

    size_t end = tokenContent.size();
    while (end > 0 && iswspace(tokenContent[end - 1])) --end;
    std::wstring trailing = tokenContent.substr(end);
    std::wstring updated = tokenContent.substr(0, end);
    if (updated.empty()) {
        updated = L"l=" + linkId;
    } else if (updated.back() == L',') {
        updated += L" l=" + linkId;
    } else {
        updated += L", l=" + linkId;
    }
    updated += trailing;
    *outContent = std::move(updated);
    return true;
}

bool IsMathOpeningTagTokenContent(const std::wstring& rawContent) {
    return IsMathTagName(TrimWhitespace(rawContent));
}

} // namespace note
