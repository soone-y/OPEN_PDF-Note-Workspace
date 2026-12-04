#include "note_view/note_table_render_layout.h"

#include "note_view/note_render_line_store.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace note_view {

static constexpr size_t kInvalidTableRenderBlock = std::numeric_limits<size_t>::max();

static size_t FindTableRenderAncestor(const note::NoteDocument& document,
                                      size_t blockIndex,
                                      note::BlockKind kind) {
    size_t current = blockIndex;
    for (size_t depth = 0; current < document.blocks.size() && depth < document.blocks.size(); ++depth) {
        if (document.blocks[current].kind == kind) return current;
        current = document.blocks[current].parent;
    }
    return kInvalidTableRenderBlock;
}

bool AssignTableRenderLineInfo(const note::NoteDocument& document,
                               size_t rowBlockIndex, const RenderLineStore& lines,
                               TableRenderLineInfo* out) {
    if (!out || rowBlockIndex >= document.blocks.size() ||
        document.blocks[rowBlockIndex].kind != note::BlockKind::TableRow) {
        return false;
    }
    const size_t tableBlockIndex = FindTableRenderAncestor(
        document, rowBlockIndex, note::BlockKind::Table);
    if (tableBlockIndex == kInvalidTableRenderBlock) return false;
    const note::BlockNode& table = document.blocks[tableBlockIndex];
    if (table.table_column_count <= 0) return false;

    out->ownerLineId = lines.LineIdForOffset(table.span.start.value);
    if (out->ownerLineId == 0) return false;
    out->columnCount = static_cast<size_t>(table.table_column_count);
    out->role = (FindTableRenderAncestor(document, rowBlockIndex, note::BlockKind::TableHead) !=
                 kInvalidTableRenderBlock)
        ? TableRenderLineRole::Header
        : TableRenderLineRole::Body;
    return true;
}

std::optional<TableRenderCellBinding> ResolveTableRenderCellBinding(
    const note::NoteDocument& document,
    size_t cellBlockIndex, const RenderLineStore& lines) {
    if (cellBlockIndex >= document.blocks.size()) return std::nullopt;
    const note::BlockNode& cell = document.blocks[cellBlockIndex];
    if (cell.kind != note::BlockKind::TableHeaderCell &&
        cell.kind != note::BlockKind::TableCell) {
        return std::nullopt;
    }
    const size_t rowBlockIndex = cell.parent;
    if (rowBlockIndex >= document.blocks.size() ||
        document.blocks[rowBlockIndex].kind != note::BlockKind::TableRow) {
        return std::nullopt;
    }

    TableRenderLineInfo lineInfo;
    if (!AssignTableRenderLineInfo(document, rowBlockIndex, lines, &lineInfo)) return std::nullopt;
    int column = 0;
    for (size_t index = 0; index < document.blocks.size(); ++index) {
        const note::BlockNode& candidate = document.blocks[index];
        if (candidate.parent != rowBlockIndex ||
            (candidate.kind != note::BlockKind::TableHeaderCell &&
             candidate.kind != note::BlockKind::TableCell)) {
            continue;
        }
        if (index == cellBlockIndex) {
            if (column < 0 || static_cast<size_t>(column) >= lineInfo.columnCount) {
                return std::nullopt;
            }
            return TableRenderCellBinding{
                lineInfo.ownerLineId,
                lineInfo.columnCount,
                column,
                cell.table_cell_align,
                cell.kind == note::BlockKind::TableHeaderCell,
            };
        }
        if (column == std::numeric_limits<int>::max()) return std::nullopt;
        ++column;
    }
    return std::nullopt;
}

bool IsMarkdownTableDividerSourceLine(std::wstring_view line) {
    bool hasDash = false;
    bool hasPipe = false;
    for (wchar_t ch : line) {
        if (ch == L'-') {
            hasDash = true;
        } else if (ch == L'|') {
            hasPipe = true;
        } else if (ch != L':' && ch != L' ' && ch != L'\t') {
            return false;
        }
    }
    return hasDash && hasPipe;
}

void TableRenderLayoutCache::Reset() {
    metrics_ = {};
    layoutsValid = false;
    entries.clear();
    entryIndices.clear();
}

bool TableRenderLayoutCache::Matches(const TableRenderMetrics& metrics) const noexcept {
    return metrics_.sourceIdentity == metrics.sourceIdentity && metrics_.baseFont == metrics.baseFont &&
           metrics_.baseFontHeight == metrics.baseFontHeight && metrics_.spaceWidth == metrics.spaceWidth &&
           metrics_.dpi == metrics.dpi;
}

