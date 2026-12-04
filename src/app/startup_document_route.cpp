#include "app/startup_document_route.h"

#include "app/startup_instance.h"
#include "core/app_core.h"
#include "workspace/navigation_paths.h"

#include <utility>

namespace startup_document_route {

Target Resolve(const std::wstring& rawPath, const std::wstring& workspaceRoot,
               const WorkspaceConfig& config) {
    if (rawPath.empty()) return {};
    const std::filesystem::path path(AbsoluteOrOriginalPath(rawPath));
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) return {Status::Missing, path, {}, {}};
    if (!IsPdfOrImageFile(path)) return {Status::Unsupported, path, {}, {}};
    if (!IsPathUnderRoot(path, workspaceRoot)) return {Status::OutsideWorkspace, path, {}, {}};

    auto canonPath = CanonicalOrSelf(path);
    const auto classesRoot = CanonicalOrSelf(WorkspaceClassesPath(workspaceRoot, config));
    auto sessionRoot = canonPath.parent_path();
    std::filesystem::path lectureRoot;
    if (IsPathUnderRoot(sessionRoot, classesRoot) && sessionRoot != classesRoot) {
        // Use the first component below classes even for nested sessions.
        const auto relative = sessionRoot.lexically_relative(classesRoot);
        if (!relative.empty() && *relative.begin() != L"..") {
            lectureRoot = classesRoot / *relative.begin();
            const auto kind = ToLowerAscii(sessionRoot.filename().wstring());
            if (sessionRoot != lectureRoot && (kind == L"pdf" || kind == L"note")) {
                sessionRoot = sessionRoot.parent_path();
            }
        }
    }
    return {Status::Ready, canonPath.empty() ? path : std::move(canonPath),
            lectureRoot, lectureRoot.empty() ? std::filesystem::path{} : sessionRoot};
}

} // namespace startup_document_route
