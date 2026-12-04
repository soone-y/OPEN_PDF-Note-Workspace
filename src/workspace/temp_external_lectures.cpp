#include "workspace/temp_external_lectures.h"

#include "core/app_core.h"
#include "workspace/navigation_paths.h"

#include <algorithm>
#include <filesystem>
#include <unordered_set>
#include <utility>

namespace temp_external_lectures {
namespace {
std::vector<TempExternalLecture> g_entries;
}

const std::vector<TempExternalLecture>& Current() {
    return g_entries;
}

void Publish(std::vector<TempExternalLecture> entries) {
    g_entries = std::move(entries);
}

void LoadFromSetup() {
    g_entries.clear();
    auto dirs = LoadSetupTempExternalLectureDirs();
    if (dirs.empty()) return;
    std::unordered_set<std::wstring> seen;
    seen.reserve(dirs.size());
    for (const auto& dir : dirs) {
        if (dir.empty()) continue;
        std::filesystem::path p(dir);
        std::wstring canon = CanonicalOrSelf(p).wstring();
        if (canon.empty()) canon = p.wstring();
        if (seen.insert(canon).second) {
            g_entries.push_back({canon});
        }
    }
}

bool PersistToSetup(std::wstring* outError) {
    std::vector<std::wstring> dirs;
    dirs.reserve(g_entries.size());
    for (const auto& item : g_entries) {
        if (!item.path.empty()) dirs.push_back(item.path);
    }
    return PersistSetupTempExternalLectureDirs(dirs, outError);
}

bool Remove(const std::wstring& lecturePath) {
    if (lecturePath.empty()) return false;
    std::wstring canon = CanonicalOrSelf(std::filesystem::path(lecturePath)).wstring();
    if (canon.empty()) canon = lecturePath;
    auto retained = g_entries;
    const size_t before = retained.size();
    retained.erase(
        std::remove_if(retained.begin(), retained.end(),
                       [&](const TempExternalLecture& item) { return item.path == canon; }),
        retained.end());
    if (retained.size() == before) return false;
    std::vector<std::wstring> paths;
    for (const auto& entry : retained) paths.push_back(entry.path);
    if (!PersistSetupTempExternalLectureDirs(paths)) return false;
    Publish(std::move(retained));
    return true;
}

bool Contains(const std::wstring& lecturePath) {
    if (lecturePath.empty()) return false;
    auto canon = CanonicalOrSelf(std::filesystem::path(lecturePath)).wstring();
    for (const auto& item : g_entries) {
        if (item.path == canon) return true;
    }
    return false;
}

} // namespace temp_external_lectures
