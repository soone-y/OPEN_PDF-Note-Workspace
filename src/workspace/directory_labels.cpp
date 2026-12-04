#include "workspace/directory_labels.h"

#include "core/identity_path_scope.h"
#include "core/localization.h"
#include "ui/core/main_window_api.h"
#include "workspace/temp_external_lectures.h"
#include "workspace/list_label_batch.h"
#include "workspace/session_order.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <unordered_set>
#include <utility>

static std::wstring TempExternalLectureLabel(const std::wstring& lecturePath) {
    std::wstring name = std::filesystem::path(lecturePath).filename().wstring();
    if (name.empty()) name = lecturePath;
    return localization::Format(L"external.temp_label", {{L"NAME", name}});
}

std::wstring DirectFilesSessionLabel() {
    return localization::Text(L"main.ui.edaca69ae4a6").c_str();
}

bool IsDirectFilesSessionPath(const std::wstring& sessionPath,
                                     const std::wstring& lecturePath) {
    if (sessionPath.empty() || lecturePath.empty()) return false;
    return SessionKeyFromPath(sessionPath) == SessionKeyFromPath(lecturePath);
}

std::wstring LectureDisplayLabelForPath(const std::wstring& lecturePath,
                                               const std::vector<std::wstring>& lecturePaths) {
    const auto makeBase = [](const std::wstring& path) {
        return IsTempExternalLecturePath(path) ? TempExternalLectureLabel(path)
                                               : workspace_display::FilenameOrPath(std::filesystem::path(path));
    };
    const auto base = makeBase(lecturePath);
    const auto parent = workspace_display::ParentSuffixForLabel(lecturePath, base, lecturePaths,
        makeBase, [](const std::wstring& path) -> const auto& { return path; });
    return workspace_display::WithParentSuffix(base, parent);
}

static std::wstring SessionBaseLabel(const SessionEntry& session) {
    return session.displayName.empty() ? workspace_display::FilenameOrPath(std::filesystem::path(session.path))
                                       : session.displayName;
}

[[nodiscard]] static std::wstring NestedSessionLabel(const SessionEntry& session,
                                                     const std::filesystem::path& lecture) {
    if (lecture.empty()) return {};
    auto path = session.path;
    std::replace(path.begin(), path.end(), L'/', L'\\');
    const auto relative = std::filesystem::path(path).lexically_relative(lecture);
    if (!relative.has_parent_path() || relative.begin()->wstring() == L"..") return {};
    return relative.wstring();
}

std::wstring SessionDisplayLabelForEntry(const SessionEntry& session,
                                                const std::vector<SessionEntry>& sessions,
                                                const std::wstring& lecturePath) {
    if (const auto origin = PinnedSessionLecturePath(session.path); !origin.empty()) {
        auto name = IsDirectFilesSessionPath(session.path, origin) ? DirectFilesSessionLabel()
                                                                 : NestedSessionLabel(session, origin);
        if (name.empty()) name = SessionBaseLabel(session);
        // Use the batch labels: the single-lecture helper probes each lecture
        // path and would multiply filesystem work for every pinned row.
        const auto lectureLabels = LectureDisplayLabelsForPaths(g_lectures);
        const auto originKey = identity_path_scope::LocalPath(origin);
        auto lectureLabel = workspace_display::FilenameOrPath(std::filesystem::path(origin));
        for (size_t i = 0; i < g_lectures.size(); ++i) {
            if (originKey && identity_path_scope::LocalPath(g_lectures[i]) == originKey) {
                lectureLabel = lectureLabels[i];
                break;
            }
        }
        return localization::Text(L"main.ui.5581ff31a58e") +
            lectureLabel + L" / " + name;
    }
    if (IsDirectFilesSessionPath(session.path, lecturePath)) {
        return DirectFilesSessionLabel();
    }
    auto lecture = lecturePath;
    std::replace(lecture.begin(), lecture.end(), L'/', L'\\');
    if (auto nested = NestedSessionLabel(session, lecture); !nested.empty()) return nested;

    const auto base = SessionBaseLabel(session);
    const auto parent = workspace_display::ParentSuffixForLabel(session.path, base, sessions,
        SessionBaseLabel, [](const SessionEntry& item) -> const auto& { return item.path; });
    return workspace_display::WithParentSuffix(base, parent);
}

