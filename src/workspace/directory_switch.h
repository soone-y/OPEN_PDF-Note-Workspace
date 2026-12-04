#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace workspace {

enum class DirectorySwitchResult {
    Ready,
    NoteSaveStopped,
    UnsafeTarget,
    UnavailableTarget,
    StagedChangesStopped,
};

struct DirectorySwitchPreparation {
    std::function<bool()> saveCurrentNote;
    std::function<bool()> checkTargetScope;
    std::function<bool()> verifyWritable;
    std::function<bool()> prepareStagedChanges;
};

// All operations run synchronously in order. The caller owns the selection
// and may publish it only on Ready. Work already completed keeps its result.
[[nodiscard]] DirectorySwitchResult PrepareDirectorySwitch(
    const DirectorySwitchPreparation& preparation);

[[nodiscard]] std::optional<std::filesystem::path> SafeSessionDestination(
    const std::wstring& lecturePath, const std::wstring& sessionPath);

} // namespace workspace
