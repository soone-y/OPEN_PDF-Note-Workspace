#include "note_view/note_document_inspection.h"

#include "core/localization.h"
#include "note/note_math.h"

#include <algorithm>
#include <string_view>

namespace note_view {
namespace {

static std::wstring NoteBlockKindLabel(note::BlockKind kind, bool englishUi) {
    switch (kind) {
    case note::BlockKind::Paragraph: return englishUi ? L"Paragraph" : L"段落";
    case note::BlockKind::Heading: return englishUi ? L"Heading" : L"見出し";
    case note::BlockKind::List: return englishUi ? L"List" : L"リスト";
    case note::BlockKind::ListItem: return englishUi ? L"List item" : L"リスト項目";
    case note::BlockKind::Quote: return englishUi ? L"Quote" : L"引用";
    case note::BlockKind::CodeBlock: return englishUi ? L"Code block" : L"コードブロック";
    case note::BlockKind::FencedContainer: return englishUi ? L"Fenced container" : L"囲みブロック";
    case note::BlockKind::HorizontalRule: return englishUi ? L"Horizontal rule" : L"区切り線";
    case note::BlockKind::Table: return englishUi ? L"Table" : L"表";
    case note::BlockKind::TableHead: return englishUi ? L"Table head" : L"表ヘッダー";
    case note::BlockKind::TableBody: return englishUi ? L"Table body" : L"表本文";
    case note::BlockKind::TableRow: return englishUi ? L"Table row" : L"表行";
    case note::BlockKind::TableHeaderCell: return englishUi ? L"Table header cell" : L"表見出しセル";
    case note::BlockKind::TableCell: return englishUi ? L"Table cell" : L"表セル";
    case note::BlockKind::Blank: return englishUi ? L"Blank" : L"空行";
    }
    return englishUi ? L"Unknown" : L"不明";
}

static std::wstring NoteInlineKindLabel(note::InlineKind kind, bool englishUi) {
    switch (kind) {
    case note::InlineKind::Text: return englishUi ? L"Text" : L"テキスト";
    case note::InlineKind::Code: return englishUi ? L"Code" : L"コード";
    case note::InlineKind::Emphasis: return englishUi ? L"Emphasis" : L"強調";
    case note::InlineKind::Strong: return englishUi ? L"Strong" : L"太字";
    case note::InlineKind::Underline: return localization::Text(L"settings.markup.underline");
    case note::InlineKind::Strike: return englishUi ? L"Strike" : L"取り消し";
    case note::InlineKind::Link: return englishUi ? L"Link" : L"リンク";
    case note::InlineKind::Image: return englishUi ? L"Image" : L"画像";
    }
    return englishUi ? L"Unknown" : L"不明";
}

static const note::BlockNode* FindActiveNoteDocumentBlock(const note::NoteDocument& document, size_t rawPos) {
    const note::BlockNode* best = nullptr;
    size_t bestSpanLen = static_cast<size_t>(-1);
    for (const auto& block : document.blocks) {
        if (rawPos < block.span.start.value || rawPos > block.span.end.value) continue;
        size_t spanLen = (block.span.end.value >= block.span.start.value) ? (block.span.end.value - block.span.start.value) : 0;
        if (!best || spanLen <= bestSpanLen) {
            best = &block;
            bestSpanLen = spanLen;
        }
    }
    return best;
}

static const note::InlineNode* FindActiveNoteDocumentInline(const note::NoteDocument& document, size_t rawPos) {
    const note::InlineNode* best = nullptr;
    size_t bestSpanLen = static_cast<size_t>(-1);
    for (const auto& inlineNode : document.inlines) {
        if (rawPos < inlineNode.span.start.value || rawPos > inlineNode.span.end.value) continue;
        size_t spanLen = (inlineNode.span.end.value >= inlineNode.span.start.value) ? (inlineNode.span.end.value - inlineNode.span.start.value) : 0;
        if (!best || spanLen <= bestSpanLen) {
            best = &inlineNode;
            bestSpanLen = spanLen;
        }
    }
    return best;
}

static const note::Diagnostic* FindFirstNoteDocumentDiagnosticForSpan(const note::NoteDocument& document, note::Span span) {
    for (const auto& diag : document.diagnostics) {
        if (span.start < diag.span.end && span.end > diag.span.start) {
            return &diag;
        }
    }
    return nullptr;
}

static std::wstring BuildAssistSnippet(std::wstring_view text, size_t limit = 160) {
    std::wstring out;
    out.reserve(std::min(limit, text.size()) + 8);
    bool truncated = false;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') {
            if (out.empty() || out.back() != L' ') {
                out.push_back(L' ');
            }
        } else {
            out.push_back(ch);
        }
        if (out.size() >= limit) {
            truncated = true;
            break;
        }
    }
    while (!out.empty() && out.back() == L' ') {
        out.pop_back();
    }
    if (truncated) {
        out += L"...";
    }
    return out;
}

} // namespace

