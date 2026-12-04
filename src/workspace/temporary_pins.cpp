#include "workspace/temporary_pins.h"

#include "core/app_core.h"
#include "core/identity_path_scope.h"
#include "core/path_safety.h"
#include "ui/core/main_window_api.h"
#include "workspace/directory_labels.h"
#include "workspace/workspace_actions.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

struct WorkspaceFilePins {
    std::unordered_set<std::wstring> pdfKeys;
    std::unordered_set<std::wstring> noteKeys;
};
static std::unordered_map<std::wstring, WorkspaceFilePins> s_filePinsByWorkspace;
static WorkspaceFilePins& CurrentWorkspaceFilePins() {
    const auto workspace = identity_path_scope::LocalPath(g_workspaceRoot);
    return s_filePinsByWorkspace[workspace ? workspace->wstring() : L""];
}
static std::unordered_set<std::wstring>& CurrentPinnedFileKeys(bool isNote) {
    auto& pins = CurrentWorkspaceFilePins();
    return isNote ? pins.noteKeys : pins.pdfKeys;
}
static bool HasRegisteredPinnedFileRoot(const std::filesystem::path& file) {
    const auto local = identity_path_scope::LocalPath(file.wstring());
    return local && std::any_of(g_lectures.begin(), g_lectures.end(), [&](const auto& path) {
        const auto lecture = identity_path_scope::LocalPath(path);
        return lecture && identity_path_scope::Below(*local, *lecture);
    });
}
struct PinnedSessionEntry {
    std::wstring workspaceKey;
    std::wstring sessionKey;
    std::wstring lecturePath;
    SessionEntry session;
};
// UI-thread-owned bookmarks only: never serialized and never a write permission.
static std::vector<PinnedSessionEntry> s_pinnedSessions;

} // namespace

bool HasPinnedTemporaryFiles() {
    const auto& pins = CurrentWorkspaceFilePins();
    return !pins.pdfKeys.empty() || !pins.noteKeys.empty();
}

bool HasPinnedTemporaryFileKey(const std::wstring& key) {
    const auto& pins = CurrentWorkspaceFilePins();
    return pins.pdfKeys.find(key) != pins.pdfKeys.end() || pins.noteKeys.find(key) != pins.noteKeys.end();
}

bool ErasePinnedTemporaryFileKey(const std::wstring& key, bool isNote) {
    return CurrentPinnedFileKeys(isNote).erase(key) != 0;
}

bool IsPinnedTemporaryFilePath(const std::wstring& path, bool isNote) {
    const std::wstring key = NormalizePathKeyForList(path);
    if (key.empty()) return false;
    const auto& keys = CurrentPinnedFileKeys(isNote);
    return keys.find(key) != keys.end();
}

std::wstring PinnedSessionLecturePath(const std::wstring& path) {
    if (s_pinnedSessions.empty() || path.empty() || g_workspaceRoot.empty()) return {};
    // Label generation must not probe the filesystem for every row.
    const auto workspace = identity_path_scope::LocalPath(g_workspaceRoot);
    const auto selected = identity_path_scope::LocalPath(path);
    if (!workspace || !selected) return {};
    const auto workspaceKey = workspace->wstring();
    const auto key = selected->wstring();
    for (const auto& pin : s_pinnedSessions)
        if (pin.workspaceKey == workspaceKey && pin.sessionKey == key)
            return pin.lecturePath;
    return {};
}

bool PinSessionPath(const std::wstring& path) {
    if (!PinnedSessionLecturePath(path).empty()) return true;
    const auto lecture = identity_path_scope::LocalPath(g_currentLecturePath);
    const auto selected = identity_path_scope::LocalPath(path);
    const auto workspace = identity_path_scope::LocalPath(g_workspaceRoot);
    if (!workspace || !lecture || !selected ||
        (*selected != *lecture && !identity_path_scope::Below(*selected, *lecture)) ||
        !identity_path_scope::NoReparseAncestors(*selected) ||
        !DirectoryExistsWin32(*selected) || FindLectureIndexByPath(g_currentLecturePath) < 0) return false;
    const auto index = FindSessionIndexByPath(path);
    if (index < 0) return false;
    s_pinnedSessions.push_back({workspace->wstring(), selected->wstring(),
                               g_currentLecturePath, g_sessions[static_cast<size_t>(index)]});
    return true;
}

bool UnpinSessionPath(const std::wstring& path) {
    const auto workspace = identity_path_scope::LocalPath(g_workspaceRoot);
    const auto selected = identity_path_scope::LocalPath(path);
    if (!workspace || !selected) return false;
    const auto workspaceKey = workspace->wstring();
    const auto key = selected->wstring();
    const auto previous = s_pinnedSessions.size();
    s_pinnedSessions.erase(std::remove_if(s_pinnedSessions.begin(), s_pinnedSessions.end(),
        [&](const auto& pin) {
            return pin.workspaceKey == workspaceKey && pin.sessionKey == key;
        }), s_pinnedSessions.end());
    return previous != s_pinnedSessions.size();
}

