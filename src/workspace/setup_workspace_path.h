#pragma once

#include <filesystem>
#include <optional>

namespace setup_workspace_path {

struct StoredRoot {
    std::filesystem::path path;
    bool relative;

    [[nodiscard]] const char* Mode() const noexcept { return relative ? "relative" : "absolute"; }
};

// Keep the path and the JSON mode from the same resolution.
[[nodiscard]] StoredRoot ForStorage(const std::filesystem::path& exeDir,
                                    const std::filesystem::path& workspaceRoot);

[[nodiscard]] std::optional<std::filesystem::path> FindFallback(
    const std::filesystem::path& exeDir, const std::filesystem::path& targetPath);

} // namespace setup_workspace_path
