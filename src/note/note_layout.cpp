#include "note_layout.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace note {

NoteLayoutLineMetrics FitMeasuredLineSpacing(
    NoteLayoutLineMetrics metrics, const NoteLineSpacingBasis& basis,
    int measuredAscentPx, int measuredDescentPx, int specialLinePad) {
    if (metrics.exact_line_height_px > 0) return metrics;

    const int basePx = basis.paragraph_height_px;
    const int baseLineHeight = basis.font_height_px;
    const int baseAscent = basis.font_ascent_px;
    const int baseDescent = std::max(1, baseLineHeight - baseAscent);
    const int innerPad = std::max(1, baseLineHeight / 12);
    constexpr int renderYOffset = 1;
    constexpr int maxTopPercent = 95;
    constexpr int maxPermille = 7000;
    const int configTopPercent = basis.top_margin_percent;
    int permille = metrics.line_height_permille;
    const int requestedFontPx = metrics.max_font_px;

    const auto ceilDiv = [](int numerator, int divisor) {
        return (numerator <= 0 || divisor <= 0) ? 0 : (numerator + divisor - 1) / divisor;
    };

    const bool lineExtendsBaseMetrics =
        (measuredAscentPx > baseAscent) || (measuredDescentPx > baseDescent) ||
        (requestedFontPx > baseLineHeight);
    const int visualSafetyPad = lineExtendsBaseMetrics
        ? std::max(1, baseLineHeight / 10)
        : 0;
    const int totalVisualPad = visualSafetyPad + specialLinePad;
    const int paddedAscent = std::max(1, measuredAscentPx + totalVisualPad);
    const int paddedDescent = std::max(1, measuredDescentPx + totalVisualPad);

    metrics.visual_ascent_px = paddedAscent;
    metrics.visual_descent_px = paddedDescent;

    int requiredTop = paddedAscent - baseAscent - innerPad - renderYOffset + 1;
    int baseBottom = std::max(0, baseLineHeight - baseAscent - innerPad - renderYOffset);
    int requiredBottom = paddedDescent - baseBottom + 1;
    requiredTop = std::max(0, requiredTop);
    requiredBottom = std::max(0, requiredBottom);

    int chosenPercent = 0;
    int minExtra = 0;
    if (requiredTop > 0 || requiredBottom > 0) {
        if (requiredTop > 0 && requiredBottom > 0) {
            int totalRequired = requiredTop + requiredBottom;
            chosenPercent = std::clamp(
                static_cast<int>(std::lround(static_cast<double>(requiredTop) * 100.0 /
                                             static_cast<double>(totalRequired))),
                5, maxTopPercent);
        } else if (requiredTop > 0) {
            chosenPercent = maxTopPercent;
        } else {
            chosenPercent = 5;
        }
        int bottomPercent = std::max(1, 100 - chosenPercent);
        int needTopExtra = ceilDiv(requiredTop * 100, chosenPercent);
        int needBottomExtra = ceilDiv(requiredBottom * 100, bottomPercent);
        minExtra = std::max(needTopExtra, needBottomExtra);
    }

    if (minExtra > 0 && permille <= 1000) {
        // Enable "margin distribution" mode so we can bias extra space toward the top.
        permille = 1001;
    }

    int targetPx = basePx;
    if (permille > 1000) {
        int want = static_cast<int>(std::lround(
            static_cast<double>(basePx) * static_cast<double>(permille) / 1000.0));
        targetPx = std::max(targetPx, want);
    }
    targetPx = std::max(targetPx, requestedFontPx);
    if (minExtra > 0) {
        targetPx = std::max(targetPx, baseLineHeight + minExtra);
    }
    targetPx = std::max(targetPx, paddedAscent + paddedDescent + 1);

    if (chosenPercent > 0 && chosenPercent != configTopPercent) {
        metrics.top_margin_percent_override = chosenPercent;
    } else if (chosenPercent == 0 && configTopPercent != 0) {
        metrics.top_margin_percent_override = 0;
    }

    metrics.max_font_px = std::max(metrics.max_font_px, targetPx);

    if (basePx > 0 && permille > 1000) {
        int needPermille = static_cast<int>(std::ceil(static_cast<double>(targetPx) * 1000.0 /
                                                      static_cast<double>(basePx)));
        needPermille = std::clamp(needPermille, 1001, maxPermille);
        permille = std::max(permille, needPermille);
    }
    metrics.line_height_permille = permille;
    return metrics;
}

