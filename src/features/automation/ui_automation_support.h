#pragma once

#include "core/annot_tool_definition.h"

#include <windows.h>

#include <filesystem>
#include <string>

// UI automation only. Shared helpers for scenarios that live in their own
// translation units. They are defined in the main unity root
// (main_ui_automation.cppinc, main_ui_open_work_tests.cppinc) and touch its
// file-local automation state, so product code must not call them.

bool BeginOwnedDialogPresenceAutomation(HWND owner, const wchar_t* expectedClass, std::wstring* outError);
bool EndOwnedDialogPresenceAutomation(HWND owner, const wchar_t* scenario, std::wstring* outError,
                                      bool requireDialog = true);
bool SetFaultInjectionPointForAutomation(const wchar_t* point);
void ClearFaultInjectionPointForAutomation();
std::wstring GetNoteAutomationIndexingText();
bool ReadUiAutomationFileBytes(const std::filesystem::path& path, std::string* out);
bool PumpOpenWorkMessages();
HWND FindUiAutomationSoftNoticeWindow();

// Test-only door to the file-local tool selection in command_dispatch.cppinc,
// so the product function itself keeps internal linkage.
bool SelectAnnotToolModeForAutomation(HWND owner, ToolMode mode, bool cycleOption, bool reverse, bool direct);
[[nodiscard]] bool SelectLastShapeToolInGroupForAutomation(HWND owner, ToolMode group);

// Entry points of the scenario run, defined in main_ui_automation.cpp and
// called from the main window procedure when the run is requested.
bool RunUiAutomationScenarios(HWND owner, std::wstring* outError);
void WriteUiAutomationResult(bool ok, const std::wstring& detail);

// Scenario entries defined in their own translation units.
bool RunUiAutomationPdfInitialViewportScenario(HWND owner, std::wstring* outError);  // main_ui_pdf_open_work_tests.cpp
bool RunUiAutomationAnnotationShortcutScenario(HWND owner, std::wstring* error);     // annotation_shortcut_tests.cpp
bool RunUiAutomationInputAssistChecks(HWND owner, std::wstring* error, std::wstring (*readInput)(),
                                     void (*dismissInputAssistNotice)(HWND));
