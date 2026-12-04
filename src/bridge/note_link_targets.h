#pragma once

#include "note/note_semantic_index.h"

#include <optional>
#include <string>
#include <vector>

struct FileEntry;
struct WorkspaceConfig;
namespace note { class NoteWorkspaceService; }

namespace note_link_targets {

[[nodiscard]] std::optional<note::SemanticLinkTargetResolution> FindInOtherNotes(
    const std::vector<FileEntry>& files, const WorkspaceConfig& config,
    note::NoteWorkspaceService& service, const std::wstring& linkId,
    const std::wstring& skipPath, const std::wstring& sourcePath,
    std::optional<std::size_t> sourcePos);

} // namespace note_link_targets
