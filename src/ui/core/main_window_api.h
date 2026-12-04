#pragma once
#include "workspace/navigation_paths.h"
#include "workspace/session_last_open_store.h"
#include "bridge/pending_link_mode.h"
#include "workspace/session_order.h"
#include "workspace/temporary_pins.h"
#include "core/ui_automation_build.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>
#include <optional>
#include <filesystem>
#include "core/ui_notify.h" // For SoftNoticeKind
void ShowMainMessageDialog(HWND owner, const std::wstring& title, const std::wstring& message,
                           SoftNoticeKind kind,
                           const std::vector<SilentDialogPath>& paths = {});
bool ConfirmMainYesNo(HWND owner, const std::wstring& title, const std::wstring& message, SoftNoticeKind kind, SilentDialogResult defaultResult, SilentDialogResult escapeResult);
void AppendMainOperationExceptionLog(const char* label, const char* what);
void ReportMainOperationException(HWND hWnd, const wchar_t* titleJa);
bool CanRequestManagedAbnormalExitFromDialog(HWND owner, SoftNoticeKind kind);
void RequestManagedAbnormalExitFromDialog(HWND owner, const std::wstring& title, const std::wstring& message);
void ShowManagedAbnormalExitReportIfPending();
int OverrideExitCodeForManagedAbnormalExit(int defaultCode);
bool LoadNoteFile(HWND hWnd, const std::wstring& notePath);
void SyncBottomPaneAfterNoteLoad(HWND hWnd);
bool IsTempExternalLecturePath(const std::wstring& lecturePath);
std::optional<std::wstring> PickFileUnder(HWND owner, const std::filesystem::path& root, const std::wstring& title,
                                        const std::wstring& confirmLabel = {});
void ApplyOwnerDrawUi(HWND hWnd);
void LayoutChildren(HWND hWnd);
#include "core/app_core.h" // For ToolMode
void ApplyActiveColorForMode(HWND hWnd, ToolMode mode);

#include <unordered_set>
extern std::unordered_set<std::wstring> s_searchTempPdfKeys;
extern std::unordered_set<std::wstring> s_searchTempNoteKeys;
bool IsTemporaryFilePathInCurrentList(const std::wstring& path, bool isNote);
bool RemoveTemporaryFilePathFromCurrentList(const std::wstring& path, bool isNote);
void RefreshTemporaryFileListDisplay(bool isNote);
extern bool s_ignoreLectureSelChange;
std::filesystem::path DialogWorkspaceInitialFolder();
std::filesystem::path DialogWorkspaceSelectionInitialFolder();
std::filesystem::path DialogDownloadsInitialFolder();
std::filesystem::path DialogDocumentsInitialFolder();
bool PersistTempExternalLecturesToSetup(std::wstring* outError = nullptr);
std::optional<std::wstring> PromptExistingLocalPath(HWND owner, const std::filesystem::path& initialDir, const std::wstring& title, bool requireDirectory,
                                                     const std::filesystem::path& highlightPath = {},
                                                     const std::wstring& confirmLabel = {});
std::optional<std::wstring> PromptExistingLocalPathAppFirst(HWND owner, const std::filesystem::path& initialDir, const std::wstring& title, bool requireDirectory,
                                                          const std::wstring& confirmLabel = {});


void LoadLectures();
bool UpdateLectureOpenTime(const std::wstring& lecturePath);
// Workspace items access
const std::vector<std::wstring>& GetLectures();
const std::vector<struct SessionEntry>& GetSessions();
const std::vector<struct FileEntry>& GetPdfFiles();
const std::vector<struct FileEntry>& GetNoteFiles();

HWND MainDialogOwner(HWND hWnd);
void ReloadSessionsAndSelect(const std::wstring& lecturePath, const std::wstring& desiredPath, bool reopenFiles);
std::vector<std::wstring> PromptExistingLocalFolders(HWND owner, const std::filesystem::path& initialDir, const std::wstring& title, bool allowMultiple,
                                                  const std::wstring& confirmLabel = {});
int CurrentSessionIndex();
bool RefreshCurrentSessionFiles();
bool OpenPdfIfDifferent(HWND hWnd, const std::wstring& path);
std::wstring NowTimestampString();

// Link creation spans the note and PDF views.  Register every PDF endpoint
// when it is created so cancellation and a later note endpoint can update the
// same staged annotation data even after a PDF switch.

#if PDF_NOTE_ENABLE_UI_AUTOMATION
void AppendUiAutomationTrace(const std::wstring& text);
#endif
bool RunUiAutomationStartupLastOpenScenario(HWND owner, std::wstring* outError);
bool PrepareUiAutomationStagedExitScenario(HWND owner, std::wstring* outError);

LRESULT CALLBACK MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
HACCEL BuildAccelerators();

int RunMainMessageLoop(HWND hWnd);
void AcknowledgeStartupAbort();

constexpr wchar_t kToolbarHostClass[] = L"PdfWorkspaceToolbarHost";
constexpr UINT kMsgStartupWatchdogAbort = WM_APP + 200;
constexpr UINT kMsgSingleInstanceShutdownRequest = WM_APP + 201;
constexpr UINT kMsgOfficeConversionWorkerComplete = WM_APP + 202;

extern HANDLE g_hSingleInstanceReadyEvent;

bool IsNoteCmdlineActive();
bool IsNoteCmdlineImeComposing();
void CancelNoteCmdline();
bool IsNoteImeComposing();
bool ClearNoteNormalVisualMode();
bool ClearNoteNormalPendingState();
enum class PaneNavContext {
    LeftPaneList,
    PdfPane,
    NotePane,
};
bool HandlePaneDirectionalNavigation(HWND owner, PaneNavContext context, HWND source, WPARAM vkey);
void EnterNoteNormalMode(HWND hWnd);
bool HandleMainPdfZoomShortcutInLoop(HWND hWnd, const MSG& msg);
bool HandleAnnotColorCycleShortcutInLoop(HWND hWnd, const MSG& msg);
bool HandleAnnotToolShortcutInLoop(HWND hWnd, const MSG& msg);

bool IsUiAutomationEnabled();
std::vector<std::wstring> PickOfficeFilesUnder(HWND owner, const std::filesystem::path& root, const std::wstring& title,
                                            const std::wstring& confirmLabel = {});
std::vector<std::wstring> PickFilesUnder(HWND owner, const std::filesystem::path& root, const std::wstring& title,
                                      const std::wstring& confirmLabel = {}, bool importFileTools = false);

bool CopyFileForImportSafely(const std::filesystem::path& src, const std::filesystem::path& dest, std::wstring* outErr);
