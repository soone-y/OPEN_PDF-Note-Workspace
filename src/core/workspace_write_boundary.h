#pragma once

#include "core/identity_path_scope.h"
#include "core/path_safety.h"
#include "core/workspace_layout.h"

#include <windows.h>

#include <filesystem>
#include <string>

// Writes into a workspace must stay inside it. A reparse point (junction,
// symbolic link, mount point) placed inside the workspace could otherwise send
// a write somewhere else, so every existing directory between the workspace
// root and the target is checked before writing. The root's own ancestors are
// judged when the workspace is chosen, not here. Targets outside the workspace
// (the application folder, an explicitly chosen export) are not judged here.
//
// The workspace root is either given by the caller or, for any path inside a
// management folder ("__pdf_note_workspace__"), taken as that folder's parent.
// The second form lets atomic_write judge every management-record write even
// when the caller does not pass a root.
namespace workspace_write_boundary {

// True when target is not inside root, or when no existing component of
// target below root is a reparse point. False also when a component cannot be
// inspected for any reason other than not existing yet.
[[nodiscard]] inline bool NoReparseBelowRoot(const std::filesystem::path& root,
                                             const std::filesystem::path& target) {
    if (root.empty() || target.empty()) return true;
    const auto localRoot = identity_path_scope::LocalPath(root.wstring());
    const auto localTarget = identity_path_scope::LocalPath(target.wstring());
    if (!localRoot || !localTarget) return true;
    if (!identity_path_scope::Below(*localTarget, *localRoot) || *localTarget == *localRoot) return true;
    auto cursor = *localRoot;
    for (const auto& part : localTarget->lexically_relative(*localRoot)) {
        cursor /= part;
        const DWORD attrs = GetFileAttributesW(ToExtendedWin32PathIfAbsoluteLocal(cursor).c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD error = GetLastError();
            return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return false;
    }
    return true;
}

// The workspace that owns path through its management folder, or empty.
[[nodiscard]] inline std::filesystem::path ManagedWorkspaceRootOf(const std::filesystem::path& path) {
    for (auto cursor = path; !cursor.empty() && cursor != cursor.root_path(); cursor = cursor.parent_path()) {
        if (_wcsicmp(cursor.filename().c_str(), workspace_layout::kRootName) == 0) return cursor.parent_path();
        if (cursor.parent_path() == cursor) break;
    }
    return {};
}

// Checks the destination and the temporary and quarantine folders a confirmed
// write may use, against root (when given) and against the workspace of any
// management folder they lie in. On refusal *error names the path.
[[nodiscard]] inline bool Allows(const std::filesystem::path& root,
                                 const std::filesystem::path& dest,
                                 const std::filesystem::path& temp,
                                 const std::filesystem::path& quarantine,
                                 std::wstring* error) {
    for (const auto* path : {&dest, &temp, &quarantine}) {
        if (NoReparseBelowRoot(root, *path) && NoReparseBelowRoot(ManagedWorkspaceRootOf(*path), *path)) continue;
        if (error) *error = L"Refusing to write through a reparse point inside the workspace: " + path->wstring();
        return false;
    }
    return true;
}

} // namespace workspace_write_boundary
