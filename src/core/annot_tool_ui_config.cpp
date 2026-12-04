#include "core/annot_tool_ui_config.h"
#include "core/json_fields.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <utility>

namespace {
using json_fields::ParseJsonStringArrayField;
using json_fields::RemoveJsonStringOrArrayField;
using json_fields::ReplaceOrInsertJsonArrayField;

static const char* AnnotToolUiStateKey(AnnotToolUiState s) {
    switch (s) {
    case AnnotToolUiState::Enabled:  return "enabled";
    case AnnotToolUiState::Disabled: return "disabled";
    case AnnotToolUiState::Hidden:   return "hidden";
    default:                         return "enabled";
    }
}

static bool AnnotToolUiStateFromKey(std::string key, AnnotToolUiState& out) {
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (key == "enabled" || key == "on" || key == "show") { out = AnnotToolUiState::Enabled; return true; }
    if (key == "disabled" || key == "off" || key == "gray" || key == "grey") { out = AnnotToolUiState::Disabled; return true; }
    if (key == "hidden" || key == "hide") { out = AnnotToolUiState::Hidden; return true; }
    return false;
}

static std::string BuildAnnotToolModeOrderArrayJson(const std::vector<ToolMode>& order) {
    std::ostringstream oss;
    oss << "[";
    bool first = true;
    for (ToolMode mode : order) {
        const char* k = AnnotToolModeKey(mode);
        if (!k || !*k) continue;
        if (!first) oss << ", ";
        first = false;
        oss << "\"" << k << "\"";
    }
    oss << "]";
    return oss.str();
}

static std::string BuildAnnotToolModeStateArrayJson(
    const std::array<AnnotToolUiState, kToolModeCount>& states) {
    std::ostringstream oss;
    oss << "[";
    bool first = true;
    for (ToolMode mode : DefaultAnnotToolModeUiOrder()) {
        const char* k = AnnotToolModeKey(mode);
        if (!k || !*k) continue;
        if (!first) oss << ", ";
        first = false;
        int idx = static_cast<int>(mode);
        AnnotToolUiState s = (idx >= 0 && idx < kToolModeCount)
            ? states[static_cast<size_t>(idx)]
            : AnnotToolUiState::Enabled;
        oss << "\"" << k << ":" << AnnotToolUiStateKey(s) << "\"";
    }
    oss << "]";
    return oss.str();
}

static AnnotToolUiConfigCandidate g_annotToolUiConfig{
    DefaultAnnotToolModeUiOrder(), DefaultAnnotToolModeUiStates()};

} // namespace

AnnotToolUiStates DefaultAnnotToolModeUiStates() {
    AnnotToolUiStates s{};
    s.fill(AnnotToolUiState::Enabled);
    return s;
}

AnnotToolUiConfigCandidate ReadAnnotToolUiConfig(const std::string& setupJson) {
    AnnotToolUiConfigCandidate candidate;
    candidate.states = DefaultAnnotToolModeUiStates();
    const auto modeOrderKeys = ParseJsonStringArrayField(setupJson, "annotToolModeOrder");
    for (const auto& k : modeOrderKeys) {
        ToolMode mode{};
        if (AnnotToolModeFromKey(k, mode)) {
            candidate.order.push_back(mode);
        }
    }

    const auto modeStateEntries = ParseJsonStringArrayField(setupJson, "annotToolModeState");
    for (const auto& entry : modeStateEntries) {
        size_t sep = entry.find(':');
        if (sep == std::string::npos) sep = entry.find('=');
        if (sep == std::string::npos) continue;
        std::string k = entry.substr(0, sep);
        std::string v = entry.substr(sep + 1);
        ToolMode mode{};
        AnnotToolUiState s{};
        if (!AnnotToolModeFromKey(k, mode)) continue;
        if (!AnnotToolUiStateFromKey(v, s)) continue;
        int idx = static_cast<int>(mode);
        if (idx < 0 || idx >= kToolModeCount) continue;
        candidate.states[static_cast<size_t>(idx)] = s;
    }

    return candidate;
}

