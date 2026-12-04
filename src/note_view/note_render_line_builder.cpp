#include "note_view/note_render_line_builder.h"

#include "core/trim_whitespace.h"
#include "note/note_markdown_escape.h"
#include "note/note_visible_text.h"
#include "note_view/note_table_render_layout.h"

#include <algorithm>
#include <cwctype>
#include <optional>
#include <utility>

namespace note_view {
namespace {

static void ApplyDefaultMathSegmentLayout(Segment* seg) {
    if (!seg || !seg->isMath || !seg->mathDisplay) return;
    seg->style.anchor = HorizontalAnchor::None;
    seg->style.anchorOffsetChars = 0;
}

static bool ColorSpecEquals(const ColorSpec& a, const ColorSpec& b) {
    return a.mode == b.mode && a.color == b.color;
}

static bool StyleEquals(const StyleState& a, const StyleState& b) {
    return a.bold == b.bold &&
           a.italic == b.italic &&
           a.underline == b.underline &&
           a.strike == b.strike &&
           a.indent == b.indent &&
           a.anchor == b.anchor &&
           a.anchorOffsetChars == b.anchorOffsetChars &&
           a.headingLevel == b.headingLevel &&
           a.linkId == b.linkId &&
           a.linkAccent == b.linkAccent &&
           a.linkUnderline == b.linkUnderline &&
           a.hasFontSize == b.hasFontSize &&
           a.fontSizePx == b.fontSizePx &&
           a.hasFontFace == b.hasFontFace &&
           a.fontFace == b.fontFace &&
           a.hasLineHeight == b.hasLineHeight &&
           a.lineHeightPermille == b.lineHeightPermille &&
           ColorSpecEquals(a.text, b.text) &&
           ColorSpecEquals(a.back, b.back);
}

static bool SegmentEquals(const Segment& a, const Segment& b) {
    return a.rawStart == b.rawStart &&
           a.rawLen == b.rawLen &&
           a.isMath == b.isMath &&
           a.isMarkupMath == b.isMarkupMath &&
           a.mathDisplay == b.mathDisplay &&
           a.isMarkdownLink == b.isMarkdownLink &&
           a.isInlineCode == b.isInlineCode &&
           a.tableColumn == b.tableColumn &&
           a.tableCellAlign == b.tableCellAlign &&
           a.text == b.text &&
           a.mathText == b.mathText &&
           StyleEquals(a.style, b.style);
}

static bool TryParseCodeFenceLine(const std::wstring& line, wchar_t* outMarker, std::wstring* outLang) {
    if (outMarker) *outMarker = 0;
    if (outLang) outLang->clear();
    if (line.size() < 3) return false;
    const wchar_t marker = line[0];
    if (marker != L'`' && marker != L'~') return false;
    if (!(line[1] == marker && line[2] == marker)) return false;
    if (outMarker) *outMarker = marker;
    if (outLang) {
        *outLang = TrimWhitespace(line.substr(3));
    }
    return true;
}

static bool TryParseCustomContainerFenceLine(const std::wstring& line,
                                             int* outFenceCount,
                                             std::wstring* outKind) {
    if (outFenceCount) *outFenceCount = 0;
    if (outKind) outKind->clear();

    size_t pos = 0;
    while (pos < line.size() && (line[pos] == L' ' || line[pos] == L'\t')) {
        ++pos;
    }
    if (pos + 3 > line.size()) return false;

    size_t count = 0;
    while (pos + count < line.size() && line[pos + count] == L':') {
        ++count;
    }
    if (count < 3) return false;

    if (outFenceCount) *outFenceCount = static_cast<int>(count);
    if (outKind) {
        *outKind = TrimWhitespace(line.substr(pos + count));
    }
    return true;
}

static bool IntersectsRawRange(note::Span span, size_t start, size_t end) {
    return span.start.value < end && span.end.value > start;
}

static bool RawPositionIsOnRenderLine(size_t pos, size_t lineStart, size_t lineEnd) {
    return pos >= lineStart && pos <= lineEnd;
}

static const note::MathSpan* FindBlockMathForRenderLine(const std::vector<const note::MathSpan*>& lineMathSpans) {
    for (const note::MathSpan* mathSpan : lineMathSpans) {
        if (mathSpan && mathSpan->kind == note::MathKind::Block) {
            return mathSpan;
        }
    }
    return nullptr;
}

static void AppendBlockMathRepresentativeSegment(const note::MathSpan& mathSpan,
                                                 size_t lineStart,
                                                 size_t lineEnd,
                                                 LineCache* cache) {
    if (!cache) return;
    if (!RawPositionIsOnRenderLine(mathSpan.span.start.value, lineStart, lineEnd)) return;

    Segment seg;
    seg.text = mathSpan.normalized_tex.empty()
        ? note::DecodeLiteralEscapes(cache->rawLine)
        : mathSpan.normalized_tex;
    seg.mathText = mathSpan.normalized_tex;
    seg.rawStart = std::min(mathSpan.span.start.value - lineStart, cache->rawLine.size());
    const size_t rawEnd = std::min(lineEnd, mathSpan.span.end.value);
    seg.rawLen = (rawEnd > mathSpan.span.start.value) ? (rawEnd - mathSpan.span.start.value) : 0;
    if (seg.rawLen == 0 && seg.rawStart < cache->rawLine.size()) {
        seg.rawLen = std::min<size_t>(2, cache->rawLine.size() - seg.rawStart);
    }
    seg.isMath = true;
    seg.isMarkupMath = (mathSpan.delimiter == note::MathDelimiter::LegacyMathTag);
    seg.mathDisplay = true;
    ApplyDefaultMathSegmentLayout(&seg);
    if (!seg.text.empty()) {
        cache->segments.push_back(std::move(seg));
    }
}

static void AppendTeXSourceRawSegment(const std::wstring& text,
                                      size_t start,
                                      size_t end,
                                      size_t lineStart,
                                      LineCache* cache) {
    if (!cache || end <= start || start < lineStart || end > text.size()) return;
    Segment seg;
    seg.text = text.substr(start, end - start);
    seg.rawStart = start - lineStart;
    seg.rawLen = end - start;
    cache->segments.push_back(std::move(seg));
}

static bool HasOnlyTeXLineWhitespaceAfter(const std::wstring& text, size_t pos) {
    while (pos < text.size() && text[pos] != L'\r' && text[pos] != L'\n') {
        if (!iswspace(text[pos])) return false;
        ++pos;
    }
    return true;
}

static LineCache BuildTeXMathRenderCacheLine(
    const std::wstring& text,
    const std::wstring& rawLine,
    NoteRenderLineInfo lineInfo, const LegacyRenderLineContext& context) {
    LineCache cache;
    cache.rawLine = rawLine;
    cache.lineHeightPermille = 1000;
    const size_t lineStart = lineInfo.start;
    const size_t lineEnd = lineInfo.end;

    // A disabled math toggle leaves every source token visible. The same is
    // true for malformed or unsupported math spans below, so raw source never
    // shares a visual range with a structured formula.
    if (!context.mathRenderActive) {
        AppendTeXSourceRawSegment(text, lineStart, lineEnd, lineStart, &cache);
        return cache;
    }

    std::vector<const note::MathSpan*> mathSpans;
    for (const note::MathSpan& mathSpan : context.document.math_spans) {
        if (IntersectsRawRange(mathSpan.span, lineStart, lineEnd)) {
            mathSpans.push_back(&mathSpan);
        }
    }
    std::sort(mathSpans.begin(), mathSpans.end(),
              [](const note::MathSpan* lhs, const note::MathSpan* rhs) {
                  return lhs->span.start.value < rhs->span.start.value;
              });

    const note::MathSpan* blockMath = FindBlockMathForRenderLine(mathSpans);
    if (blockMath &&
        CanRenderTeXMathSpan(*blockMath, context.mathRenderActive, context.canRenderMathFormula) &&
        HasOnlyTeXLineWhitespaceAfter(text, blockMath->span.end.value)) {
        // A block formula has one structured representative at its opening
        // line. Its remaining source lines deliberately have no structured
        // text, preventing a second copy of the same formula from painting.
        if (RawPositionIsOnRenderLine(blockMath->span.start.value, lineStart, lineEnd)) {
            AppendTeXSourceRawSegment(text, lineStart, blockMath->span.start.value,
                                      lineStart, &cache);
            Segment seg;
            const size_t segmentEnd = std::min(lineEnd, blockMath->span.end.value);
            seg.text = text.substr(blockMath->span.start.value,
                                   segmentEnd - blockMath->span.start.value);
            seg.mathText = blockMath->normalized_tex;
            seg.rawStart = blockMath->span.start.value - lineStart;
            seg.rawLen = segmentEnd - blockMath->span.start.value;
            seg.isMath = true;
            seg.mathDisplay = true;
            ApplyDefaultMathSegmentLayout(&seg);
            cache.segments.push_back(std::move(seg));
            if (blockMath->span.end.value <= lineEnd) {
                AppendTeXSourceRawSegment(text, blockMath->span.end.value, lineEnd,
                                          lineStart, &cache);
            }
        }
        return cache;
    }

    size_t cursor = lineStart;
    for (const note::MathSpan* mathSpan : mathSpans) {
        if (!mathSpan || mathSpan->kind != note::MathKind::Inline ||
            !CanRenderTeXMathSpan(*mathSpan, context.mathRenderActive, context.canRenderMathFormula)) {
            continue;
        }
        const size_t mathStart = mathSpan->span.start.value;
        const size_t mathEnd = mathSpan->span.end.value;
        // Inline TeX is single-line by contract. Leave any malformed or
        // cross-line candidate raw rather than splitting ownership.
        if (mathStart < lineStart || mathEnd > lineEnd || mathEnd <= mathStart ||
            mathStart < cursor) {
            continue;
        }
        AppendTeXSourceRawSegment(text, cursor, mathStart, lineStart, &cache);
        Segment seg;
        seg.text = text.substr(mathStart, mathEnd - mathStart);
        seg.mathText = mathSpan->normalized_tex;
        seg.rawStart = mathStart - lineStart;
        seg.rawLen = mathEnd - mathStart;
        seg.isMath = true;
        ApplyDefaultMathSegmentLayout(&seg);
        cache.segments.push_back(std::move(seg));
        cursor = mathEnd;
    }
    AppendTeXSourceRawSegment(text, cursor, lineEnd, lineStart, &cache);
    return cache;
}

static std::optional<size_t> MarkdownOpeningRunStart(const std::wstring& text,
                                                     size_t lineStart,
                                                     size_t sliceEnd,
                                                     wchar_t marker,
                                                     size_t minRun) {
    if (sliceEnd > text.size()) return std::nullopt;
    size_t markerStart = sliceEnd;
    while (markerStart > lineStart && text[markerStart - 1] == marker) {
        --markerStart;
    }
    if (sliceEnd - markerStart >= minRun) return markerStart;
    return std::nullopt;
}

static std::optional<size_t> MarkdownLinkOpeningStart(const std::wstring& text,
                                                      size_t lineStart,
                                                      size_t sliceEnd,
                                                      bool image) {
    if (sliceEnd > text.size()) return std::nullopt;
    size_t pos = sliceEnd;
    while (pos > lineStart) {
        const wchar_t ch = text[pos - 1];
        if (ch == L'[') {
            if (!image) return pos - 1;
            if (pos - 1 > lineStart && text[pos - 2] == L'!') return pos - 2;
            return std::nullopt;
        }
        if (ch == L'*' || ch == L'_' || ch == L'`' || ch == L'~') {
            --pos;
            continue;
        }
        break;
    }
    return std::nullopt;
}

static size_t HideMarkdownOpeningMarkerEnd(const std::wstring& text,
                                           size_t lineStart,
                                           size_t sliceEnd,
                                           const std::vector<const note::InlineNode*>& overlays) {
    size_t visibleEnd = sliceEnd;
    for (const note::InlineNode* overlay : overlays) {
        if (!overlay) continue;
        if (overlay->span.start.value != sliceEnd) continue;

        std::optional<size_t> markerStart;
        switch (overlay->kind) {
        case note::InlineKind::Emphasis:
            markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'*', 1);
            if (!markerStart) {
                markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'_', 1);
            }
            break;
        case note::InlineKind::Strong:
            markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'*', 2);
            if (!markerStart) {
                markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'_', 2);
            }
            break;
        case note::InlineKind::Underline:
            markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'_', 2);
            break;
        case note::InlineKind::Strike:
            markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'~', 2);
            break;
        case note::InlineKind::Code:
            markerStart = MarkdownOpeningRunStart(text, lineStart, sliceEnd, L'`', 1);
            break;
        case note::InlineKind::Link:
            markerStart = MarkdownLinkOpeningStart(text, lineStart, sliceEnd, false);
            break;
        case note::InlineKind::Image:
            markerStart = MarkdownLinkOpeningStart(text, lineStart, sliceEnd, true);
            break;
        default:
            break;
        }
        if (markerStart && *markerStart < visibleEnd) {
            visibleEnd = *markerStart;
        }
    }
    return visibleEnd;
}

} // namespace