const note::MathSpan* FindMathSpanForSelection(const note::NoteDocument& document,
                                               size_t rawStart, size_t rawEnd,
                                               bool hasSelection) {
    const note::MathSpan* best = nullptr;
    size_t bestSpanLen = static_cast<size_t>(-1);
    for (const auto& mathSpan : document.math_spans) {
        const bool contains = hasSelection
            ? (rawStart >= mathSpan.span.start.value && rawEnd <= mathSpan.span.end.value && rawEnd > rawStart)
            : (rawStart >= mathSpan.span.start.value && rawStart < mathSpan.span.end.value);
        if (!contains) continue;
        size_t spanLen = (mathSpan.span.end.value >= mathSpan.span.start.value)
            ? (mathSpan.span.end.value - mathSpan.span.start.value)
            : 0;
        if (!best || spanLen <= bestSpanLen) {
            best = &mathSpan;
            bestSpanLen = spanLen;
        }
    }
    return best;
}

std::wstring BuildBottomAssistDocumentDetails(
    const note::NoteDocument* document, const note::NoteTextModel& textModel,
    size_t headingCount, DocumentInspectionSelection selection,
    bool plainTextRoute, bool englishUi) {
    size_t warningCount = 0;
    size_t errorCount = 0;
    if (document) {
        for (const auto& diag : document->diagnostics) {
            if (diag.severity == note::DiagnosticSeverity::Error) {
                ++errorCount;
            } else {
                ++warningCount;
            }
        }
    }
    const note::Diagnostic* firstDiagnostic =
        document && !document->diagnostics.empty() ? &document->diagnostics.front() : nullptr;
    const note::BlockNode* activeBlock = document ? FindActiveNoteDocumentBlock(*document, selection.caret) : nullptr;
    const note::InlineNode* activeInline = document ? FindActiveNoteDocumentInline(*document, selection.caret) : nullptr;
    const bool hasSelection = selection.end > selection.start;
    const note::MathSpan* selectedMath = document
        ? FindMathSpanForSelection(*document,
                                   hasSelection ? selection.start : selection.caret,
                                   hasSelection ? selection.end : selection.caret,
                                   hasSelection)
        : nullptr;
    const note::Diagnostic* selectedMathDiagnostic =
        selectedMath ? FindFirstNoteDocumentDiagnosticForSpan(*document, selectedMath->span) : nullptr;
    std::wstring text;
    if (englishUi) {
        if (document) {
            text += L"\nNote AST: blocks=" + std::to_wstring(document->blocks.size()) +
                    L", inlines=" + std::to_wstring(document->inlines.size()) +
                    L", headings=" + std::to_wstring(headingCount) +
                    L", styles=" + std::to_wstring(document->style_spans.size()) +
                    L", math=" + std::to_wstring(document->math_spans.size()) +
                    L"\nNote diagnostics: errors=" + std::to_wstring(errorCount) +
                    L", warnings=" + std::to_wstring(warningCount);
            if (selectedMath) {
                const note::LineColumn loc = note::ResolveLineColumn(textModel, selectedMath->span.start.value);
                const std::wstring rawMath = BuildAssistSnippet(
                    textModel.raw.substr(selectedMath->span.start.value,
                                               selectedMath->span.end.value - selectedMath->span.start.value));
                const std::wstring normalizedMath = BuildAssistSnippet(selectedMath->normalized_tex);
                text += L"\nSelected math: " +
                        std::wstring(selectedMath->kind == note::MathKind::Block ? L"Block" : L"Inline") +
                        L" / " + note::MathDelimiterLabel(selectedMath->delimiter) +
                        L" @" + std::to_wstring(loc.line) + L":" + std::to_wstring(loc.column) +
                        L"\nSelected math raw: " + rawMath;
                if (!normalizedMath.empty()) {
                    text += L"\nSelected math normalized: " + normalizedMath;
                }
                if (selectedMathDiagnostic) {
                    text += L"\nSelected math diagnostic: " + selectedMathDiagnostic->code +
                            L" - " + selectedMathDiagnostic->message;
                }
            }
            if (activeBlock) {
                text += L"\nNote caret block: " + NoteBlockKindLabel(activeBlock->kind, true);
                if (activeBlock->kind == note::BlockKind::Heading && activeBlock->level > 0) {
                    text += L" L" + std::to_wstring(activeBlock->level);
                }
                text += L" @" + std::to_wstring(activeBlock->loc.line) +
                        L":" + std::to_wstring(activeBlock->loc.column);
            }
            if (activeInline) {
                text += L"\nNote caret inline: " + NoteInlineKindLabel(activeInline->kind, true);
            }
            if (firstDiagnostic) {
                text += L"\nNote first diagnostic: " + firstDiagnostic->code +
                        L" - " + firstDiagnostic->message;
            }
        } else if (plainTextRoute) {
            text += L"\nNote parser: disabled for plain-text route";
        } else {
            text += L"\nNote parser: (not parsed yet)";
        }
        return text;
    }
    if (document) {
        text += L"\nノート構造: block=" + std::to_wstring(document->blocks.size()) +
                L", inline=" + std::to_wstring(document->inlines.size()) +
                L", 見出し=" + std::to_wstring(headingCount) +
                L", style=" + std::to_wstring(document->style_spans.size()) +
                L", math=" + std::to_wstring(document->math_spans.size()) +
                L"\nノート診断: error=" + std::to_wstring(errorCount) +
                L", warning=" + std::to_wstring(warningCount);
        if (selectedMath) {
            const note::LineColumn loc = note::ResolveLineColumn(textModel, selectedMath->span.start.value);
            const std::wstring rawMath = BuildAssistSnippet(
                textModel.raw.substr(selectedMath->span.start.value,
                                           selectedMath->span.end.value - selectedMath->span.start.value));
            const std::wstring normalizedMath = BuildAssistSnippet(selectedMath->normalized_tex);
            text += L"\n選択中数式: " +
                    std::wstring(selectedMath->kind == note::MathKind::Block ? L"ブロック" : L"インライン") +
                    L" / " + note::MathDelimiterLabel(selectedMath->delimiter) +
                    L" @" + std::to_wstring(loc.line) + L":" + std::to_wstring(loc.column);
            text += L"\n選択中数式の原文: " + rawMath;
            if (!normalizedMath.empty()) {
                text += L"\n選択中正規化: " + normalizedMath;
            }
            if (selectedMathDiagnostic) {
                text += L"\n選択中診断: " + selectedMathDiagnostic->code +
                        L" - " + selectedMathDiagnostic->message;
            }
        }
        if (activeBlock) {
            text += L"\nキャレットblock: " + NoteBlockKindLabel(activeBlock->kind, false);
            if (activeBlock->kind == note::BlockKind::Heading && activeBlock->level > 0) {
                text += L" L" + std::to_wstring(activeBlock->level);
            }
            text += L" @" + std::to_wstring(activeBlock->loc.line) +
                    L":" + std::to_wstring(activeBlock->loc.column);
        }
        if (activeInline) {
            text += L"\nキャレットinline: " + NoteInlineKindLabel(activeInline->kind, false);
        }
        if (firstDiagnostic) {
            text += L"\n最初の診断: " + firstDiagnostic->code +
                    L" - " + firstDiagnostic->message;
        }
    } else if (plainTextRoute) {
        text += L"\nノート解析器: プレーンテキスト経路では無効";
    } else {
        text += L"\nノート解析器: 未解析";
    }
    return text;
}

} // namespace note_view
