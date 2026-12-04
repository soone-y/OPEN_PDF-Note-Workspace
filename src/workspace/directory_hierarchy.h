#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

enum class DirectoryHierarchyItemKind {
    Info,
    ParentFolder,
    Folder,
    Pdf,
    Image,
    Note,
    Clrop
};

struct DirectoryHierarchyItem {
    std::wstring text;
    std::wstring path;
    DirectoryHierarchyItemKind kind = DirectoryHierarchyItemKind::Info;
};

[[nodiscard]] bool IsPotentialNetworkPath(const std::filesystem::path& path);
[[nodiscard]] bool IsClropFilePath(const std::filesystem::path& path);
[[nodiscard]] std::wstring DirectoryHierarchyDisplayName(const std::filesystem::path& path);
[[nodiscard]] std::vector<DirectoryHierarchyItem> BuildDirectoryHierarchyItems(const std::filesystem::path& root);
[[nodiscard]] std::optional<std::vector<DirectoryHierarchyItem>> ReadDirectoryHierarchyFolder(
    const std::filesystem::path& root, const std::filesystem::path& directory);
