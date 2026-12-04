#include "workspace/setup_workspace_path.h"

#include "core/path_safety.h"

#include <utility>

namespace setup_workspace_path {

namespace {

std::optional<std::filesystem::path> FindWorkspaceRootInBase(
    const std::filesystem::path& baseDir,
    const std::filesystem::path& targetPath) {
    std::error_code ec;
    if (baseDir.empty() || !std::filesystem::exists(baseDir, ec) ||
        !std::filesystem::is_directory(baseDir, ec)) {
        return std::nullopt;
    }
    std::filesystem::path targetName = targetPath.filename();
    if (targetName.empty()) return std::nullopt;

    std::filesystem::path direct = baseDir / targetName;
    if (std::filesystem::exists(direct, ec) && std::filesystem::is_directory(direct, ec)) {
        return direct;
    }

    constexpr int kMaxDepth = 6;
    std::filesystem::recursive_directory_iterator it(
        baseDir, std::filesystem::directory_options::skip_permission_denied, ec);
    for (; it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        bool isReparse = false;
        if (TryIsReparsePointNoFollow(it->path(), isReparse) && isReparse) {
            it.disable_recursion_pending();
            continue;
        }
        if (it.depth() >= kMaxDepth) {
            it.disable_recursion_pending();
        }
        if (!it->is_directory(ec)) continue;
        if (it->path().filename() == targetName) {
            return it->path();
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<std::filesystem::path> FindFallback(
    const std::filesystem::path& exeDir,
    const std::filesystem::path& targetPath) {
    std::filesystem::path parent = targetPath.parent_path();
    if (auto found = FindWorkspaceRootInBase(parent, targetPath)) return found;
    if (parent != exeDir) {
        if (auto found = FindWorkspaceRootInBase(exeDir, targetPath)) return found;
    }
    return std::nullopt;
}

StoredRoot ForStorage(const std::filesystem::path& exeDir,
                      const std::filesystem::path& workspaceRoot) {
    std::error_code ec;
    std::filesystem::path rootCanon = std::filesystem::weakly_canonical(workspaceRoot, ec);
    if (ec || rootCanon.empty()) rootCanon = workspaceRoot;
    ec.clear();
    std::filesystem::path exeCanon = std::filesystem::weakly_canonical(exeDir, ec);
    if (ec || exeCanon.empty()) exeCanon = exeDir;
    ec.clear();
    std::filesystem::path rel = std::filesystem::relative(rootCanon, exeCanon, ec);
    if (!ec && !rel.empty() && !rel.is_absolute()) {
        auto it = rel.begin();
        if (it == rel.end() || *it != L"..") {
            return {std::move(rel), true};
        }
    }
    return {std::move(rootCanon), false};
}

} // namespace setup_workspace_path
