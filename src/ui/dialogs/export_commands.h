#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <vector>

struct WorkspaceConfig;
struct PageCache;

namespace export_commands {

// The caller owns the active window, current document, and menu state.
// Returns true when the interactive export path requires a menu refresh.
[[nodiscard]] bool Run(HWND owner, UINT id, const WorkspaceConfig& config,
                       const std::vector<PageCache>& pages, bool hasPdf, bool hasNote);

} // namespace export_commands
