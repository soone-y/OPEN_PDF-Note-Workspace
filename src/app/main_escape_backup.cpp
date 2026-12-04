#include "app/main_escape_backup.h"

#include "core/app_core.h"
#include "core/preview_trace.h"
#include "core/workspace_layout.h"
#include "core/workspace_write_boundary.h"
#include "diagnostics/normal_operations.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace {

constexpr wchar_t kLectureLastOpenFileName[] = L"lecture_last_open.txt";

std::filesystem::path CanonicalOrSelf(const std::filesystem::path& p) {
    std::error_code ec;
    auto c = std::filesystem::weakly_canonical(p, ec);
    return ec ? p : c;
}

std::wstring ToLowerAscii(std::wstring s) {
    for (wchar_t& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return s;
}

bool IsPathUnderRoot(const std::filesystem::path& path, const std::filesystem::path& root) {
    auto p = CanonicalOrSelf(path);
    auto r = CanonicalOrSelf(root);
    if (p.empty() || r.empty()) return false;
    auto pIt = p.begin();
    for (auto rIt = r.begin(); rIt != r.end(); ++rIt, ++pIt) {
        if (pIt == p.end()) return false;
        if (ToLowerAscii(rIt->wstring()) != ToLowerAscii(pIt->wstring())) return false;
    }
    return true;
}

} // namespace

std::filesystem::path BackupRootPath() {
    return workspace_layout::Backup(std::filesystem::path(g_workspaceRoot));
}

