#pragma once

#include <cstdint>

namespace note {

enum class NoteLoadChoice {
    Disk,
    DiscardRedundantStage,
    Stage,
    AskAboutStage,
    Unavailable,
};

struct NoteLoadFacts {
    bool diskReadable;
    bool stageResolved;
    bool stageMatchesDisk;
    bool cachedEditor;
    bool stageCreatedInProcess;
};

[[nodiscard]] NoteLoadChoice ChooseNoteLoadSource(const NoteLoadFacts& facts) noexcept;
[[nodiscard]] bool IsStaleNoteLoad(bool targetsCurrentPath, bool reloadingMovedNote, bool usingStage,
                                   std::uint64_t loadedRevision, std::uint64_t currentRevision) noexcept;

} // namespace note