bool operator==(const NoteLayoutLineMetrics& lhs,
                const NoteLayoutLineMetrics& rhs) {
    return lhs.line_height_permille == rhs.line_height_permille &&
           lhs.max_font_px == rhs.max_font_px &&
           lhs.exact_line_height_px == rhs.exact_line_height_px &&
           lhs.top_margin_percent_override == rhs.top_margin_percent_override &&
           lhs.visual_ascent_px == rhs.visual_ascent_px &&
           lhs.visual_descent_px == rhs.visual_descent_px;
}

bool operator!=(const NoteLayoutLineMetrics& lhs,
                const NoteLayoutLineMetrics& rhs) {
    return !(lhs == rhs);
}

bool NoteLayoutMetricsSnapshot::Matches(
    NoteDerivedSnapshotIdentity identity) const {
    return source_identity.valid() && source_identity == identity;
}

void NoteLayoutMetricsSnapshot::Commit(
    NoteDerivedSnapshotIdentity identity,
    std::vector<NoteLayoutLineMetrics> nextLines) {
    source_identity = identity;
    lines = std::move(nextLines);
}

void NoteLayoutMetricsSnapshot::Reset() {
    source_identity = {};
    lines.clear();
}

bool SameParagraphSpacing(const NoteLayoutLineMetrics& lhs,
                          const NoteLayoutLineMetrics& rhs) {
    return lhs.line_height_permille == rhs.line_height_permille &&
           lhs.max_font_px == rhs.max_font_px &&
           lhs.exact_line_height_px == rhs.exact_line_height_px;
}

bool SameParagraphSpacing(const std::vector<NoteLayoutLineMetrics>& lhs,
                          const std::vector<NoteLayoutLineMetrics>& rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (size_t i = 0; i < lhs.size(); ++i) {
        if (!SameParagraphSpacing(lhs[i], rhs[i])) return false;
    }
    return true;
}

bool SameVisualMetrics(const NoteLayoutLineMetrics& lhs,
                       const NoteLayoutLineMetrics& rhs) {
    return lhs.top_margin_percent_override == rhs.top_margin_percent_override &&
           lhs.visual_ascent_px == rhs.visual_ascent_px &&
           lhs.visual_descent_px == rhs.visual_descent_px;
}

bool SameVisualMetrics(const std::vector<NoteLayoutLineMetrics>& lhs,
                       const std::vector<NoteLayoutLineMetrics>& rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (size_t i = 0; i < lhs.size(); ++i) {
        if (!SameVisualMetrics(lhs[i], rhs[i])) return false;
    }
    return true;
}

bool CanAdvanceLayoutSnapshot(const NoteLayoutMetricsSnapshot& previous,
                              NoteDerivedSnapshotIdentity nextIdentity) {
    return previous.source_identity.valid() && nextIdentity.valid() &&
           previous.source_identity.note_id == nextIdentity.note_id &&
           previous.source_identity.source_revision <= nextIdentity.source_revision;
}

bool LayoutMetricsUnchangedOutsideRange(
    const std::vector<NoteLayoutLineMetrics>& before,
    const std::vector<NoteLayoutLineMetrics>& after,
    size_t first,
    size_t last) {
    if (before.size() != after.size() || first > last || last >= after.size()) {
        return false;
    }
    for (size_t line = 0; line < after.size(); ++line) {
        if (line >= first && line <= last) continue;
        if (before[line] != after[line]) return false;
    }
    return true;
}

} // namespace note
