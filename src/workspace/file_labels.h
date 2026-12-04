#pragma once

#include <string>
#include <vector>

struct FileEntry;

namespace workspace_display {

enum class FileLabelKind { Regular, Pinned, Search, Hierarchy };

// Reads the current UI-thread file-list state.
[[nodiscard]] FileLabelKind FileLabelKindForPath(const std::wstring& filePath);

} // namespace workspace_display

[[nodiscard]] std::wstring FileDisplayLabelForPath(const std::wstring& filePath,
                                                   const std::vector<FileEntry>& files);
[[nodiscard]] std::vector<std::wstring> FileDisplayLabelsForPaths(const std::vector<FileEntry>& files);
