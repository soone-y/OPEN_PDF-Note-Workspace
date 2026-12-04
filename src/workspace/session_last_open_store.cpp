#include "workspace/session_last_open_store.h"

#include "app/startup_last_open.h"
#include "core/app_core.h"
#include "core/workspace_layout.h"
#include "core/workspace_relocation.h"
#include "diagnostics/normal_operations.h"
#include "ui/core/main_window_api.h"
#include "workspace/directory_labels.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

std::unordered_map<std::wstring, std::wstring> g_lastNoteBySession;
std::unordered_map<std::wstring, std::wstring> g_lastPdfBySession;

} // namespace

std::filesystem::path SessionLastOpenFilePath() {
    if (g_workspaceRoot.empty()) return {};
    return workspace_layout::Recent(std::filesystem::path(g_workspaceRoot)) / L"session_last_open.txt";
}

void ClearSessionLastOpenMap() {
    g_lastPdfBySession.clear();
    g_lastNoteBySession.clear();
}

static bool SaveSessionLastOpenMap() {
    auto path = SessionLastOpenFilePath();
    if (path.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::vector<std::wstring> keys;
    keys.reserve(g_lastPdfBySession.size() + g_lastNoteBySession.size());
    std::unordered_set<std::wstring> seen;
    for (const auto& kv : g_lastPdfBySession) {
        if (seen.insert(kv.first).second) keys.push_back(kv.first);
    }
    for (const auto& kv : g_lastNoteBySession) {
        if (seen.insert(kv.first).second) keys.push_back(kv.first);
    }
    std::sort(keys.begin(), keys.end());
    std::string out;
    out.reserve(keys.size() * 96);
    for (const auto& key : keys) {
        std::wstring pdf;
        std::wstring note;
        auto itPdf = g_lastPdfBySession.find(key);
        if (itPdf != g_lastPdfBySession.end()) pdf = itPdf->second;
        auto itNote = g_lastNoteBySession.find(key);
        if (itNote != g_lastNoteBySession.end()) note = itNote->second;
        // Paths inside the workspace are stored relative to it so the record
        // survives renaming or moving the workspace folder.
        const std::filesystem::path workspaceRoot(g_workspaceRoot);
        auto recordPath = [&](const std::wstring& value) {
            return value.empty() ? value
                                 : workspace_relocation::ToRecordPath(value, workspaceRoot);
        };
        out += WideToUTF8(startup_last_open::SerializeSessionEntry(
            {recordPath(key), recordPath(pdf), recordPath(note)}));
    }
    std::filesystem::path preferredTmp;
    std::filesystem::path quarantineDir;
    if (!g_workspaceRoot.empty()) {
        preferredTmp = workspace_layout::Tmp(std::filesystem::path(g_workspaceRoot));
        quarantineDir = workspace_layout::Failed(std::filesystem::path(g_workspaceRoot));
    }
    std::wstring err;
    return write_checks::ObservedWriteUtf8(g_workspaceRoot, path, out, preferredTmp, quarantineDir, &err);
}

void LoadSessionLastOpenMap() {
    ClearSessionLastOpenMap();
    auto path = SessionLastOpenFilePath();
    if (path.empty()) return;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return;
    std::string buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (buf.empty()) return;
    std::wstring text = UTF8ToWide(buf);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find(L'\n', pos);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        startup_last_open::SessionEntry entry;
        if (startup_last_open::ParseSessionEntry(line, &entry)) {
            std::wstring& key = entry.key;
            std::wstring& pdf = entry.pdfPath;
            std::wstring& note = entry.notePath;
            // Relative values were written for paths inside the workspace.
            const std::filesystem::path workspaceRoot(g_workspaceRoot);
            auto resolve = [&](std::wstring& value) {
                if (value.empty()) return;
                const auto resolved =
                    workspace_relocation::FromRecordPath(value, workspaceRoot);
                value = resolved ? resolved->wstring() : std::wstring{};
            };
            resolve(key);
            resolve(pdf);
            resolve(note);
            if (key.empty()) {
                pos = end + 1;
                continue;
            }
            key = SessionKeyFromPath(key);
            std::error_code ec;
            if (!pdf.empty() && std::filesystem::exists(pdf, ec) && !ec) {
                g_lastPdfBySession[key] = pdf;
            }
            ec.clear();
            if (!note.empty() && std::filesystem::exists(note, ec) && !ec) {
                g_lastNoteBySession[key] = note;
            }
        }
        pos = end + 1;
    }
}

std::wstring PreferredNoteForSession(const std::wstring& sessionPath) {
    auto key = SessionKeyFromPath(sessionPath);
    auto it = g_lastNoteBySession.find(key);
    std::error_code ec;
    if (it != g_lastNoteBySession.end() && std::filesystem::exists(it->second, ec) && !ec) {
        return it->second;
    }
    return L"";
}

std::wstring PreferredPdfForSession(const std::wstring& sessionPath) {
    auto key = SessionKeyFromPath(sessionPath);
    auto it = g_lastPdfBySession.find(key);
    std::error_code ec;
    if (it != g_lastPdfBySession.end() && std::filesystem::exists(it->second, ec) && !ec) {
        return it->second;
    }
    return L"";
}

void RememberCurrentSessionFiles() {
    if (g_currentSessionPath.empty()) return;
    if (IsTempExternalLecturePath(g_currentLecturePath)) return;
    auto key = SessionKeyFromPath(g_currentSessionPath);
    if (!key.empty()) {
        bool changed = false;
        if (!g_currentNotePath.empty()) {
            auto it = g_lastNoteBySession.find(key);
            if (it == g_lastNoteBySession.end() || it->second != g_currentNotePath) {
                g_lastNoteBySession[key] = g_currentNotePath;
                changed = true;
            }
        }
        const std::wstring& logicalPdfPath = CurrentLogicalPdfPath();
        if (!logicalPdfPath.empty()) {
            auto it = g_lastPdfBySession.find(key);
            if (it == g_lastPdfBySession.end() || it->second != logicalPdfPath) {
                g_lastPdfBySession[key] = logicalPdfPath;
                changed = true;
            }
        }
        if (changed) {
            SaveSessionLastOpenMap();
        }
    }
}