void AppendPinnedSessionsToCurrentList() {
    const auto workspace = identity_path_scope::LocalPath(g_workspaceRoot);
    if (!workspace) return;
    const auto workspaceKey = workspace->wstring();
    for (const auto& pin : s_pinnedSessions) {
        if (pin.workspaceKey != workspaceKey) continue;
        const auto lecture = identity_path_scope::LocalPath(pin.lecturePath);
        const bool registered = lecture && std::any_of(g_lectures.begin(), g_lectures.end(), [&](const auto& path) {
            return identity_path_scope::LocalPath(path) == lecture;
        });
        if (!registered) continue;
        const bool found = std::any_of(g_sessions.begin(), g_sessions.end(), [&](const auto& session) {
            const auto path = identity_path_scope::LocalPath(session.path);
            return path && path->wstring() == pin.sessionKey;
        });
        if (!found) g_sessions.push_back(pin.session);
    }
}

void UpdatePinsAfterDirectoryChange(const std::filesystem::path& source,
                                    const std::filesystem::path& destination) {
    const auto sourcePath = identity_path_scope::LocalPath(source.wstring());
    if (!sourcePath) return;
    const auto remap = [&](const std::wstring& value) -> std::optional<std::wstring> {
        const auto path = identity_path_scope::LocalPath(value);
        if (!path || (*path != *sourcePath && !identity_path_scope::Below(*path, *sourcePath))) return {};
        if (destination.empty()) return std::wstring{};
        const auto relative = path->lexically_relative(*sourcePath);
        return (*path == *sourcePath ? destination : destination / relative).wstring();
    };
    for (auto& workspacePins : s_filePinsByWorkspace) {
        for (auto* keys : {&workspacePins.second.pdfKeys, &workspacePins.second.noteKeys}) {
            std::unordered_set<std::wstring> updated;
            for (const auto& key : *keys) {
                const auto replacement = remap(key);
                if (!replacement) updated.insert(key);
                else if (!replacement->empty()) updated.insert(NormalizePathKeyForList(*replacement));
            }
            keys->swap(updated);
        }
    }
    s_pinnedSessions.erase(std::remove_if(s_pinnedSessions.begin(), s_pinnedSessions.end(), [&](auto& pin) {
        const auto session = remap(pin.session.path);
        if (session) {
            if (session->empty()) return true;
            pin.session.path = *session;
            const auto key = identity_path_scope::LocalPath(*session);
            if (!key) return true;
            pin.sessionKey = key->wstring();
            pin.session.displayName = std::filesystem::path(*session).filename().wstring();
        }
        const auto lecture = remap(pin.lecturePath);
        if (lecture) {
            if (lecture->empty()) return true;
            pin.lecturePath = *lecture;
        }
        return false;
    }), s_pinnedSessions.end());
}

bool PinTemporaryFilePath(const std::wstring& path, bool isNote) {
    const std::filesystem::path file(path);
    if (g_workspaceRoot.empty() || !HasRegisteredPinnedFileRoot(file) ||
        !identity_path_scope::NoReparseAncestors(file) || (isNote ? !IsNoteFile(file)
                              : !(IsPdfOrImageFile(file) || IsOfficeImportSourcePath(file)))) return false;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || ec) return false;
    const std::wstring key = NormalizePathKeyForList(path);
    if (key.empty()) return false;
    auto& keys = CurrentPinnedFileKeys(isNote);
    keys.insert(key);
    return true;
}

bool UnpinTemporaryFilePath(const std::wstring& path, bool isNote) {
    const std::wstring key = NormalizePathKeyForList(path);
    if (key.empty()) return false;
    auto& keys = CurrentPinnedFileKeys(isNote);
    if (keys.erase(key) == 0) return false;
    const auto file = identity_path_scope::LocalPath(path);
    const auto session = identity_path_scope::LocalPath(g_currentSessionPath);
    if (!(file && session && IsDirectSessionFilePath(*file, *session)) &&
        !IsTemporaryFilePathInCurrentList(path, isNote)) {
        // Do not leave an unlabelled foreign file masquerading as local after
        // unpinning. The open document and its unsaved edits remain untouched.
        auto& files = isNote ? g_noteFiles : g_pdfFiles;
        files.erase(std::remove_if(files.begin(), files.end(), [&](const auto& entry) {
            return NormalizePathKeyForList(entry.path) == key;
        }), files.end());
    }
    return true;
}

bool KeepCurrentNoteOpenAcrossDirectoryChange() {
    return !g_currentNotePath.empty() && IsPinnedTemporaryFilePath(g_currentNotePath, true);
}

void AppendPinnedTemporaryFilesToCurrentLists() {
    auto append = [](std::vector<FileEntry>& files,
                     const std::unordered_set<std::wstring>& keys,
                     bool isNote) {
        for (const auto& key : keys) {
            if (key.empty()) continue;
            const std::filesystem::path path(key);
            if (!HasRegisteredPinnedFileRoot(path) || !identity_path_scope::NoReparseAncestors(path)) continue;
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec) || ec) continue;
            if (isNote ? !IsNoteFile(path)
                       : !(IsPdfOrImageFile(path) || IsOfficeImportSourcePath(path))) continue;
            const bool found = std::any_of(files.begin(), files.end(), [&](const FileEntry& entry) {
                return NormalizePathKeyForList(entry.path) == key;
            });
            if (!found) files.push_back({path.wstring(), IsPdfFile(path)});
        }
    };
    append(g_pdfFiles, CurrentPinnedFileKeys(false), false);
    append(g_noteFiles, CurrentPinnedFileKeys(true), true);
}
