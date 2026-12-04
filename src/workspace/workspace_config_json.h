#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct WorkspaceConfig;

namespace workspace_config_json {

inline constexpr std::uint64_t kMaxWorkspaceJsonBytes = 512ull * 1024ull; // DoS guard

[[nodiscard]] bool LooksLikeWorkspaceJson(const std::string& json);
[[nodiscard]] bool WorkspaceJsonHasUnknownTopLevelFields(
    const std::string& json, std::vector<std::string>* outUnknown = nullptr);

// The caller supplies validated JSON and owns the settings candidate.
void Apply(const std::string& json, WorkspaceConfig& config);
[[nodiscard]] std::optional<std::string> Serialize(const WorkspaceConfig& config,
                                                  const std::wstring& defaultFontFace);
[[nodiscard]] std::wstring NormalizeNoteBgSource(const std::wstring& source);
[[nodiscard]] std::wstring NormalizeLineDashStyle(const std::wstring& mode);

} // namespace workspace_config_json
