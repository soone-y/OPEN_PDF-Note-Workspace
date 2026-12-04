#include "workspace/directory_switch.h"
#include "core/identity_path_scope.h"

namespace workspace {

DirectorySwitchResult PrepareDirectorySwitch(const DirectorySwitchPreparation& preparation) {
    if (!preparation.saveCurrentNote()) return DirectorySwitchResult::NoteSaveStopped;
    if (!preparation.checkTargetScope()) return DirectorySwitchResult::UnsafeTarget;
    if (!preparation.verifyWritable()) return DirectorySwitchResult::UnavailableTarget;
    if (!preparation.prepareStagedChanges()) return DirectorySwitchResult::StagedChangesStopped;
    return DirectorySwitchResult::Ready;
}

std::optional<std::filesystem::path> SafeSessionDestination(
    const std::wstring& lecturePath, const std::wstring& sessionPath) {
    const auto lecture = identity_path_scope::LocalPath(lecturePath);
    auto session = identity_path_scope::LocalPath(sessionPath);
    if (!lecture || !session ||
        (*session != *lecture && !identity_path_scope::Below(*session, *lecture)) ||
        !identity_path_scope::NoReparseAncestors(*session)) {
        return std::nullopt;
    }
    return session;
}

} // namespace workspace
