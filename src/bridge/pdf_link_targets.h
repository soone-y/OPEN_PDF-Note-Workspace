#pragma once

#include "core/annot_types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct FileEntry;

namespace pdf_link_targets {

[[nodiscard]] const Annotation* FindMarker(const std::vector<Annotation>& annotations,
                                           std::wstring_view linkId);

struct StoredTarget {
    std::wstring path;
    Annotation annotation;
};

[[nodiscard]] std::optional<StoredTarget> FindInOtherPdfs(
    const std::vector<FileEntry>& files, std::wstring_view currentPdf, std::wstring_view linkId,
    bool (*pathExists)(const std::filesystem::path&));

} // namespace pdf_link_targets
