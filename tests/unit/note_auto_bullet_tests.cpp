#include "note/note_auto_bullet.h"
#include "note/note_markdown_indent.h"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
int checks = 0;
void Check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}

void Prefix(const std::wstring& text, const std::wstring& prefix,
            const std::wstring& continuation, bool structural, bool content,
            size_t padding = 0, bool policy = true) {
    // Parsing a physical line must not depend on the caret's column.
    for (size_t caret = 0; caret <= text.size(); ++caret) {
        const auto result = note::AnalyzeAutoBulletLine(text, caret, policy);
        Check(result.valid, "valid prefix");
        Check(result.lineStart == 0 && result.lineEnd == text.size(), "line bounds");
        Check(result.prefix == prefix && result.prefixEnd == prefix.size(), "original prefix");
        Check(result.continuationPrefix == continuation, "continuation prefix");
        Check(result.structuralPrefix == structural && result.hasContent == content, "prefix classification");
        Check(result.orderedPaddingCount == padding, "ordered alignment padding");
        Check(result.markerPos <= result.prefixEnd, "marker lies within prefix");
    }
}

void CheckMarkdownIndent() {
    using note::MarkdownIndentDirection;
    const std::wstring lines = L"- list\nplain\nnext";
    const auto forward = note::BuildMarkdownBlockIndentEdit(lines, 1, 13, MarkdownIndentDirection::Indent);
    Check(forward && forward->start == 0 && forward->end == 12 &&
          forward->replacement == L"  - list\n    plain", "indent covers selected lines only");
    const auto reversed = note::BuildMarkdownBlockIndentEdit(lines, 13, 1, MarkdownIndentDirection::Indent);
    Check(reversed && reversed->start == 0 && reversed->end == 12 &&
          reversed->replacement == L"  - list\n    plain", "reverse selection preserves the same line range");
    const auto crlf = note::BuildMarkdownBlockIndentEdit(L"- a\r\nb", 0, 6, MarkdownIndentDirection::Indent);
    Check(crlf && crlf->replacement == L"  - a\r    \n    b", "CR and LF preserve indexed line semantics");

    const std::wstring indented = L"    - list\n     plain\n\t* tab\nnext";
    const auto outdent = note::BuildMarkdownBlockIndentEdit(indented, 0, indented.size(),
                                                           MarkdownIndentDirection::Outdent);
    Check(outdent && outdent->start == 0 && outdent->end == indented.size() &&
          outdent->replacement == L"  - list\n plain\n* tab\nnext", "outdent removes one level per line");
    Check(note::CountMarkdownOutdentChars(L"  ", 0, 0) == 0, "empty line does not outdent");
    Check(note::CountMarkdownOutdentChars(L"    x", 0, 5) == 4, "plain line uses four spaces");

    for (const std::wstring marker : {L"-", L"+", L"*", L"12.", L"3)"}) {
        const auto edit = note::BuildMarkdownListTabEdit(marker, marker.size());
        Check(edit && edit->completesMarker && edit->text.start == marker.size() &&
              edit->text.end == marker.size() && edit->text.replacement == L" " &&
              edit->caretInReplacement == 1, "bare marker Tab completes the separator");
    }
    const auto nested = note::BuildMarkdownListTabEdit(L"plain\n- item\nnext", 9);
    Check(nested && !nested->completesMarker && nested->text.start == 6 && nested->text.end == 12 &&
          nested->text.replacement == L"  - item" && nested->caretInReplacement == 5,
          "list Tab nests the item and preserves the caret column relative to its text");
    Check(!note::BuildMarkdownListTabEdit(L"ordinary", 3), "ordinary Tab belongs to the editor");
    Check(!note::BuildMarkdownListTabEdit(L"12x", 3), "partial ordered marker falls through");
}