bool CanRenderTeXMathSpan(const note::MathSpan& mathSpan,
                          bool mathRenderActive,
                          MathFormulaAvailable available) {
    return mathRenderActive && !mathSpan.normalized_tex.empty() &&
           mathSpan.diagnostic_ids.empty() && available &&
           available(mathSpan.normalized_tex);
}

bool LineCacheEquals(const LineCache& a, const LineCache& b) {
    if (a.rawLine != b.rawLine || a.headingLevel != b.headingLevel ||
        a.headingPrefixLevel != b.headingPrefixLevel ||
        a.hasFontSize != b.hasFontSize ||
        a.fontSizePx != b.fontSizePx ||
        a.hasLineHeight != b.hasLineHeight ||
        a.lineHeightPermille != b.lineHeightPermille ||
        a.isCodeBlockLine != b.isCodeBlockLine ||
        a.isHorizontalRuleLine != b.isHorizontalRuleLine ||
        a.table.role != b.table.role ||
        a.table.ownerLineId != b.table.ownerLineId ||
        a.table.columnCount != b.table.columnCount ||
        a.isCodeFenceLine != b.isCodeFenceLine ||
        a.isCodeFenceOpening != b.isCodeFenceOpening ||
        a.isCodeFenceClosing != b.isCodeFenceClosing ||
        a.codeFenceMarker != b.codeFenceMarker ||
        a.codeFenceLanguage != b.codeFenceLanguage ||
        a.isCustomContainerLine != b.isCustomContainerLine ||
        a.isCustomContainerFenceLine != b.isCustomContainerFenceLine ||
        a.isCustomContainerOpening != b.isCustomContainerOpening ||
        a.isCustomContainerClosing != b.isCustomContainerClosing ||
        a.customContainerFenceCount != b.customContainerFenceCount ||
        a.customContainerKind != b.customContainerKind ||
        a.segments.size() != b.segments.size()) {
        return false;
    }
    for (size_t i = 0; i < a.segments.size(); ++i) {
        if (!SegmentEquals(a.segments[i], b.segments[i])) return false;
    }
    return true;
}