std::vector<std::wstring> LectureDisplayLabelsForPaths(const std::vector<std::wstring>& paths) {
    std::unordered_set<std::wstring> externalPaths;
    for (const auto& item : temp_external_lectures::Current()) externalPaths.insert(item.path);
    const workspace_display::LabelBatch labels(paths, [&](const std::wstring& path) {
        // External roots have already been canonicalized by LoadLectures.
        const bool external = externalPaths.count(path) != 0;
        return external ? TempExternalLectureLabel(path) : workspace_display::FilenameOrPath(std::filesystem::path(path));
    });
    const auto parents = labels.ParentSuffixes(paths, [](const std::wstring& path) -> const auto& { return path; });
    std::vector<std::wstring> result;
    result.reserve(paths.size());
    for (size_t index = 0; index < paths.size(); ++index) {
        result.push_back(workspace_display::WithParentSuffix(labels.Base(index), parents[index]));
    }
    return result;
}

std::vector<std::wstring> SessionDisplayLabelsForEntries(const std::vector<SessionEntry>& sessions,
                                                       const std::wstring& lecturePath) {
    const workspace_display::LabelBatch labels(sessions, SessionBaseLabel);
    const auto parents = labels.ParentSuffixes(sessions, [](const SessionEntry& item) -> const auto& { return item.path; });
    const auto lectureKey = SessionKeyFromPath(lecturePath);
    auto lecture = lecturePath;
    std::replace(lecture.begin(), lecture.end(), L'/', L'\\');
    const std::filesystem::path lectureRoot(lecture);
    std::vector<std::wstring> result;
    result.reserve(sessions.size());
    for (size_t index = 0; index < sessions.size(); ++index) {
        const auto& session = sessions[index];
        if (!PinnedSessionLecturePath(session.path).empty()) {
            result.push_back(SessionDisplayLabelForEntry(session, sessions, lecturePath));
            continue;
        }
        if (!session.path.empty() && !lectureKey.empty() && SessionKeyFromPath(session.path) == lectureKey) {
            result.push_back(DirectFilesSessionLabel());
            continue;
        }
        if (auto nested = NestedSessionLabel(session, lectureRoot); !nested.empty()) {
            result.push_back(std::move(nested));
            continue;
        }
        result.push_back(workspace_display::WithParentSuffix(labels.Base(index), parents[index]));
    }
    return result;
}


std::wstring SessionKeyFromPath(const std::wstring& sessionPath) {
    if (sessionPath.empty()) return L"";
    return CanonicalOrSelf(std::filesystem::path(sessionPath)).wstring();
}

int FindLectureIndexByPath(const std::wstring& lecturePath) {
    if (lecturePath.empty()) return -1;
    std::wstring key = NormalizePathKeyForList(lecturePath);
    for (size_t i = 0; i < g_lectures.size(); ++i) {
        if (NormalizePathKeyForList(g_lectures[i]) == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int FindSessionIndexByPath(const std::wstring& sessionPath) {
    if (sessionPath.empty()) return -1;
    std::wstring key = SessionKeyFromPath(sessionPath);
    for (size_t i = 0; i < g_sessions.size(); ++i) {
        if (SessionKeyFromPath(g_sessions[i].path) == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool IsDirectSessionFilePath(const std::filesystem::path& file,
                                    const std::filesystem::path& session) {
    const auto parent = file.parent_path();
    return parent == session || parent == session / L"pdf" || parent == session / L"note";
}

std::wstring NormalizePathKeyForList(const std::wstring& path) {
    if (path.empty()) return L"";
    std::filesystem::path p(path);
    std::error_code ec;
    auto canon = std::filesystem::weakly_canonical(p, ec);
    std::wstring key = ec ? p.wstring() : canon.wstring();
    std::transform(key.begin(), key.end(), key.begin(), ::towlower);
    return key;
}
