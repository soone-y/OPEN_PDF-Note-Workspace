#include "bridge/pdf_link_targets.h"

#include "clrop/bridge.h"
#include "file_output/file_output.h"
#include "workspace/file_entry.h"

namespace pdf_link_targets {

const Annotation* FindMarker(const std::vector<Annotation>& annotations, std::wstring_view linkId) {
    if (linkId.empty()) return nullptr;
    for (const auto& annotation : annotations) {
        if (annotation.type == Annotation::Type::LinkMarker && annotation.linkId == linkId) {
            return &annotation;
        }
    }
    return nullptr;
}

std::optional<StoredTarget> FindInOtherPdfs(
    const std::vector<FileEntry>& files, std::wstring_view currentPdf, std::wstring_view linkId,
    bool (*pathExists)(const std::filesystem::path&)) {
    if (linkId.empty()) return std::nullopt;
    for (const auto& file : files) {
        if (file.path.empty() || !file.isPdf || file.path == currentPdf) continue;

        std::wstring error;
        std::vector<Annotation> annotations;
        const auto staged = file_output::FindLatestStagedClropPathForPdf(file.path);
        bool loaded = false;
        if (!staged.empty()) {
            loaded = file_output::LoadResolvedStagedAnnotations(file.path, staged, &annotations, &error);
            if (!loaded) annotations.clear();
        }
        if (!loaded) {
            const std::wstring clropPath = clrop_bridge::ClropPathForPdf(file.path);
            if (clropPath.empty() || !pathExists(std::filesystem::path(clropPath))) continue;
            bool mismatch = false;
            if (!clrop_bridge::LoadAnnotations(clropPath, file.path, annotations, mismatch, nullptr, error,
                                               clrop_bridge::LoadAnnotationsValidation::None)) {
                continue;
            }
        }
        if (const auto* marker = FindMarker(annotations, linkId)) {
            return StoredTarget{file.path, *marker};
        }
    }
    return std::nullopt;
}

} // namespace pdf_link_targets
