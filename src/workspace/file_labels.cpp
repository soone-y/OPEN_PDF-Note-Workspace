#include "workspace/file_labels.h"

#include "core/localization.h"
#include "workspace/file_entry.h"
#include "workspace/list_label_batch.h"

#include <filesystem>

namespace {

std::wstring FileBaseLabel(const FileEntry& file) {
    return workspace_display::FilenameOrPath(std::filesystem::path(file.path));
}

std::wstring FileLabelPrefix(workspace_display::FileLabelKind kind) {
    switch (kind) {
    case workspace_display::FileLabelKind::Pinned:
        return localization::Text(L"main.ui.5581ff31a58e").c_str();
    case workspace_display::FileLabelKind::Search:
        return localization::Text(L"main.ui.709793f5ff93").c_str();
    case workspace_display::FileLabelKind::Hierarchy:
        return localization::Text(L"main.ui.441dd4e29aa1").c_str();
    case workspace_display::FileLabelKind::Regular:
        return {};
    }
    return {};
}

std::wstring FileDisplayLabel(const std::wstring& filePath, const std::wstring& base,
                              const std::wstring& parent) {
    if (filePath.empty()) return L"-";
    const auto kind = workspace_display::FileLabelKindForPath(filePath);
    return workspace_display::WithParentSuffix(FileLabelPrefix(kind) + base, parent);
}

} // namespace

std::wstring FileDisplayLabelForPath(const std::wstring& filePath,
                                    const std::vector<FileEntry>& files) {
    if (filePath.empty()) return L"-";
    const auto base = workspace_display::FilenameOrPath(std::filesystem::path(filePath));
    const auto parent = workspace_display::ParentSuffixForLabel(filePath, base, files,
        FileBaseLabel, [](const FileEntry& item) -> const auto& { return item.path; });
    return FileDisplayLabel(filePath, base, parent);
}

std::vector<std::wstring> FileDisplayLabelsForPaths(const std::vector<FileEntry>& files) {
    const workspace_display::LabelBatch labels(files, FileBaseLabel);
    const auto parents = labels.ParentSuffixes(files, [](const FileEntry& item) -> const auto& { return item.path; });
    std::vector<std::wstring> result;
    result.reserve(files.size());
    for (size_t i = 0; i < files.size(); ++i) {
        result.push_back(FileDisplayLabel(files[i].path, labels.Base(i), parents[i]));
    }
    return result;
}
