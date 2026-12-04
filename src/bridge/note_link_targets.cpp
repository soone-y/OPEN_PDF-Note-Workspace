#include "bridge/note_link_targets.h"

#include "core/localization.h"
#include "core/note_text_metadata.h"
#include "core/preview_trace.h"
#include "file_output/note_snapshot.h"
#include "note/note_file_policy.h"
#include "note/note_load_decode.h"
#include "note/note_workspace_service.h"
#include "workspace/file_entry.h"

#include <filesystem>
#include <utility>

namespace note_link_targets {

std::optional<note::SemanticLinkTargetResolution> FindInOtherNotes(
    const std::vector<FileEntry>& files, const WorkspaceConfig& config,
    note::NoteWorkspaceService& service, const std::wstring& linkId,
    const std::wstring& skipPath, const std::wstring& sourcePath,
    std::optional<std::size_t> sourcePos) {
    if (linkId.empty()) return std::nullopt;
    const std::wstring skipKey = note::NoteNavigationPathKey(skipPath);
    const std::wstring sourceKey = note::NoteNavigationPathKey(sourcePath);
    for (const auto& file : files) {
        if (file.path.empty()) continue;
        const std::wstring candidateKey = note::NoteNavigationPathKey(file.path);
        if (!skipKey.empty() && candidateKey == skipKey) continue;
        if (note::ContentKindForNotePath(file.path) != note::NoteContentKind::Markdown) continue;

        auto snapshot = note_snapshot::LoadLatestTextSnapshot(file.path);
        if (!snapshot.ok) continue;
        text_encoding::DecodedText decoded;
        std::wstring decodeError;
        const wchar_t* errorTextId = nullptr;
        if (!note_load_decode::Decode(file.path, snapshot.bytes, &decoded, &decodeError, &errorTextId)) {
            preview_trace::Append(L"LoadLatestNoteTextSnapshot",
                                  L"decode_failed path=" + file.path + L" err=" + localization::Text(errorTextId));
            continue;
        }

        const auto localExclude = !sourceKey.empty() && candidateKey == sourceKey
            ? sourcePos : std::nullopt;
        auto metadata = BuildNoteTextMetadata(config, std::filesystem::path(snapshot.targetPath).filename().wstring());
        const auto index = service.ResolveIndex(
            snapshot.identity, snapshot.targetPath, std::move(metadata),
            std::move(decoded.text), note::NoteContentKind::Markdown);
        if (!index) continue;
        const auto anchorPos = note::FindWorkspaceLinkIdAnchor(*index, linkId, localExclude);
        if (!anchorPos) continue;
        if (note_snapshot::IsStageSource(snapshot.source)) {
            preview_trace::Append(L"FindNoteTargetForLinkId", L"found_in_stage path=" + snapshot.targetPath);
        }
        return note::SemanticLinkTargetResolution{
            snapshot.targetPath.empty() ? file.path : std::move(snapshot.targetPath),
            snapshot.identity, *anchorPos};
    }
    return std::nullopt;
}

} // namespace note_link_targets