void RunChecks() {
    Prefix(L"- text", L"- ", L"- ", true, true);
    Prefix(L"*\ttext", L"*\t", L"*\t", true, true);
    Prefix(L"+   text", L"+   ", L"+   ", true, true);
    Prefix(L"  - item", L"  - ", L"  - ", true, true);
    Prefix(L"- ", L"- ", L"- ", true, false);
    Prefix(L"\t  ", L"\t  ", L"\t  ", false, false);
    Prefix(L"  ordinary", L"  ", L"  ", false, true);
    Prefix(L"> quote", L"> ", L"> ", true, true);
    Prefix(L">", L">", L">", true, false);
    Prefix(L" > > - item", L" > > - ", L" > > - ", true, true);
    Prefix(L"> \t", L"> \t", L"> \t", true, false);
    Prefix(L"- [x] task", L"- [x] ", L"- [ ] ", true, true);
    Prefix(L"+ [X]\ttask", L"+ [X]\t", L"+ [ ] ", true, true);
    Prefix(L"* [ ] ", L"* [ ] ", L"* [ ] ", true, false);
    Prefix(L"- [q] text", L"- ", L"- ", true, true);
    Prefix(L"- [x]", L"- ", L"- ", true, true);
    Prefix(L"1. item", L"1. ", L"2. ", true, true);
    Prefix(L"8) item", L"8) ", L"9) ", true, true);
    Prefix(L"9. item", L"9. ", L"10. ", true, true, 1);
    Prefix(L"99) item", L"99) ", L"100) ", true, true, 1);
    Prefix(L"9.   item", L"9.   ", L"10.  ", true, true);
    Prefix(L"009. item", L"009. ", L"10.  ", true, true);
    Prefix(L"0. item", L"0. ", L"2. ", true, true);
    Prefix(L"9999999999. item", L"9999999999. ", L"1000000000. ", true, true);
    Prefix(L"> 9. [X] item", L"> 9. [X] ", L"> 10. [ ] ", true, true, 1);
    Prefix(L"1.\titem", L"1.\t", L"2.\t", true, true);
    Prefix(L"1. \t item", L"1. \t ", L"2. \t ", true, true);
    // Preserve the existing caller-controlled suppression, including checklist behavior.
    Prefix(L"1.\titem", L"1.\t", L"", true, true, 0, false);
    Prefix(L"1.\t[x] item", L"1.\t[x] ", L"[ ] ", true, true, 0, false);
    Prefix(L"9. item", L"9. ", L"10. ", true, true, 1, false);
    Prefix(L"- \u3000", L"- ", L"- ", true, true);
    Prefix(L"- \u65e5\u672c\U0001f600", L"- ", L"- ", true, true);
    for (const auto* text : {L"", L"plain", L"-", L"*text", L"-\u3000text", L"\u3000- item",
                             L"1.text", L"1.", L"1] text", L"[x] item", L"\uff11. item"}) {
        const auto result = note::AnalyzeAutoBulletLine(text, std::wstring(text).size(), true);
        Check(!result.valid, "malformed or plain line rejected");
    }
    const auto aligned = note::AnalyzeAutoBulletLine(L"> 9. item", 9, true);
    Check(aligned.markerPos == 2 && aligned.orderedPaddingInsertPos == 5, "quoted ordered insertion positions");
    for (const auto* newline : {L"\r", L"\n", L"\r\n"}) {
        const std::wstring text = std::wstring(L"first") + newline + L"  - item";
        const size_t start = 5 + std::wstring(newline).size();
        for (size_t caret = start; caret <= text.size() + 2; ++caret) {
            const auto result = note::AnalyzeAutoBulletLine(text, caret, true);
            Check(result.valid && result.lineStart == start && result.lineEnd == text.size(), "multiline bounds and end clamp");
            Check(result.markerPos == start + 2 && result.prefixEnd == start + 4, "absolute prefix positions");
            Check(note::FindNoteLineStart(text, caret) == start && note::FindNoteLineEnd(text, caret) == text.size(), "line helpers");
        }
    }
    const std::wstring crlf = L"- a\r\n+ b";
    Check(note::AnalyzeAutoBulletLine(crlf, 3, true).prefix == L"- ", "caret on CR belongs to prior line");
    Check(!note::AnalyzeAutoBulletLine(crlf, 4, true).valid, "caret between CR and LF is empty");
    Check(note::AnalyzeAutoBulletLine(crlf, 5, true).prefix == L"+ ", "caret after CRLF belongs to next line");
    Check(!note::AnalyzeAutoBulletLine(L"- a\n", 4, true).valid, "trailing empty line");
    Check(note::AnalyzeAutoBulletLine(L"- a", std::numeric_limits<size_t>::max(), true).valid, "oversized caret clamped");
    Check(note::FindNoteLineStart(L"", 99) == 0 && note::FindNoteLineEnd(L"", 99) == 0, "empty line helpers");
    for (const auto* text : {L"- item", L"\t* item", L"  + ", L"0. item", L"9999999999) item"})
        Check(note::IsMarkdownListLine(text, 0, std::wstring(text).size()), "direct list for indentation");
    for (const auto* text : {L"plain", L"", L"> - item", L"-", L"1.item", L"\u3000- item"})
        Check(!note::IsMarkdownListLine(text, 0, std::wstring(text).size()), "non-direct list for indentation");
    for (wchar_t ch : std::wstring(L" \t\u3000-+*0129x\n")) {
        Check(note::IsNoteBulletIndentChar(ch) == (ch == L' ' || ch == L'\t'), "indent alphabet");
        Check(note::IsMarkdownBulletMarker(ch) == (ch == L'-' || ch == L'+' || ch == L'*'), "bullet alphabet");
        Check(note::IsMarkdownOrderedListDigit(ch) == (ch >= L'0' && ch <= L'9'), "digit alphabet");
    }
}
}

int main() {
    try {
        RunChecks();
        CheckMarkdownIndent();
        std::cout << "PASS note auto bullet: " << checks << " checks\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL check " << checks << ": " << error.what() << '\n';
        return 1;
    }
}