AnnotToolUiConfigCandidate PrepareAnnotToolUiConfig(AnnotToolUiConfigCandidate candidate) {
    std::array<bool, kToolModeCount> seen{};
    std::vector<ToolMode> order;
    order.reserve(kToolModeCount);
    const auto appendUnseen = [&](const std::vector<ToolMode>& modes) {
        for (ToolMode mode : modes) {
            const int idx = static_cast<int>(mode);
            if (idx < 0 || idx >= kToolModeCount || seen[static_cast<size_t>(idx)]) continue;
            seen[static_cast<size_t>(idx)] = true;
            order.push_back(mode);
        }
    };
    appendUnseen(candidate.order);
    appendUnseen(DefaultAnnotToolModeUiOrder());
    candidate.order = std::move(order);
    if (std::none_of(candidate.states.begin(), candidate.states.end(),
                     [](AnnotToolUiState state) { return state == AnnotToolUiState::Enabled; })) {
        candidate.states[static_cast<size_t>(ToolMode::Select)] = AnnotToolUiState::Enabled;
    }
    return candidate;
}

std::string DefaultAnnotToolUiSetupJsonFields() {
    return "  \"annotToolModeOrder\": " + BuildAnnotToolModeOrderArrayJson(DefaultAnnotToolModeUiOrder()) +
           ",\n  \"annotToolModeState\": " + BuildAnnotToolModeStateArrayJson(DefaultAnnotToolModeUiStates()) +
           "\n";
}

bool UpdateAnnotToolUiSetupJson(std::string& json, const std::vector<ToolMode>& order,
                               const std::array<AnnotToolUiState, kToolModeCount>& states) {
    bool changed = false;
    changed |= RemoveJsonStringOrArrayField(json, "annotToolUiStructure");
    changed |= RemoveJsonStringOrArrayField(json, "annotToolOrder");
    changed |= RemoveJsonStringOrArrayField(json, "annotToolState");
    changed |= ReplaceOrInsertJsonArrayField(json, "annotToolModeOrder", BuildAnnotToolModeOrderArrayJson(order));
    changed |= ReplaceOrInsertJsonArrayField(json, "annotToolModeState", BuildAnnotToolModeStateArrayJson(states));
    return changed;
}

const std::vector<ToolMode>& AnnotToolModeUiOrder() {
    return g_annotToolUiConfig.order;
}

AnnotToolUiState AnnotToolModeUiStateFor(ToolMode mode) {
    int idx = static_cast<int>(mode);
    if (idx < 0 || idx >= kToolModeCount) return AnnotToolUiState::Enabled;
    return g_annotToolUiConfig.states[static_cast<size_t>(idx)];
}

AnnotToolUiStates GetAnnotToolModeUiStates() {
    return g_annotToolUiConfig.states;
}

void PublishAnnotToolUiConfig(AnnotToolUiConfigCandidate preparedConfig) {
    g_annotToolUiConfig = std::move(preparedConfig);
}

AnnotToolUiState AnnotToolFamilyUiStateFor(AnnotToolFamily family) {
    bool anyEnabled = false;
    bool anyDisabled = false;
    for (ToolMode mode : AnnotToolModeUiOrder()) {
        if (AnnotToolFamilyForMode(mode) != family) continue;
        AnnotToolUiState state = AnnotToolModeUiStateFor(mode);
        if (state == AnnotToolUiState::Enabled) anyEnabled = true;
        else if (state == AnnotToolUiState::Disabled) anyDisabled = true;
    }
    if (anyEnabled) return AnnotToolUiState::Enabled;
    if (anyDisabled) return AnnotToolUiState::Disabled;
    return AnnotToolUiState::Hidden;
}

void LoadAnnotToolUiConfigFromSetupJson(const std::string& setupJson) {
    PublishAnnotToolUiConfig(PrepareAnnotToolUiConfig(ReadAnnotToolUiConfig(setupJson)));
}