bool TableRenderLayoutCache::ReadyFor(const TableRenderMetrics& metrics) const noexcept {
    return Matches(metrics) && layoutsValid;
}

const TableRenderLayoutEntry* TableRenderLayoutCache::Find(uint64_t ownerLineId) const {
    const auto found = entryIndices.find(ownerLineId);
    if (found == entryIndices.end() ||
        found->second >= entries.size()) {
        return nullptr;
    }
    return &entries[found->second];
}

bool TableRenderLayoutCache::Rebuild(const TableRenderMetrics& metrics, RenderLineStore& lines,
                                     const TableSegmentMeasurement& measurement,
                                     int (*resolveIndent)(const LineCache&)) {
    if (!measurement.advance || !resolveIndent || metrics.spaceWidth <= 0) return false;
    if (Matches(metrics)) return layoutsValid;
    const int spaceWidth = metrics.spaceWidth;
    struct PendingTable {
        uint64_t ownerLineId = 0;
        size_t columnCount = 0;
        int leftIndentPx = 0;
        bool hasContentRowIndent = false;
        bool invalid = false;
        std::vector<note::NoteTableColumnMeasure> cellMeasures;
    };
    std::vector<PendingTable> pending;
    std::unordered_map<uint64_t, size_t> pendingIndices;
    auto findOrCreate = [&pending, &pendingIndices](const TableRenderLineInfo& table) -> PendingTable* {
        const auto found = pendingIndices.find(table.ownerLineId);
        if (found != pendingIndices.end()) {
            if (found->second >= pending.size()) return nullptr;
            PendingTable& candidate = pending[found->second];
            if (candidate.columnCount != table.columnCount) candidate.invalid = true;
            return &candidate;
        }
        const size_t nextIndex = pending.size();
        pending.push_back(PendingTable{table.ownerLineId, table.columnCount});
        if (!pendingIndices.emplace(table.ownerLineId, nextIndex).second) {
            pending.back().invalid = true;
        }
        return &pending.back();
    };

    const std::optional<std::vector<RenderLineStore::SnapshotEntry>> renderEntries =
        lines.SnapshotEntries();
    if (!renderEntries.has_value()) return false;
    for (const RenderLineStore::SnapshotEntry& entry : *renderEntries) {
        if (!entry.cache) return false;
        const LineCache& cache = *entry.cache;
        if (!cache.table.active()) continue;
        PendingTable* table = findOrCreate(cache.table);
        if (!table || table->columnCount == 0 || table->columnCount > 256) {
            if (table) table->invalid = true;
            continue;
        }
        // A table's visual origin belongs to its first content row, not to
        // the Markdown delimiter. Publishing it alongside the column layout
        // avoids per-row remeasurement in WM_PAINT and makes every border and
        // cell share the exact same X coordinate.
        if (!table->hasContentRowIndent && cache.table.role != TableRenderLineRole::Divider) {
            const int indentChars = resolveIndent(cache);
            if (indentChars < 0 || indentChars > std::numeric_limits<int>::max() / spaceWidth) {
                table->invalid = true;
                continue;
            }
            table->leftIndentPx = indentChars * spaceWidth;
            table->hasContentRowIndent = true;
        }

        std::vector<int64_t> cellWidths(table->columnCount, 0);
        for (const Segment& seg : cache.segments) {
            if (seg.tableColumn < 0) continue;
            const size_t column = static_cast<size_t>(seg.tableColumn);
            if (column >= table->columnCount) {
                table->invalid = true;
                break;
            }
            const int width = measurement.advance(measurement.context, cache, seg);
            if (width < 0 || cellWidths[column] > std::numeric_limits<int>::max() - width) {
                table->invalid = true;
                break;
            }
            cellWidths[column] += width;
        }
        if (table->invalid) continue;
        for (size_t column = 0; column < cellWidths.size(); ++column) {
            table->cellMeasures.push_back(note::NoteTableColumnMeasure{
                column, static_cast<int>(cellWidths[column])});
        }
    }

    TableRenderLayoutCache next;
    next.metrics_ = metrics;
    next.entries.reserve(pending.size());
    next.entryIndices.reserve(pending.size());
    const int cappedSpaceWidth = std::min(
        std::numeric_limits<int>::max() / 4, std::max(1, spaceWidth));
    const int minimumCellWidth = cappedSpaceWidth * 4;
    const int cellPadding = std::clamp(spaceWidth / 2 + spaceWidth % 2, 3, 24);
    next.layoutsValid = true;
    for (const PendingTable& table : pending) {
        note::NoteTableLayout layout;
        if (!table.invalid && table.hasContentRowIndent) {
            note::NoteTableLayoutInput input;
            input.column_count = table.columnCount;
            input.minimum_content_width_px = minimumCellWidth;
            input.cell_horizontal_padding_px = cellPadding;
            input.border_width_px = 1;
            input.cell_measures = table.cellMeasures;
            layout = note::ResolveNoteTableLayout(input);
        }
        const size_t entryIndex = next.entries.size();
        const bool inserted = next.entryIndices.emplace(table.ownerLineId, entryIndex).second;
        if (!inserted || !layout.valid) next.layoutsValid = false;
        next.entries.push_back(TableRenderLayoutEntry{
            table.ownerLineId, std::move(layout), table.leftIndentPx});
    }
    if (!next.entries.empty() && next.layoutsValid) {
        // Verify all entries once before publish. WM_PAINT only reads this
        // cached result and never walks the table collection.
        next.layoutsValid = std::all_of(next.entries.begin(), next.entries.end(),
                                        [](const TableRenderLayoutEntry& entry) {
                                            return entry.layout.valid;
                                        });
    }
    *this = std::move(next);
    return layoutsValid;
}

