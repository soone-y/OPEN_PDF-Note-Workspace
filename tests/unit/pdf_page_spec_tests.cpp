#include "file_output/pdf_page_spec.h"

#include <cstdio>
#include <string>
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

using file_output::ParsePdfPageSpec;
using file_output::PdfPageSpec;

bool Indices(const std::vector<PdfPageSpec>& pages, const std::vector<int>& expected) {
    if (pages.size() != expected.size()) return false;
    for (size_t i = 0; i < pages.size(); ++i) {
        if (pages[i].pageIndex != expected[i]) return false;
    }
    return true;
}

bool Fails(const std::wstring& spec, int pageCount, const std::wstring& message) {
    std::wstring err = L"stale";
    const auto pages = ParsePdfPageSpec(spec, pageCount, false, &err);
    return pages.empty() && err == message;
}
} // namespace

int main() {
    std::wstring err = L"stale";

    auto pages = ParsePdfPageSpec(L"1-3", 5, true, &err);
    Check(Indices(pages, {0, 1, 2}) && err.empty(), "a range expands to zero-based pages and clears the error");
    Check(pages.size() == 3 && pages[0].withAnnotations && !pages[0].cropPt && pages[0].rotation == 0,
          "pages take the default annotation choice and no crop or rotation");

    pages = ParsePdfPageSpec(L" 2a , 4N / 5 ", 5, false, &err);
    Check(Indices(pages, {1, 3, 4}), "commas, slashes and spaces separate tokens");
    Check(pages.size() == 3 && pages[0].withAnnotations && !pages[1].withAnnotations && !pages[2].withAnnotations,
          "a and n suffixes override the default per token, case-insensitively");

    pages = ParsePdfPageSpec(L"3,1,3", 5, false, &err);
    Check(Indices(pages, {2, 0, 2}), "order and repeats are kept as written");

    pages = ParsePdfPageSpec(L"", 5, false, &err);
    Check(pages.empty() && err.empty(), "an empty selection is no pages and no error");
    pages = ParsePdfPageSpec(L" , ,", 5, false, &err);
    Check(pages.empty() && err.empty(), "empty tokens are skipped");

    pages = ParsePdfPageSpec(L"1[0:0:360:540]", 5, false, &err);
    Check(pages.size() == 1 && pages[0].cropPt && pages[0].cropPt->left == 0.0 && pages[0].cropPt->bottom == 0.0 &&
              pages[0].cropPt->right == 360.0 && pages[0].cropPt->top == 540.0,
          "a crop rectangle is read as left:bottom:right:top");
    pages = ParsePdfPageSpec(L"1-2[ 10.5 : 20 : 30 : 40.25 ]a", 5, false, &err);
    Check(pages.size() == 2 && pages[1].cropPt && pages[1].cropPt->left == 10.5 && pages[1].cropPt->top == 40.25 &&
              pages[0].withAnnotations && pages[1].withAnnotations,
          "a crop applies to every page of a range and combines with a suffix");

    const std::wstring badPage = L"ページ番号が不正です。";
    const std::wstring badRange = L"ページ範囲の指定が不正です。";
    const std::wstring badSpec = L"ページ指定が不正です。";
    const std::wstring cropSyntax = L"切り出し矩形は page[left:bottom:right:top] の形式で指定してください。";
    const std::wstring cropNumber = L"切り出し矩形は数値の left:bottom:right:top で指定してください。";
    const std::wstring cropOrder = L"切り出し矩形は left < right かつ bottom < top にしてください。";

    Check(Fails(L"6", 5, badPage), "a page past the end is refused");
    Check(Fails(L"0", 5, badPage), "page zero is refused");
    Check(Fails(L"1", 0, badPage), "a document without pages accepts no page");
    Check(Fails(L"99999999999999999999", 5, badPage), "a huge page number is refused without overflow");
    Check(Fails(L"+1", 5, badPage) && Fails(L"1.0", 5, badPage) && Fails(L"x", 5, badPage),
          "only plain decimal digits name a page");
    Check(Fails(L"1,6", 5, badPage), "one bad token refuses the whole selection");
    Check(Fails(L"3-1", 5, badRange), "a reversed range is refused");
    Check(Fails(L"1-", 5, badRange) && Fails(L"-2", 5, badRange), "a range needs both ends");
    Check(Fails(L"1-9", 5, badRange), "a range past the end is refused before expanding");
    Check(Fails(L"a", 5, badSpec), "a suffix alone is not a page");
    Check(Fails(L"[0:0:1:1]", 5, badSpec), "a crop alone is not a page");
    Check(Fails(L"1[0:0:1:1]x", 5, cropSyntax), "text after the crop is refused");
    Check(Fails(L"1[0:0:1:1", 5, cropSyntax), "an unclosed crop is refused");
    Check(Fails(L"1[[0:0:1:1]", 5, cropSyntax), "a nested bracket is refused");
    Check(Fails(L"1[0:0:x:1]", 5, cropNumber) && Fails(L"1[0:0::1]", 5, cropNumber),
          "crop values must be numbers");
    Check(Fails(L"1[0:0:inf:1]", 5, cropNumber) && Fails(L"1[0:0:nan:1]", 5, cropNumber),
          "crop values must be finite");
    Check(Fails(L"1[0:0:1]", 5, cropOrder) && Fails(L"1[0:0:1:1:1]", 5, cropOrder),
          "a crop needs exactly four values");
    Check(Fails(L"1[5:0:5:1]", 5, cropOrder) && Fails(L"1[0:5:1:4]", 5, cropOrder),
          "a crop needs left < right and bottom < top");

    pages = ParsePdfPageSpec(L"2", 5, false, nullptr);
    Check(Indices(pages, {1}), "the error output is optional");

    std::printf("PASS pdf page spec: %d checks\n", g_checks - g_failures);
    if (g_failures) std::fprintf(stderr, "%d of %d checks failed\n", g_failures, g_checks);
    return g_failures ? 1 : 0;
}
