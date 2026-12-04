#pragma once

#include "core/annot_tool_definition.h"
#include "core/constants.h"

#include <windows.h>

struct WorkspaceConfig;

namespace line_tool_styles {

struct StrokeStyle {
    COLORREF color = RGB(255, 140, 0);
    double widthPt = 2.0;
    double alpha = kLineAlphaDefault;
};

struct State {
    bool share = true;
    StrokeStyle line{};
    StrokeStyle arrow{};
    StrokeStyle wave{};
};

[[nodiscard]] const State& Current();
void Publish(const State& styles);
void ApplyConfig(const WorkspaceConfig& config);
void SaveToConfig(WorkspaceConfig& config);

[[nodiscard]] const StrokeStyle* ForMode(ToolMode mode);
[[nodiscard]] bool SetColor(ToolMode mode, COLORREF color);
[[nodiscard]] bool SetWidth(ToolMode mode, double widthPt);
[[nodiscard]] bool SetAlpha(ToolMode mode, double alpha);

} // namespace line_tool_styles
