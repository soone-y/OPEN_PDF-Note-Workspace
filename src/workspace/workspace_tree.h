// file: main/workspace_tree.h
// Public API for the workspace tree (lecture / session / file lists).
#pragma once

#include "app/startup_last_open_store.h"
#include "workspace/session_last_open_store.h"
#include "workspace/directory_labels.h"
#include "workspace/file_labels.h"
#include "workspace/session_order.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>
#include <vector>
#include <optional>
#include <filesystem>
#include <unordered_map>
#include <climits>

// ---------------------------------------------------------------------------
// Types and enums used by workspace_tree and its callers
// ---------------------------------------------------------------------------

enum class LectureSortMode { Recent, Name, Manual };

// ---------------------------------------------------------------------------
// Public API: called from workspace_config_io.cpp, main.cpp, etc.
// ---------------------------------------------------------------------------

// Load the full lecture list into the left-pane listbox.
void LoadLectures();
// Refresh registered external rows from memory; no filesystem rescan or file selection.
void RefreshRegisteredExternalLectures(const std::vector<std::wstring>& previousPaths);

// Reload session list for lecturePath, then select and optionally open desiredPath.
void ReloadSessionsAndSelect(const std::wstring& lecturePath,
                             const std::wstring& desiredPath,
                             bool reopenFiles);

// Refresh the file lists for the currently open session.
bool RefreshCurrentSessionFiles();

// Rescan one displayed directory list without reopening the active documents.
[[nodiscard]] bool RefreshWorkspaceList(HWND list);

// Called once the workspace root has been validated and loaded.
void OnWorkspaceLoaded(HWND hWnd);

// Internal helpers also called directly from main.cpp event handlers
// (static in the original .cppinc; kept here so main.cpp can see them)
void LoadSessions(const std::wstring& lecturePath);
void LoadFiles(const struct SessionEntry& session,
               std::wstring& preferredPdf,
               std::wstring& preferredNote);

// ---------------------------------------------------------------------------
// Helpers defined in main.cpp that workspace_tree.cpp needs
// (de-staticified so that the separate TU can link to them)
// ---------------------------------------------------------------------------

// Index helpers
int CurrentLectureIndex();
int CurrentPdfIndex();
int CurrentNoteIndex();

// Session file management
void AutoOpenSingleSessionFiles(HWND hWnd);
void ApplySessionAutoOpenPreference(const struct SessionEntry& session,
                                    std::wstring& preferredPdf,
                                    std::wstring& preferredNote);
bool RecoverPendingFileOperationTransactionsForSession(
    HWND owner, const std::filesystem::path& sessionRoot);

// Sort / rank
LectureSortMode ParseLectureSortMode(const std::wstring& mode);

// Lecture last-open tracking
std::filesystem::path LectureLastOpenFilePath();
std::unordered_map<std::wstring, long long> LoadLectureOpenTimes(
    const std::filesystem::path& path);

// Globals accessed by workspace_tree.cpp (defined in main.cpp)
extern const wchar_t kLectureSettingsDirName[];
