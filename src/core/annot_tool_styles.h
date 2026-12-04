#pragma once

#include "core/annot_tool_definition.h"
#include "core/constants.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <optional>

struct WorkspaceConfig;

namespace annot_tool_styles {

struct State {
    double freehandWidthPt = 2.5;
    double markerFreeWidthPt = 8.0;
    double markerTextWidthPt = 4.0;
    double eraserWidthPt = 4.0;
    double markerAlpha = kMarkerAlphaDefault;
    double freehandAlpha = 1.0;
    double shapeAlpha = 0.35;
    COLORREF textColor = RGB(255, 140, 0);
    COLORREF freehandColor = RGB(255, 140, 0);
    COLORREF markerFreeColor = RGB(255, 140, 0);
    COLORREF markerTextColor = RGB(255, 140, 0);
    COLORREF shapeColor = RGB(255, 140, 0);
};

[[nodiscard]] const State& Current();
void Publish(const State& styles);
void ApplyConfig(const WorkspaceConfig& config);
void SaveToConfig(WorkspaceConfig& config);
void SaveForNewWorkspace(WorkspaceConfig& config);

[[nodiscard]] std::optional<COLORREF> ColorForMode(ToolMode mode);

} // namespace annot_tool_styles

void StoreToolColorForMode(ToolMode mode, COLORREF color);
double ToolWidthPtForMode(ToolMode mode);
void StoreToolWidthPtForMode(ToolMode mode, double pt);
double ToolAlphaForMode(ToolMode mode);
void StoreToolAlphaForMode(ToolMode mode, double alpha);
