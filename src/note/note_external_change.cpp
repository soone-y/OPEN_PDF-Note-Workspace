#include "note/note_external_change.h"

#include <utility>

namespace note {
namespace {
bool SameStamp(const NoteFileStamp& first, const NoteFileStamp& second) noexcept {
    return first.size == second.size && first.modifiedMs == second.modifiedMs;
}
} // namespace

void NoteExternalChangeTracker::Clear() {
    *this = {};
}

void NoteExternalChangeTracker::SetBaseline(std::wstring pathKey, NoteFileStamp stamp) {
    baseline_ = stamp;
    pathKey_ = std::move(pathKey);
    missingAcknowledged_ = false;
    acknowledgedChange_.reset();
}

bool NoteExternalChangeTracker::HasBaselineFor(std::wstring_view pathKey) const noexcept {
    return baseline_.has_value() && pathKey_ == pathKey;
}

void NoteExternalChangeTracker::Retarget(std::wstring pathKey) {
    pathKey_ = std::move(pathKey);
}

NoteExternalChangeAction NoteExternalChangeTracker::Observe(std::optional<NoteFileStamp> stamp) noexcept {
    if (!baseline_) return NoteExternalChangeAction::Unchanged;
    if (!stamp) {
        return missingAcknowledged_ ? NoteExternalChangeAction::KnownChange
                                    : NoteExternalChangeAction::PromptMissing;
    }
    missingAcknowledged_ = false;
    if (SameStamp(*stamp, *baseline_)) {
        acknowledgedChange_.reset();
        return NoteExternalChangeAction::Unchanged;
    }
    if (acknowledgedChange_ && SameStamp(*stamp, *acknowledgedChange_)) {
        return NoteExternalChangeAction::KnownChange;
    }
    return NoteExternalChangeAction::PromptChanged;
}

void NoteExternalChangeTracker::RecordMissingPrompt(bool retry) noexcept {
    missingAcknowledged_ = !retry;
}

void NoteExternalChangeTracker::RecordChangedPrompt(NoteFileStamp stamp, bool retry) noexcept {
    if (retry) acknowledgedChange_.reset();
    else acknowledgedChange_ = stamp;
}

} // namespace note