static note::NoteTableCellAlignment ResolveTableCellAlignment(
    note::TableCellAlign alignment) noexcept {
    switch (alignment) {
    case note::TableCellAlign::Center:
        return note::NoteTableCellAlignment::Center;
    case note::TableCellAlign::Right:
        return note::NoteTableCellAlignment::Right;
    case note::TableCellAlign::Left:
    case note::TableCellAlign::Default:
    default:
        return note::NoteTableCellAlignment::Left;
    }
}

bool TableRenderLayoutCache::BuildRowGeometry(const LineCache& cache,
                                               const TableSegmentMeasurement& measurement,
                                               TableRenderRowGeometry* out) const {
    if (!out || !measurement.advance || !cache.table.active()) {
        return false;
    }
    const TableRenderLayoutEntry* table = Find(cache.table.ownerLineId);
    if (!table || !table->layout.valid) return false;

    TableRenderRowGeometry next;
    next.table = table;
    next.prior_content_widths_px.assign(cache.segments.size(), 0);
    next.content_widths_px.assign(table->layout.columns.size(), 0);
    for (size_t index = 0; index < cache.segments.size(); ++index) {
        const Segment& candidate = cache.segments[index];
        if (candidate.text.empty()) continue;
        if (candidate.tableColumn < 0) return false;
        const size_t columnIndex = static_cast<size_t>(candidate.tableColumn);
        if (columnIndex >= next.content_widths_px.size()) return false;
        const int width = measurement.advance(measurement.context, cache, candidate);
        if (width < 0 ||
            next.content_widths_px[columnIndex] > std::numeric_limits<int>::max() - width) {
            return false;
        }
        next.prior_content_widths_px[index] = next.content_widths_px[columnIndex];
        next.content_widths_px[columnIndex] += width;
    }
    *out = std::move(next);
    return true;
}

bool ResolveTableSegmentX(const TableRenderRowGeometry& geometry,
                                 const LineCache& cache,
                                 size_t segmentIndex,
                                 int tableLeftX,
                                 int* outX) {
    if (!outX || !geometry.table || segmentIndex >= cache.segments.size() ||
        segmentIndex >= geometry.prior_content_widths_px.size() ||
        !cache.table.active()) {
        return false;
    }
    const Segment& segment = cache.segments[segmentIndex];
    if (segment.tableColumn < 0) return false;
    const size_t columnIndex = static_cast<size_t>(segment.tableColumn);
    if (!geometry.table->layout.valid || columnIndex >= geometry.table->layout.columns.size() ||
        columnIndex >= geometry.content_widths_px.size()) {
        return false;
    }
    const note::NoteTableColumnLayout& column = geometry.table->layout.columns[columnIndex];
    const int contentOffset = note::ResolveNoteTableCellContentOffset(
        column, geometry.content_widths_px[columnIndex],
        ResolveTableCellAlignment(segment.tableCellAlign));
    const int64_t x = static_cast<int64_t>(tableLeftX) + column.content_x_px +
        contentOffset + geometry.prior_content_widths_px[segmentIndex];
    if (x < std::numeric_limits<int>::min() || x > std::numeric_limits<int>::max()) return false;
    *outX = static_cast<int>(x);
    return true;
}

} // namespace note_view
