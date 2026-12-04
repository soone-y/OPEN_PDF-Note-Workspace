#include "note_view/note_segment_layout.h"

#include "note_view/note_render_line_store.h"
#include "note_view/note_table_render_layout.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace note_view {
namespace {

// The rounded background is part of inline code's occupied geometry, not an
// overlay on adjacent prose. Account for both internal side pads in every
// flow calculation so following punctuation cannot be painted inside it.
static int InlineCodeChipHorizontalPaddingPx(const LineCache& cache,
                                             const Segment& seg,
                                             int baseFontHeight) {
    if (!seg.isInlineCode || cache.isCodeBlockLine || seg.text.empty()) return 0;
    return std::max(3, std::max(1, baseFontHeight) / 4);
}

static bool SameAnchoredLayout(const Segment& a, const Segment& b) {
    return a.style.anchor == b.style.anchor &&
           a.style.anchorOffsetChars == b.style.anchorOffsetChars;
}

static int ClampCoordinate(std::int64_t x) {
    return static_cast<int>(std::clamp<std::int64_t>(x, std::numeric_limits<int>::min(),
                                                    std::numeric_limits<int>::max()));
}

} // namespace

bool SegmentUsesAnchoredLayout(const Segment& seg) {
    return seg.style.anchor != HorizontalAnchor::None;
}

int SegmentFlowAdvanceWidth(const LineCache& cache,
                            const Segment& seg,
                            int baseFontHeight,
                            int contentWidth) {
    const int width = std::max(0, contentWidth);
    const int pad = InlineCodeChipHorizontalPaddingPx(cache, seg, baseFontHeight);
    if (pad <= 0 || width > std::numeric_limits<int>::max() - pad * 2) {
        return pad <= 0 ? width : std::numeric_limits<int>::max();
    }
    return width + pad * 2;
}

static int MeasureAnchoredRunWidth(const LineCache& cache,
                                   std::size_t startIndex,
                                   int baseFontHeight,
                                   const SegmentLayoutMeasurement& measure) {
    const Segment& first = cache.segments[startIndex];
    int width = 0;
    for (std::size_t i = startIndex; i < cache.segments.size(); ++i) {
        const Segment& seg = cache.segments[i];
        if (!SameAnchoredLayout(first, seg)) break;
        const int contentWidth = measure.contentWidth(measure.context, cache, seg);
        const int flowWidth = SegmentFlowAdvanceWidth(cache, seg, baseFontHeight, contentWidth);
        if (width > std::numeric_limits<int>::max() - flowWidth) {
            return std::numeric_limits<int>::max();
        }
        width += flowWidth;
    }
    return width;
}

int ResolveAnchoredSegmentX(const LineCache& cache, std::size_t segmentIndex,
                            const SegmentLayoutMetrics& metrics,
                            const SegmentLayoutMeasurement& measure) {
    if (segmentIndex >= cache.segments.size()) return 0;
    const Segment& segment = cache.segments[segmentIndex];
    if (!SegmentUsesAnchoredLayout(segment)) return 0;
    const int width = MeasureAnchoredRunWidth(cache, segmentIndex, metrics.baseFontHeight, measure);
    std::int64_t x = static_cast<std::int64_t>(segment.style.anchorOffsetChars) * metrics.spaceWidth -
                     metrics.scrollX;
    const std::int64_t freeSpace = static_cast<std::int64_t>(std::max(0, metrics.viewportWidth)) - width;
    if (segment.style.anchor == HorizontalAnchor::Center) x += freeSpace / 2;
    if (segment.style.anchor == HorizontalAnchor::Right) {
        // The ink can extend past GDI's advance width.
        x += freeSpace - metrics.rightInkPadding;
    }
    for (std::size_t i = segmentIndex; i > 0; --i) {
        const Segment& previous = cache.segments[i - 1];
        if (!SameAnchoredLayout(previous, segment)) break;
        if (previous.text.empty()) continue;
        const int contentWidth = measure.contentWidth(measure.context, cache, previous);
        x += SegmentFlowAdvanceWidth(cache, previous, metrics.baseFontHeight, contentWidth);
    }
    return ClampCoordinate(x);
}

bool BuildRenderedLineSegments(const LineCache& cache, int baseX,
                               const SegmentLayoutMetrics& metrics,
                               const SegmentLayoutMeasurement& measure,
                               const TableRenderRowGeometry* tableRow,
                               int* flowEndX,
                               std::vector<RenderedSegmentPlacement>* placements) {
    std::int64_t runX = 0;
    placements->reserve(cache.segments.size());
    for (std::size_t index = 0; index < cache.segments.size(); ++index) {
        const Segment& segment = cache.segments[index];
        if (segment.text.empty()) continue;
        const int width = measure.contentWidth(measure.context, cache, segment);
        const int pad = InlineCodeChipHorizontalPaddingPx(cache, segment, metrics.baseFontHeight);
        if (segment.tableColumn >= 0) {
            int tableX = 0;
            if (!tableRow || !ResolveTableSegmentX(*tableRow, cache, index, baseX, &tableX)) return false;
            placements->push_back({&segment, ClampCoordinate(static_cast<std::int64_t>(tableX) + pad), width});
            continue;
        }
        const bool anchored = SegmentUsesAnchoredLayout(segment);
        std::int64_t x = static_cast<std::int64_t>(baseX) + runX;
        if (anchored) {
            x = ResolveAnchoredSegmentX(cache, index, metrics, measure);
        } else if (runX == 0 && pad == 0) {
            x += measure.firstGlyphBearing(measure.context, cache, segment);
        }
        x += pad;
        placements->push_back({&segment, ClampCoordinate(x), width});
        if (!anchored) {
            runX += SegmentFlowAdvanceWidth(cache, segment, metrics.baseFontHeight, width);
            // Glyph extents include left-bearing alignment as well as the inline chip's trailing pad.
            *flowEndX = std::max(*flowEndX, ClampCoordinate(x + width + pad));
        }
    }
    return true;
}

} // namespace note_view
