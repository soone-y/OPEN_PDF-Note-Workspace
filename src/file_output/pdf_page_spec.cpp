#include "file_output/pdf_page_spec.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>

namespace file_output {
namespace {

// Same rule as TrimWhitespace in app_core; kept local so page selection
// parses without the application core.
std::wstring TrimSpaces(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && std::iswspace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && std::iswspace(s[end - 1])) --end;
    return s.substr(start, end - start);
}

bool TryParseFinitePdfNumber(const std::wstring& text, double* out) {
    if (out) *out = 0.0;
    std::wstring trimmed = TrimSpaces(text);
    if (trimmed.empty()) return false;
    wchar_t* end = nullptr;
    const double value = std::wcstod(trimmed.c_str(), &end);
    if (end == trimmed.c_str()) return false;
    while (end && *end != L'\0' && std::iswspace(*end)) ++end;
    if (end && *end != L'\0') return false;
    if (!std::isfinite(value)) return false;
    if (out) *out = value;
    return true;
}

bool ExtractPdfCropRectFromPageToken(std::wstring* token,
                                            std::optional<PdfCropRectPt>* outCrop,
                                            std::wstring* err) {
    if (outCrop) outCrop->reset();
    if (!token) return false;
    const size_t open = token->find(L'[');
    if (open == std::wstring::npos) return true;
    const size_t close = token->rfind(L']');
    if (close == std::wstring::npos || close != token->size() - 1 || token->find(L'[', open + 1) != std::wstring::npos) {
        if (err) *err = L"切り出し矩形は page[left:bottom:right:top] の形式で指定してください。";
        return false;
    }
    const std::wstring cropText = token->substr(open + 1, close - open - 1);
    *token = TrimSpaces(token->substr(0, open));

    std::vector<double> values;
    size_t pos = 0;
    while (pos <= cropText.size()) {
        const size_t next = cropText.find(L':', pos);
        const std::wstring part = TrimSpaces(cropText.substr(pos, next == std::wstring::npos
                                                                    ? std::wstring::npos
                                                                    : next - pos));
        double value = 0.0;
        if (!TryParseFinitePdfNumber(part, &value)) {
            if (err) *err = L"切り出し矩形は数値の left:bottom:right:top で指定してください。";
            return false;
        }
        values.push_back(value);
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }
    if (values.size() != 4 || values[2] <= values[0] || values[3] <= values[1]) {
        if (err) *err = L"切り出し矩形は left < right かつ bottom < top にしてください。";
        return false;
    }
    if (outCrop) {
        PdfCropRectPt crop{};
        crop.left = values[0];
        crop.bottom = values[1];
        crop.right = values[2];
        crop.top = values[3];
        *outCrop = crop;
    }
    return true;
}

} // namespace

std::vector<PdfPageSpec> ParsePdfPageSpec(const std::wstring& spec, int pageCount,
                                       bool defaultAnnot, std::wstring* err) {
    if (err) err->clear();
    std::vector<PdfPageSpec> pages;
    // This parser owns only a candidate selection, never the document. Require
    // exact decimal page numbers in the source bounds before allocating ranges.
    const auto parsePage = [pageCount](const std::wstring& text, int& value) {
        value = 0;
        if (text.empty() || pageCount <= 0) return false;
        for (wchar_t digit : text) {
            if (digit < L'0' || digit > L'9') return false;
            const int number = digit - L'0';
            if (value > pageCount / 10 ||
                (value == pageCount / 10 && number > pageCount % 10)) return false;
            value = value * 10 + number;
        }
        return value > 0;
    };
    std::wstring normalized = spec;
    std::replace(normalized.begin(), normalized.end(), L'/', L',');
    size_t pos = 0;
    while (pos < normalized.size()) {
        size_t next = normalized.find(L',', pos);
        std::wstring token = TrimSpaces(normalized.substr(pos, next == std::wstring::npos
                                                                    ? std::wstring::npos
                                                                    : next - pos));
        pos = (next == std::wstring::npos) ? normalized.size() : (next + 1);
        if (token.empty()) continue;

        bool withAnnotations = defaultAnnot;
        wchar_t suffix = static_cast<wchar_t>(std::towlower(token.back()));
        if (suffix == L'a' || suffix == L'n') {
            withAnnotations = (suffix == L'a');
            token.pop_back();
            token = TrimSpaces(token);
        }
        std::optional<PdfCropRectPt> cropPt;
        if (!ExtractPdfCropRectFromPageToken(&token, &cropPt, err)) {
            return {};
        }
        if (token.empty()) {
            if (err) *err = L"ページ指定が不正です。";
            return {};
        }

        auto appendPage = [&](int pageNo) {
            if (pageNo <= 0) return false;
            PdfPageSpec pageSpec{};
            pageSpec.pageIndex = pageNo - 1;
            pageSpec.withAnnotations = withAnnotations;
            pageSpec.cropPt = cropPt;
            pages.push_back(pageSpec);
            return true;
        };

        size_t dash = token.find(L'-');
        if (dash != std::wstring::npos) {
            const std::wstring firstText = TrimSpaces(token.substr(0, dash));
            const std::wstring lastText = TrimSpaces(token.substr(dash + 1));
            if (firstText.empty() || lastText.empty()) {
                if (err) *err = L"ページ範囲の指定が不正です。";
                return {};
            }
            int first = 0;
            int last = 0;
            if (!parsePage(firstText, first) || !parsePage(lastText, last) || first > last) {
                if (err) *err = L"ページ範囲の指定が不正です。";
                return {};
            }
            for (int page = first;; ++page) {
                if (!appendPage(page)) {
                    if (err) *err = L"ページ番号が不正です。";
                    return {};
                }
                if (page == last) break;
            }
            continue;
        }

        int pageNo = 0;
        if (!parsePage(token, pageNo) || !appendPage(pageNo)) {
            if (err) *err = L"ページ番号が不正です。";
            return {};
        }
    }
    return pages;
}

} // namespace file_output