bool SegmentDecodesMarkdownBackslashEscapes(const LineCache& cache, const Segment& seg) {
    return !cache.isCodeBlockLine && !seg.isInlineCode && !seg.isMath;
}

void SeedMarkdownFenceStateFromPreviousLine(const RenderLineStore& caches,
                                                   size_t startLine,
                                                   MarkdownFenceState* outState) {
    if (!outState || startLine == 0 || startLine > caches.size()) return;
    const LineCache& prev = caches[startLine - 1];
    if (prev.isCodeBlockLine && !prev.isCodeFenceClosing) {
        outState->insideFence = true;
        outState->activeFenceMarker = prev.codeFenceMarker;
        outState->activeFenceLanguage = prev.codeFenceLanguage;
    }
    if (prev.isCustomContainerLine && !prev.isCustomContainerClosing) {
        outState->insideCustomContainer = true;
        outState->activeCustomContainerFenceCount = prev.customContainerFenceCount;
        outState->activeCustomContainerKind = prev.customContainerKind;
    }
}

LineCache BuildLegacyRenderCacheLine(const std::wstring& text,
                                    const std::wstring& rawLine,
                                    NoteRenderLineInfo lineInfo,
                                    const LegacyRenderLineContext& context,
                                    MarkdownFenceState* fenceState) {
    LineCache cache;
    if (context.texMathOnly) {
        return BuildTeXMathRenderCacheLine(text, rawLine, lineInfo, context);
    }
    const int baseFontHeightPx = context.baseFontHeightPx;
    cache.rawLine = rawLine;
    cache.headingLevel = 0;
    cache.headingPrefixLevel = 0;
    cache.lineHeightPermille = 1000;

    const size_t lineStart = lineInfo.start;
    const size_t lineEnd = lineInfo.end;

    bool insideFence = fenceState ? fenceState->insideFence : false;
    wchar_t activeFenceMarker = fenceState ? fenceState->activeFenceMarker : 0;
    std::wstring activeFenceLanguage = fenceState ? fenceState->activeFenceLanguage : std::wstring();
    bool insideCustomContainer = fenceState ? fenceState->insideCustomContainer : false;
    int activeCustomContainerFenceCount = fenceState ? fenceState->activeCustomContainerFenceCount : 0;
    std::wstring activeCustomContainerKind =
        fenceState ? fenceState->activeCustomContainerKind : std::wstring();

    wchar_t fenceMarker = 0;
    std::wstring fenceLanguage;
    const bool isFenceLine = TryParseCodeFenceLine(cache.rawLine, &fenceMarker, &fenceLanguage);
    int customFenceCount = 0;
    std::wstring customContainerKind;
    const bool isCustomContainerFenceLine =
        TryParseCustomContainerFenceLine(cache.rawLine, &customFenceCount, &customContainerKind);
    if (insideFence) {
        cache.isCodeBlockLine = true;
        cache.codeFenceMarker = activeFenceMarker;
        cache.codeFenceLanguage = activeFenceLanguage;
        if (isFenceLine && fenceMarker == activeFenceMarker) {
            cache.isCodeFenceLine = true;
            cache.isCodeFenceClosing = true;
            if (cache.codeFenceLanguage.empty()) {
                cache.codeFenceLanguage = fenceLanguage;
            }
            insideFence = false;
            activeFenceMarker = 0;
            activeFenceLanguage.clear();
        }
    } else if (isFenceLine) {
        cache.isCodeBlockLine = true;
        cache.isCodeFenceLine = true;
        cache.isCodeFenceOpening = true;
        cache.codeFenceMarker = fenceMarker;
        cache.codeFenceLanguage = fenceLanguage;
        insideFence = true;
        activeFenceMarker = fenceMarker;
        activeFenceLanguage = fenceLanguage;
    }

    if (insideCustomContainer) {
        cache.isCustomContainerLine = true;
        cache.customContainerFenceCount = activeCustomContainerFenceCount;
        cache.customContainerKind = activeCustomContainerKind;
        if (!insideFence && isCustomContainerFenceLine && customContainerKind.empty() &&
            customFenceCount >= std::max(3, activeCustomContainerFenceCount)) {
            cache.isCustomContainerFenceLine = true;
            cache.isCustomContainerClosing = true;
            insideCustomContainer = false;
            activeCustomContainerFenceCount = 0;
            activeCustomContainerKind.clear();
        }
    } else if (!insideFence && isCustomContainerFenceLine) {
        cache.isCustomContainerLine = true;
        cache.isCustomContainerFenceLine = true;
        cache.isCustomContainerOpening = true;
        cache.customContainerFenceCount = customFenceCount;
        cache.customContainerKind = customContainerKind;
        insideCustomContainer = true;
        activeCustomContainerFenceCount = customFenceCount;
        activeCustomContainerKind = customContainerKind;
    }

    std::vector<const note::InlineNode*> lineTextNodes;
    std::vector<const note::InlineNode*> lineOverlayNodes;
    std::vector<const note::StyleSpan*> lineStyleSpans;
    std::vector<const note::MathSpan*> lineMathSpans;
    std::optional<TableRenderLineInfo> enclosingTable;
    const note::NoteDocument& document = context.document;

    for (size_t blockIndex = 0; blockIndex < document.blocks.size(); ++blockIndex) {
        const note::BlockNode& block = document.blocks[blockIndex];
        if (!IntersectsRawRange(block.span, lineStart, lineEnd)) continue;
        if (block.kind == note::BlockKind::Heading) {
            cache.headingLevel = std::max(cache.headingLevel, block.level);
            cache.headingPrefixLevel = std::max(cache.headingPrefixLevel, block.level);
        } else if (block.kind == note::BlockKind::HorizontalRule) {
            cache.isHorizontalRuleLine = true;
        } else if (block.kind == note::BlockKind::Table) {
            if (block.table_column_count > 0) {
                enclosingTable = TableRenderLineInfo{
                    TableRenderLineRole::None,
                    context.lines.LineIdForOffset(block.span.start.value),
                    static_cast<size_t>(block.table_column_count),
                };
            }
        } else if (block.kind == note::BlockKind::TableRow) {
            TableRenderLineInfo tableLine;
            if (note_view::AssignTableRenderLineInfo(document, blockIndex, context.lines, &tableLine)) {
                cache.table = tableLine;
            }
        }
    }
    if (!cache.table.active() && enclosingTable.has_value() &&
        note_view::IsMarkdownTableDividerSourceLine(cache.rawLine)) {
        cache.table = *enclosingTable;
        cache.table.role = TableRenderLineRole::Divider;
    }

    for (const auto& inlineNode : document.inlines) {
        if (!IntersectsRawRange(inlineNode.span, lineStart, lineEnd)) continue;
        if (inlineNode.kind == note::InlineKind::Text) {
            lineTextNodes.push_back(&inlineNode);
        } else {
            lineOverlayNodes.push_back(&inlineNode);
        }
    }
    for (const auto& styleSpan : context.document.style_spans) {
        if (IntersectsRawRange(styleSpan.span, lineStart, lineEnd)) {
            lineStyleSpans.push_back(&styleSpan);
        }
    }
    std::stable_sort(lineStyleSpans.begin(), lineStyleSpans.end(), [](const note::StyleSpan* a, const note::StyleSpan* b) {
        size_t lenA = a->span.end > a->span.start ? a->span.end - a->span.start : 0;
        size_t lenB = b->span.end > b->span.start ? b->span.end - b->span.start : 0;
        return lenA > lenB;
    });
    for (const auto& mathSpan : context.document.math_spans) {
        if (IntersectsRawRange(mathSpan.span, lineStart, lineEnd)) {
            lineMathSpans.push_back(&mathSpan);
        }
    }

    std::sort(lineTextNodes.begin(), lineTextNodes.end(), [](const note::InlineNode* lhs, const note::InlineNode* rhs) {
        if (lhs->span.start != rhs->span.start) return lhs->span.start < rhs->span.start;
        return lhs->span.end < rhs->span.end;
    });

    for (const note::InlineNode* inlineNode : lineTextNodes) {
        if (!inlineNode) continue;
        const auto tableCell = note_view::ResolveTableRenderCellBinding(document, inlineNode->parent_block, context.lines);
        if (!tableCell.has_value()) continue;
        cache.table.ownerLineId = tableCell->tableOwnerLineId;
        cache.table.columnCount = tableCell->columnCount;
        cache.table.role = tableCell->header ? TableRenderLineRole::Header : TableRenderLineRole::Body;
        break;
    }

    // In structured-text-only mode, a block formula must remain fully raw.
    // Otherwise the representative hides $$ while its TeX body is painted as
    // ordinary text, which is neither source presentation nor math layout.
    const note::MathSpan* blockMathSpan = context.mathRenderActive
        ? FindBlockMathForRenderLine(lineMathSpans)
        : nullptr;
    if (blockMathSpan) {
        AppendBlockMathRepresentativeSegment(*blockMathSpan, lineStart, lineEnd, &cache);
    }

    if (!blockMathSpan) {
        const auto& markupSettings = context.markupStyle;
        size_t firstVisibleRaw = lineEnd;
        for (const note::InlineNode* inlineNode : lineTextNodes) {
            if (!inlineNode) continue;
            note::Span clipped{
                {std::max(inlineNode->span.start.value, lineStart)},
                {std::min(inlineNode->span.end.value, lineEnd)}
            };
            if (clipped.end <= clipped.start) continue;
            const std::vector<note::Span> visibleSlices =
                note_view::CollectVisibleRawSlicesForNoteDocument(text, clipped, baseFontHeightPx, markupSettings);
            if (!visibleSlices.empty()) {
                firstVisibleRaw = std::min(firstVisibleRaw, visibleSlices.front().start.value);
            }
        }

        if (!cache.table.active() && cache.headingLevel == 0 &&
            firstVisibleRaw > lineStart && firstVisibleRaw <= lineEnd) {
            const std::vector<note::Span> prefixSlices =
                note_view::CollectVisibleRawSlicesForNoteDocument(
                    text, note::Span{lineStart, firstVisibleRaw}, baseFontHeightPx, markupSettings);
            for (const auto& slice : prefixSlices) {
                if (slice.end.value <= slice.start.value) continue;
                const size_t visibleEnd = HideMarkdownOpeningMarkerEnd(text, lineStart, slice.end.value, lineOverlayNodes);
                if (visibleEnd <= slice.start.value) continue;
                Segment seg;
                seg.text = note::DecodeLiteralEscapes(note::DecodeMarkdownBackslashEscapes(
                    text.substr(slice.start.value, visibleEnd - slice.start.value)));
                seg.rawStart = slice.start.value - lineStart;
                seg.rawLen = visibleEnd - slice.start.value;
                if (!seg.text.empty()) {
                    cache.segments.push_back(std::move(seg));
                }
            }
        }

        for (const note::InlineNode* inlineNode : lineTextNodes) {
            if (!inlineNode) continue;
            const auto tableCell = note_view::ResolveTableRenderCellBinding(document, inlineNode->parent_block, context.lines);
            note::Span clipped{
                {std::max(inlineNode->span.start.value, lineStart)},
                {std::min(inlineNode->span.end.value, lineEnd)}
            };
            if (clipped.end <= clipped.start) continue;

            const std::vector<note::Span> visibleSlices =
                note_view::CollectVisibleRawSlicesForNoteDocument(text, clipped, baseFontHeightPx, markupSettings);
            for (const auto& slice : visibleSlices) {
                if (slice.end.value <= slice.start.value) continue;
                std::vector<size_t> cuts{slice.start.value, slice.end.value};
                for (const note::InlineNode* overlay : lineOverlayNodes) {
                    if (!overlay || !IntersectsRawRange(overlay->span, slice.start.value, slice.end.value)) continue;
                    if (overlay->span.start.value > slice.start.value && overlay->span.start.value < slice.end.value) {
                        cuts.push_back(overlay->span.start.value);
                    }
                    if (overlay->span.end.value > slice.start.value && overlay->span.end.value < slice.end.value) {
                        cuts.push_back(overlay->span.end.value);
                    }
                }
                for (const note::StyleSpan* styleSpan : lineStyleSpans) {
                    if (!styleSpan || !IntersectsRawRange(styleSpan->span, slice.start.value, slice.end.value)) continue;
                    if (styleSpan->span.start.value > slice.start.value && styleSpan->span.start.value < slice.end.value) {
                        cuts.push_back(styleSpan->span.start.value);
                    }
                    if (styleSpan->span.end.value > slice.start.value && styleSpan->span.end.value < slice.end.value) {
                        cuts.push_back(styleSpan->span.end.value);
                    }
                }
                for (const note::MathSpan* mathSpan : lineMathSpans) {
                    if (!mathSpan || !IntersectsRawRange(mathSpan->span, slice.start.value, slice.end.value)) continue;
                    if (mathSpan->span.start.value > slice.start.value && mathSpan->span.start.value < slice.end.value) {
                        cuts.push_back(mathSpan->span.start.value);
                    }
                    if (mathSpan->span.end.value > slice.start.value && mathSpan->span.end.value < slice.end.value) {
                        cuts.push_back(mathSpan->span.end.value);
                    }
                }
                std::sort(cuts.begin(), cuts.end());
                cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

                for (size_t i = 0; i + 1 < cuts.size(); ++i) {
                    const size_t segStart = cuts[i];
                    const size_t segEnd = cuts[i + 1];
                    if (segEnd <= segStart) continue;

                    Segment seg;
                    seg.rawStart = segStart - lineStart;
                    seg.rawLen = segEnd - segStart;

                    for (const note::InlineNode* overlay : lineOverlayNodes) {
                        if (!overlay) continue;
                        if (overlay->span.start.value > segStart || overlay->span.end.value < segEnd) continue;
                        switch (overlay->kind) {
                        case note::InlineKind::Emphasis:
                            seg.style.italic = true;
                            break;
                        case note::InlineKind::Strong:
                            seg.style.bold = true;
                            break;
                        case note::InlineKind::Underline:
                            seg.style.underline = true;
                            break;
                        case note::InlineKind::Strike:
                            seg.style.strike = true;
                            break;
                        case note::InlineKind::Link:
                            seg.isMarkdownLink = true;
                            break;
                        case note::InlineKind::Image:
                            seg.isMarkdownLink = true;
                            break;
                        case note::InlineKind::Code:
                            seg.isInlineCode = true;
                            break;
                        default:
                            break;
                        }
                    }

                    for (const note::StyleSpan* styleSpan : lineStyleSpans) {
                        if (!styleSpan) continue;
                        if (styleSpan->span.start.value > segStart || styleSpan->span.end.value < segEnd) continue;
                        note_view::ApplyNoteStyleSpanToStyle(*styleSpan, baseFontHeightPx, &seg.style);
                    }

                    if (tableCell.has_value()) {
                        seg.tableColumn = tableCell->column;
                        seg.tableCellAlign = tableCell->alignment;
                        if (tableCell->header) seg.style.bold = true;
                    }

                    for (const note::MathSpan* mathSpan : lineMathSpans) {
                        if (!mathSpan) continue;
                        if (mathSpan->span.start.value > segStart || mathSpan->span.end.value < segEnd) continue;
                        seg.isMath = true;
                        seg.isMarkupMath = (mathSpan->delimiter == note::MathDelimiter::LegacyMathTag);
                        seg.mathDisplay = (mathSpan->kind == note::MathKind::Block);
                        const size_t contentStart = std::max(mathSpan->content_span.start.value, segStart);
                        const size_t contentEnd = std::min(mathSpan->content_span.end.value, segEnd);
                        if (contentEnd > contentStart) {
                            seg.mathText = text.substr(contentStart, contentEnd - contentStart);
                        }
                        ApplyDefaultMathSegmentLayout(&seg);
                        break;
                    }

                    const std::wstring rawSegment = text.substr(segStart, segEnd - segStart);
                    seg.text = note::DecodeLiteralEscapes(
                        SegmentDecodesMarkdownBackslashEscapes(cache, seg)
                            ? note::DecodeMarkdownBackslashEscapes(rawSegment)
                            : rawSegment);

                    if (!seg.text.empty()) {
                        cache.segments.push_back(std::move(seg));
                    }
                }
            }
        }

        if (cache.segments.empty() && cache.isCodeFenceLine && !cache.rawLine.empty()) {
            Segment seg;
            seg.text = note::DecodeLiteralEscapes(cache.rawLine);
            seg.rawStart = 0;
            seg.rawLen = cache.rawLine.size();
            cache.segments.push_back(std::move(seg));
        }
    }

    for (const auto& seg : cache.segments) {
        if (seg.style.hasFontSize) {
            cache.hasFontSize = true;
            cache.fontSizePx = std::max(cache.fontSizePx, seg.style.fontSizePx);
        }
        if (seg.style.hasLineHeight) {
            cache.hasLineHeight = true;
            cache.lineHeightPermille = std::max(cache.lineHeightPermille,
                                                std::max(1000, seg.style.lineHeightPermille));
        }
    }

    if (fenceState) {
        fenceState->insideFence = insideFence;
        fenceState->activeFenceMarker = activeFenceMarker;
        fenceState->activeFenceLanguage = activeFenceLanguage;
        fenceState->insideCustomContainer = insideCustomContainer;
        fenceState->activeCustomContainerFenceCount = activeCustomContainerFenceCount;
        fenceState->activeCustomContainerKind = activeCustomContainerKind;
    }
    return cache;
}

} // namespace note_view
