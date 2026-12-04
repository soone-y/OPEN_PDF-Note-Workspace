#pragma once

#include "note/note_identity.h"
#include "note/note_presentation.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace note_view {

struct LineCache;
struct TableRenderLineInfo;
struct Segment;
class RenderLineStore;

struct TableRenderCellBinding {
    uint64_t tableOwnerLineId = 0;
    size_t columnCount = 0;
    int column = -1;
    note::TableCellAlign alignment = note::TableCellAlign::Default;
    bool header = false;
};

[[nodiscard]] bool AssignTableRenderLineInfo(const note::NoteDocument& document,
                                             size_t rowBlockIndex, const RenderLineStore& lines,
                                             TableRenderLineInfo* out);
[[nodiscard]] std::optional<TableRenderCellBinding> ResolveTableRenderCellBinding(
    const note::NoteDocument& document, size_t cellBlockIndex, const RenderLineStore& lines);
[[nodiscard]] bool IsMarkdownTableDividerSourceLine(std::wstring_view line);

struct TableRenderLayoutEntry {
    uint64_t ownerLineId = 0;
    note::NoteTableLayout layout;
    // A Markdown delimiter has no visible cell segment and therefore cannot
    // supply its own indentation. Every grid row instead uses the first
    // content row's resolved offset, published with the measured layout.
    int leftIndentPx = 0;
};

// Per-row data derived from the same glyph widths as the table layout.  It
// makes each table segment lookup O(1), even if a cell has many style runs.
struct TableRenderRowGeometry {
    const TableRenderLayoutEntry* table = nullptr;
    std::vector<int> prior_content_widths_px;
    std::vector<int> content_widths_px;
};

struct TableRenderMetrics {
    note::NoteDerivedSnapshotIdentity sourceIdentity{};
    HFONT baseFont = nullptr;
    int baseFontHeight = 0;
    int spaceWidth = 0;
    int dpi = 96;
};

// A synchronous measurement borrows the view's drawing context during a rebuild or row lookup.
struct TableSegmentMeasurement {
    const void* context;
    int (*advance)(const void*, const LineCache&, const Segment&);
};

class TableRenderLayoutCache {
public:
    void Reset();
    [[nodiscard]] const TableRenderLayoutEntry* Find(uint64_t ownerLineId) const;
    [[nodiscard]] bool ReadyFor(const TableRenderMetrics& metrics) const noexcept;
    [[nodiscard]] bool Rebuild(const TableRenderMetrics& metrics, RenderLineStore& lines,
                               const TableSegmentMeasurement& measurement,
                               int (*resolveIndent)(const LineCache&));
    [[nodiscard]] bool BuildRowGeometry(const LineCache& cache, const TableSegmentMeasurement& measurement,
                                        TableRenderRowGeometry* out) const;

private:
    [[nodiscard]] bool Matches(const TableRenderMetrics& metrics) const noexcept;
    TableRenderMetrics metrics_;
    // The paint path reads the publication and never measures the collection.
    bool layoutsValid = false;
    std::vector<TableRenderLayoutEntry> entries;
    std::unordered_map<uint64_t, size_t> entryIndices;
};

[[nodiscard]] bool ResolveTableSegmentX(const TableRenderRowGeometry& geometry, const LineCache& cache,
                                        size_t segmentIndex, int tableLeftX, int* outX);

} // namespace note_view