EscapeBackupPresence ScanEscapeBackupPresence() {
    const ULONGLONG startTick = preview_trace::TickNow();
    EscapeBackupPresence state;
    auto escapeRoot = BackupRootPath();
    if (escapeRoot.empty()) {
        preview_trace::Append(
            L"ScanEscapeBackupPresence",
            L"skip=no_escape_root elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return state;
    }
    std::error_code ec;
    if (!std::filesystem::exists(escapeRoot, ec) || ec || !std::filesystem::is_directory(escapeRoot, ec)) {
        preview_trace::Append(
            L"ScanEscapeBackupPresence",
            L"skip=missing_or_invalid elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return state;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(escapeRoot, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); ++it) {
        std::error_code stEc;
        if (!it->is_regular_file(stEc) || stEc) continue;
        const std::wstring name = it->path().filename().wstring();
        if (!state.hasPdfPositionBackup && name.rfind(L"pdf_view_positions.txt", 0) == 0) {
            state.hasPdfPositionBackup = true;
        } else if (!state.hasLectureLastOpenBackup && name.rfind(kLectureLastOpenFileName, 0) == 0) {
            state.hasLectureLastOpenBackup = true;
        } else if (!state.hasSessionLastOpenBackup && name.rfind(L"session_last_open.txt", 0) == 0) {
            state.hasSessionLastOpenBackup = true;
        }
        if (!state.hasSavedFileBackup &&
            name.size() >= 9 &&
            name.rfind(L".meta.txt") == name.size() - 9 &&
            (IsPathUnderRoot(it->path(), escapeRoot / L"note") ||
             IsPathUnderRoot(it->path(), escapeRoot / L"clrop"))) {
            state.hasSavedFileBackup = true;
        }
        if (state.hasPdfPositionBackup &&
            state.hasLectureLastOpenBackup &&
            state.hasSessionLastOpenBackup &&
            state.hasSavedFileBackup) {
            break;
        }
    }
    preview_trace::Append(
        L"ScanEscapeBackupPresence",
        L"end pdfBackup=" + preview_trace::Bool(state.hasPdfPositionBackup) +
        L" lectureBackup=" + preview_trace::Bool(state.hasLectureLastOpenBackup) +
        L" sessionBackup=" + preview_trace::Bool(state.hasSessionLastOpenBackup) +
        L" savedFileBackup=" + preview_trace::Bool(state.hasSavedFileBackup) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    return state;
}

namespace main_escape_backup {
namespace {

bool IsLocalChild(const std::filesystem::path& parent, const std::filesystem::path& child) {
    const auto owner = identity_path_scope::LocalPath(parent.wstring());
    const auto candidate = identity_path_scope::LocalPath(child.wstring());
    return owner && candidate && identity_path_scope::Below(*candidate, *owner);
}

} // namespace

std::vector<std::filesystem::path> ListByPrefix(const std::filesystem::path& workspaceRoot,
                                                const std::wstring& expectedNamePrefix) {
    const ULONGLONG startTick = preview_trace::TickNow();
    std::vector<std::filesystem::path> paths;
    const auto escapeRoot = workspace_layout::Backup(workspaceRoot);
    if (escapeRoot.empty()) {
        preview_trace::Append(
            L"ListEscapeBackupsByPrefix",
            L"skip=no_escape_root prefix=" + expectedNamePrefix +
            L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return paths;
    }
    std::error_code ec;
    if (!std::filesystem::exists(escapeRoot, ec) || ec || !std::filesystem::is_directory(escapeRoot, ec)) {
        preview_trace::Append(
            L"ListEscapeBackupsByPrefix",
            L"skip=missing_or_invalid prefix=" + expectedNamePrefix +
            L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return paths;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(escapeRoot, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code stEc;
        if (!it->is_regular_file(stEc) || stEc) continue;
        std::wstring name = it->path().filename().wstring();
        if (name.rfind(expectedNamePrefix, 0) == 0) {
            paths.push_back(it->path());
        }
    }
    std::sort(paths.begin(), paths.end());
    preview_trace::Append(
        L"ListEscapeBackupsByPrefix",
        L"end prefix=" + expectedNamePrefix +
        L" count=" + std::to_wstring(paths.size()) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    return paths;
}

bool DeleteSelected(const std::filesystem::path& workspaceRoot,
                    const std::vector<std::filesystem::path>& paths,
                    const std::filesystem::path& keepPath) {
    const auto root = workspace_layout::Backup(workspaceRoot);
    const auto canonicalKeep = keepPath.empty() ? std::filesystem::path{} : CanonicalOrSelf(keepPath);
    bool ok = true;
    for (const auto& path : paths) {
        if (!canonicalKeep.empty() && CanonicalOrSelf(path) == canonicalKeep) continue;
        if (!IsLocalChild(root, path) ||
            !workspace_write_boundary::Allows(workspaceRoot, path, {}, {}, nullptr)) {
            ok = false;
            continue;
        }
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) && !ec) continue;
        if (ec || !std::filesystem::is_regular_file(path, ec) || ec) {
            ok = false;
            continue;
        }
        if (!std::filesystem::remove(path, ec) && ec) ok = false;
    }
    return ok;
}

bool MoveStateToBackup(const std::filesystem::path& workspaceRoot,
                       const std::filesystem::path& source, const std::wstring& stamp,
                       std::filesystem::path* outBackupPath) {
    if (outBackupPath) outBackupPath->clear();
    if (!IsLocalChild(workspace_layout::Recent(workspaceRoot), source)) return false;
    const auto backupRoot = workspace_layout::Backup(workspaceRoot);
    const auto directory = backupRoot / stamp;
    if (!IsLocalChild(backupRoot, directory) ||
        !workspace_write_boundary::Allows(workspaceRoot, source, {}, directory, nullptr)) return false;

    std::error_code ec;
    if (!std::filesystem::exists(source, ec)) return !ec;
    if (ec || !std::filesystem::is_regular_file(source, ec) || ec) return false;
    std::filesystem::create_directories(directory, ec);
    if (ec) return false;

    auto destination = directory / source.filename();
    if (std::filesystem::exists(destination, ec)) {
        destination = directory / (source.filename().wstring() + L"_" + std::to_wstring(GetTickCount64()));
    }
    if (ec || !workspace_write_boundary::Allows(workspaceRoot, source, {}, destination, nullptr)) return false;
    // The source and backup are on the same volume. Preserve both records if a move is refused.
    if (!MoveFileExW(ToExtendedWin32PathIfAbsoluteLocal(source).c_str(),
                     ToExtendedWin32PathIfAbsoluteLocal(destination).c_str(),
                     MOVEFILE_WRITE_THROUGH)) return false;
    if (outBackupPath) *outBackupPath = std::move(destination);
    return true;
}

RestoreResult RestoreState(const std::filesystem::path& workspaceRoot,
                           const std::filesystem::path& source, const std::filesystem::path& target,
                           std::wstring* outError) {
    if (outError) outError->clear();
    if (!IsLocalChild(workspace_layout::Backup(workspaceRoot), source) ||
        !workspace_write_boundary::Allows(workspaceRoot, source, {}, {}, nullptr)) {
        return RestoreResult::SourceUnavailable;
    }
    if (!IsLocalChild(workspace_layout::Recent(workspaceRoot), target)) return RestoreResult::DestinationFailed;
    std::string bytes;
    if (!ReadFileBytesWin32(source, bytes)) return RestoreResult::SourceUnavailable;
    if (!write_checks::ObservedWriteUtf8(workspaceRoot, target, bytes, workspace_layout::Tmp(workspaceRoot),
                                       workspace_layout::Failed(workspaceRoot), outError)) {
        return RestoreResult::DestinationFailed;
    }
    return RestoreResult::Restored;
}

} // namespace main_escape_backup
