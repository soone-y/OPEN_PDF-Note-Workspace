#include "core/annot_tool_styles.h"

#include "core/line_tool_styles.h"
#include "core/workspace_config.h"

#include <algorithm>

namespace {
annot_tool_styles::State g_styles;
}

namespace annot_tool_styles {

const State& Current() {
    return g_styles;
}

void Publish(const State& styles) {
    g_styles = styles;
}

void ApplyConfig(const WorkspaceConfig& config) {
    if (config.freehandWidthPt > 0.0) g_styles.freehandWidthPt = config.freehandWidthPt;
    if (config.markerFreeWidthPt > 0.0) g_styles.markerFreeWidthPt = config.markerFreeWidthPt;
    if (config.markerTextWidthPt > 0.0) g_styles.markerTextWidthPt = config.markerTextWidthPt;
    if (config.eraserWidthPt > 0.0) g_styles.eraserWidthPt = config.eraserWidthPt;
    if (config.markerAlpha > 0.0) g_styles.markerAlpha = config.markerAlpha;
    if (config.freehandAlpha > 0.0) g_styles.freehandAlpha = config.freehandAlpha;
    if (config.shapeAlpha >= 0.0) g_styles.shapeAlpha = std::clamp(config.shapeAlpha, 0.0, 1.0);
    g_styles.textColor = config.textColor;
    g_styles.freehandColor = config.freehandColor;
    g_styles.markerFreeColor = config.markerFreeColor;
    g_styles.markerTextColor = config.markerTextColor;
    g_styles.shapeColor = config.shapeColor;
}

void SaveToConfig(WorkspaceConfig& config) {
    config.freehandWidthPt = g_styles.freehandWidthPt;
    config.markerFreeWidthPt = g_styles.markerFreeWidthPt;
    config.markerTextWidthPt = g_styles.markerTextWidthPt;
    config.eraserWidthPt = g_styles.eraserWidthPt;
    config.markerAlpha = g_styles.markerAlpha;
    config.freehandAlpha = g_styles.freehandAlpha;
    config.shapeAlpha = g_styles.shapeAlpha;
    config.textColor = g_styles.textColor;
    config.freehandColor = g_styles.freehandColor;
    config.markerFreeColor = g_styles.markerFreeColor;
    config.markerTextColor = g_styles.markerTextColor;
    config.shapeColor = g_styles.shapeColor;
}

void SaveForNewWorkspace(WorkspaceConfig& config) {
    SaveToConfig(config);
    const State defaults;
    config.freehandWidthPt = (g_styles.freehandWidthPt > 0.0) ? g_styles.freehandWidthPt : defaults.freehandWidthPt;
    config.markerFreeWidthPt = (g_styles.markerFreeWidthPt > 0.0) ? g_styles.markerFreeWidthPt : defaults.markerFreeWidthPt;
    config.markerTextWidthPt = (g_styles.markerTextWidthPt > 0.0) ? g_styles.markerTextWidthPt : defaults.markerTextWidthPt;
    config.eraserWidthPt = (g_styles.eraserWidthPt > 0.0) ? g_styles.eraserWidthPt : defaults.eraserWidthPt;
    config.markerAlpha = (g_styles.markerAlpha > 0.0) ? g_styles.markerAlpha : defaults.markerAlpha;
    config.freehandAlpha = std::clamp(g_styles.freehandAlpha, 0.05, 1.0);
    config.shapeAlpha = std::clamp(g_styles.shapeAlpha, 0.0, 1.0);
}

std::optional<COLORREF> ColorForMode(ToolMode mode) {
    if (const auto* style = line_tool_styles::ForMode(mode)) return style->color;
    if (AnnotToolUsesGeometry(mode, AnnotToolGeometry::Shape)) return g_styles.shapeColor;
    switch (mode) {
    case ToolMode::TextBox:    return g_styles.textColor;
    case ToolMode::MarkerFree:
        return g_styles.markerFreeColor;
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerTextColor:
    case ToolMode::MarkerText: return g_styles.markerTextColor;
    case ToolMode::Freehand:   return g_styles.freehandColor;
    default:
        return std::nullopt;
    }
}

} // namespace annot_tool_styles

void StoreToolColorForMode(ToolMode mode, COLORREF color) {
    if (line_tool_styles::SetColor(mode, color)) return;
    if (AnnotToolUsesGeometry(mode, AnnotToolGeometry::Shape)) {
        g_styles.shapeColor = color;
        return;
    }
    switch (mode) {
    case ToolMode::TextBox:    g_styles.textColor = color; break;
    case ToolMode::MarkerFree: g_styles.markerFreeColor = color; break;
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerTextColor:
    case ToolMode::MarkerText: g_styles.markerTextColor = color; break;
    case ToolMode::Freehand:   g_styles.freehandColor = color; break;
    default: break;
    }
}

double ToolWidthPtForMode(ToolMode mode) {
    if (const auto* style = line_tool_styles::ForMode(mode)) return style->widthPt;
    switch (mode) {
    case ToolMode::MarkerFree:
        return g_styles.markerFreeWidthPt;
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerText:
        return g_styles.markerTextWidthPt;
    case ToolMode::Freehand:
        return g_styles.freehandWidthPt;
    case ToolMode::Eraser:
        return g_styles.eraserWidthPt;
    default:
        return 0.0;
    }
}

void StoreToolWidthPtForMode(ToolMode mode, double pt) {
    if (line_tool_styles::SetWidth(mode, pt)) return;
    switch (mode) {
    case ToolMode::MarkerFree:
        g_styles.markerFreeWidthPt = pt;
        break;
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerText:
        g_styles.markerTextWidthPt = pt;
        break;
    case ToolMode::Freehand:
        g_styles.freehandWidthPt = pt;
        break;
    case ToolMode::Eraser:
        g_styles.eraserWidthPt = std::clamp(pt, 1.0, 80.0);
        break;
    default:
        break;
    }
}

double ToolAlphaForMode(ToolMode mode) {
    if (const auto* style = line_tool_styles::ForMode(mode)) return std::clamp(style->alpha, 0.05, 1.0);
    if (AnnotToolUsesGeometry(mode, AnnotToolGeometry::Shape)) {
        return std::clamp(g_styles.shapeAlpha, 0.0, 1.0);
    }
    switch (mode) {
    case ToolMode::MarkerText:
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerFree:
        return std::clamp(g_styles.markerAlpha, 0.05, 1.0);
    case ToolMode::Freehand:
        return std::clamp(g_styles.freehandAlpha, 0.05, 1.0);
    default:
        return 1.0;
    }
}

void StoreToolAlphaForMode(ToolMode mode, double alpha) {
    if (line_tool_styles::SetAlpha(mode, alpha)) return;
    if (AnnotToolUsesGeometry(mode, AnnotToolGeometry::Shape)) {
        g_styles.shapeAlpha = std::clamp(alpha, 0.0, 1.0);
        return;
    }
    switch (mode) {
    case ToolMode::MarkerText:
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerFree:
        alpha = std::clamp(alpha, 0.05, 1.0);
        g_styles.markerAlpha = alpha;
        break;
    case ToolMode::Freehand:
        g_styles.freehandAlpha = std::clamp(alpha, 0.05, 1.0);
        break;
    default:
        break;
    }
}
