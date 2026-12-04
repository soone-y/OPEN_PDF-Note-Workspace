#include "app/startup_last_open_store.h"

#include "core/app_core.h"
#include "core/identity_path_scope.h"
#include "core/workspace_layout.h"
#include "diagnostics/normal_operations.h"

#include <fstream>
#include <iterator>

namespace {

std::wstring lastSavedTarget;
bool restoring = false;

} // namespace

ScopedStartupLastOpenRestore::ScopedStartupLastOpenRestore() {
    restoring = true;
}
ScopedStartupLastOpenRestore::~ScopedStartupLastOpenRestore() {
    restoring = false;
}

bool IsRestoringStartupLastOpen() {
    return restoring;
}

void ClearStartupLastOpenCache() {
    lastSavedTarget.clear();
}

#if PDF_NOTE_ENABLE_UI_AUTOMATION
bool HasStartupLastOpenSavedRecord() {
    return !lastSavedTarget.empty();
}
#endif

std::filesystem::path StartupLastOpenTargetFilePath() {
    if (g_workspaceRoot.empty()) return {};
    const auto path = workspace_layout::Recent(std::filesystem::path(g_workspaceRoot)) / L"startup_last_open.txt";
    const auto local = identity_path_scope::LocalPath(path.wstring());
    if (!local || !identity_path_scope::NoReparseAncestors(*local)) return {};
    return path;
}

bool LoadStartupLastOpenTarget(startup_last_open::Target* out) {
    if (!out) return false;
    *out = startup_last_open::Target{};
    auto path = StartupLastOpenTargetFilePath();
    if (path.empty()) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::string buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (ifs.bad() || buf.empty()) return false;
    std::wstring line = UTF8ToWide(buf);
    while (!line.empty() && (line.back() == L'\n' || line.back() == L'\r')) {
        line.pop_back();
    }
    if (!startup_last_open::Parse(line, out)) return false;
    lastSavedTarget = startup_last_open::Serialize(*out);
    return true;
}

bool SaveStartupLastOpenTarget() {
    // UI-thread navigation is best effort; exit/root switching checks failure
    // before clearing state. Only a successful write advances this cache.
    if (restoring || g_workspaceRoot.empty()) return true;
    startup_last_open::Target target{g_currentLecturePath, g_currentSessionPath,
                                CurrentLogicalPdfPath(), g_currentNotePath};
    // With resume disabled, an untouched workspace-only launch preserves the
    // previous record. An explicit close after opening still records "closed".
    if (!g_config.restoreLastSession && lastSavedTarget.empty() &&
        target.lecturePath.empty() && target.sessionPath.empty() &&
        target.pdfPath.empty() && target.notePath.empty()) return true;
    auto path = StartupLastOpenTargetFilePath();
    if (path.empty()) return false;
    const std::wstring line = startup_last_open::Serialize(target);
    std::error_code ec;
    if (line == lastSavedTarget && std::filesystem::is_regular_file(path, ec) && !ec)
        return true;
    ec.clear();
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::filesystem::path preferredTmp;
    std::filesystem::path quarantineDir;
    if (!g_workspaceRoot.empty()) {
        preferredTmp = workspace_layout::Tmp(std::filesystem::path(g_workspaceRoot));
        quarantineDir = workspace_layout::Failed(std::filesystem::path(g_workspaceRoot));
        const auto localQuarantine = identity_path_scope::LocalPath(quarantineDir.wstring());
        if (!localQuarantine || !identity_path_scope::NoReparseAncestors(*localQuarantine)) return false;
    }
    std::wstring err;
    if (!write_checks::ObservedWriteUtf8(g_workspaceRoot, path, WideToUTF8(line), preferredTmp, quarantineDir, &err)) {
        return false;
    }
    lastSavedTarget = line;
    return true;
}
