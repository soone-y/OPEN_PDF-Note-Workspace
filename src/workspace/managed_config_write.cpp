#include "workspace/managed_config_write.h"

#include "core/save_operation_state.h"
#include "core/workspace_layout.h"
#include "diagnostics/normal_operations.h"

namespace workspace_config {

bool AtomicWriteUtf8WithWorkspaceDirs(const std::filesystem::path& dest,
                                      std::string_view utf8,
                                      const std::filesystem::path& workspaceRoot,
                                      std::wstring* err) {
    SaveOperationGuard guard;
    std::filesystem::path preferredTmp;
    std::filesystem::path quarantineDir;
    if (!workspaceRoot.empty()) {
        preferredTmp = workspace_layout::Tmp(workspaceRoot);
        quarantineDir = workspace_layout::Failed(workspaceRoot);
    }
    return write_checks::ObservedWriteUtf8(workspaceRoot, dest, utf8, preferredTmp, quarantineDir, err);
}

} // namespace workspace_config
