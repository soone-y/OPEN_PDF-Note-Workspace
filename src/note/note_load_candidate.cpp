#include "note/note_load_candidate.h"

#include "file_output/note_snapshot.h"
#include "note/note_load_decode.h"

#include <filesystem>
#include <utility>

namespace note {
namespace {

// A stage that predates this process is a recovery candidate. Stages written
// after startup belong to the current editing session and can be resumed
// without asking the user again.
const std::filesystem::file_time_type g_noteRecoveryProcessStartTime =
    std::filesystem::file_time_type::clock::now();

bool IsNoteStageCreatedDuringCurrentProcess(const std::filesystem::path& stagePath) {
    if (stagePath.empty()) return false;
    std::error_code ec;
    const auto writeTime = std::filesystem::last_write_time(stagePath, ec);
    return !ec && writeTime >= g_noteRecoveryProcessStartTime;
}

} // namespace

NoteLoadChoice ChooseNoteLoadSourceFromStorage(const note_snapshot::TextStorageSnapshot& storageSnapshot,
                                              bool hasCachedEditForTarget) {
    const bool diskOk = storageSnapshot.diskOk;
    const bool stageResolved = storageSnapshot.hasStage && storageSnapshot.stageResolved;
    const bool stageMatchesDisk = stageResolved && diskOk && storageSnapshot.stageBytes == storageSnapshot.diskBytes;
    const bool stageCreatedInProcess = stageResolved && !stageMatchesDisk &&
        IsNoteStageCreatedDuringCurrentProcess(storageSnapshot.stagePath);
    return ChooseNoteLoadSource(
        {diskOk, stageResolved, stageMatchesDisk, hasCachedEditForTarget, stageCreatedInProcess});
}

NoteLoadCandidateResult PrepareNoteLoadCandidate(const std::wstring& path,
                                                 const note_snapshot::TextStorageSnapshot& storageSnapshot,
                                                 bool useStage) {
    const auto& bytes = useStage ? storageSnapshot.stageBytes : storageSnapshot.diskBytes;
    text_encoding::DecodedText decoded;
    const wchar_t* errorTextId = nullptr;
    if (!note_load_decode::Decode(path, bytes, &decoded, nullptr, &errorTextId)) {
        return {std::nullopt, errorTextId};
    }
    const auto snapshot = useStage
        ? BuildSnapshotIdentity(storageSnapshot.noteIdentity.note_id,
              storageSnapshot.stageContentRevision, storageSnapshot.stagePersistenceRevision, bytes)
        : SnapshotIdentity{storageSnapshot.noteIdentity.note_id, 0,
              storageSnapshot.diskPersistenceRevision, storageSnapshot.diskContentFingerprint};
    return {NoteLoadCandidate{std::move(decoded), snapshot, useStage,
                              useStage ? storageSnapshot.stageRestoreView : std::nullopt}};
}

} // namespace note
