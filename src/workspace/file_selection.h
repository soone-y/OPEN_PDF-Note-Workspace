#pragma once

#include "workspace/file_entry.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace workspace {

std::optional<std::filesystem::file_time_type> TryLastWriteTime(const std::filesystem::path& path);

// Prefer the highest stem match, then the newest readable timestamp.
// Candidates with equal rank and timestamps keep their original ordering.
std::wstring BestMatchByStem(const std::filesystem::path& anchor,
                             const std::vector<FileEntry>& candidates);

} // namespace workspace
