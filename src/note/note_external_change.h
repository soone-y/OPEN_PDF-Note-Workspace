#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace note {

struct NoteFileStamp {
    std::uint64_t size = 0;
    std::int64_t modifiedMs = 0;
};

enum class NoteExternalChangeAction {
    Unchanged,
    KnownChange,
    PromptMissing,
    PromptChanged,
};

class NoteExternalChangeTracker {
public:
    void Clear();
    void SetBaseline(std::wstring pathKey, NoteFileStamp stamp);
    [[nodiscard]] bool HasBaselineFor(std::wstring_view pathKey) const noexcept;
    // Preserve observations when a committed move preserves the document.
    void Retarget(std::wstring pathKey);
    [[nodiscard]] NoteExternalChangeAction Observe(std::optional<NoteFileStamp> stamp) noexcept;
    void RecordMissingPrompt(bool retry) noexcept;
    void RecordChangedPrompt(NoteFileStamp stamp, bool retry) noexcept;

private:
    std::optional<NoteFileStamp> baseline_;
    std::wstring pathKey_;
    bool missingAcknowledged_ = false;
    std::optional<NoteFileStamp> acknowledgedChange_;
};

} // namespace note
