#pragma once

#include "core/annot_tool_definition.h"

#include <array>
#include <string>
#include <vector>

enum class AnnotToolUiState { Enabled, Disabled, Hidden };

using AnnotToolUiStates = std::array<AnnotToolUiState, kToolModeCount>;

struct AnnotToolUiConfigCandidate {
    std::vector<ToolMode> order;
    // Indexed by ToolMode, independently of the display order.
    AnnotToolUiStates states{};
};

[[nodiscard]] AnnotToolUiStates DefaultAnnotToolModeUiStates();
[[nodiscard]] AnnotToolUiConfigCandidate ReadAnnotToolUiConfig(const std::string& setupJson);
[[nodiscard]] AnnotToolUiConfigCandidate PrepareAnnotToolUiConfig(AnnotToolUiConfigCandidate candidate);
[[nodiscard]] std::string DefaultAnnotToolUiSetupJsonFields();

// Update the working copy of setup.json after the caller's auto-update policy accepts it.
[[nodiscard]] bool UpdateAnnotToolUiSetupJson(std::string& json, const std::vector<ToolMode>& order,
                                              const std::array<AnnotToolUiState, kToolModeCount>& states);

[[nodiscard]] const std::vector<ToolMode>& AnnotToolModeUiOrder();
[[nodiscard]] AnnotToolUiState AnnotToolModeUiStateFor(ToolMode mode);
[[nodiscard]] AnnotToolUiState AnnotToolFamilyUiStateFor(AnnotToolFamily family);
[[nodiscard]] AnnotToolUiStates GetAnnotToolModeUiStates();
void PublishAnnotToolUiConfig(AnnotToolUiConfigCandidate preparedConfig);
void LoadAnnotToolUiConfigFromSetupJson(const std::string& setupJson);
