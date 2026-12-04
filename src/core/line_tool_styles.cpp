#include "core/line_tool_styles.h"

#include "core/workspace_config.h"

#include <algorithm>

namespace line_tool_styles {
namespace {

State g_styles;

StrokeStyle* MutableStyleForMode(ToolMode mode) {
    if (AnnotToolUsesGeometry(mode, AnnotToolGeometry::Line)) return &g_styles.line;
    if (IsArrowAnnotToolMode(mode)) return g_styles.share ? &g_styles.line : &g_styles.arrow;
    if (IsWaveAnnotToolMode(mode)) return g_styles.share ? &g_styles.line : &g_styles.wave;
    return nullptr;
}

void ApplyStroke(StrokeStyle& stroke, COLORREF color, double widthPt, double alpha) {
    stroke.color = color;
    if (widthPt > 0.0) stroke.widthPt = widthPt;
    if (alpha > 0.0) stroke.alpha = alpha;
}

} // namespace

const State& Current() {
    return g_styles;
}

void Publish(const State& styles) {
    g_styles = styles;
}

void ApplyConfig(const WorkspaceConfig& config) {
    g_styles.share = config.lineToolsShareStyle;
    ApplyStroke(g_styles.line, config.lineColor, config.lineWidthPt, config.lineAlpha);
    ApplyStroke(g_styles.arrow, config.arrowColor, config.arrowWidthPt, config.arrowAlpha);
    ApplyStroke(g_styles.wave, config.waveColor, config.waveWidthPt, config.waveAlpha);
}

void SaveToConfig(WorkspaceConfig& config) {
    config.lineToolsShareStyle = g_styles.share;
    config.lineWidthPt = g_styles.line.widthPt;
    config.arrowWidthPt = g_styles.arrow.widthPt;
    config.waveWidthPt = g_styles.wave.widthPt;
    config.lineAlpha = g_styles.line.alpha;
    config.arrowAlpha = g_styles.arrow.alpha;
    config.waveAlpha = g_styles.wave.alpha;
    config.lineColor = g_styles.line.color;
    config.arrowColor = g_styles.arrow.color;
    config.waveColor = g_styles.wave.color;
}

const StrokeStyle* ForMode(ToolMode mode) {
    return MutableStyleForMode(mode);
}

bool SetColor(ToolMode mode, COLORREF color) {
    auto* style = MutableStyleForMode(mode);
    if (!style) return false;
    style->color = color;
    return true;
}

bool SetWidth(ToolMode mode, double widthPt) {
    auto* style = MutableStyleForMode(mode);
    if (!style) return false;
    style->widthPt = widthPt;
    return true;
}

bool SetAlpha(ToolMode mode, double alpha) {
    auto* style = MutableStyleForMode(mode);
    if (!style) return false;
    style->alpha = std::clamp(alpha, 0.05, 1.0);
    return true;
}

} // namespace line_tool_styles
