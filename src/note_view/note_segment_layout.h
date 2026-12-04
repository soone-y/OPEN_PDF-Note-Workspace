#pragma once

#include <cstddef>
#include <vector>

namespace note_view {

struct LineCache;
struct Segment;
struct TableRenderRowGeometry;

struct RenderedSegmentPlacement {
    const Segment* segment = nullptr;
    int x = 0;
    int width = 0;
};

struct SegmentLayoutMetrics {
    int baseFontHeight;
    int spaceWidth;
    int viewportWidth;
    int scrollX;
    int rightInkPadding;
};

struct SegmentLayoutMeasurement {
    const void* context;
    int (*contentWidth)(const void*, const LineCache&, const Segment&);
    int (*firstGlyphBearing)(const void*, const LineCache&, const Segment&);
};

[[nodiscard]] bool SegmentUsesAnchoredLayout(const Segment& segment);
[[nodiscard]] int SegmentFlowAdvanceWidth(const LineCache& cache, const Segment& segment,
                                          int baseFontHeight, int contentWidth);
[[nodiscard]] int ResolveAnchoredSegmentX(const LineCache& cache, std::size_t segmentIndex,
                                         const SegmentLayoutMetrics& metrics,
                                         const SegmentLayoutMeasurement& measure);

[[nodiscard]] bool BuildRenderedLineSegments(const LineCache& cache, int baseX,
                                             const SegmentLayoutMetrics& metrics,
                                             const SegmentLayoutMeasurement& measure,
                                             const TableRenderRowGeometry* tableRow,
                                             int* flowEndX,
                                             std::vector<RenderedSegmentPlacement>* placements);

} // namespace note_view
