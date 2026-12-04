#pragma once

// UI automation only. Test-only doors into the main window's file-local
// helpers, for main_ui_automation.cpp. They are defined at the end of
// main.cpp inside `#if PDF_NOTE_ENABLE_UI_AUTOMATION`, forward to the
// helpers unchanged, and keep those helpers' internal linkage in every build.
// Product code must not include this header.
//
// The names match the helpers so the scenario code reads them through
// `using namespace main_automation;` without being rewritten.

#include "core/annot_tool_definition.h"
#include "ui/lists/empty_clro_delete_result.h"

#include <windows.h>

#include <filesystem>
#include <string>

// main.cpp; already external.
void EnforceImePolicyForWindow(HWND hWnd);

namespace main_automation {

// Lists and selection.
bool SetListboxSelAndNotify(HWND list, int newSel);
bool EnsureListboxSelection(HWND list);
int ListboxItemCount(HWND list);
std::wstring FirstOpenablePdfListPath();
bool RestoreStartupLastOpenSelection(HWND hWnd);
void SelectFirstSessionForInitialSample(HWND hWnd);
bool CloseFileDisplayFromContext(HWND owner, bool isNote, const std::wstring& path);
EmptyClroDeleteResult DeleteEmptyClroNoteFile(const std::filesystem::path& path, DWORD* outError);
bool RemoveTempExternalLecturePath(const std::wstring& lecturePath);
void OrganizeCurrentSessionFiles(HWND hWnd);

// Notes and input assistance.
bool OpenNoteIfDifferent(HWND hWnd, const std::wstring& path);
bool InsertSnippetIntoNoteAt(size_t pos, const std::wstring& snippet);
std::wstring GetShortcutBodyInput();
void FocusNoteEditAtNormalCaret();
[[nodiscard]] bool HandleNoteAssistShortcutInLoop(HWND owner, const MSG& msg);
void DismissNoteInputAssistNotice(HWND owner);

// Annotation tools and toolbar.
bool SelectAnnotToolMode(HWND hWnd, ToolMode mode, bool cycleOption, bool reverse, bool direct = false);
[[nodiscard]] bool SelectLastShapeToolInGroup(HWND hWnd, ToolMode group);
bool ToolModeEnabledForCurrentPdfView(ToolMode mode);
bool EnsureToolbarPaletteButtons();

// Exit.
bool CommitActiveEditsForAppExit(HWND hWnd);

} // namespace main_automation
