// file: main.cpp
#include "bridge/pending_link_mode.h"
#include "core/app_core.h"
#include "core/ui_automation_build.h"
#include "ui/lists/empty_clro_delete_result.h"
#if PDF_NOTE_ENABLE_UI_AUTOMATION
#include "features/automation/main_automation_access.h"
#include "features/automation/ui_automation_support.h"
#endif
#include "ui/annot_tool_presentation.h"
#include "ui/shape_boundary_options.h"
#include "core/localization.h"
#include "core/fault_injection.h"
#include "core/preview_trace.h"
#include "core/workspace_relocation.h"
#include "core/workspace_layout.h"
#include "core/font_list.h"
#include "core/private_fonts.h"
#include "help/help.h"
#include "pdf_view/pdf_view.h"
#include "pdf_view/textbox_font_update.h"
#include "note_view/note_view.h"
#include "note/note_identity_store.h"
#include "note/note_link_markup.h"
#include "note/note_input_assist.h"
#include "file_output/file_output.h"
#include "recovery/stage_recovery.h"
#include "search/search.h"
#include "search/search_process.h"
#include "lecture_order/lecture_order.h"
#include "workspace/workspace_memo.h"
#include "settings/settings.h"
#include "resources/app_resource.h"
#include "ui/toolbar.h"
#include "ui/combobox_guard.h"
#include "ui/listbox_presentation.h"
#include "ui/listbox_scroll.h"
#include "ui/lists/local_path_actions.h"
#include "workspace/directory_hierarchy.h"
#include "workspace/directory_labels.h"
#include "workspace/session_last_open_store.h"
#include "workspace/session_file_organization.h"
#include "workspace/file_labels.h"
#include "workspace/list_label_batch.h"
#include "ui/application_shortcuts.h"
#include "ui/page_number.h"
#include "ui/office_conversion_progress.h"
#include "ui/noop_nav_guard.h"
#include "clrop/bridge.h"
#include "ui/splitter.h"
#include "core/atomic_write.h"
#include "diagnostics/normal_operations.h"
#include "diagnostics/managed_abnormal_exit_report.h"
#include "diagnostics/about_application.h"
#include "diagnostics/open_work_counters.h"
#include "workspace/workspace_config_io.h"
#include "ui/core/main_window_api.h"
#include "ui/core/setup_file_verification.h"
#include "workspace/temp_external_lectures.h"
#include "workspace/workspace_actions.h"
#include "ui/dialogs/dialogs.h"
#include "workspace/workspace_tree.h"
#include "workspace/directory_switch.h"
#include "workspace/file_ops.h"
#include "workspace/workspace_resource_identity.h"
#include "workspace/workspace_write_lock.h"
#include "app/main_close_policy.h"
#include "ui/menus/main_debug_menu.h"
#include "ui/dialogs/write_checks_dialog.h"
#include "ui/dialogs/pdf_pair_finder.h"
#include "ui/dialogs/pending_write_retry.h"
#include "diagnostics/write_checks.h"
#include "ui/menus/context_menu_helpers.h"
#include "core/identity_path_scope.h"
#include "app/main_escape_backup.h"
#include "app/readonly_viewer_launch.h"
#include "core/windows_command_line.h"

bool HandleAnnotToolShortcutInLoop(HWND owner, const MSG& msg);
[[nodiscard]] bool HandleMainApplicationShortcutInLoop(HWND owner, const MSG& msg);
bool HandleFixedAnnotToolNavigationShortcutInLoop(HWND owner, const MSG& msg);
bool HandleAnnotColorCycleShortcutInLoop(HWND owner, const MSG& msg);
bool HandleMainPdfZoomShortcutInLoop(HWND owner, const MSG& msg);
#include "ui/menus/main_menu_owner_draw.h"
#include "ui/theme_presentation.h"
#include "ui/menus/main_menu_snapshot.h"
#include "ui/menus/main_status_display.h"
#include "workspace/main_workspace_logs.h"
#include "ui/menus/menu_build.h"
#include "app/startup_document_route.h"
#include "app/startup_instance.h"
#include "app/startup_last_open_store.h"
#include "app/main_window_liveness_policy.h"
#include "app/main_window_recovery_notice.h"
#include "ui/core/wheel_routing.h"
#include "ui/dialogs/annot_math_panel.h"
#include "note_view/bottom_math_panel.h"
#include "ui/dialogs/export_dialog.h"
#include "ui/dialogs/export_commands.h"
#include "office/docx_space_protection.h"
#include "fpdf_edit.h"
#include "fpdf_save.h"
#include <richedit.h>
#include <commctrl.h>
#include <shlobj.h>
#include <imm.h>
#include <oleacc.h>
#include <wincodec.h>
#include <climits>
#include <chrono>
#include <iterator>
#include <regex>
#include <unordered_set>
#include <unordered_map>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <sstream>
#include <vector>

void LayoutChildren(HWND hWnd);
static void LayoutChildrenLive(HWND hWnd);
static void LayoutChildrenImpl(HWND hWnd, ui::LayoutPass pass);
void SyncBottomPaneAfterNoteLoad(HWND hWnd);
void AutoOpenSingleSessionFiles(HWND hWnd);
static bool ActivateExistingInstance();
static HANDLE g_hSingleInstanceMutex = nullptr;
HANDLE g_hSingleInstanceReadyEvent = nullptr;
static HANDLE g_hStartupWatchdogThread = nullptr;
static DWORD WINAPI StartupWatchdogThread(LPVOID);
static void AppendStartupWatchdogLog(const char* line);
static void RecoverSelfMainWindowOrRequestClose();
static HANDLE g_hStartupAbortAckEvent = nullptr;
static DWORD g_mainThreadId = 0;
// MainWndProc WM_APP message; keep value in the central registry in core/app_core.h.
// Main thread WM_APP message; keep value in the central registry in core/app_core.h.
static HANDLE g_hSingleInstanceShutdownRequestEvent = nullptr;
static HANDLE g_hProcessShutdownRequestEvent = nullptr;
static HANDLE g_hSingleInstanceShutdownStopEvent = nullptr;
static HANDLE g_hSingleInstanceShutdownThread = nullptr;
static DWORD WINAPI SingleInstanceShutdownRequestThread(LPVOID);
// Workers coalesce diagnostics without touching the app log mutex or disk.
// Only the UI owner drains them on recovery/cleanup.
enum class StartupMonitorEvent : unsigned {
    RecoveryRequested = 1, RequestFailed = 2, UserRequested = 4,
    NoticeUnavailable = 8, MonitorUnavailable = 16, ShutdownRequested = 32,
};
static_assert(std::atomic<unsigned>::is_always_lock_free);
static std::atomic<unsigned> s_startupMonitorEvents{0};
// MainWndProc timer ID; keep unique with the MainWndProc timer registry in core/app_core.h.
static constexpr UINT_PTR kExitRetryTimerId = 0x5E11;
static constexpr ULONGLONG kExitSaveWaitPromptMs = 30000;
// MainWndProc: only active while cooperative process-exit observations exist.
static constexpr UINT_PTR kProcessShutdownObserveTimerId = 0x50C;
static std::vector<ProcessShutdownObservation> s_processShutdownObservations;
static bool s_exitInProgress = false;
static bool s_exitPending = false;
// Start of the current wait for an active save before exit, and whether the
// user was already asked during this wait (so a stuck save cannot trap exit).
static ULONGLONG s_exitPendingSinceTick = 0;
static bool s_exitWaitPrompted = false;
static bool s_systemEndSessionObserved = false;
static constexpr int kManagedAbnormalExitCode = 3;
struct ManagedAbnormalExitState {
    bool requested = false;
    bool completed = false;
    bool reportPending = false;
    int exitCode = 0;
    std::wstring triggerTitle;
    std::wstring triggerMessage;
    std::wstring reportText;
};
static ManagedAbnormalExitState s_managedAbnormalExit;
static bool s_inSizeMove = false;
bool s_ignoreLectureSelChange = false;
static bool s_skipAutoChildFocusOnce = false;
enum class ListClickKind {
    Pdf,
    Note
};

struct ListClickState {
    ListClickKind kind = ListClickKind::Pdf;
    int preSel = -1;
    int hitIndex = -1;
    bool tracking = false;
    bool suppressNextScroll = false;
    int pendingSel = -1;
    std::wstring openPath; // snapshot at WM_LBUTTONDOWN to avoid "newly opened file" false positives
};

static ListClickState s_pdfListClick{ListClickKind::Pdf};
static ListClickState s_noteListClick{ListClickKind::Note};
std::unordered_set<std::wstring> s_searchTempPdfKeys;
std::unordered_set<std::wstring> s_searchTempNoteKeys;
struct DirectoryListDblClickState {
    bool pending = false;
    bool cancelled = false;
    int hitIndex = -1;
    POINT start{};
};

static DirectoryListDblClickState s_lectureListDblClick;
static DirectoryListDblClickState s_sessionListDblClick;
static int  CalcListItemHeight();
static void OrganizeCurrentSessionFiles(HWND hWnd);
static void OnLectureSelChange(HWND hWnd);
static void OnSessionSelChange(HWND hWnd);
static void OnPdfSelChange(HWND hWnd);
static void OnNoteSelChange(HWND hWnd);
static bool FocusAutoOpenedSoleNoteForEditing();
void ReloadSessionsAndSelect(const std::wstring& lecturePath,
                                    const std::wstring& desiredPath,
                                    bool reopenFiles);
void RefreshStatusDisplay(HWND hWnd);
int CurrentLectureIndex();
int CurrentSessionIndex();
int CurrentPdfIndex();
int CurrentNoteIndex();
static bool HandleAppExit(HWND hWnd);
static bool HandleManagedAbnormalExit(HWND hWnd);
static void FinalizeAppExitState(HWND hWnd);
static void ClearManagedAbnormalExitRequest();
static std::wstring BuildManagedAbnormalExitReportText(bool noteHadDirty,
                                                       bool noteStageOk,
                                                       bool annotHadDirty,
                                                       bool annotStageOk);
static bool PrepareWorkspaceRestart(HWND hWnd);
static bool RestoreStartupLastOpenSelection(HWND hWnd);
static void RebuildFileListBox(HWND list, const std::vector<FileEntry>& files);
void ShowOtherPackageHeadlessProcessDiagnostics(HWND hWnd);
namespace {
}
void LoadLectures();
static void SetBottomPaneRuntimeMode(BottomPanePin pin, BottomNoteMode noteMode);
static void ReloadWorkspaceFromRoot(HWND hWnd, const std::wstring& root, bool promptClassdir, bool persistConfig);
static void ScrollPdfToFileStart();
static void ScrollNoteToFileStart();
static bool SetListboxSelAndNotify(HWND list, int newSel);
static bool OpenNoteIfDifferent(HWND hWnd, const std::wstring& path);
static void StartAutoOpenedPdfBeforeNote();
bool OpenPdfIfDifferent(HWND hWnd, const std::wstring& path);
void LoadSessions(const std::wstring& lecturePath);
void LoadFiles(const SessionEntry& session, std::wstring& preferredPdf, std::wstring& preferredNote);
bool ValidateCreateFileSystemName(HWND owner,
                                  const std::wstring& name,
                                  const std::wstring& title);
bool IsWorkspaceReservedImportDirectoryName(const std::filesystem::path& path);
void EnterNoteNormalMode(HWND hWnd);
static bool EnsureListboxSelection(HWND list);
static bool ShowDirectoryListContextMenu(HWND list, LPARAM lParam);
static bool ShowDirectoryHierarchyPopup(HWND owner,
                                        const std::filesystem::path& root,
                                        const std::wstring& label,
                                        POINT screenPt);
static bool IsOfficeFileListPath(const std::wstring& path);
static bool CanOpenPdfListPathInApp(const std::wstring& path);
static std::wstring FirstOpenablePdfListPath();
static std::wstring SoleCurrentSessionFilePath(const std::vector<FileEntry>& files);
static void RestorePdfListSelectionToCurrent();
static bool PromptOfficeFileListAction(HWND owner, const std::wstring& officePath);
static LRESULT CALLBACK PdfNoteListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                        UINT_PTR, DWORD_PTR);
static LRESULT CALLBACK DirectoryListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                          UINT_PTR, DWORD_PTR);
static bool IsExplicitImeTargetWindow(HWND hWnd);
void EnforceImePolicyForWindow(HWND hWnd);
bool ShouldSkipImeMessageInLoop(const MSG& msg);
static bool DrawLeftPaneListItem(const DRAWITEMSTRUCT* dis);

namespace {
}

static bool PromptStayOrOpenDiffManager(HWND hWnd,
                                        const std::wstring& blockedAction,
                                        const std::wstring& failureDetail) {
    // A failed integration queues its recovery window. Do not let it open on
    // its own after an aborted operation: explain and let the user choose.
    if (recovery::HasPendingStageRecovery()) {
        const std::filesystem::path stage = recovery::TakePendingStageRecovery();
        SaveLastPdfViewInfo();
        if (!hWnd) return false;
        SilentDialogOptions dialog;
        dialog.title = localization::Text(L"main.ui.ea6a7d5bcb5c").c_str();
        dialog.message = localization::Format(L"main.staged_diff.operation_needs_recovery", {
            { L"ACTION", blockedAction }
        });
        if (!failureDetail.empty()) {
            dialog.message += L"\n\n";
            dialog.message += failureDetail;
        }
        dialog.kind = SoftNoticeKind::Warning;
        dialog.buttons = SilentDialogButtons::YesNo;
        dialog.defaultResult = SilentDialogResult::No;
        dialog.escapeResult = SilentDialogResult::No;
        dialog.yesLabel = localization::Text(L"ui.layout.exit_save_failed.recover");
        dialog.noLabel = localization::Text(L"main.ui.0684d9a0cd66").c_str();
        if (ShowSilentDialog(hWnd, dialog) == SilentDialogResult::Yes)
            recovery::RequestStageRecovery(hWnd, stage);
        return false;
    }
    // A blocked switch can be the last action before the user restarts the app.
    // Keep the PDF restore point current even though the document itself stays open.
    SaveLastPdfViewInfo();
    if (!hWnd) return false;
    if (!file_output::HasAnyStagedDiffs()) {
        std::wstring msg = blockedAction;
        msg += L"を中止しました。\n現在のファイルはそのままです。";
        // A save/stage preparation error can occur before a diff exists.  Do
        // not direct the user to Diff Manager in that case: it cannot resolve
        // the problem and made an IME-state failure look like a missing diff.
        msg += localization::Text(L"main.ui.455309e62a34").c_str();
        ShowSoftNotice(hWnd, msg, SoftNoticeKind::Warning);
        return false;
    }

    SilentDialogOptions dialog;
    dialog.title = localization::Text(L"main.ui.ea6a7d5bcb5c").c_str();
    dialog.message = localization::Format(L"main.staged_diff.operation_blocked", {
        { L"ACTION", blockedAction }
    });
    if (!failureDetail.empty()) {
        dialog.message += L"\n\n";
        dialog.message += failureDetail;
    }
    const std::wstring stagedLocations = file_output::FormatStagedDiffLocationSummary();
    if (!stagedLocations.empty()) {
        dialog.message += L"\n\n";
        dialog.message += stagedLocations;
    }
    dialog.kind = SoftNoticeKind::Warning;
    dialog.buttons = SilentDialogButtons::YesNo;
    dialog.defaultResult = SilentDialogResult::Yes;
    dialog.escapeResult = SilentDialogResult::No;
    dialog.yesLabel = localization::Text(L"main.ui.9b59f5e7e12f").c_str();
    dialog.noLabel = localization::Text(L"main.ui.0684d9a0cd66").c_str();
    if (ShowSilentDialog(hWnd, dialog) == SilentDialogResult::Yes) {
        ShowStageManagerDialog(hWnd);
    }
    return false;
}

const wchar_t kLectureSettingsDirName[] = L"__pdf_note_workspace__";  // workspace_layout::kRootName
static constexpr wchar_t kLectureLastOpenFileName[] = L"lecture_last_open.txt";
static HBRUSH s_hShortcutTagBrush = nullptr;
static COLORREF s_shortcutTagBrushColor = CLR_INVALID;


using StartupLastOpenTarget = startup_last_open::Target;


struct StatusDisplayStateSnapshot {
    std::wstring text;

    bool operator==(const StatusDisplayStateSnapshot& other) const {
        return text == other.text;
    }
};

static std::optional<MainMenuStateSnapshot> s_lastMainMenuStateSnapshot;
static std::optional<StatusDisplayStateSnapshot> s_lastStatusDisplayStateSnapshot;
enum class StatusDisplayDensity {
    Full,
    Endpoints,
    Ellipsis,
};

// Once the top-level menu has actually wrapped, only reduce the status detail
// for the remainder of this run so the menu bar does not oscillate between rows.
// Keep the outer hierarchy entries first; only fall back to the old all-ellipsis
// form when even those two entries cannot share the menu row.
static StatusDisplayDensity s_statusDisplayDensity = StatusDisplayDensity::Full;
static int s_deferredMainWindowUiRefreshDepth = 0;
static bool s_deferredMainWindowUiRefreshPending = false;
static HWND s_deferredMainWindowUiRefreshOwner = nullptr;


HACCEL BuildAccelerators();
bool HandleMainPdfZoomShortcutInLoop(HWND owner, const MSG& msg);
bool HandleFixedAnnotToolNavigationShortcutInLoop(HWND owner, const MSG& msg);
bool HandleAnnotColorCycleShortcutInLoop(HWND owner, const MSG& msg);
void RefreshMainMenuBar(HWND hWnd);
void RefreshMainWindowUiState(HWND hWnd);
static std::wstring BuildSaveStateStatusText();
HWND MainDialogOwner(HWND owner);
static void ShowMainSoftNotice(HWND owner, const std::wstring& text,
                               SoftNoticeKind kind = SoftNoticeKind::Info);
void AppendMainOperationExceptionLog(const char* area, const char* detail);
void ReportMainOperationException(HWND owner, const wchar_t* operation);
static void RestorePreviousNoteAfterException(HWND owner, const std::wstring& previousNotePath);
static void RestorePreviousPdfAfterException(HWND owner, const std::wstring& previousPdfPath);
static void RestoreLectureSessionStateAfterException(HWND owner,
                                                     const std::wstring& previousLecturePath,
                                                     const std::wstring& previousSessionPath,
                                                     const std::wstring& previousPdfPath,
                                                     const std::wstring& previousNotePath);
bool ConfirmMainYesNo(HWND owner, const std::wstring& title, const std::wstring& message,
                             SoftNoticeKind kind, SilentDialogResult defaultResult,
                             SilentDialogResult escapeResult);
static void ArchiveWorkspaceLogFiles(HWND owner);
static void DeleteWorkspaceLogFiles(HWND owner);
static void ToggleAllDebugLogs(HWND owner);

struct ScopedDeferredMainWindowUiRefresh {
    explicit ScopedDeferredMainWindowUiRefresh(HWND owner) {
        HWND resolvedOwner = g_hMainWnd ? g_hMainWnd : owner;
        if (resolvedOwner) {
            s_deferredMainWindowUiRefreshOwner = resolvedOwner;
        }
        ++s_deferredMainWindowUiRefreshDepth;
    }

    ~ScopedDeferredMainWindowUiRefresh() {
        if (s_deferredMainWindowUiRefreshDepth <= 0) return;
        --s_deferredMainWindowUiRefreshDepth;
        if (s_deferredMainWindowUiRefreshDepth != 0 || !s_deferredMainWindowUiRefreshPending) return;
        HWND owner = s_deferredMainWindowUiRefreshOwner;
        s_deferredMainWindowUiRefreshPending = false;
        s_deferredMainWindowUiRefreshOwner = nullptr;
        if (owner) {
            RefreshMainWindowUiState(owner);
        }
    }
};

struct ScopedDeferredLeftPaneSelection {
    ScopedDeferredLeftPaneSelection() {
        BeginDeferredLeftPaneSelection();
    }

    ~ScopedDeferredLeftPaneSelection() {
        EndDeferredLeftPaneSelection();
    }
};
// MainWndProc WM_APP message; keep value in the central registry in core/app_core.h.
static constexpr UINT kMsgListMaybeScroll = WM_APP + 120;
static constexpr UINT_PTR kListReselectTimerId = 0x12001;
static constexpr bool kEnableSwitchTimingLogs = true;

static void EmitSwitchTimingLine(const std::wstring& line) {
    std::wstring out = line + L"\n";
    OutputDebugStringW(out.c_str());
    if (!kEnableSwitchTimingLogs) return;
    AppendAppLogLine(AppLogKind::SwitchTiming, line);
}

static std::wstring FormatTimingMs(double ms) {
    wchar_t buf[64] = {};
    swprintf_s(buf, L"%.2f", ms);
    return std::wstring(buf);
}

static std::wstring ShortPathForTiming(const std::wstring& path) {
    if (path.empty()) return L"(empty)";
    try {
        std::filesystem::path p(path);
        if (!p.filename().empty()) return p.filename().wstring();
    } catch (...) {
    }
    return path;
}

class SwitchTimingScope {
public:
    SwitchTimingScope(const wchar_t* op, const std::wstring& targetPath)
        : m_op(op ? op : L"switch"),
          m_target(ShortPathForTiming(targetPath)),
          m_outcome(L"unfinished") {
        if (!kEnableSwitchTimingLogs) return;
        if (!QueryPerformanceFrequency(&m_freq)) return;
        QueryPerformanceCounter(&m_start);
        m_last = m_start;
        m_enabled = true;
        LogLine(L"begin", 0.0, 0.0);
    }

    void Mark(const wchar_t* step) {
        if (!m_enabled) return;
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const double lapMs = ElapsedMs(m_last, now);
        const double totalMs = ElapsedMs(m_start, now);
        LogLine(step ? step : L"step", lapMs, totalMs);
        m_last = now;
    }

    void SetOutcome(const wchar_t* outcome) {
        m_outcome = outcome ? outcome : L"unknown";
    }

    ~SwitchTimingScope() {
        if (!m_enabled) return;
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        const double totalMs = ElapsedMs(m_start, now);
        std::wstring line = L"[switch_timing] op=" + m_op +
                            L" target=\"" + m_target + L"\"" +
                            L" result=" + m_outcome +
                            L" total_ms=" + FormatTimingMs(totalMs);
        EmitSwitchTimingLine(line);
    }

private:
    double ElapsedMs(const LARGE_INTEGER& from, const LARGE_INTEGER& to) const {
        const LONGLONG delta = to.QuadPart - from.QuadPart;
        return (1000.0 * static_cast<double>(delta)) / static_cast<double>(m_freq.QuadPart);
    }

    void LogLine(const wchar_t* step, double lapMs, double totalMs) const {
        std::wstring line = L"[switch_timing] op=" + m_op +
                            L" target=\"" + m_target + L"\"" +
                            L" step=" + (step ? step : L"step") +
                            L" lap_ms=" + FormatTimingMs(lapMs) +
                            L" total_ms=" + FormatTimingMs(totalMs);
        EmitSwitchTimingLine(line);
    }

    bool m_enabled = false;
    LARGE_INTEGER m_freq{};
    LARGE_INTEGER m_start{};
    LARGE_INTEGER m_last{};
    std::wstring m_op;
    std::wstring m_target;
    std::wstring m_outcome;
};

class SwitchBackdropGuard {
public:
    explicit SwitchBackdropGuard(HWND owner) : m_owner(owner) {}

    void AddWindow(HWND hwnd) {
        if (!hwnd || !IsWindow(hwnd)) return;
        for (const auto& e : m_entries) {
            if (e.hwnd == hwnd) return;
        }
        Entry e{};
        e.hwnd = hwnd;
        e.wasVisible = (IsWindowVisible(hwnd) != FALSE);
        m_entries.push_back(e);
    }

    void Activate() {
        if (m_active) return;
        bool anyHidden = false;
        for (const auto& e : m_entries) {
            if (!e.wasVisible) continue;
            ShowWindow(e.hwnd, SW_HIDE);
            anyHidden = true;
        }
        m_active = anyHidden;
        if (m_active) {
            RedrawWindow(ResolveOwner(), nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            PaintBackdropRects();
        }
    }

    ~SwitchBackdropGuard() {
        if (!m_active) return;
        for (const auto& e : m_entries) {
            if (!e.wasVisible) continue;
            ShowWindow(e.hwnd, SW_SHOWNA);
        }
        RedrawWindow(ResolveOwner(), nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }

private:
    struct Entry {
        HWND hwnd = nullptr;
        bool wasVisible = false;
    };

    HWND ResolveOwner() const {
        if (m_owner && IsWindow(m_owner)) return m_owner;
        if (g_hMainWnd && IsWindow(g_hMainWnd)) return g_hMainWnd;
        if (!m_entries.empty()) {
            HWND root = GetAncestor(m_entries.front().hwnd, GA_ROOT);
            if (root && IsWindow(root)) return root;
        }
        return nullptr;
    }

    static COLORREF BackdropColorForWindow(HWND hwnd) {
        if (hwnd == g_hPdfView) {
            return g_theme.pdfBg;
        }
        if (hwnd == g_hNoteEdit || hwnd == g_hNoteRender) {
            return g_noteBgColor;
        }
        return g_theme.panelBg;
    }

    void PaintBackdropRects() const {
        HWND owner = ResolveOwner();
        if (!owner || !IsWindow(owner)) return;
        HDC hdc = GetDC(owner);
        if (!hdc) return;
        RECT ownerClient{};
        GetClientRect(owner, &ownerClient);
        for (const auto& e : m_entries) {
            if (!e.wasVisible || !e.hwnd || !IsWindow(e.hwnd)) continue;
            RECT rc{};
            if (!GetWindowRect(e.hwnd, &rc)) continue;
            MapWindowPoints(HWND_DESKTOP, owner, reinterpret_cast<LPPOINT>(&rc), 2);
            RECT clipped{};
            if (!IntersectRect(&clipped, &rc, &ownerClient)) continue;
            HBRUSH br = CreateSolidBrush(BackdropColorForWindow(e.hwnd));
            if (!br) continue;
            FillRect(hdc, &clipped, br);
            DeleteObject(br);
        }
        ReleaseDC(owner, hdc);
    }

    HWND m_owner = nullptr;
    std::vector<Entry> m_entries;
    bool m_active = false;
};

#include "features/external_files/main_temp_external.cppinc"


static bool HasClropFilesUnderPath(const std::filesystem::path& root) {
    if (root.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(root, ec) || ec) return false;
    if (!std::filesystem::is_directory(root, ec) || ec) return false;

    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); ++it) {
        bool isReparse = false;
        if (TryIsReparsePointNoFollow(it->path(), isReparse) && isReparse) {
            it.disable_recursion_pending();
            continue;
        }
        std::error_code stEc;
        if (!it->is_regular_file(stEc) || stEc) continue;
        std::wstring ext = it->path().extension().wstring();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        if (ext == L".clrop") return true;
    }
    return false;
}

static bool ConfirmRecommendedPdfExportBeforeRemovingTempLecture(HWND owner,
                                                                 const std::filesystem::path& lectureRoot) {
    if (!HasClropFilesUnderPath(lectureRoot)) return true;

    std::wstring msg = localization::Text(g_config.studentMode
        ? L"main.temp_external.clrop_warning_lecture"
        : L"main.temp_external.clrop_warning_parent");
    return ConfirmMainYesNo(owner, GetUiText().menuRemoveTempExternalLecture, msg,
                            SoftNoticeKind::Info, SilentDialogResult::No,
                            SilentDialogResult::No);
}

static std::wstring SessionKey(const SessionEntry& s) {
    return SessionKeyFromPath(s.path);
}

std::wstring NowTimestampString() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    wchar_t buf[32];
    swprintf(buf, 32, L"%04d%02d%02d_%02d%02d%02d",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec);
    return buf;
}


enum class SessionAutoOpenMode { Off, Edit, View };

static COLORREF BlendColor(COLORREF a, COLORREF b, double t) {
    int ar = GetRValue(a), ag = GetGValue(a), ab = GetBValue(a);
    int br = GetRValue(b), bg = GetGValue(b), bb = GetBValue(b);
    int r = static_cast<int>(std::lround(ar + (br - ar) * t));
    int g = static_cast<int>(std::lround(ag + (bg - ag) * t));
    int b2 = static_cast<int>(std::lround(ab + (bb - ab) * t));
    return RGB(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b2, 0, 255));
}

static SessionAutoOpenMode ParseSessionAutoOpenMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"off") return SessionAutoOpenMode::Off;
    if (m == L"edit") return SessionAutoOpenMode::Edit;
    if (m == L"view") return SessionAutoOpenMode::View;
    return SessionAutoOpenMode::Off;
}




static std::wstring FormatSig2(double v) {
    wchar_t buf[32]{};
    swprintf(buf, 32, L"%.2g", v);
    std::wstring s = buf;
    if (v >= 0.0 && v < 10.0 && std::floor(v) == v &&
        s.find(L'.') == std::wstring::npos &&
        s.find(L'e') == std::wstring::npos && s.find(L'E') == std::wstring::npos) {
        s += L".0";
    }
    return s;
}

static void DebugAppendLayoutLog(const wchar_t*, HWND, int, int) {}

static void EnableOwnerDrawButton(HWND hWnd);
void ApplyOwnerDrawUi(HWND hWnd);

void UpdateSessionLastOpenTargetsAfterOpen() {
    RememberCurrentSessionFiles();
    (void)SaveStartupLastOpenTarget();
}

static std::filesystem::path LectureSettingsDir() {
    if (g_workspaceRoot.empty()) return {};
    return std::filesystem::path(g_workspaceRoot) / kLectureSettingsDirName;
}

static std::filesystem::path PdfViewPositionsFilePath() {
    if (g_workspaceRoot.empty()) return {};
    return workspace_layout::Recent(std::filesystem::path(g_workspaceRoot)) / L"pdf_view_positions.txt";
}

static bool BackupTempFileToEscape(const std::filesystem::path& src, std::filesystem::path* outBackupPath) {
    if (outBackupPath) outBackupPath->clear();
    if (g_workspaceRoot.empty() || src.empty()) return false;
    if (!EnsureWorkspaceResourceDirs(nullptr)) return false;
    return main_escape_backup::MoveStateToBackup(g_workspaceRoot, src, NowTimestampString(), outBackupPath);
}

static bool ResetLectureLastOpenTimes(std::filesystem::path* outBackupPath) {
    return BackupTempFileToEscape(LectureLastOpenFilePath(), outBackupPath);
}

static bool ResetSessionLastOpenTimes(std::filesystem::path* outBackupPath) {
    if (!BackupTempFileToEscape(SessionLastOpenFilePath(), outBackupPath)) return false;
    ClearSessionLastOpenMap();
    return true;
}

static bool OpenStartupDocumentPath(HWND hWnd, const std::wstring& rawPath) {
    using startup_document_route::Status;
    const auto target = startup_document_route::Resolve(rawPath, g_workspaceRoot, g_config);
    switch (target.status) {
    case Status::Empty:
        return false;
    case Status::Missing:
        ShowSoftNotice(hWnd, localization::Format(L"main.startup_document.not_found", {{L"PATH", target.path.wstring()}}),
                       SoftNoticeKind::Warning);
        return false;
    case Status::Unsupported:
        ShowSoftNotice(hWnd, localization::Format(L"main.startup_document.unsupported", {{L"PATH", target.path.wstring()}}),
                       SoftNoticeKind::Warning);
        return false;
    case Status::OutsideWorkspace:
        ShowSoftNotice(hWnd, localization::Text(L"main.startup_document.outside_workspace"), SoftNoticeKind::Warning);
        return false;
    case Status::Ready:
        break;
    }
    if (!target.lecture.empty()) {
        g_currentLecturePath = target.lecture.wstring();
        LoadLectures();
        LoadSessions(g_currentLecturePath);
        const int index = FindSessionIndexByPath(target.session.wstring());
        if (index >= 0) {
            std::wstring prefPdf, prefNote;
            LoadFiles(g_sessions[static_cast<size_t>(index)], prefPdf, prefNote);
        }
    }

    const bool opened = OpenPdfIfDifferent(hWnd, target.path.wstring());
    if (opened) {
        SyncLeftPaneSelection();
        RefreshMainWindowUiState(hWnd);
        if (g_hPdfView) SetFocus(g_hPdfView);
    }
    return opened;
}

static bool OpenPendingStartupDocument(HWND hWnd) {
    std::wstring path = ConsumePendingStartupOpenDocumentPath();
    if (path.empty()) return false;
    ScopedDocumentOpenLockNoticeSuppression suppressDocumentOpenLockNotice;
    return OpenStartupDocumentPath(hWnd, path);
}

static void PollOtherPackageShutdownRequests(HWND hWnd) {
    for (auto it = s_processShutdownObservations.begin(); it != s_processShutdownObservations.end();) {
        const auto status = it->Poll();
        if (status == ProcessShutdownStatus::Pending) { ++it; continue; }
        const wchar_t* id = status == ProcessShutdownStatus::Exited ? L"startup.process.exited" :
            status == ProcessShutdownStatus::TimedOut ? L"startup.process.timeout" : L"startup.process.observe_failed";
        it = s_processShutdownObservations.erase(it);
        ShowSoftNotice(hWnd, localization::Text(id),
                       status == ProcessShutdownStatus::Exited ? SoftNoticeKind::Info : SoftNoticeKind::Warning);
    }
    if (s_processShutdownObservations.empty()) KillTimer(hWnd, kProcessShutdownObserveTimerId);
}

void ShowOtherPackageHeadlessProcessDiagnostics(HWND hWnd) {
    const auto processes = FindOtherPackageHeadlessMainProcesses();
    for (const auto& process : processes) {
        SilentDialogOptions dialog;
        dialog.title = localization::Text(L"startup.process.title");
        dialog.message = localization::Text(L"startup.process.detected");
        dialog.paths = {{localization::Text(L"startup.process.location"), process.packageDirectory}};
        if (!process.canRequestShutdown) {
            dialog.message = localization::Text(L"startup.process.legacy");
            dialog.kind = SoftNoticeKind::Warning;
            dialog.buttons = SilentDialogButtons::Ok;
            (void)ShowSilentDialog(hWnd, dialog);
            continue;
        }
        dialog.kind = SoftNoticeKind::Warning;
        dialog.buttons = SilentDialogButtons::YesNo;
        dialog.defaultResult = SilentDialogResult::No;
        dialog.escapeResult = SilentDialogResult::No;
        dialog.yesLabel = localization::Text(L"startup.process.try_exit");
        dialog.noLabel = localization::Text(L"startup.process.leave");
        dialog.preferredWidthPx = 700;
        if (ShowSilentDialog(hWnd, dialog) != SilentDialogResult::Yes) continue;

        SilentDialogOptions confirm = dialog;
        confirm.message = localization::Text(L"startup.process.confirm");
        confirm.yesLabel = localization::Text(L"startup.process.send");
        if (ShowSilentDialog(hWnd, confirm) != SilentDialogResult::Yes) continue;
        auto observation = RequestOtherPackageHeadlessMainProcessShutdown(process);
        if (observation) {
            s_processShutdownObservations.push_back(std::move(*observation));
            if (SetTimer(hWnd, kProcessShutdownObserveTimerId, 250, nullptr)) {
                ShowSoftNotice(hWnd, localization::Text(L"startup.process.sent"), SoftNoticeKind::Info);
                PollOtherPackageShutdownRequests(hWnd);
            } else {
                s_processShutdownObservations.clear();
                ShowSoftNotice(hWnd, localization::Text(L"startup.process.observe_failed"), SoftNoticeKind::Warning);
            }
        } else {
            ShowSoftNotice(hWnd, localization::Text(L"startup.process.changed"), SoftNoticeKind::Warning);
        }
    }
}

static std::vector<std::filesystem::path> ListEscapeBackupsByPrefix(const std::wstring& expectedNamePrefix) {
    return main_escape_backup::ListByPrefix(g_workspaceRoot, expectedNamePrefix);
}

static bool DeleteBackupFiles(const std::vector<std::filesystem::path>& paths,
                              const std::filesystem::path& keepPath) {
    return main_escape_backup::DeleteSelected(g_workspaceRoot, paths, keepPath);
}

static bool PickEscapeBackupFile(HWND owner,
                                 const std::wstring& expectedNamePrefix,
                                 const std::wstring& dialogTitle,
                                 std::filesystem::path* outPath,
                                 std::wstring* outErr,
                                 bool* outCanceled,
                                 const std::wstring& confirmLabel) {
    if (outPath) *outPath = std::filesystem::path{};
    if (outErr) outErr->clear();
    if (outCanceled) *outCanceled = false;
    if (g_workspaceRoot.empty()) {
        if (outErr) *outErr = localization::Text(L"main.ui.55c168692754").c_str();
        return false;
    }
    if (!EnsureWorkspaceResourceDirs(nullptr)) {
        if (outErr) *outErr = localization::Text(L"main.ui.ed98441f5586").c_str();
        return false;
    }
    std::filesystem::path escapeRoot = BackupRootPath();
    std::error_code ec;
    if (!std::filesystem::exists(escapeRoot, ec) || ec || !std::filesystem::is_directory(escapeRoot, ec)) {
        if (outErr) *outErr = localization::Text(L"main.ui.cc57d833f286").c_str();
        return false;
    }

    auto picked = PickFileUnder(owner, escapeRoot, dialogTitle, confirmLabel);
    if (!picked) {
        if (outCanceled) *outCanceled = true;
        return false;
    }
    std::filesystem::path src(*picked);
    if (!IsPathUnderRoot(src, escapeRoot)) {
        if (outErr) *outErr = localization::Text(L"main.ui.5c119b894fc3").c_str();
        return false;
    }
    std::wstring fileName = src.filename().wstring();
    if (fileName.rfind(expectedNamePrefix, 0) != 0) {
        if (outErr) {
            *outErr = localization::Format(L"main.backup.select_prefix", {
                { L"PREFIX", expectedNamePrefix }
            });
        }
        return false;
    }
    if (outPath) *outPath = src;
    return true;
}

static bool RestoreTempDataFromEscape(HWND owner,
                                      const std::filesystem::path& targetPath,
                                      const std::wstring& expectedNamePrefix,
                                      const std::wstring& dialogTitle,
                                      std::wstring* outErr,
                                      bool* outCanceled) {
    std::filesystem::path src;
    if (!PickEscapeBackupFile(owner, expectedNamePrefix, dialogTitle, &src, outErr, outCanceled,
                              localization::Text(L"dialog.action.restore"))) {
        return false;
    }

    std::wstring writeErr;
    const auto result = main_escape_backup::RestoreState(g_workspaceRoot, src, targetPath, &writeErr);
    if (result == main_escape_backup::RestoreResult::Restored) return true;
    if (outErr) {
        if (result == main_escape_backup::RestoreResult::SourceUnavailable) {
            *outErr = localization::Text(L"main.ui.a7f764be475b");
        } else {
            *outErr = localization::Text(L"main.ui.e373c44ecb75");
            if (!writeErr.empty()) *outErr += L"\n" + writeErr;
        }
    }
    return false;
}

static bool AskDeleteOlderBackups(HWND owner,
                                  const std::wstring& menuTitle,
                                  const std::wstring& backupKindLabel,
                                  bool* outDeleteOld) {
    if (outDeleteOld) *outDeleteOld = false;
    if (!outDeleteOld) return false;
    std::wstring msg = localization::Format(L"main.backup.delete_older", {
        { L"KIND", backupKindLabel }
    });
    SilentDialogOptions options;
    options.title = menuTitle;
    options.message = msg;
    options.kind = SoftNoticeKind::Warning;
    options.buttons = SilentDialogButtons::YesNo;
    options.yesLabel = localization::Text(L"dialog.action.delete");
    options.noLabel = localization::Text(L"dialog.action.keep_continue");
    options.defaultResult = SilentDialogResult::No;
    options.escapeResult = SilentDialogResult::No;
    *outDeleteOld = ShowSilentDialog(owner, options) == SilentDialogResult::Yes;
    return true;
}

static long long ParseLectureOpenStamp(const std::wstring& text) {
    long long value = 0;
    int digits = 0;
    for (wchar_t ch : text) {
        if (ch >= L'0' && ch <= L'9') {
            value = value * 10 + (ch - L'0');
            ++digits;
        }
    }
    return (digits > 0) ? value : 0;
}

static bool SaveLectureOpenMap(const std::filesystem::path& path,
                               const std::unordered_map<std::wstring, std::wstring>& entries);

static std::unordered_map<std::wstring, std::wstring> LoadLectureOpenMap(const std::filesystem::path& path) {
    std::unordered_map<std::wstring, std::wstring> entries;
    if (path.empty()) return entries;
    auto readFile = [&](const std::filesystem::path& src) -> bool {
        std::ifstream ifs(src, std::ios::binary);
        if (!ifs) return false;
        std::string buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        if (buf.empty()) return false;
        std::wstring text = UTF8ToWide(buf);
        size_t pos = 0;
        while (pos < text.size()) {
            size_t end = text.find(L'\n', pos);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == L'\r') line.pop_back();
            size_t tab = line.find(L'\t');
            if (tab != std::wstring::npos) {
                std::wstring name = line.substr(0, tab);
                std::wstring stamp = line.substr(tab + 1);
                if (!name.empty() && !stamp.empty()) {
                    entries[name] = stamp;
                }
            }
            pos = end + 1;
        }
        return !entries.empty();
    };
    readFile(path);
    return entries;
}

static bool SaveLectureOpenMap(const std::filesystem::path& path,
                               const std::unordered_map<std::wstring, std::wstring>& entries) {
    if (path.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::vector<std::pair<std::wstring, std::wstring>> ordered(entries.begin(), entries.end());
    std::sort(ordered.begin(), ordered.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    std::string out;
    out.reserve(ordered.size() * 32);
    for (const auto& kv : ordered) {
        std::wstring line = kv.first + L"\t" + kv.second + L"\n";
        std::string utf8 = WideToUTF8(line);
        out.append(utf8);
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

std::unordered_map<std::wstring, long long> LoadLectureOpenTimes(const std::filesystem::path& path) {
    std::unordered_map<std::wstring, long long> times;
    auto entries = LoadLectureOpenMap(path);
    for (const auto& kv : entries) {
        long long stamp = ParseLectureOpenStamp(kv.second);
        if (stamp > 0) times[kv.first] = stamp;
    }
    return times;
}

bool UpdateLectureOpenTime(const std::wstring& lecturePath) {
    if (lecturePath.empty()) return false;
    std::wstring name = std::filesystem::path(lecturePath).filename().wstring();
    if (name.empty()) return false;
    auto path = LectureLastOpenFilePath();
    if (path.empty()) return false;
    auto entries = LoadLectureOpenMap(path);
    entries[name] = NowTimestampString();
    return SaveLectureOpenMap(path, entries);
}

static bool LaunchReadOnlyViewerForPdf(HWND owner, const std::wstring& pdfPath) {
    return LaunchReadOnlyViewerForPdfAt(owner, pdfPath, -1, 0.0, false);
}

static bool PickFileForReadOnlyViewer(HWND owner) {
    // The picker is only shown after an explicit menu action.  Its helper
    // accepts existing local paths and rejects network locations before a
    // viewer process is started.
    const auto selected = PickFileUnder(owner, DialogContextInitialFolder(),
                                        localization::Text(L"menu.viewer.open_file"),
                                        localization::Text(L"ui.local_path.3b3a39d56026"));
    if (!selected.has_value()) return false;
    return IsPdfFile(std::filesystem::path(*selected))
               ? LaunchReadOnlyViewerForPdf(owner, *selected)
               : LaunchReadOnlyViewerForFile(owner, *selected);
}

[[nodiscard]] static bool ReloadWorkspaceListFromContext(HWND list) {
    HWND owner = GetParent(list);
    const bool reloaded = RefreshWorkspaceList(list);
    if (reloaded) RefreshMainWindowUiState(owner);
    ShowSoftNotice(owner, localization::Text(reloaded ? L"workspace.context.list_reloaded"
                                                     : L"workspace.context.list_reload_failed"),
                   reloaded ? SoftNoticeKind::Info : SoftNoticeKind::Warning);
    return true;
}

[[nodiscard]] static bool ShowEmptyWorkspaceListContextMenu(HWND list, LPARAM lParam) {
    HWND owner = GetParent(list);
    if (!owner) return false;
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    if (lParam == -1) { point = {12, 12}; ClientToScreen(list, &point); }
    else {
        POINT clientPoint = point;
        RECT client{};
        ScreenToClient(list, &clientPoint);
        if (!GetClientRect(list, &client) || !PtInRect(&client, clientPoint)) return false;
    }
    const bool canReload = list == g_hLectureList ? !g_workspaceRoot.empty()
        : list == g_hSessionList ? !g_currentLecturePath.empty() : !g_currentSessionPath.empty();
    ui::context_menu::PopupMenu menu;
    if (!menu) return false;
    constexpr UINT kReload = 1;
    AppendMenuW(menu.get(), MF_STRING | (canReload ? 0 : MF_GRAYED), kReload,
                localization::Text(L"workspace.context.reload_list").c_str());
    SetForegroundWindow(owner);
    const UINT command = menu.TrackCommand(owner, point, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY);
    menu.Close();
    if (command == kReload && canReload) return ReloadWorkspaceListFromContext(list);
    return true;
}

static bool ShowPathInExplorer(HWND owner, const std::wstring& pathText) {
    if (pathText.empty()) return false;

    std::filesystem::path target(pathText);
    if (IsUncPath(target)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.e3b3bc9ab218").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    bool isReparse = false;
    if (TryIsReparsePointNoFollow(target, isReparse) && isReparse) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.9160a4ea3405").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(target, ec) || ec) {
        ShowSoftNotice(owner, localization::Format(L"main.path.not_found", {
            { L"PATH", pathText }
        }), SoftNoticeKind::Warning);
        return false;
    }

    const bool isDir = std::filesystem::is_directory(target, ec) && !ec;
    ec.clear();
    const bool isFile = std::filesystem::is_regular_file(target, ec) && !ec;
    if (!isDir && !isFile) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.3fbe32e3a3af").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    std::wstring params = isDir ? QuoteWindowsCommandLineArg(target.wstring())
                                : (L"/select," + QuoteWindowsCommandLineArg(target.wstring()));
    HINSTANCE result = ShellExecuteW(owner, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.0c031c0de1dc").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    return true;
}

static bool IsOfficeFileListPath(const std::wstring& path) {
    return !path.empty() && IsOfficeImportSourcePath(std::filesystem::path(path));
}

static bool CanOpenPdfListPathInApp(const std::wstring& path) {
    if (path.empty()) return false;
    return !IsOfficeFileListPath(path);
}

static std::wstring FirstOpenablePdfListPath() {
    for (const auto& file : g_pdfFiles) {
        if (CanOpenPdfListPathInApp(file.path)) return file.path;
    }
    return {};
}

static std::wstring SoleCurrentSessionFilePath(const std::vector<FileEntry>& files) {
    const auto session = identity_path_scope::LocalPath(g_currentSessionPath);
    if (!session) return {};
    std::wstring sole;
    for (const auto& file : files) {
        const auto path = identity_path_scope::LocalPath(file.path);
        if (!path) continue;
        if (!IsDirectSessionFilePath(*path, *session)) continue;
        if (!sole.empty()) return {};
        sole = file.path;
    }
    return sole;
}

static void TracePdfSelectionRoute(const wchar_t* step, HWND owner, int selectedIndex = -2) {
    if (!preview_trace::IsEnabled()) return;
    const int listSelection = g_hPdfList
        ? static_cast<int>(SendMessageW(g_hPdfList, LB_GETCURSEL, 0, 0))
        : -1;
    preview_trace::Append(
        L"PdfSelectionRoute",
        L"step=" + std::wstring(step ? step : L"(null)") +
        L" owner=" + preview_trace::Window(owner) +
        L" focus=" + preview_trace::Window(GetFocus()) +
        L" listSel=" + std::to_wstring(listSelection) +
        L" selectedIndex=" + std::to_wstring(selectedIndex) +
        L" currentPdfIndex=" + std::to_wstring(CurrentPdfIndex()) +
        L" currentPdfOpen=" + preview_trace::Bool(!CurrentLogicalPdfPath().empty()) +
        L" mainVisible=" + preview_trace::Bool(g_hMainWnd && IsWindowVisible(g_hMainWnd)) +
        L" mainIconic=" + preview_trace::Bool(g_hMainWnd && IsIconic(g_hMainWnd)));
}

static void RestorePdfListSelectionToCurrent() {
    if (!g_hPdfList) return;
    TracePdfSelectionRoute(L"restore_pdf_selection_before", g_hMainWnd);
    const int index = CurrentPdfIndex();
    SendMessageW(g_hPdfList,
                 LB_SETCURSEL,
                 index >= 0 ? static_cast<WPARAM>(index) : static_cast<WPARAM>(-1),
                 0);
    InvalidateRect(g_hPdfList, nullptr, FALSE);
    TracePdfSelectionRoute(L"restore_pdf_selection_after", g_hMainWnd, index);
}

static bool HighlightPdfListPathForPendingOpen(HWND owner, const std::wstring& path) {
    if (!g_hPdfList || path.empty()) return false;
    TracePdfSelectionRoute(L"highlight_pending_open_before", owner);
    const std::wstring targetKey = NormalizePathKey(std::filesystem::path(path));
    for (size_t i = 0; i < g_pdfFiles.size(); ++i) {
        if (NormalizePathKey(std::filesystem::path(g_pdfFiles[i].path)) != targetKey) continue;
        // Password prompts are part of opening this PDF. Reflect that pending
        // open in the list without sending a selection-change notification;
        // cancel/failure paths restore the selection to the currently open PDF.
        SendMessageW(g_hPdfList, LB_SETCURSEL, static_cast<WPARAM>(i), 0);
        InvalidateRect(g_hPdfList, nullptr, FALSE);
        TracePdfSelectionRoute(L"highlight_pending_open_after", owner, static_cast<int>(i));
        return true;
    }
    TracePdfSelectionRoute(L"highlight_pending_open_not_found", owner);
    return false;
}

static bool PromptOfficeFileListAction(HWND owner, const std::wstring& officePath) {
    if (!owner || officePath.empty()) return false;
    std::filesystem::path path(officePath);

    SilentDialogOptions dialog;
    dialog.title = localization::Text(L"main.ui.c48599e41c8b").c_str();
    dialog.message = localization::Format(L"main.office_file.action_prompt", {
        { L"FILE", path.filename().wstring() }
    });
    dialog.kind = SoftNoticeKind::Info;
    dialog.buttons = SilentDialogButtons::YesNoCancel;
    dialog.yesLabel = localization::Text(L"main.ui.7470105ed551").c_str();
    dialog.noLabel = localization::Text(L"main.ui.9208055ca154").c_str();
    dialog.cancelLabel = localization::Text(L"main.ui.3672b0b92134").c_str();
    dialog.defaultResult = SilentDialogResult::Yes;
    dialog.escapeResult = SilentDialogResult::Cancel;
    dialog.paths = {{L"", officePath}};

    const SilentDialogResult result = ShowSilentDialog(owner, dialog);
    if (result == SilentDialogResult::Yes) {
        return ConvertOfficeFileToCurrentSession(owner, path);
    }
    if (result == SilentDialogResult::No) {
        return ShowPathInExplorer(owner, officePath);
    }
    return false;
}

static void ShowSelectedPathDialog(HWND owner,
                                   const std::wstring& label,
                                   const std::wstring& pathText) {
    if (!owner || pathText.empty()) return;
    const std::wstring title = label.empty()
        ? (localization::Text(L"main.ui.eb7a77e31d46").c_str())
        : label;
    SilentDialogOptions dialog;
    dialog.title = title;
    dialog.message = localization::Text(L"main.ui.d012849c040a");
    dialog.kind = SoftNoticeKind::Info;
    dialog.buttons = SilentDialogButtons::YesNoCancel;
    dialog.yesLabel = localization::Text(L"main.ui.eabc3b94d0f6").c_str();
    dialog.noLabel = localization::Text(L"main.ui.9806c16958b1").c_str();
    dialog.cancelLabel = localization::Text(L"main.ui.603bc62f3f34").c_str();
    dialog.defaultResult = SilentDialogResult::Yes;
    dialog.escapeResult = SilentDialogResult::Cancel;
    dialog.paths = {{L"", pathText}};
    const SilentDialogResult result = ShowSilentDialog(owner, dialog);
    if (result == SilentDialogResult::Yes) {
        ShowPathInExplorer(owner, pathText);
    } else if (result == SilentDialogResult::No) {
        CopyPathToClipboard(owner, pathText);
    }
}

static std::wstring RemapChildPathAfterDirectoryMove(const std::filesystem::path& oldParent,
                                                     const std::filesystem::path& newParent,
                                                     const std::wstring& oldChildPath) {
    if (oldChildPath.empty() || oldParent.empty() || newParent.empty()) return L"";
    std::filesystem::path child(oldChildPath);
    if (!IsPathUnderRoot(child, oldParent)) return L"";
    std::error_code ec;
    std::filesystem::path relative = std::filesystem::relative(child, oldParent, ec);
    if (ec || relative.empty()) return L"";
    return (newParent / relative).wstring();
}

static bool IsCurrentLectureTargetPath(const std::filesystem::path& path) {
    return !g_currentLecturePath.empty() &&
           NormalizePathKeyForList(g_currentLecturePath) == NormalizePathKeyForList(path.wstring());
}

static bool IsCurrentSessionTargetPath(const std::filesystem::path& path) {
    return !g_currentSessionPath.empty() &&
           SessionKeyFromPath(g_currentSessionPath) == SessionKeyFromPath(path.wstring());
}

static bool ContainsCurrentSession(const std::filesystem::path& path) {
    return !g_currentSessionPath.empty() && IsPathUnderRoot(g_currentSessionPath, path);
}

static bool IsWorkspaceManagedDirectoryTarget(const std::filesystem::path& path) {
    if (path.empty() || g_workspaceRoot.empty()) return false;
    if (IsPotentialNetworkPath(path)) return false;
    bool isReparse = false;
    if (TryIsReparsePointNoFollow(path, isReparse) && isReparse) return false;
    return IsPathUnderRoot(path, std::filesystem::path(g_workspaceRoot));
}

static bool EnsureDirectoryMutationReady(HWND owner,
                                         const std::filesystem::path& target,
                                         const std::wstring& blockedAction,
                                         bool requireIntegratedSave = false) {
    if (target.empty()) return false;

    const bool touchesCurrentLecture = IsCurrentLectureTargetPath(target);
    const bool touchesCurrentSession = ContainsCurrentSession(target);
    const bool touchesCurrentPdf = !CurrentLogicalPdfPath().empty() &&
                                   IsPathUnderRoot(std::filesystem::path(CurrentLogicalPdfPath()), target);
    const bool touchesCurrentNote = !g_currentNotePath.empty() &&
                                    IsPathUnderRoot(std::filesystem::path(g_currentNotePath), target);
    const bool touchesCurrentState =
        touchesCurrentLecture || touchesCurrentSession || touchesCurrentPdf || touchesCurrentNote;

    if (touchesCurrentState) {
        RememberCurrentSessionFiles();
        if (!SaveNoteIfDirty(owner)) {
            PromptStayOrOpenDiffManager(
                owner,
                blockedAction,
                localization::Text(L"main.ui.5ec6b17ea986").c_str());
            return false;
        }
        if (!file_output::PrepareStagedDiffsForSwitch(owner)) {
            PromptStayOrOpenDiffManager(
                owner,
                blockedAction,
                localization::Text(L"main.ui.5ec6b17ea986").c_str());
            return false;
        }
    }

    if (!file_output::HasPendingOrStagedDiffsUnderPath(target)) return true;

    std::wstring msg = localization::Text(L"main.ui.a1e3568ea4cd").c_str();
    if (!ConfirmMainYesNo(owner, blockedAction, msg, SoftNoticeKind::Warning,
                          SilentDialogResult::No, SilentDialogResult::No)) {
        return false;
    }

    // Deletion must not race a background save. Complete the integration
    // before moving the directory into the recovery area.
    bool saved = true;
    if (requireIntegratedSave) {
        saved = file_output::RunSaveAndIntegrateTransaction(owner);
    } else {
        SaveAllManual(owner);
    }
    if (!saved || file_output::HasPendingOrStagedDiffsUnderPath(target)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.5c35e0b9aae0").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    return true;
}

static bool MoveDirectoryToDeletedItemsEscape(const std::filesystem::path& source,
                                              const wchar_t* prefix,
                                              std::filesystem::path* outMovedPath,
                                              std::wstring* outErr) {
    if (outMovedPath) *outMovedPath = std::filesystem::path{};
    if (outErr) outErr->clear();
    if (source.empty()) return false;

    std::filesystem::path escapeRoot = BackupRootPath();
    if (escapeRoot.empty()) {
        if (outErr) *outErr = localization::Text(L"main.ui.71e7f9a08fe1").c_str();
        return false;
    }

    std::error_code ec;
    std::filesystem::path deletedRoot = workspace_layout::Deleted(std::filesystem::path(g_workspaceRoot)) / NowTimestampString();
    std::filesystem::create_directories(deletedRoot, ec);
    if (ec) {
        if (outErr) {
            *outErr = (localization::Text(L"main.ui.06d3c8d54a48").c_str()) +
                      deletedRoot.wstring() + L"\n" + UTF8ToWide(ec.message());
        }
        return false;
    }

    std::filesystem::path baseName = source.filename();
    if (baseName.empty()) baseName = prefix;
    baseName = std::filesystem::path(std::wstring(prefix) + baseName.wstring());
    std::filesystem::path dest = atomic_write::MakeUniqueDestInDir(deletedRoot, baseName);
    ec = document_source_protection::Rename(source, dest).operationError;
    if (ec) {
        if (outErr) {
            *outErr = (localization::Text(L"main.ui.8c61872a9e0c").c_str()) +
                      source.wstring() + L"\n\n" + UTF8ToWide(ec.message());
        }
        return false;
    }
    if (outMovedPath) *outMovedPath = dest;
    UpdatePinsAfterDirectoryChange(source, {});
    return true;
}

static std::wstring LectureUiText(const wchar_t* lectureId, const wchar_t* parentId) {
    return localization::Text(g_config.studentMode ? lectureId : parentId);
}

static bool RemoveTempExternalLectureFromContext(HWND owner, const std::wstring& lecturePath) {
    if (lecturePath.empty()) return false;
    if (file_output::HasPendingOrStagedDiffsUnderPath(std::filesystem::path(lecturePath))) {
        std::wstring msg = LectureUiText(L"main.temp_external.pending_changes_lecture",
                                         L"main.temp_external.pending_changes_parent");
        if (!ConfirmMainYesNo(owner, GetUiText().menuRemoveTempExternalLecture, msg, SoftNoticeKind::Warning,
                              SilentDialogResult::No, SilentDialogResult::No)) {
            return false;
        }
        if (!file_output::RunSaveAndIntegrateTransaction(owner) ||
            file_output::HasPendingOrStagedDiffsUnderPath(std::filesystem::path(lecturePath))) {
            ShowSoftNotice(owner, LectureUiText(L"main.temp_external.pending_remain_lecture",
                                                 L"main.temp_external.pending_remain_parent"), SoftNoticeKind::Warning);
            return false;
        }
    }
    if (!ConfirmRecommendedPdfExportBeforeRemovingTempLecture(owner, std::filesystem::path(lecturePath))) {
        return false;
    }
    const bool removingCurrent = (!g_currentLecturePath.empty() && lecturePath == g_currentLecturePath);
    if (removingCurrent) {
        RememberCurrentSessionFiles();
        if (!SaveNoteIfDirty(owner)) {
            PromptStayOrOpenDiffManager(
                owner,
                LectureUiText(L"main.temp_external.removing_lecture", L"main.temp_external.removing_parent"),
                localization::Text(L"main.ui.5ec6b17ea986").c_str());
            return false;
        }
        ClearPdfAndNoteSelection();
        ResetSessionAndFiles();
        g_currentLecturePath.clear();
    }
    if (!RemoveTempExternalLecturePath(lecturePath)) return false;
    s_ignoreLectureSelChange = true;
    LoadLectures();
    s_ignoreLectureSelChange = false;
    UpdateWindowTitle(owner);
    RefreshMainMenuBar(owner);
    return true;
}

static bool RenameLectureDirectoryFromContext(HWND owner,
                                             const std::filesystem::path& lecturePath,
                                             const std::wstring& label) {
    if (!IsWorkspaceManagedDirectoryTarget(lecturePath)) return false;
    if (!EnsureDirectoryMutationReady(owner, lecturePath,
                                      LectureUiText(L"main.lecture.rename_action", L"main.parent.rename_action"))) {
        return false;
    }

    std::wstring newName;
    if (!PromptSimpleText(owner,
                          LectureUiText(L"main.lecture.rename", L"main.parent.rename"),
                          lecturePath.filename().wstring(),
                          newName)) {
        return false;
    }
    newName = TrimWhitespace(newName);
    if (newName.empty()) return false;
    if (!ValidateCreateFileSystemName(owner, newName,
                                      LectureUiText(L"main.lecture.rename", L"main.parent.rename"))) {
        return false;
    }
    if (IsWorkspaceReservedImportDirectoryName(std::filesystem::path(newName))) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.058073b6ff28").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    std::filesystem::path dest = lecturePath.parent_path() / newName;
    if (NormalizePathKeyForList(dest.wstring()) == NormalizePathKeyForList(lecturePath.wstring())) return false;
    std::error_code ec;
    if (std::filesystem::exists(dest, ec) && !ec) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.047517fb7ee4").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    const bool wasCurrentLecture = IsCurrentLectureTargetPath(lecturePath);
    const std::wstring remappedSession = RemapChildPathAfterDirectoryMove(lecturePath, dest, g_currentSessionPath);
    const std::wstring remappedPdf = RemapChildPathAfterDirectoryMove(lecturePath, dest, CurrentLogicalPdfPath());
    const std::wstring remappedNote = RemapChildPathAfterDirectoryMove(lecturePath, dest, g_currentNotePath);

    ec = document_source_protection::Rename(lecturePath, dest).operationError;
    if (ec) {
        ShowMainMessageDialog(owner,
                              LectureUiText(L"main.lecture.rename", L"main.parent.rename"),
                              (localization::Text(L"main.ui.4e9bbd360427").c_str()) +
                                  UTF8ToWide(ec.message()),
                              SoftNoticeKind::Warning,
                              {{localization::Text(L"dialog.path.source"), lecturePath.wstring()},
                               {localization::Text(L"dialog.path.destination"), dest.wstring()}});
        return false;
    }

    UpdatePinsAfterDirectoryChange(lecturePath, dest);
    bool prioritySaveFailed = false;
    if (auto priority = g_config.lecturePriorities.find(lecturePath.filename().wstring());
        priority != g_config.lecturePriorities.end()) {
        const auto previousPriorities = g_config.lecturePriorities;
        const int value = priority->second;
        g_config.lecturePriorities.erase(priority);
        g_config.lecturePriorities[newName] = value;
        if (!TryPersistConfig()) {
            g_config.lecturePriorities = previousPriorities;
            prioritySaveFailed = true;
        }
    }

    s_ignoreLectureSelChange = true;
    LoadLectures();
    s_ignoreLectureSelChange = false;
    if (wasCurrentLecture) {
        ClearPdfAndNoteSelection();
        ResetSessionAndFiles();
        g_currentLecturePath.clear();
        const int lectureIndex = FindLectureIndexByPath(dest.wstring());
        if (lectureIndex >= 0) {
            SendMessageW(g_hLectureList, LB_SETCURSEL, lectureIndex, 0);
            OnLectureSelChange(owner);
            if (!remappedSession.empty()) {
                const int sessionIndex = FindSessionIndexByPath(remappedSession);
                if (sessionIndex >= 0) {
                    SetListboxSelAndNotify(g_hSessionList, sessionIndex);
                }
            }
            if (!remappedPdf.empty()) OpenPdfIfDifferent(owner, remappedPdf);
            if (!remappedNote.empty()) OpenNoteIfDifferent(owner, remappedNote);
        }
    } else {
        const bool refreshed = RefreshWorkspaceList(g_hSessionList);
        (void)refreshed;
        SyncLeftPaneSelection();
        RefreshMainWindowUiState(owner);
    }
    if (prioritySaveFailed) {
        ShowSoftNotice(owner, localization::Text(L"lecture_order.save_failed"), SoftNoticeKind::Warning);
    } else {
        ShowSoftNotice(owner,
                       (localization::Text(L"main.ui.07a636c539f8").c_str()) + label,
                       SoftNoticeKind::Info);
    }
    return true;
}

static bool RenameSessionDirectoryFromContext(HWND owner,
                                             const std::filesystem::path& sessionPath,
                                             const std::wstring& lecturePath,
                                             const std::wstring& label) {
    if (!IsWorkspaceManagedDirectoryTarget(sessionPath)) return false;
    if (IsDirectFilesSessionPath(sessionPath.wstring(), lecturePath)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.f723b89b8aca").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    if (!EnsureDirectoryMutationReady(owner, sessionPath,
                                      localization::Text(L"main.ui.eea7b176bb54").c_str())) {
        return false;
    }

    std::wstring newName;
    if (!PromptSimpleText(owner,
                          localization::Text(L"main.ui.1e4cced51092").c_str(),
                          sessionPath.filename().wstring(),
                          newName)) {
        return false;
    }
    newName = TrimWhitespace(newName);
    if (newName.empty()) return false;
    if (!ValidateCreateFileSystemName(owner, newName,
                                      localization::Text(L"main.ui.1e4cced51092").c_str())) {
        return false;
    }
    if (IsWorkspaceReservedImportDirectoryName(std::filesystem::path(newName))) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.058073b6ff28").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    std::filesystem::path dest = sessionPath.parent_path() / newName;
    if (SessionKeyFromPath(dest.wstring()) == SessionKeyFromPath(sessionPath.wstring())) return false;
    std::error_code ec;
    if (std::filesystem::exists(dest, ec) && !ec) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.047517fb7ee4").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }

    const std::wstring previousSession = g_currentSessionPath;
    const bool wasCurrentSession = ContainsCurrentSession(sessionPath);
    const auto remappedSession = IsCurrentSessionTargetPath(sessionPath) ? dest.wstring()
        : RemapChildPathAfterDirectoryMove(sessionPath, dest, previousSession);
    const std::wstring remappedPdf = RemapChildPathAfterDirectoryMove(sessionPath, dest, CurrentLogicalPdfPath());
    const std::wstring remappedNote = RemapChildPathAfterDirectoryMove(sessionPath, dest, g_currentNotePath);

    ec = document_source_protection::Rename(sessionPath, dest).operationError;
    if (ec) {
        ShowMainMessageDialog(owner,
                              localization::Text(L"main.ui.1e4cced51092").c_str(),
                              (localization::Text(L"main.ui.4e9bbd360427").c_str()) +
                                  UTF8ToWide(ec.message()),
                              SoftNoticeKind::Warning,
                              {{localization::Text(L"dialog.path.source"), sessionPath.wstring()},
                               {localization::Text(L"dialog.path.destination"), dest.wstring()}});
        return false;
    }

    UpdatePinsAfterDirectoryChange(sessionPath, dest);
    LoadSessions(lecturePath);
    if (wasCurrentSession) {
        ClearPdfAndNoteSelection();
        ResetSessionAndFiles();
        const int sessionIndex = FindSessionIndexByPath(remappedSession);
        if (sessionIndex >= 0) {
            SetListboxSelAndNotify(g_hSessionList, sessionIndex);
            if (!remappedPdf.empty()) OpenPdfIfDifferent(owner, remappedPdf);
            if (!remappedNote.empty()) OpenNoteIfDifferent(owner, remappedNote);
        }
    } else {
        g_currentSessionPath = previousSession;
        SyncLeftPaneSelection();
        RefreshMainWindowUiState(owner);
    }
    ShowSoftNotice(owner,
                   (localization::Text(L"main.ui.07a636c539f8").c_str()) + label,
                   SoftNoticeKind::Info);
    return true;
}

static bool DeleteLectureDirectoryFromContext(HWND owner,
                                             int lectureIndex,
                                             const std::filesystem::path& lecturePath,
                                             const std::wstring& label) {
    if (IsTempExternalLecturePath(lecturePath.wstring())) {
        return RemoveTempExternalLectureFromContext(owner, lecturePath.wstring());
    }
    if (!IsWorkspaceManagedDirectoryTarget(lecturePath)) return false;
    if (!EnsureDirectoryMutationReady(owner, lecturePath,
                                      LectureUiText(L"main.lecture.delete_action", L"main.parent.delete_action"),
                                      /*requireIntegratedSave=*/true)) {
        return false;
    }

    std::wstring confirm = localization::Format(LectureUiText(L"main.lecture.delete_confirm", L"main.parent.delete_confirm"), {
        { L"PATH", lecturePath.wstring() }
    });
    if (!ConfirmMainYesNo(owner,
                          LectureUiText(L"main.lecture.delete", L"main.parent.delete"),
                          confirm, SoftNoticeKind::Warning,
                          SilentDialogResult::No, SilentDialogResult::No)) {
        return false;
    }

    std::filesystem::path movedPath;
    std::wstring err;
    if (!MoveDirectoryToDeletedItemsEscape(lecturePath, L"lecture_", &movedPath, &err)) {
        ShowMainMessageDialog(owner,
                              LectureUiText(L"main.lecture.delete", L"main.parent.delete"),
                              err, SoftNoticeKind::Warning,
                              {{L"", lecturePath.wstring()}});
        return false;
    }

    const bool wasCurrentLecture = IsCurrentLectureTargetPath(lecturePath);
    s_ignoreLectureSelChange = true;
    if (wasCurrentLecture) {
        ClearPdfAndNoteSelection();
        ResetSessionAndFiles();
        g_currentLecturePath.clear();
    }
    LoadLectures();
    s_ignoreLectureSelChange = false;
    if (wasCurrentLecture) {
        const int count = g_hLectureList
            ? static_cast<int>(SendMessageW(g_hLectureList, LB_GETCOUNT, 0, 0))
            : 0;
        if (count > 0) {
            SetListboxSelAndNotify(g_hLectureList, std::clamp(lectureIndex, 0, count - 1));
        } else {
            RefreshMainWindowUiState(owner);
        }
    } else {
        const bool refreshed = RefreshWorkspaceList(g_hSessionList);
        (void)refreshed;
        SyncLeftPaneSelection();
        RefreshMainWindowUiState(owner);
    }
    ShowSoftNotice(owner,
                   localization::Text(L"main.ui.527a998eb84c").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

static bool DeleteSessionDirectoryFromContext(HWND owner,
                                             int sessionIndex,
                                             const std::filesystem::path& sessionPath,
                                             const std::wstring& lecturePath) {
    if (!IsWorkspaceManagedDirectoryTarget(sessionPath)) return false;
    if (IsDirectFilesSessionPath(sessionPath.wstring(), lecturePath)) {
        ShowSoftNotice(owner,
                       localization::Text(L"main.ui.04908cdc926d").c_str(),
                       SoftNoticeKind::Warning);
        return false;
    }
    if (!EnsureDirectoryMutationReady(owner, sessionPath,
                                      localization::Text(L"main.ui.96c859575e3b").c_str(),
                                      /*requireIntegratedSave=*/true)) {
        return false;
    }

    std::wstring confirm = localization::Format(L"main.session.delete_confirm", {
        { L"PATH", sessionPath.wstring() }
    });
    if (!ConfirmMainYesNo(owner, localization::Text(L"main.ui.f46725ce2c3c").c_str(),
                          confirm, SoftNoticeKind::Warning,
                          SilentDialogResult::No, SilentDialogResult::No)) {
        return false;
    }

    const std::wstring previousSession = g_currentSessionPath;
    const bool wasCurrentSession = ContainsCurrentSession(sessionPath);
    std::filesystem::path movedPath;
    std::wstring err;
    if (!MoveDirectoryToDeletedItemsEscape(sessionPath, L"session_", &movedPath, &err)) {
        ShowMainMessageDialog(owner, localization::Text(L"main.ui.f46725ce2c3c").c_str(),
                              err, SoftNoticeKind::Warning,
                              {{L"", sessionPath.wstring()}});
        return false;
    }

    if (wasCurrentSession) {
        ClearPdfAndNoteSelection();
        ResetSessionAndFiles();
    }
    LoadSessions(lecturePath);
    if (wasCurrentSession) {
        const int count = g_hSessionList
            ? static_cast<int>(SendMessageW(g_hSessionList, LB_GETCOUNT, 0, 0))
            : 0;
        if (count > 0) {
            SetListboxSelAndNotify(g_hSessionList, std::clamp(sessionIndex, 0, count - 1));
        } else {
            RefreshMainWindowUiState(owner);
        }
    } else {
        g_currentSessionPath = previousSession;
        SyncLeftPaneSelection();
        RefreshMainWindowUiState(owner);
    }
    ShowSoftNotice(owner,
                   localization::Text(L"main.ui.932dcc315e37").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

static bool TryGetShortcutPanelRect(const RECT& client, const ui::SplitBands& bands, RECT* out) {
    if (!out) return false;
    int bottomY = bands.hMain.bottom;
    if (bottomY < client.top) bottomY = client.top;
    if (bottomY >= client.bottom) return false;

    if (g_leftPaneCollapsed) return false;
    int leftW = bands.vLeft.left;
    if (leftW <= client.left) return false;
    leftW = std::clamp(leftW, static_cast<int>(client.left), static_cast<int>(client.right));
    if (leftW <= client.left) return false;
    *out = RECT{ client.left, bottomY, leftW, client.bottom };
    return true;
}

static void RedrawWorkspaceLayout(HWND hWnd) {
    ui::RedrawLayoutTree(hWnd);
}

static void ResetSplitToDefault(HWND hWnd) {
    RECT rc{};
    GetClientRect(hWnd, &rc);
    int cw = static_cast<int>(rc.right - rc.left);
    int ch = static_cast<int>(rc.bottom - rc.top);
    if (cw <= 0 || ch <= 0) return;
    int split = ui::SplitBandThickness();
    int maxLeft = cw - kMinPane - kMinPane - split * 2;
    int defLeft = (g_config.defaultLeftWidth > 0) ? g_config.defaultLeftWidth : kDefaultLeftPane;
    g_leftWidth = std::clamp(defLeft, kMinPane, std::max(kMinPane, maxLeft));
    int maxRight = cw - g_leftWidth - kMinPane - split * 2;
    int defRight = (g_config.defaultRightWidth > 0) ? g_config.defaultRightWidth : kDefaultRightPane;
    g_rightWidth = std::clamp(defRight, kMinPane, std::max(kMinPane, maxRight));
    int desiredTop = (g_config.defaultTopHeight > 0)
        ? g_config.defaultTopHeight
        : static_cast<int>(std::round(ch * kTopSplitRatio));
    int maxTop = ch - split - kMinPane;
    g_topHeight = std::clamp(desiredTop, kMinPane, std::max(kMinPane, maxTop));

    // reset left column inner splits to "thirds" of the available list area (band-aware)
    constexpr int kNewBtnH = 28;
    constexpr int kNewBtnGap = 6;
    constexpr int kNewBtnTop = 6;
    int listTopOffset = kNewBtnTop + kNewBtnH + kNewBtnGap;
    int available = std::max(0, g_topHeight - listTopOffset);
    int listSpace = std::max(0, available - split * 2);
    int seg = (listSpace > 0) ? (listSpace / 3) : 0;
    int defSplit1 = g_config.defaultLeftSplit1;
    int defSplit2 = g_config.defaultLeftSplit2;
    if (defSplit1 > 0 && defSplit2 > 0 && defSplit1 < defSplit2) {
        g_leftSplit1 = defSplit1;
        g_leftSplit2 = defSplit2;
    } else {
        g_leftSplit1 = listTopOffset + seg + split;
        g_leftSplit2 = listTopOffset + seg * 2 + split * 2;
    }

    ui::ApplyLayout(hWnd, ui::LayoutPass::Commit);
    RedrawWorkspaceLayout(hWnd);
    PersistConfig();
}

static int CalcListItemHeight() {
    HDC hdc = GetDC(nullptr);
    if (!hdc) return 0;
    HFONT old = nullptr;
    if (g_hUIFont) old = static_cast<HFONT>(SelectObject(hdc, g_hUIFont));
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    if (old) SelectObject(hdc, old);
    ReleaseDC(nullptr, hdc);
    int h = static_cast<int>(tm.tmHeight + tm.tmExternalLeading + 4);
    return h;
}

static void ScrollPdfToFileStart() {
    if (!g_hPdfView || g_pdf.pages.empty()) return;
    g_pdf.scrollX = 0.0;
    JumpToPage(g_hPdfView, 0);
}

static void ScrollNoteToFileStart() {
    if (!g_hNoteEdit) return;
    POINT topLeft{0, 0};
    if (!SendMessageW(g_hNoteEdit, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&topLeft))) {
        SendMessageW(g_hNoteEdit, WM_VSCROLL, SB_TOP, 0);
        SendMessageW(g_hNoteEdit, WM_HSCROLL, SB_LEFT, 0);
    }
}

static void TraceNoteListActivation(const wchar_t* origin,
                                    int selectedIndex,
                                    bool sameOpenNote,
                                    bool preserveRenderedOpeningView) {
    preview_trace::Append(
        L"NoteListActivation",
        L"origin=" + std::wstring(origin ? origin : L"unknown") +
        L" selectedIndex=" + std::to_wstring(selectedIndex) +
        L" currentIndex=" + std::to_wstring(CurrentNoteIndex()) +
        L" sameOpenNote=" + preview_trace::Bool(sameOpenNote) +
        L" preserveRenderedOpeningView=" + preview_trace::Bool(preserveRenderedOpeningView) +
        L" focus=" + preview_trace::Window(GetFocus()) +
        L" vimEnabled=" + preview_trace::Bool(g_noteVimModeEnabled) +
        L" vimNormal=" + preview_trace::Bool(g_noteNormalMode));
}

static void FocusNoteFromListAtFileStart() {
    if (!g_hNoteEdit) return;
    // This also covers returning to the already open note.  Loading a
    // different note starts the hold itself, but the same-note route does
    // not, which would otherwise expose the first line as raw on focus.
    PreserveRenderedNoteOpeningView();
    TraceNoteListActivation(L"focus_file_start_before", CurrentNoteIndex(), true, true);
    SendMessageW(g_hNoteEdit, EM_SETSEL, 0, 0);
    g_noteNormalCaret = 0;
    ScrollNoteToFileStart();
    // Entering a note from the list is a display/focus operation.  It must
    // not implicitly enter Vim normal mode; that transition is reserved for
    // an explicit note command.
    g_noteNormalMode = false;
    OnExitNoteNormalMode();
    SetFocus(g_hNoteEdit);
    SendMessageW(g_hNoteEdit, EM_SETSEL, 0, 0);
    SendMessageW(g_hNoteEdit, EM_SCROLLCARET, 0, 0);
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
    TraceCurrentNoteFocusState(L"focus_file_start_after");
}

static bool OpenOrFocusSelectedNoteAtFileStart(HWND owner) {
    if (!g_hNoteList) return false;
    bool changed = EnsureListboxSelection(g_hNoteList);
    int sel = static_cast<int>(SendMessageW(g_hNoteList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_noteFiles.size())) return false;
    const std::wstring selPath = g_noteFiles[static_cast<size_t>(sel)].path;
    if (selPath.empty()) return false;
    const bool requiresOpen = changed || NormalizePathKey(selPath) != NormalizePathKey(g_currentNotePath);
    TraceNoteListActivation(L"open_or_focus", sel, !requiresOpen, false);
    if (requiresOpen) {
        if (!OpenNoteIfDifferent(owner, selPath)) return false;
    }
    FocusNoteFromListAtFileStart();
    return true;
}

static bool CaptureNoteCaretForNormalMode() {
    const auto selection = GetNoteEditorSelectionAsCanonical(g_hNoteEdit);
    if (!selection || selection->second > std::numeric_limits<DWORD>::max()) return false;
    g_noteNormalCaret = static_cast<DWORD>(selection->second);
    return true;
}

static void FocusNoteEditAtNormalCaret() {
    if (!g_hNoteEdit) return;
    if (!SetNoteEditorSelectionFromCanonical(g_hNoteEdit,
            static_cast<size_t>(g_noteNormalCaret), static_cast<size_t>(g_noteNormalCaret))) return;
    g_noteNormalMode = false;
    OnExitNoteNormalMode();
    SetFocus(g_hNoteEdit);
    SendMessageW(g_hNoteEdit, EM_SCROLLCARET, 0, 0);
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
}

static void CancelAndDisableMainIme(HWND hWnd) {
    if (!hWnd) return;
    HIMC himc = ImmGetContext(hWnd);
    if (himc) {
        ImmNotifyIME(himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
        ImmSetOpenStatus(himc, FALSE);
        ImmReleaseContext(hWnd, himc);
    }
    ImmAssociateContextEx(hWnd, nullptr, 0);
}

static bool IsEditableTextInputControl(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return false;
    wchar_t cls[64]{};
    if (GetClassNameW(hWnd, cls, static_cast<int>(sizeof(cls) / sizeof(cls[0]))) <= 0) {
        return false;
    }
    if (_wcsicmp(cls, L"Edit") == 0 ||
        _wcsicmp(cls, MSFTEDIT_CLASS) == 0 ||
        _wcsnicmp(cls, L"RICHEDIT", 8) == 0) {
        LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
        return (style & ES_READONLY) == 0;
    }
    if (_wcsicmp(cls, L"ComboBox") == 0) {
        LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
        // DropDownList has no text input surface; treat only editable combos as IME targets.
        return (style & CBS_DROPDOWNLIST) == 0;
    }
    return false;
}

static bool IsExplicitImeTargetWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return false;
    if (hWnd == g_hPdfView) {
        return g_pdf.editingText;
    }
    if (hWnd == g_hNoteEdit || (g_hNoteEdit && IsChild(g_hNoteEdit, hWnd))) {
        return !(g_noteVimModeEnabled && g_noteNormalMode);
    }
    return IsEditableTextInputControl(hWnd);
}

static void DisableImeForControl(HWND hWnd) {
    if (!hWnd) return;
    HIMC himc = ImmGetContext(hWnd);
    if (himc) {
        ImmNotifyIME(himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
        ImmSetOpenStatus(himc, FALSE);
        ImmReleaseContext(hWnd, himc);
    }
    ImmAssociateContextEx(hWnd, nullptr, 0);
}

static void EnableImeForControl(HWND hWnd) {
    if (!hWnd) return;
    ImmAssociateContextEx(hWnd, nullptr, IACE_DEFAULT);
}

static HWND ResolveImeTargetWindow(const MSG& msg) {
    HWND focused = GetFocus();
    if (IsExplicitImeTargetWindow(msg.hwnd)) {
        return msg.hwnd;
    }
    if (IsExplicitImeTargetWindow(focused)) {
        return focused;
    }
    return msg.hwnd ? msg.hwnd : focused;
}

static bool IsImeComposingOnWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return false;
    HIMC himc = ImmGetContext(hWnd);
    if (!himc) return false;
    const LONG compBytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, nullptr, 0);
    ImmReleaseContext(hWnd, himc);
    return compBytes > 0;
}

// A composition can be active with an empty IMM payload. Track its lifecycle
// in the actual body edit instead of treating a zero-length payload as idle.
static bool s_shortcutBodyImeComposing = false;
static LRESULT CALLBACK ShortcutBodySubclassProc(HWND window, UINT message,
                                                WPARAM wParam, LPARAM lParam,
                                                UINT_PTR subclassId, DWORD_PTR) {
    if (message == WM_IME_STARTCOMPOSITION) s_shortcutBodyImeComposing = true;
    const LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (message == WM_IME_ENDCOMPOSITION) s_shortcutBodyImeComposing = false;
    if (message == WM_NCDESTROY) {
        s_shortcutBodyImeComposing = false;
        RemoveWindowSubclass(window, ShortcutBodySubclassProc, subclassId);
    }
    return result;
}

void EnforceImePolicyForWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return;
    if (GetWindowThreadProcessId(hWnd, nullptr) != GetCurrentThreadId()) return;
    if (IsExplicitImeTargetWindow(hWnd)) {
        EnableImeForControl(hWnd);
        return;
    }
    DisableImeForControl(hWnd);
}

bool ShouldSkipImeMessageInLoop(const MSG& msg) {
    HWND focused = GetFocus();
    // The status pane reports the current focus, including transitions
    // between lists/PDF/command input that do not notify the note subclass.
    static HWND previousFocus = nullptr;
    if (focused != previousFocus) {
        previousFocus = focused;
        if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
    }
    if (focused) {
        EnforceImePolicyForWindow(focused);
    }
    // While typing in an explicit text target, don't let parent-window messages
    // force-close IME state for that focused input control.
    if (msg.hwnd && msg.hwnd != focused && !IsExplicitImeTargetWindow(focused)) {
        EnforceImePolicyForWindow(msg.hwnd);
    }
    bool isImeMsg = (msg.message == WM_IME_STARTCOMPOSITION ||
                     msg.message == WM_IME_COMPOSITION ||
                     msg.message == WM_IME_ENDCOMPOSITION);
    HWND imeTarget = ResolveImeTargetWindow(msg);
    if (isImeMsg && !IsExplicitImeTargetWindow(imeTarget)) {
        DisableImeForControl(imeTarget);
        return true;
    }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_PROCESSKEY &&
        !IsExplicitImeTargetWindow(imeTarget)) {
        return true;
    }
    return false;
}

void EnterNoteNormalMode(HWND hWnd) {
    if (!CommitActiveNoteEditBoundary(hWnd)) return;
    if (!CaptureNoteCaretForNormalMode()) return;
    g_noteNormalMode = g_noteVimModeEnabled;
    if (g_noteNormalMode) {
        OnEnterNoteNormalMode();
        FocusNoteEditForNormalMode();
    } else {
        OnExitNoteNormalMode();
        s_skipAutoChildFocusOnce = true;
        CancelAndDisableMainIme(hWnd);
        SetFocus(hWnd);
    }
    if (g_hNoteEdit) InvalidateRect(g_hNoteEdit, nullptr, FALSE);
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
}

void FocusNoteEditForNormalMode() {
    if (!g_hNoteEdit || !IsWindow(g_hNoteEdit)) return;
    EnforceImePolicyForWindow(g_hNoteEdit);
    SetFocus(g_hNoteEdit);
    if (g_hNoteEdit) InvalidateRect(g_hNoteEdit, nullptr, FALSE);
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
}

static void ActivateOrScrollSelection(HWND owner,
                                      ListClickKind kind,
                                      int sel,
                                      bool preserveRenderedOpeningView = false) {
    if (sel < 0) return;
    if (kind == ListClickKind::Pdf) {
        if (sel >= static_cast<int>(g_pdfFiles.size())) return;
        const std::wstring selPath = g_pdfFiles[static_cast<size_t>(sel)].path;
        if (IsOfficeFileListPath(selPath)) {
            PromptOfficeFileListAction(owner, selPath);
            RestorePdfListSelectionToCurrent();
            return;
        }
        std::wstring openKey = NormalizePathKey(CurrentLogicalPdfPath());
        std::wstring selKey = NormalizePathKey(selPath);
        if (!openKey.empty() && openKey == selKey) {
            ScrollPdfToFileStart();
        } else {
            OpenPdfIfDifferent(owner, selPath);
        }
        return;
    }

    if (sel >= static_cast<int>(g_noteFiles.size())) return;
    const std::wstring selPath = g_noteFiles[static_cast<size_t>(sel)].path;
    std::wstring openKey = NormalizePathKey(g_currentNotePath);
    std::wstring selKey = NormalizePathKey(selPath);
    if (!openKey.empty() && openKey == selKey) {
        TraceNoteListActivation(L"activate_existing", sel, true, preserveRenderedOpeningView);
        HWND focused = GetFocus();
        bool focusInNoteEdit =
            (focused == g_hNoteEdit) || (focused && g_hNoteEdit && IsChild(g_hNoteEdit, focused));
        if (!focusInNoteEdit) {
            // Re-selecting the already open note with the mouse is an open/focus
            // action, not an edit. Keep the first caret line rendered just as a
            // freshly loaded note does. Keyboard activation intentionally keeps
            // its existing raw-caret behavior.
            if (preserveRenderedOpeningView) PreserveRenderedNoteOpeningView();
            FocusNoteEditAtNormalCaret();
            TraceCurrentNoteFocusState(L"activate_existing_after_focus");
        } else {
            ScrollNoteToFileStart();
        }
    } else {
        TraceNoteListActivation(L"activate_open", sel, false, preserveRenderedOpeningView);
        OpenNoteIfDifferent(owner, selPath);
    }
}

static void NotifyListboxSelChange(HWND list) {
    if (!list) return;
    HWND owner = GetParent(list);
    if (!owner) return;
    SendMessageW(owner, WM_COMMAND, MAKEWPARAM(0, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list));
}

static bool SetListboxSelAndNotify(HWND list, int newSel) {
    if (!list) return false;
    int count = static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0));
    if (count <= 0) return false;
    newSel = std::clamp(newSel, 0, count - 1);
    int curSel = static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    if (curSel == newSel) return false;
    SendMessageW(list, LB_SETCURSEL, newSel, 0);
    NotifyListboxSelChange(list);
    return true;
}

static bool EnsureListboxSelection(HWND list) {
    if (!list) return false;
    int curSel = static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    if (curSel >= 0) return false;
    return SetListboxSelAndNotify(list, 0);
}

static int FindFileEntryIndexByPath(const std::vector<FileEntry>& files, const std::wstring& path) {
    if (path.empty()) return -1;
    const std::wstring wanted = NormalizePathKey(std::filesystem::path(path));
    if (wanted.empty()) return -1;
    for (size_t i = 0; i < files.size(); ++i) {
        if (NormalizePathKey(std::filesystem::path(files[i].path)) == wanted) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

static bool IsStartupLastOpenFileInList(const std::vector<FileEntry>& files,
                                        const std::wstring& path) {
    return FindFileEntryIndexByPath(files, path) >= 0;
}

static void TraceStartupLastOpenRestore(const std::wstring& step,
                                        ULONGLONG startTick,
                                        const StartupLastOpenTarget& target,
                                        bool lectureRestored,
                                        bool sessionRestored,
                                        bool pdfRestored,
                                        bool noteRestored) {
    preview_trace::Append(
        L"StartupLastOpenRestore",
        L"step=" + step +
        L" lectureRestored=" + preview_trace::Bool(lectureRestored) +
        L" sessionRestored=" + preview_trace::Bool(sessionRestored) +
        L" pdfRestored=" + preview_trace::Bool(pdfRestored) +
        L" noteRestored=" + preview_trace::Bool(noteRestored) +
        L" targetLecture=" + target.lecturePath +
        L" targetSession=" + target.sessionPath +
        L" currentLecture=" + g_currentLecturePath +
        L" currentSession=" + g_currentSessionPath +
        L" currentPdf=" + CurrentLogicalPdfPath() +
        L" currentNote=" + g_currentNotePath +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}

static void ShowStartupLastOpenPartialNotice(HWND hWnd, const std::vector<std::wstring>& missing) {
    if (missing.empty()) return;
    std::wstring msg = localization::Text(L"main.ui.7d96d036fd4c").c_str();
    for (size_t i = 0; i < missing.size(); ++i) {
        if (i > 0) msg += L", ";
        msg += missing[i];
    }
    ShowSoftNotice(hWnd ? hWnd : g_hMainWnd, msg, SoftNoticeKind::Warning);
}

static void SelectFirstSessionForInitialSample(HWND) {
    if (!g_config.startupSelectFirstSession) return;
    std::error_code ec;
    const auto path = StartupLastOpenTargetFilePath();
    // Explicit sample opt-in applies only before any restart record exists.
    if (path.empty() || std::filesystem::exists(path, ec) || ec) return;
    EnsureListboxSelection(g_hLectureList);
    EnsureListboxSelection(g_hSessionList);
}

static bool RestoreStartupLastOpenSelection(HWND hWnd) {
    // A workspace-only launch leaves saved targets intact for a later restart.
    if (!g_config.restoreLastSession) return false;
    ScopedDocumentOpenLockNoticeSuppression suppressDocumentOpenLockNotice;
    const ULONGLONG startTick = preview_trace::TickNow();
    StartupLastOpenTarget target;
    std::vector<std::wstring> missing;
    bool lectureRestored = false;
    bool sessionRestored = false;
    bool pdfRestored = false;
    bool noteRestored = false;

    auto finish = [&](const std::wstring& step) -> bool {
        TraceStartupLastOpenRestore(step, startTick, target,
                                    lectureRestored, sessionRestored, pdfRestored, noteRestored);
        if (lectureRestored && !missing.empty() &&
            !suppressDocumentOpenLockNotice.sawSuppressedConflict()) {
            ShowStartupLastOpenPartialNotice(hWnd, missing);
        }
        return lectureRestored || sessionRestored || pdfRestored || noteRestored;
    };

    if (!hWnd || !g_hLectureList) return finish(L"skip=no_window");
    if (!LoadStartupLastOpenTarget(&target)) return finish(L"skip=no_target");
    if (target.pdfPath.empty() && target.notePath.empty()) return finish(L"skip=closed_files");
    // Persisted paths do not grant permission to touch network/reparse paths.
    for (const auto* value : {&target.lecturePath, &target.sessionPath, &target.pdfPath, &target.notePath}) {
        if (value->empty()) continue;
        const auto local = identity_path_scope::LocalPath(*value);
        if (!local || !identity_path_scope::NoReparseAncestors(*local))
            return finish(L"skip=unsafe_target");
    }
    // Selection notifications must neither auto-open a closed counterpart nor
    // overwrite the durable snapshot with an intermediate navigation state.
    const ScopedStartupLastOpenRestore restoring;

    std::error_code ec;
    if (!target.lecturePath.empty()) {
        const std::filesystem::path lecturePath(target.lecturePath);
        if (!std::filesystem::is_directory(lecturePath, ec) || ec)
            return finish(L"missing=lecture");
        const int lectureIdx = FindLectureIndexByPath(target.lecturePath);
        if (lectureIdx < 0) return finish(L"missing=lecture_index");
        const bool changed = SetListboxSelAndNotify(g_hLectureList, lectureIdx);
        if (!changed && NormalizePathKeyForList(g_currentLecturePath) != NormalizePathKeyForList(target.lecturePath))
            NotifyListboxSelChange(g_hLectureList);
        lectureRestored = NormalizePathKeyForList(g_currentLecturePath) == NormalizePathKeyForList(target.lecturePath);
        if (!lectureRestored) return finish(L"failed=lecture_select");
    }

    SessionEntry targetSession;
    if (!target.sessionPath.empty()) {
        if (!lectureRestored) return finish(L"missing=session_parent");
        const std::filesystem::path sessionPath(target.sessionPath);
        ec.clear();
        if (!std::filesystem::is_directory(sessionPath, ec) || ec) {
            missing.push_back(localization::Text(L"main.ui.e697706531f2").c_str());
            return finish(L"missing=session_path");
        }
        targetSession.displayName = sessionPath.filename().wstring();
        targetSession.path = target.sessionPath;
        if (!g_sessions.empty()) {
            const int sessionIdx = FindSessionIndexByPath(target.sessionPath);
            if (sessionIdx < 0) {
                missing.push_back(localization::Text(L"main.ui.ca5fb960f714").c_str());
                return finish(L"missing=session_index");
            }
            const bool changed = SetListboxSelAndNotify(g_hSessionList, sessionIdx);
            if (!changed && SessionKeyFromPath(g_currentSessionPath) != SessionKeyFromPath(target.sessionPath))
                NotifyListboxSelChange(g_hSessionList);
            targetSession = g_sessions[static_cast<size_t>(sessionIdx)];
        }
        sessionRestored = SessionKeyFromPath(g_currentSessionPath) == SessionKeyFromPath(target.sessionPath);
        if (!sessionRestored) {
            missing.push_back(localization::Text(L"main.ui.3f14862af168").c_str());
            return finish(L"failed=session_select");
        }
    }

    std::wstring preferredPdf = target.pdfPath;
    std::wstring preferredNote = target.notePath;
    if (!targetSession.path.empty()) {
        LoadFiles(targetSession, preferredPdf, preferredNote);
    } else {
        AppendPinnedTemporaryFilesToCurrentLists();
        RebuildFileListBox(g_hPdfList, g_pdfFiles);
        RebuildFileListBox(g_hNoteList, g_noteFiles);
    }
    // Enumeration may suggest newest files. Restart uses only its snapshot,
    // independently of the directory-selection auto-open setting.
    preferredPdf = target.pdfPath;
    preferredNote = target.notePath;
    if (!preferredPdf.empty()) {
        if (IsStartupLastOpenFileInList(g_pdfFiles, preferredPdf) && CanOpenPdfListPathInApp(preferredPdf)) {
            pdfRestored = OpenPdfIfDifferent(hWnd, preferredPdf);
            if (pdfRestored) StartAutoOpenedPdfBeforeNote();
        }
        if (!pdfRestored) missing.push_back(L"PDF");
    }
    if (!preferredNote.empty()) {
        noteRestored = IsStartupLastOpenFileInList(g_noteFiles, preferredNote) &&
                       OpenNoteIfDifferent(hWnd, preferredNote);
        if (!noteRestored) missing.push_back(localization::Text(L"main.ui.6e2cda623cf3").c_str());
    }
    SyncLeftPaneSelection();
    RefreshMainWindowUiState(hWnd);
    return finish(L"end=open_files");
}

static int ListboxItemCount(HWND list) {
    if (!list) return 0;
    int count = static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0));
    return std::max(0, count);
}

static void FocusHierarchyPrevFromList(HWND list);
static bool OpenSelectionForList(HWND list);
bool HandlePaneDirectionalNavigation(HWND owner, PaneNavContext context, HWND source, WPARAM vkey);

static int CurrentLogicalListIndex(HWND list) {
    if (!list) return -1;
    if (list == g_hLectureList) return CurrentLectureIndex();
    if (list == g_hSessionList) return CurrentSessionIndex();
    if (list == g_hPdfList) return CurrentPdfIndex();
    if (list == g_hNoteList) return CurrentNoteIndex();
    return static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
}

static void MoveListboxSelOnly(HWND list, int delta) {
    if (!list) return;
    int count = static_cast<int>(SendMessageW(list, LB_GETCOUNT, 0, 0));
    if (count <= 0) return;
    int curSel = static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    int logicalSel = CurrentLogicalListIndex(list);
    // Prefer the actual listbox selection for navigation; fall back to the
    // logical "currently open" item only when nothing is selected.
    int baseSel = (curSel >= 0) ? curSel : ((logicalSel >= 0) ? logicalSel : 0);
    int newSel = std::clamp(baseSel + delta, 0, count - 1);
    if (curSel == newSel) return;
    SendMessageW(list, LB_SETCURSEL, newSel, 0);
}

static bool HandleHjklListNavigation(HWND list, UINT msg, WPARAM wParam) {
    if (!list) return false;
    switch (msg) {
    case WM_KEYDOWN:
        if (wParam == VK_PROCESSKEY) return true;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
            (GetKeyState(VK_MENU) & 0x8000) == 0 &&
            (GetKeyState(VK_SHIFT) & 0x8000) == 0) {
            if (HandlePaneDirectionalNavigation(GetParent(list), PaneNavContext::LeftPaneList, list, wParam)) {
                return true;
            }
        }
        if ((GetKeyState(VK_CONTROL) & 0x8000) == 0 &&
            (GetKeyState(VK_MENU) & 0x8000) == 0) {
            if (wParam == 'H') {
                FocusHierarchyPrevFromList(list);
                return true;
            }
            if (wParam == 'L') {
                OpenSelectionForList(list);
                return true;
            }
            if (wParam == 'J') {
                MoveListboxSelOnly(list, +1);
                return true;
            }
            if (wParam == 'K') {
                MoveListboxSelOnly(list, -1);
                return true;
            }
        }
        if (wParam == VK_LEFT) {
            FocusHierarchyPrevFromList(list);
            return true;
        }
        if (wParam == VK_RIGHT) {
            OpenSelectionForList(list);
            return true;
        }
        return false;
    default:
        return false;
    }
}

static void InvalidateDirectoryListFocusFrame(HWND hWnd) {
    if (!hWnd) return;
    RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
}

static void DrawDirectoryListFocusFrame(HWND hWnd) {
    if (!hWnd || GetFocus() != hWnd) return;
    HDC hdc = GetWindowDC(hWnd);
    if (!hdc) return;
    RECT rc{};
    if (GetWindowRect(hWnd, &rc)) {
        OffsetRect(&rc, -rc.left, -rc.top);
        const COLORREF outerColor = g_theme.accent;
        const COLORREF innerColor = BlendColor(g_theme.accent, g_theme.panelBg, 0.35);
        HPEN outerPen = CreatePen(PS_SOLID, 1, outerColor);
        HPEN innerPen = CreatePen(PS_SOLID, 1, innerColor);
        HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
        HGDIOBJ oldPen = SelectObject(hdc, outerPen);
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        InflateRect(&rc, -1, -1);
        SelectObject(hdc, innerPen);
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(hdc, oldPen);
        SelectObject(hdc, oldBrush);
        DeleteObject(innerPen);
        DeleteObject(outerPen);
    }
    ReleaseDC(hWnd, hdc);
}

static void FocusHierarchyPrevFromList(HWND list) {
    if (list == g_hSessionList && g_hLectureList) {
        SetFocus(g_hLectureList);
        return;
    }
    if (list == g_hPdfList && g_hSessionList) {
        SetFocus(g_hSessionList);
        return;
    }
    if (list == g_hNoteList && g_hPdfList) {
        SetFocus(g_hPdfList);
        return;
    }
}


static bool OpenSelectedLecture(HWND owner) {
    if (!g_hLectureList) return false;
    int sel = static_cast<int>(SendMessageW(g_hLectureList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_lectures.size())) return false;
    const std::wstring selected = g_lectures[static_cast<size_t>(sel)];
    OnLectureSelChange(owner);
    return !selected.empty() && selected == g_currentLecturePath;
}

static bool OpenSelectedSession(HWND owner) {
    if (!g_hSessionList) return false;
    int sel = static_cast<int>(SendMessageW(g_hSessionList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_sessions.size())) return false;
    const auto& target = g_sessions[static_cast<size_t>(sel)];
    auto targetCanon = CanonicalOrSelf(std::filesystem::path(target.path));
    OnSessionSelChange(owner);
    auto currentCanon = g_currentSessionPath.empty()
        ? std::filesystem::path{}
        : CanonicalOrSelf(std::filesystem::path(g_currentSessionPath));
    return !targetCanon.empty() && !currentCanon.empty() && targetCanon == currentCanon;
}

static bool OpenSelectedPdf(HWND owner) {
    if (!g_hPdfList) return false;
    int sel = static_cast<int>(SendMessageW(g_hPdfList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_pdfFiles.size())) return false;
    const auto& f = g_pdfFiles[static_cast<size_t>(sel)];
    if (IsOfficeFileListPath(f.path)) {
        PromptOfficeFileListAction(owner, f.path);
        RestorePdfListSelectionToCurrent();
        return false;
    }
    const std::wstring selected = f.path;
    OnPdfSelChange(owner);
    return !selected.empty() && selected == CurrentLogicalPdfPath();
}

static bool OpenSelectionForList(HWND list) {
    HWND owner = list ? GetParent(list) : nullptr;
    if (!owner) return false;
    if (list == g_hLectureList) {
        const bool opened = OpenSelectedLecture(owner);
        if (opened && g_hSessionList) {
            SetFocus(g_hSessionList);
            EnsureListboxSelection(g_hSessionList);
        }
        return opened;
    }
    if (list == g_hSessionList) {
        const bool opened = OpenSelectedSession(owner);
        // A session switch can auto-open its sole note.  Keep that note ready
        // for keyboard editing instead of moving the focus back to the PDF list.
        if (opened && FocusAutoOpenedSoleNoteForEditing()) return true;
        if (opened && g_hPdfList) {
            SetFocus(g_hPdfList);
            EnsureListboxSelection(g_hPdfList);
        }
        return opened;
    }
    if (list == g_hPdfList) {
        const bool opened = OpenSelectedPdf(owner);
        if (opened && g_hNoteList) {
            SetFocus(g_hNoteList);
            EnsureListboxSelection(g_hNoteList);
        }
        return opened;
    }
    if (list == g_hNoteList) {
        return OpenOrFocusSelectedNoteAtFileStart(owner);
    }
    return false;
}

static bool IsCtrlPaneNavChar(WPARAM ch) {
    return ch == L'\b' || ch == L'\n' || ch == 0x0B || ch == 0x0C;
}

static void ExitNoteNormalModeForPaneSwitch() {
    if (!g_noteNormalMode) return;
    g_noteNormalMode = false;
    OnExitNoteNormalMode();
    if (g_hNoteEdit) InvalidateRect(g_hNoteEdit, nullptr, FALSE);
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
}

static bool FocusListPaneForPaneNav(HWND list) {
    if (!list || !IsWindow(list) || !IsWindowVisible(list)) return false;
    SetFocus(list);
    EnsureListboxSelection(list);
    return true;
}

static bool FocusPdfPaneForPaneNav(HWND owner) {
    (void)owner;
    if (!g_hPdfView || !IsWindow(g_hPdfView)) return false;
    SetFocus(g_hPdfView);
    return true;
}

static bool FocusNotePaneForPaneNav(HWND owner) {
    if (!g_hNoteEdit || !IsWindow(g_hNoteEdit)) return false;
    if (g_noteVimModeEnabled) {
        // Keyboard pane navigation must not begin typing implicitly. Reuse
        // Esc's protected edit/caret boundary; failure keeps the source focus.
        EnterNoteNormalMode(owner);
        return g_noteNormalMode && GetFocus() == g_hNoteEdit;
    }
    // Standard input keeps the existing opening presentation and input mode.
    PreserveRenderedNoteOpeningView();
    g_noteNormalMode = false;
    OnExitNoteNormalMode();
    SetFocus(g_hNoteEdit);
    return true;
}

// Ctrl+h / Ctrl+j / Ctrl+k name a destination pane (list / note / PDF), not
// a direction, so every pane resolves them the same way. Pressing the key of
// the current pane is consumed and keeps the focus there.
bool HandlePaneDirectionalNavigation(HWND owner, PaneNavContext context, HWND source, WPARAM vkey) {
    switch (context) {
    case PaneNavContext::LeftPaneList:
        switch (vkey) {
        case 'H':
            return true;
        case 'J':
            if (source == g_hNoteList) return OpenOrFocusSelectedNoteAtFileStart(owner);
            return FocusNotePaneForPaneNav(owner);
        case 'K':
            if (source == g_hPdfList && owner) {
                (void)OpenSelectedPdf(owner);
            }
            return FocusPdfPaneForPaneNav(owner);
        case 'L':
            if (source == g_hNoteList) {
                return OpenOrFocusSelectedNoteAtFileStart(owner);
            }
            if (source == g_hPdfList && owner) {
                (void)OpenSelectedPdf(owner);
            }
            return FocusPdfPaneForPaneNav(owner);
        default:
            return false;
        }
    case PaneNavContext::PdfPane:
        switch (vkey) {
        case 'H':
            return FocusListPaneForPaneNav(g_hPdfList);
        case 'J':
            return FocusNotePaneForPaneNav(owner);
        case 'K':
            return true;
        default:
            return false;
        }
    case PaneNavContext::NotePane:
        switch (vkey) {
        case 'H':
            ExitNoteNormalModeForPaneSwitch();
            return FocusListPaneForPaneNav(g_hNoteList);
        case 'J':
            // From the main window (standard input after Esc) this enters the
            // note; inside the note it keeps the current mode and caret.
            if (GetFocus() == g_hNoteEdit) return true;
            return FocusNotePaneForPaneNav(owner);
        case 'K':
            ExitNoteNormalModeForPaneSwitch();
            return FocusPdfPaneForPaneNav(owner);
        default:
            return false;
        }
    default:
        return false;
    }
}

// Context-menu "close" commands only end the current display.  They never
// remove a directory, a file, or a temporary-path registration.
static bool PrepareContextDisplayClose(HWND owner, const wchar_t* operationJa,
                                       const wchar_t* operationEn) {
    if (!SaveNoteIfDirty(owner)) {
        SyncLeftPaneSelection();
        PromptStayOrOpenDiffManager(owner, IsEnglishUi() ? operationEn : operationJa,
                                    localization::Text(L"main.ui.5ec6b17ea986").c_str());
        return false;
    }
    PreparePendingLinkForPdfSwitch(owner);
    if (!file_output::PrepareStagedDiffsForSwitch(owner)) {
        SyncLeftPaneSelection();
        PromptStayOrOpenDiffManager(owner, IsEnglishUi() ? operationEn : operationJa,
                                    localization::Text(L"main.ui.5ec6b17ea986").c_str());
        return false;
    }
    return true;
}

static void FinishContextDisplayClose(HWND owner) {
    (void)SaveStartupLastOpenTarget();
    SyncLeftPaneSelection();
    RefreshMainWindowUiState(owner);
    RefreshStatusDisplay(owner);
}

static bool CloseFileDisplayFromContext(HWND owner, bool isNote, const std::wstring& path) {
    if (path.empty()) return false;
    const std::wstring openPath = isNote ? g_currentNotePath : CurrentLogicalPdfPath();
    if (NormalizePathKeyForList(path) != NormalizePathKeyForList(openPath)) return false;
    if (!PrepareContextDisplayClose(owner, L"ファイルを閉じる", L"Closing file")) return false;

    if (isNote) {
        ClearNoteEditorSilently(owner, L"");
        g_previewNote.clear();
        RefreshBottomPaneView();
    } else {
        SaveLastPdfViewInfo();
        ClearPdfState();
        if (g_hPdfView) InvalidateRect(g_hPdfView, nullptr, FALSE);
    }
    FinishContextDisplayClose(owner);
    ShowSoftNotice(owner, localization::Text(L"main.ui.ec3b7ea7321a").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

[[nodiscard]] static bool CloseCurrentFileDisplays(HWND owner) {
    // Checkpoint both displays before clearing either one. A failure leaves
    // the current documents, their recovery data, and their locks in place.
    const auto operation = localization::Text(L"menu.file.close");
    if (!PrepareContextDisplayClose(owner, operation.c_str(), operation.c_str())) return false;
    ClearPdfAndNoteSelection();
    FinishContextDisplayClose(owner);
    ShowSoftNotice(owner, localization::Text(L"main.ui.ec3b7ea7321a").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

static bool CloseSessionDisplayFromContext(HWND owner, const std::wstring& path) {
    if (path.empty() || SessionKeyFromPath(path) != SessionKeyFromPath(g_currentSessionPath)) return false;
    if (!PrepareContextDisplayClose(owner, L"回次を閉じる", L"Closing session")) return false;

    ClearPdfAndNoteSelection();
    g_currentSessionPath.clear();
    g_pdfFiles.clear();
    g_noteFiles.clear();
    if (g_hSessionList) SendMessageW(g_hSessionList, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
    if (g_hPdfList) {
        SendMessageW(g_hPdfList, LB_RESETCONTENT, 0, 0);
        InvalidateRect(g_hPdfList, nullptr, TRUE);
    }
    if (g_hNoteList) {
        SendMessageW(g_hNoteList, LB_RESETCONTENT, 0, 0);
        InvalidateRect(g_hNoteList, nullptr, TRUE);
    }
    FinishContextDisplayClose(owner);
    ShowSoftNotice(owner, localization::Text(L"main.ui.b601f9401e0b").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

static bool CloseLectureDisplayFromContext(HWND owner, const std::wstring& path) {
    if (path.empty() || NormalizePathKeyForList(path) != NormalizePathKeyForList(g_currentLecturePath)) return false;
    if (!PrepareContextDisplayClose(owner, L"授業を閉じる", L"Closing lecture")) return false;

    ClearPdfAndNoteSelection();
    ResetSessionAndFiles();
    g_currentLecturePath.clear();
    if (g_hLectureList) SendMessageW(g_hLectureList, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
    FinishContextDisplayClose(owner);
    ShowSoftNotice(owner, localization::Text(L"main.ui.94c143be5a7e").c_str(),
                   SoftNoticeKind::Info);
    return true;
}

#include "ui/lists/main_pdf_list_context.cppinc"

static LRESULT CALLBACK PdfNoteListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                        UINT_PTR, DWORD_PTR refData) {
    auto* state = reinterpret_cast<ListClickState*>(refData);
    switch (msg) {
    case WM_SIZE: {
        const auto result = DefSubclassProc(hWnd, msg, wParam, lParam);
        ui::ClampFittingListBoxScroll(hWnd);
        return result;
    }
    case WM_ERASEBKGND:
        return 1; // The buffered paint includes the empty list area.
    case WM_PRINTCLIENT:
        ui::EraseListBoxPrintBackground(hWnd, reinterpret_cast<HDC>(wParam), lParam, g_theme.panelBg);
        break;
    case WM_PAINT:
        if (ui::PaintBufferedListBox(hWnd, g_theme.panelBg)) return 0;
        break;
    case WM_DROPFILES:
        HandleWorkspaceListDrop(hWnd, reinterpret_cast<HDROP>(wParam));
        return 0;
    case WM_SETFOCUS:
        EnforceImePolicyForWindow(hWnd);
        InvalidateRect(hWnd, nullptr, FALSE);
        break;
    case WM_KILLFOCUS:
        InvalidateRect(hWnd, nullptr, FALSE);
        break;
    case WM_IME_STARTCOMPOSITION:
    case WM_IME_COMPOSITION:
    case WM_IME_ENDCOMPOSITION:
        EnforceImePolicyForWindow(hWnd);
        return 0;
    case WM_LBUTTONDOWN: {
        DWORD hit = static_cast<DWORD>(SendMessageW(hWnd, LB_ITEMFROMPOINT, 0, lParam));
        int idx = static_cast<int>(LOWORD(hit));
        bool outside = HIWORD(hit) != 0;
        if (state) {
            state->suppressNextScroll = false;
            state->pendingSel = -1;
            state->openPath = (state->kind == ListClickKind::Pdf) ? CurrentLogicalPdfPath() : g_currentNotePath;
            state->preSel = static_cast<int>(SendMessageW(hWnd, LB_GETCURSEL, 0, 0));
            state->hitIndex = outside ? -1 : idx;
            state->tracking = !outside;
            if (state->kind == ListClickKind::Note) {
                preview_trace::Append(
                    L"NoteListActivation",
                    L"origin=note_list_mouse_down hitIndex=" + std::to_wstring(state->hitIndex) +
                    L" previousIndex=" + std::to_wstring(state->preSel) +
                    L" sameOpenNote=" + preview_trace::Bool(
                        !state->openPath.empty() &&
                        state->openPath == g_currentNotePath));
            }
            // Re-select detection must not fire on double-click. Delay action until the
            // double-click time elapses, and cancel if a WM_LBUTTONDBLCLK arrives.
            KillTimer(hWnd, kListReselectTimerId);
            if (!outside && idx >= 0 && idx == state->preSel) {
                state->pendingSel = idx;
                UINT delay = std::max<UINT>(1, GetDoubleClickTime() + 10);
                SetTimer(hWnd, kListReselectTimerId, delay, nullptr);
            }
        }
        break;
    }
    case WM_LBUTTONDBLCLK:
        if (state) {
            state->suppressNextScroll = true;
            state->pendingSel = -1;
            KillTimer(hWnd, kListReselectTimerId);
        }
        break;
    case WM_CONTEXTMENU:
        if (ShowPdfListContextMenu(hWnd, lParam)) {
            return 0;
        }
        break;
    case WM_LBUTTONUP: {
        LRESULT res = DefSubclassProc(hWnd, msg, wParam, lParam);
        if (state) {
            state->preSel = -1;
            state->hitIndex = -1;
            state->tracking = false;
            state->openPath.clear();
        }
        return res;
    }
    case WM_TIMER:
        if (wParam == kListReselectTimerId) {
            KillTimer(hWnd, kListReselectTimerId);
            if (!state) return 0;
            int curSel = static_cast<int>(SendMessageW(hWnd, LB_GETCURSEL, 0, 0));
            if (!state->suppressNextScroll && state->pendingSel >= 0 && curSel == state->pendingSel) {
                ActivateOrScrollSelection(GetParent(hWnd), state->kind, state->pendingSel, true);
            }
            state->pendingSel = -1;
            state->suppressNextScroll = false;
            return 0;
        }
        break;
    case kMsgListMaybeScroll: {
        if (!state) return 0;
        if (state->suppressNextScroll) {
            state->suppressNextScroll = false;
            state->pendingSel = -1;
            state->openPath.clear();
            return 0;
        }
        if (state->pendingSel >= 0) {
            ActivateOrScrollSelection(GetParent(hWnd), state->kind, state->pendingSel, true);
            state->pendingSel = -1;
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (!state) break;
        if (state->kind == ListClickKind::Note &&
            (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_RETURN || wParam == VK_SPACE ||
             wParam == 'H' || wParam == 'J' || wParam == 'K' || wParam == 'L')) {
            TraceNoteListActivation(L"note_list_key", static_cast<int>(SendMessageW(hWnd, LB_GETCURSEL, 0, 0)),
                                    false, false);
            preview_trace::Append(L"NoteListActivation",
                                  L"keyCode=" + std::to_wstring(static_cast<unsigned long long>(wParam)));
        }
        if (wParam == VK_TAB) {
            if (g_hPdfView) SetFocus(g_hPdfView);
            return 0;
        }
        if (HandleHjklListNavigation(hWnd, msg, wParam)) {
            return 0;
        }
        if (wParam == VK_RETURN || wParam == VK_SPACE) {
            int curSel = static_cast<int>(SendMessageW(hWnd, LB_GETCURSEL, 0, 0));
            if (curSel >= 0) {
                ActivateOrScrollSelection(GetParent(hWnd), state->kind, curSel);
                return 0;
            }
        }
        break;
    }
    case WM_CHAR:
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 && IsCtrlPaneNavChar(wParam)) {
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        // Capture changes can happen during normal listbox click handling; do not
        // cancel re-select detection here. (We verify selection again on timer fire.)
        break;
    case WM_CANCELMODE:
        if (state) {
            state->preSel = -1;
            state->hitIndex = -1;
            state->tracking = false;
            state->suppressNextScroll = false;
            state->pendingSel = -1;
            state->openPath.clear();
            KillTimer(hWnd, kListReselectTimerId);
        }
        break;
    default:
        break;
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

static int ListboxItemFromClientPoint(HWND list, LPARAM pointParam, bool* outside) {
    DWORD hit = static_cast<DWORD>(SendMessageW(list, LB_ITEMFROMPOINT, 0, pointParam));
    if (outside) *outside = HIWORD(hit) != 0;
    return static_cast<int>(LOWORD(hit));
}

static void ResetDirectoryListDblClick(HWND list, DirectoryListDblClickState* state) {
    if (!state) return;
    state->pending = false;
    state->cancelled = false;
    state->hitIndex = -1;
    state->start = {};
    if (list && GetCapture() == list) {
        ReleaseCapture();
    }
}

static bool IsDirectoryListDblClickDeferred(HWND list) {
    DirectoryListDblClickState* state = nullptr;
    if (list == g_hLectureList) {
        state = &s_lectureListDblClick;
    } else if (list == g_hSessionList) {
        state = &s_sessionListDblClick;
    }
    return state && state->pending;
}

static void NotifyDirectoryListDblClick(HWND list) {
    HWND owner = list ? GetParent(list) : nullptr;
    if (!owner) return;
    SendMessageW(owner, WM_COMMAND, MAKEWPARAM(0, LBN_DBLCLK), reinterpret_cast<LPARAM>(list));
}

struct DirectoryHierarchyPopupData {
    std::wstring title;
    std::filesystem::path root;
    std::filesystem::path directory;
    std::vector<DirectoryHierarchyItem> items;
    HWND hTitle = nullptr;
    HWND hList = nullptr;
};

static HWND s_hDirectoryHierarchyPopup = nullptr;
static bool s_directoryHierarchyContextMenuActive = false;
static constexpr wchar_t kDirectoryHierarchyPopupClass[] = L"PdfNoteDirectoryHierarchyPopup";
static std::unordered_set<std::wstring> s_hierarchyTempPdfKeys;
static std::unordered_set<std::wstring> s_hierarchyTempNoteKeys;
static std::wstring s_hierarchyTempOriginLectureKey;

static std::wstring ListBoxTextAt(HWND list, int index) {
    if (!list || index < 0) return {};
    LRESULT len = SendMessageW(list, LB_GETTEXTLEN, static_cast<WPARAM>(index), 0);
    if (len == LB_ERR || len < 0) return {};
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    LRESULT got = SendMessageW(list, LB_GETTEXT, static_cast<WPARAM>(index),
                               reinterpret_cast<LPARAM>(text.data()));
    if (got == LB_ERR) return {};
    text.resize(static_cast<size_t>(got));
    return text;
}

static int FindFileListIndexByPath(const std::vector<FileEntry>& files, const std::wstring& path);

static void PopulateFileListBox(HWND list, const std::vector<FileEntry>& files) {
    if (!list) return;
    const ui::ListBoxUpdate update(list);
    ui::RememberOpenListIndex(list, -1);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const auto& label : FileDisplayLabelsForPaths(files)) {
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    ui::RememberOpenListIndex(list, FindFileListIndexByPath(files,
        list == g_hNoteList ? g_currentNotePath : CurrentLogicalPdfPath()));
    ui::UpdateListBoxHorizontalExtent(list);
}

static void AddTemporaryOpenedFileToFileList(const std::wstring& path,
                                             DirectoryHierarchyItemKind kind,
                                             bool markSearchResult) {
    if (path.empty()) return;
    if (kind != DirectoryHierarchyItemKind::Pdf &&
        kind != DirectoryHierarchyItemKind::Image &&
        kind != DirectoryHierarchyItemKind::Note) {
        return;
    }

    const bool isNote = (kind == DirectoryHierarchyItemKind::Note);
    HWND list = isNote ? g_hNoteList : g_hPdfList;
    if (!list) return;

    auto& files = isNote ? g_noteFiles : g_pdfFiles;
    auto& hierarchyTempKeys = isNote ? s_hierarchyTempNoteKeys : s_hierarchyTempPdfKeys;
    auto& searchTempKeys = isNote ? s_searchTempNoteKeys : s_searchTempPdfKeys;
    const std::wstring targetKey = NormalizePathKeyForList(path);
    int targetIndex = -1;
    for (size_t i = 0; i < files.size(); ++i) {
        if (NormalizePathKeyForList(files[i].path) == targetKey) {
            targetIndex = static_cast<int>(i);
            files[i].isPdf = kind == DirectoryHierarchyItemKind::Pdf;
            break;
        }
    }
    if (targetIndex < 0) {
        files.push_back({path, kind == DirectoryHierarchyItemKind::Pdf});
        targetIndex = static_cast<int>(files.size() - 1);
        if (markSearchResult) {
            searchTempKeys.insert(targetKey);
        } else {
            hierarchyTempKeys.insert(targetKey);
        }
        s_hierarchyTempOriginLectureKey = NormalizePathKeyForList(g_currentLecturePath);
    }

    PopulateFileListBox(list, files);
    SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(targetIndex), 0);
    InvalidateRect(list, nullptr, TRUE);
}

bool IsTemporaryFilePathInCurrentList(const std::wstring& path, bool isNote) {
    const std::wstring key = NormalizePathKeyForList(path);
    if (key.empty()) return false;
    const auto& searchKeys = isNote ? s_searchTempNoteKeys : s_searchTempPdfKeys;
    const auto& hierarchyKeys = isNote ? s_hierarchyTempNoteKeys : s_hierarchyTempPdfKeys;
    return searchKeys.find(key) != searchKeys.end() ||
           hierarchyKeys.find(key) != hierarchyKeys.end();
}

bool RemoveTemporaryFilePathFromCurrentList(const std::wstring& path, bool isNote) {
    const std::wstring key = NormalizePathKeyForList(path);
    if (key.empty()) return false;
    auto& files = isNote ? g_noteFiles : g_pdfFiles;
    auto& searchKeys = isNote ? s_searchTempNoteKeys : s_searchTempPdfKeys;
    auto& hierarchyKeys = isNote ? s_hierarchyTempNoteKeys : s_hierarchyTempPdfKeys;
    const auto removedSearch = searchKeys.erase(key);
    const auto removedHierarchy = hierarchyKeys.erase(key);
    const bool removedPin = ErasePinnedTemporaryFileKey(key, isNote);
    const bool wasTemporary = removedSearch || removedHierarchy || removedPin;
    if (!wasTemporary) return false;

    files.erase(std::remove_if(files.begin(), files.end(), [&](const FileEntry& entry) {
        return NormalizePathKeyForList(entry.path) == key;
    }), files.end());
    HWND list = isNote ? g_hNoteList : g_hPdfList;
    if (list) {
        PopulateFileListBox(list, files);
        InvalidateRect(list, nullptr, TRUE);
    }
    return true;
}

static void AddHierarchyOpenedFileToFileList(const std::wstring& path,
                                             DirectoryHierarchyItemKind kind) {
    AddTemporaryOpenedFileToFileList(path, kind, false);
}

bool OpenSearchResultFileInCurrentFileList(HWND owner, const std::wstring& path) {
    if (path.empty()) return false;
    DirectoryHierarchyItemKind kind = DirectoryHierarchyItemKind::Info;
    if (IsPdfFile(std::filesystem::path(path))) {
        kind = DirectoryHierarchyItemKind::Pdf;
    } else if (IsImageFile(std::filesystem::path(path))) {
        kind = DirectoryHierarchyItemKind::Image;
    } else if (IsNoteFile(std::filesystem::path(path))) {
        kind = DirectoryHierarchyItemKind::Note;
    } else {
        return false;
    }

    AddTemporaryOpenedFileToFileList(path, kind, true);
    HWND targetOwner = owner ? owner : g_hMainWnd;
    if (kind == DirectoryHierarchyItemKind::Note) {
        OnNoteSelChange(targetOwner);
        return NormalizePathKeyForList(g_currentNotePath) == NormalizePathKeyForList(path);
    }
    OnPdfSelChange(targetOwner);
    return NormalizePathKeyForList(CurrentLogicalPdfPath()) == NormalizePathKeyForList(path);
}

static void RebuildFileListBox(HWND list, const std::vector<FileEntry>& files) {
    PopulateFileListBox(list, files);
}

void RefreshTemporaryFileListDisplay(bool isNote) {
    RebuildFileListBox(isNote ? g_hNoteList : g_hPdfList,
                       isNote ? g_noteFiles : g_pdfFiles);
}

static int FindFileListIndexByPath(const std::vector<FileEntry>& files, const std::wstring& path) {
    if (path.empty()) return -1;
    const std::wstring key = NormalizePathKeyForList(path);
    for (size_t i = 0; i < files.size(); ++i) {
        if (NormalizePathKeyForList(files[i].path) == key) return static_cast<int>(i);
    }
    return -1;
}

static bool RemoveHierarchyTemporaryFilesFromList(std::vector<FileEntry>& files,
                                                  const std::unordered_set<std::wstring>& tempKeys) {
    if (tempKeys.empty() || files.empty()) return false;
    const auto before = files.size();
    files.erase(std::remove_if(files.begin(), files.end(),
                               [&](const FileEntry& file) {
                                   const bool isNote = IsNoteFile(std::filesystem::path(file.path));
                                   return tempKeys.find(NormalizePathKeyForList(file.path)) != tempKeys.end() &&
                                       !IsPinnedTemporaryFilePath(file.path, isNote);
                               }),
                files.end());
    return files.size() != before;
}

static void ClearHierarchyTemporaryFileDisplaysIfSafe() {
    if (s_hierarchyTempPdfKeys.empty() && s_hierarchyTempNoteKeys.empty()) return;
    if (s_hierarchyTempOriginLectureKey.empty()) return;
    if (NormalizePathKeyForList(g_currentLecturePath) == s_hierarchyTempOriginLectureKey) return;
    if (file_output::HasAnyStagedDiffs()) return;

    const bool removedPdf = RemoveHierarchyTemporaryFilesFromList(g_pdfFiles, s_hierarchyTempPdfKeys);
    const bool removedNote = RemoveHierarchyTemporaryFilesFromList(g_noteFiles, s_hierarchyTempNoteKeys);
    s_hierarchyTempPdfKeys.clear();
    s_hierarchyTempNoteKeys.clear();
    s_hierarchyTempOriginLectureKey.clear();

    if (removedPdf) {
        RebuildFileListBox(g_hPdfList, g_pdfFiles);
        int idx = FindFileListIndexByPath(g_pdfFiles, CurrentLogicalPdfPath());
        SendMessageW(g_hPdfList, LB_SETCURSEL, idx >= 0 ? static_cast<WPARAM>(idx) : static_cast<WPARAM>(-1), 0);
        InvalidateRect(g_hPdfList, nullptr, TRUE);
    }
    if (removedNote) {
        RebuildFileListBox(g_hNoteList, g_noteFiles);
        int idx = FindFileListIndexByPath(g_noteFiles, g_currentNotePath);
        SendMessageW(g_hNoteList, LB_SETCURSEL, idx >= 0 ? static_cast<WPARAM>(idx) : static_cast<WPARAM>(-1), 0);
        InvalidateRect(g_hNoteList, nullptr, TRUE);
    }
}

[[nodiscard]] static bool BrowseDirectoryHierarchyFolder(HWND popup, DirectoryHierarchyPopupData& data,
                                                         const std::filesystem::path& directory);

static bool OpenDirectoryHierarchySelection(HWND list) {
    if (!list) return false;
    HWND popup = GetAncestor(list, GA_ROOT);
    if (!popup) return false;
    auto* data = reinterpret_cast<DirectoryHierarchyPopupData*>(GetWindowLongPtrW(popup, GWLP_USERDATA));
    if (!data) return false;
    int sel = static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(data->items.size())) return false;

    const auto item = data->items[static_cast<size_t>(sel)];
    HWND owner = GetWindow(popup, GW_OWNER);
    if (!owner) owner = GetParent(popup);
    if (!owner) owner = g_hMainWnd;

    switch (item.kind) {
    case DirectoryHierarchyItemKind::Folder:
    case DirectoryHierarchyItemKind::ParentFolder:
        return BrowseDirectoryHierarchyFolder(popup, *data, item.path);
    case DirectoryHierarchyItemKind::Pdf:
    case DirectoryHierarchyItemKind::Image:
        if (!OpenPdfIfDifferent(owner, item.path)) return false;
        AddHierarchyOpenedFileToFileList(item.path, item.kind);
        return true;
    case DirectoryHierarchyItemKind::Note:
        if (!OpenNoteIfDifferent(owner, item.path)) return false;
        AddHierarchyOpenedFileToFileList(item.path, item.kind);
        return true;
    default:
        return false;
    }
}

static bool IsDirectoryHierarchyAppOpenable(DirectoryHierarchyItemKind kind) {
    return kind == DirectoryHierarchyItemKind::Folder ||
           kind == DirectoryHierarchyItemKind::Pdf ||
           kind == DirectoryHierarchyItemKind::Image ||
           kind == DirectoryHierarchyItemKind::Note;
}

static bool IsDirectoryHierarchyExplorerOpenable(DirectoryHierarchyItemKind kind) {
    return kind == DirectoryHierarchyItemKind::Folder ||
           kind == DirectoryHierarchyItemKind::Pdf ||
           kind == DirectoryHierarchyItemKind::Image ||
           kind == DirectoryHierarchyItemKind::Note ||
           kind == DirectoryHierarchyItemKind::Clrop;
}

static bool OpenDirectoryHierarchyItemInExplorer(HWND owner, const DirectoryHierarchyItem& item) {
    if (item.path.empty() || !IsDirectoryHierarchyExplorerOpenable(item.kind)) return false;
    return ShowPathInExplorer(owner, item.path);
}

#include "ui/lists/main_directory_list_context.cppinc"

static LRESULT CALLBACK DirectoryListProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                          UINT_PTR, DWORD_PTR refData) {
    auto* dblClick = reinterpret_cast<DirectoryListDblClickState*>(refData);
    switch (msg) {
    case WM_SIZE: {
        const auto result = DefSubclassProc(hWnd, msg, wParam, lParam);
        ui::ClampFittingListBoxScroll(hWnd);
        return result;
    }
    case WM_DROPFILES:
        HandleWorkspaceListDrop(hWnd, reinterpret_cast<HDROP>(wParam));
        return 0;
    case WM_SETFOCUS:
        EnforceImePolicyForWindow(hWnd);
        InvalidateDirectoryListFocusFrame(hWnd);
        InvalidateRect(hWnd, nullptr, FALSE);
        break;
    case WM_KILLFOCUS:
        ResetDirectoryListDblClick(hWnd, dblClick);
        InvalidateDirectoryListFocusFrame(hWnd);
        SendMessageW(hWnd, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        InvalidateRect(hWnd, nullptr, FALSE);
        break;
    case WM_IME_STARTCOMPOSITION:
    case WM_IME_COMPOSITION:
    case WM_IME_ENDCOMPOSITION:
        EnforceImePolicyForWindow(hWnd);
        return 0;
    case WM_ERASEBKGND: {
        // Paint rows and their empty background together in WM_PAINT.
        return 1;
    }
    case WM_PRINTCLIENT:
        ui::EraseListBoxPrintBackground(hWnd, reinterpret_cast<HDC>(wParam), lParam, g_theme.panelBg);
        break;
    case WM_KEYDOWN:
        if (wParam == VK_TAB) {
            if (g_hPdfView) SetFocus(g_hPdfView);
            return 0;
        }
        if (HandleHjklListNavigation(hWnd, msg, wParam)) {
            return 0;
        }
        break;
    case WM_CHAR:
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0 && IsCtrlPaneNavChar(wParam)) {
            return 0;
        }
        break;
    case WM_LBUTTONDOWN:
        ResetDirectoryListDblClick(hWnd, dblClick);
        break;
    case WM_LBUTTONDBLCLK: {
        if (!dblClick) return 0;
        bool outside = false;
        int idx = ListboxItemFromClientPoint(hWnd, lParam, &outside);
        if (outside || idx < 0) {
            ResetDirectoryListDblClick(hWnd, dblClick);
            return 0;
        }
        dblClick->pending = true;
        dblClick->cancelled = false;
        dblClick->hitIndex = idx;
        dblClick->start = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        SetCapture(hWnd);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (dblClick && dblClick->pending && (wParam & MK_LBUTTON)) {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            const int dragX = std::max<int>(1, GetSystemMetrics(SM_CXDRAG));
            const int dragY = std::max<int>(1, GetSystemMetrics(SM_CYDRAG));
            bool outside = false;
            int idx = ListboxItemFromClientPoint(hWnd, lParam, &outside);
            if (std::abs(pt.x - dblClick->start.x) > dragX ||
                std::abs(pt.y - dblClick->start.y) > dragY ||
                outside || idx != dblClick->hitIndex) {
                dblClick->cancelled = true;
            }
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (dblClick && dblClick->pending) {
            bool outside = false;
            int idx = ListboxItemFromClientPoint(hWnd, lParam, &outside);
            bool accept = !dblClick->cancelled && !outside && idx == dblClick->hitIndex;
            ResetDirectoryListDblClick(hWnd, dblClick);
            if (accept) {
                NotifyDirectoryListDblClick(hWnd);
            }
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        if (dblClick && dblClick->pending && reinterpret_cast<HWND>(lParam) != hWnd) {
            ResetDirectoryListDblClick(hWnd, dblClick);
        }
        break;
    case WM_CANCELMODE:
        ResetDirectoryListDblClick(hWnd, dblClick);
        break;
    case WM_CONTEXTMENU:
        ResetDirectoryListDblClick(hWnd, dblClick);
        if (ShowDirectoryListContextMenu(hWnd, lParam)) {
            return 0;
        }
        break;
    case WM_PAINT: {
        LRESULT res = ui::PaintBufferedListBox(hWnd, g_theme.panelBg)
            ? 0 : DefSubclassProc(hWnd, msg, wParam, lParam);
        DrawDirectoryListFocusFrame(hWnd);
        return res;
    }
    case WM_NCPAINT: {
        LRESULT res = DefSubclassProc(hWnd, msg, wParam, lParam);
        DrawDirectoryListFocusFrame(hWnd);
        return res;
    }
    case WM_ENABLE:
    case WM_THEMECHANGED:
        InvalidateDirectoryListFocusFrame(hWnd);
        break;
    default:
        break;
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

namespace {
constexpr std::array<int, 9> kToolbarTextFontPt10Values = {100, 120, 140, 160, 180, 200, 240, 280, 320};
constexpr DWORD_PTR kToolbarTextFontFixedFlag = 0x10000;
constexpr DWORD_PTR kToolbarTextFontPreviewFlag = 0x20000;
constexpr double kToolbarTextFontRatioBasePt = 14.0;
constexpr double kA4WidthPt = 595.0;
constexpr double kA4HeightPt = 842.0;
constexpr double kA4SizeTolerancePt = 6.0;
}

static DWORD_PTR EncodeToolbarTextFontComboData(bool useA4Scale, int pt10) {
    DWORD_PTR data = static_cast<DWORD_PTR>(std::max(0, pt10));
    if (!useA4Scale) data |= kToolbarTextFontFixedFlag;
    return data;
}

static bool ToolbarTextFontComboUsesA4Scale(DWORD_PTR data) {
    return (data & kToolbarTextFontFixedFlag) == 0;
}

static int ToolbarTextFontComboPt10(DWORD_PTR data) {
    return static_cast<int>(data & ~(kToolbarTextFontFixedFlag | kToolbarTextFontPreviewFlag));
}

static bool IsA4LikePageSizePt(double widthPt, double heightPt) {
    auto closeEnough = [](double a, double b) {
        return std::abs(a - b) <= kA4SizeTolerancePt;
    };
    return (closeEnough(widthPt, kA4WidthPt) && closeEnough(heightPt, kA4HeightPt)) ||
           (closeEnough(widthPt, kA4HeightPt) && closeEnough(heightPt, kA4WidthPt));
}

static int CurrentToolbarTextFontPageIndex() {
    if (!g_hPdfView || g_pdf.pages.empty()) return -1;
    int pageIndex = PageAtCurrentView();
    if (pageIndex < 0 || pageIndex >= static_cast<int>(g_pdf.pages.size())) return -1;
    return pageIndex;
}

static bool ShouldShowFixedToolbarTextFontChoices(int pageIndex) {
    if (pageIndex < 0 || pageIndex >= static_cast<int>(g_pdf.pages.size())) return false;
    const auto& page = g_pdf.pages[static_cast<size_t>(pageIndex)];
    return !IsA4LikePageSizePt(page.widthPt, page.heightPt);
}

static std::wstring BuildAdaptiveToolbarTextFontLabel(int pt10) {
    double ratio = static_cast<double>(pt10) / (kToolbarTextFontRatioBasePt * 10.0);
    double pt = static_cast<double>(pt10) / 10.0;
    return localization::Format(L"main.toolbar.font_ratio", {
        { L"RATIO", FormatSig2(ratio) }, { L"PT", FormatSig2(pt) }
    });
}

static std::wstring BuildFixedToolbarTextFontLabel(int pt10) {
    double pt = static_cast<double>(pt10) / 10.0;
    return localization::Format(L"main.toolbar.font_fixed", {
        { L"PT", FormatSig2(pt) }
    });
}

static void SelectToolbarTextFontComboChoice(HWND combo, DWORD_PTR wantData) {
    if (!combo) return;
    int count = static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0));
    int fallbackIndex = -1;
    int closestIndex = -1;
    int closestDelta = std::numeric_limits<int>::max();
    for (int i = 0; i < count; ++i) {
        DWORD_PTR data = static_cast<DWORD_PTR>(SendMessageW(combo, CB_GETITEMDATA, i, 0));
        if (data == wantData) {
            SendMessageW(combo, CB_SETCURSEL, i, 0);
            return;
        }
        if (ToolbarTextFontComboPt10(data) == ToolbarTextFontComboPt10(wantData) &&
            ToolbarTextFontComboUsesA4Scale(data)) {
            fallbackIndex = i;
        }
        int delta = std::abs(ToolbarTextFontComboPt10(data) - ToolbarTextFontComboPt10(wantData));
        if (delta < closestDelta) {
            closestDelta = delta;
            closestIndex = i;
        }
    }
    if (fallbackIndex >= 0) {
        SendMessageW(combo, CB_SETCURSEL, fallbackIndex, 0);
    } else if (closestIndex >= 0) {
        SendMessageW(combo, CB_SETCURSEL, closestIndex, 0);
    } else if (count > 0) {
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
    } else {
        SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(-1), 0);
    }
}

static void SaveActiveToolbarFontSizeSlot() {
    if (std::clamp(g_textFontActiveSizeSlot, 0, 1) == 1) {
        g_textFontPtSlotB = std::clamp(g_textFontPt, 6.0, 96.0);
        g_textFontUseA4ScaleSlotB = g_textFontUseA4Scale;
    } else {
        g_textFontPtSlotA = std::clamp(g_textFontPt, 6.0, 96.0);
        g_textFontUseA4ScaleSlotA = g_textFontUseA4Scale;
    }
}

static void LoadActiveToolbarFontSizeSlot() {
    g_textFontActiveSizeSlot = std::clamp(g_textFontActiveSizeSlot, 0, 1);
    if (g_textFontActiveSizeSlot == 1) {
        g_textFontPt = std::clamp(g_textFontPtSlotB, 6.0, 96.0);
        g_textFontUseA4Scale = g_textFontUseA4ScaleSlotB;
    } else {
        g_textFontPt = std::clamp(g_textFontPtSlotA, 6.0, 96.0);
        g_textFontUseA4Scale = g_textFontUseA4ScaleSlotA;
    }
}

static void SetActiveToolbarFontSizeSlot(int slot) {
    slot = std::clamp(slot, 0, 1);
    const bool slotChanged = slot != std::clamp(g_textFontActiveSizeSlot, 0, 1);
    if (slotChanged) {
        SaveActiveToolbarFontSizeSlot();
        g_textFontActiveSizeSlot = slot;
    }
    // A/B are presets: clicking the already active button also reapplies it
    // after an annotation-specific size change. The PDF edit path skips no-ops.
    LoadActiveToolbarFontSizeSlot();
    if (slotChanged) PersistConfig();
    if (g_hPdfView) SendMessageW(g_hPdfView, kMsgTextBoxFontUpdate, kTextBoxFontSizeOnly, 0);
    SyncToolbarFontSizeCombo();
    if (slotChanged) {
        if (g_hRadioFontSizeSlotA) InvalidateRect(g_hRadioFontSizeSlotA, nullptr, FALSE);
        if (g_hRadioFontSizeSlotB) InvalidateRect(g_hRadioFontSizeSlotB, nullptr, FALSE);
    }
}

static bool ReadToolbarFontSizeComboValue(HWND combo, double* outPt, bool* outUseA4Scale) {
    if (!combo) return false;
    int sel = static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
    if (sel < 0) return false;
    LRESULT data = SendMessageW(combo, CB_GETITEMDATA, sel, 0);
    if (data == CB_ERR) return false;
    DWORD_PTR itemData = static_cast<DWORD_PTR>(data);
    // The live-size row is display-only. Selecting it must not round the size
    // or replace the saved A/B preset with the temporary annotation value.
    if ((itemData & kToolbarTextFontPreviewFlag) != 0) return false;
    if (outUseA4Scale) *outUseA4Scale = ToolbarTextFontComboUsesA4Scale(itemData);
    if (outPt) *outPt = static_cast<double>(ToolbarTextFontComboPt10(itemData)) / 10.0;
    return true;
}

static bool ApplyToolbarFontSizeComboSelection(HWND combo) {
    double pt = g_textFontPt;
    bool useA4Scale = g_textFontUseA4Scale;
    if (!ReadToolbarFontSizeComboValue(combo, &pt, &useA4Scale)) return false;
    const bool slotB = (combo == g_hComboFontSizeAlt);
    if (slotB) {
        g_textFontPtSlotB = pt;
        g_textFontUseA4ScaleSlotB = useA4Scale;
    } else {
        g_textFontPtSlotA = pt;
        g_textFontUseA4ScaleSlotA = useA4Scale;
    }
    if ((slotB ? 1 : 0) == std::clamp(g_textFontActiveSizeSlot, 0, 1)) {
        g_textFontPt = pt;
        g_textFontUseA4Scale = useA4Scale;
    }
    return true;
}

static void SyncToolbarFontSizeComboForSlot(HWND combo, double pt, bool useA4Scale, bool preview = false) {
    if (!combo || !IsWindow(combo)) return;
    if (SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != 0) return;

    const int pageIndex = CurrentToolbarTextFontPageIndex();
    const bool showFixed = ShouldShowFixedToolbarTextFontChoices(pageIndex);
    const int pt10 = static_cast<int>(std::llround(std::clamp(pt, 4.0, 200.0) * 10.0));
    const DWORD_PTR wantData = preview
        ? EncodeToolbarTextFontComboData(false, pt10) | kToolbarTextFontPreviewFlag
        : EncodeToolbarTextFontComboData(useA4Scale, pt10);
    const int expectedCount = static_cast<int>(kToolbarTextFontPt10Values.size()) * (showFixed ? 2 : 1) + (preview ? 1 : 0);

    struct FontSizeComboCache {
        HWND combo = nullptr;
        int pageIndex = std::numeric_limits<int>::min();
        bool showFixed = false;
        double previewPt = 0.0;
    };
    static FontSizeComboCache s_cache[2];
    FontSizeComboCache& cache = (combo == g_hComboFontSizeAlt) ? s_cache[1] : s_cache[0];

    int currentCount = static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0));
    bool needRebuild = (combo != cache.combo) ||
                       (pageIndex != cache.pageIndex) ||
                       (showFixed != cache.showFixed) ||
                       (currentCount != expectedCount) ||
                       (preview && cache.previewPt != pt);
    const LRESULT selected = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    const LRESULT selectedData = selected == CB_ERR ? CB_ERR : SendMessageW(combo, CB_GETITEMDATA, selected, 0);
    const bool needReselect = needRebuild || selectedData == CB_ERR ||
        static_cast<DWORD_PTR>(selectedData) != wantData;

    if (needRebuild) {
        SendMessageW(combo, WM_SETREDRAW, FALSE, 0);
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
        for (int pt10Value : kToolbarTextFontPt10Values) {
            std::wstring label = BuildAdaptiveToolbarTextFontLabel(pt10Value);
            int idx = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str())));
            if (idx >= 0) {
                SendMessageW(combo, CB_SETITEMDATA, idx,
                             static_cast<LPARAM>(EncodeToolbarTextFontComboData(true, pt10Value)));
            }
        }
        if (showFixed) {
            for (int pt10Value : kToolbarTextFontPt10Values) {
                std::wstring label = BuildFixedToolbarTextFontLabel(pt10Value);
                int idx = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str())));
                if (idx >= 0) {
                    SendMessageW(combo, CB_SETITEMDATA, idx,
                                 static_cast<LPARAM>(EncodeToolbarTextFontComboData(false, pt10Value)));
                }
            }
        }
        if (preview) {
            std::wostringstream pointText;
            pointText.precision(10);
            pointText << pt;
            const auto label = localization::Format(L"main.toolbar.font_current", {{L"PT", pointText.str()}});
            const int item = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str())));
            if (item >= 0) SendMessageW(combo, CB_SETITEMDATA, item, static_cast<LPARAM>(wantData));
        }
        SendMessageW(combo, CB_SETDROPPEDWIDTH, 240, 0);
        SendMessageW(combo, WM_SETREDRAW, TRUE, 0);
    }

    if (needReselect) {
        SelectToolbarTextFontComboChoice(combo, wantData);
    }

    cache.combo = combo;
    cache.pageIndex = pageIndex;
    cache.showFixed = showFixed;
    cache.previewPt = preview ? pt : 0.0;
}

void SyncToolbarTextWritingMode() {
    if (!g_hChkTextVertical) return;
    bool vertical = g_textBoxVertical;
    if (g_pdf.editingText) vertical = g_pdf.editWritingMode == TextWritingMode::VerticalRl;
    else {
        int selected = GetActiveSelectedAnnotationIndex();
        if (selected < 0 && g_hAnnotList)
            selected = static_cast<int>(SendMessageW(g_hAnnotList, LB_GETCURSEL, 0, 0));
        if (selected >= 0 && selected < static_cast<int>(g_annots.size()) &&
            g_annots[static_cast<size_t>(selected)].type == Annotation::Type::TextBox)
            vertical = g_annots[static_cast<size_t>(selected)].writingMode == TextWritingMode::VerticalRl;
    }
    const auto checked = vertical ? BST_CHECKED : BST_UNCHECKED;
    if (SendMessageW(g_hChkTextVertical, BM_GETCHECK, 0, 0) != checked)
        SendMessageW(g_hChkTextVertical, BM_SETCHECK, checked, 0);
}

void SyncToolbarFontSizeCombo(bool activeSizeOnly) {
    SyncToolbarTextWritingMode();
    g_textFontActiveSizeSlot = std::clamp(g_textFontActiveSizeSlot, 0, 1);
    double actualPt = 0.0;
    std::wstring actualFont = g_textFontName;
    if (g_pdf.editingText) {
        actualPt = g_pdf.editFontPt;
        if (!g_pdf.editFontName.empty()) actualFont = g_pdf.editFontName;
    } else {
        const int selected = GetActiveSelectedAnnotationIndex();
        if (selected >= 0 && selected < static_cast<int>(g_annots.size()) &&
            g_annots[static_cast<size_t>(selected)].type == Annotation::Type::TextBox) {
            const auto& box = g_annots[static_cast<size_t>(selected)];
            actualPt = box.fontPt;
            if (!box.fontName.empty()) actualFont = box.fontName;
        }
    }
    const bool preview = std::isfinite(actualPt) && actualPt > 0.0;
    if (!activeSizeOnly || g_textFontActiveSizeSlot == 0) {
        SyncToolbarFontSizeComboForSlot(g_hComboFontSize,
            preview && g_textFontActiveSizeSlot == 0 ? actualPt : g_textFontPtSlotA,
            g_textFontUseA4ScaleSlotA, preview && g_textFontActiveSizeSlot == 0);
    }
    if (!activeSizeOnly || g_textFontActiveSizeSlot == 1) {
        SyncToolbarFontSizeComboForSlot(g_hComboFontSizeAlt,
            preview && g_textFontActiveSizeSlot == 1 ? actualPt : g_textFontPtSlotB,
            g_textFontUseA4ScaleSlotB, preview && g_textFontActiveSizeSlot == 1);
    }
    if (g_hComboFont && !actualFont.empty() && SendMessageW(g_hComboFont, CB_GETDROPPEDSTATE, 0, 0) == 0) {
        const auto label = ResolveFontDisplayName(actualFont);
        int item = static_cast<int>(SendMessageW(g_hComboFont, CB_FINDSTRINGEXACT, -1,
                                               reinterpret_cast<LPARAM>(label.c_str())));
        if (item == CB_ERR) item = static_cast<int>(SendMessageW(g_hComboFont, CB_ADDSTRING, 0,
                                               reinterpret_cast<LPARAM>(label.c_str())));
        if (item >= 0 && SendMessageW(g_hComboFont, CB_GETCURSEL, 0, 0) != item)
            SendMessageW(g_hComboFont, CB_SETCURSEL, item, 0);
    }
    // Keep family display updates (including Undo), but Ctrl+/- must not
    // rebuild/select the inactive size preset or repaint its button.
    if (activeSizeOnly) return;
    if (g_hRadioFontSizeSlotA) {
        SendMessageW(g_hRadioFontSizeSlotA, BM_SETCHECK,
                     g_textFontActiveSizeSlot == 0 ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (g_hRadioFontSizeSlotB) {
        SendMessageW(g_hRadioFontSizeSlotB, BM_SETCHECK,
                     g_textFontActiveSizeSlot == 1 ? BST_CHECKED : BST_UNCHECKED, 0);
    }
}


#include "workspace/workspace_controller.cppinc"

#include "ui/core/main_view_layout.cppinc"


static void EnableOwnerDrawButton(HWND hWnd) {
    if (!hWnd) return;
    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    style &= ~BS_TYPEMASK;
    style |= BS_OWNERDRAW;
    SetWindowLongPtrW(hWnd, GWL_STYLE, style);
    SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static void RestoreButtonType(HWND hWnd, LONG_PTR typeStyle) {
    if (!hWnd) return;
    LONG_PTR style = GetWindowLongPtrW(hWnd, GWL_STYLE);
    style &= ~BS_TYPEMASK;
    style |= (typeStyle & BS_TYPEMASK);
    SetWindowLongPtrW(hWnd, GWL_STYLE, style);
    SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static void InvalidateThemeButton(HWND hWnd) {
    if (!hWnd) return;
    RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

static LRESULT CALLBACK TextBoxPaletteFocusProc(HWND button, UINT message, WPARAM wParam,
                                              LPARAM lParam, UINT_PTR subclass, DWORD_PTR) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(button, TextBoxPaletteFocusProc, subclass);
    const bool keepEditor = (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) &&
        g_pdf.editingText && GetFocus() == g_hPdfView;
    const LRESULT result = DefSubclassProc(button, message, wParam, lParam);
    // Let the native button retain capture/click behavior, then return keyboard
    // input to the existing editor without committing or changing its selection.
    if (keepEditor && g_pdf.editingText && IsWindow(g_hPdfView)) SetFocus(g_hPdfView);
    return result;
}

static bool EnsureToolbarPaletteButtons() {
    if (!g_hPdfToolbar) return false;
    bool changed = false;
    while (g_colorButtons.size() > g_palette.size()) {
        HWND h = g_colorButtons.back();
        g_colorButtons.pop_back();
        if (h && IsWindow(h)) {
            DestroyWindow(h);
            changed = true;
        }
    }
    while (g_colorButtons.size() < g_palette.size()) {
        const size_t i = g_colorButtons.size();
        HWND btn = CreateWindowExW(0, L"BUTTON", L"",
                                   WS_CHILD | BS_OWNERDRAW,
                                   0, 0, 24, 24, g_hPdfToolbar,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_COLOR_BASE + static_cast<int>(i))),
                                   g_hInst, nullptr);
        if (!btn) break;
        if (!SetWindowSubclass(btn, TextBoxPaletteFocusProc, 1, 0)) {
            DestroyWindow(btn);
            break;
        }
        SetUIFont(btn);
        g_colorButtons.push_back(btn);
        changed = true;
    }
    return changed;
}

static void RemoveOwnerDrawButtonsOnly(HWND hWnd) {
    RestoreButtonType(g_hAnnotShow, BS_AUTOCHECKBOX);

    RestoreButtonType(g_hBtnModeSelect, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModePan, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeMagnifier, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeMarker, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeMarkerFree, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeMarkerLine, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeMarkerArrow, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeMarkerWave, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeText, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeLine, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeArrow, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeWave, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeFreehand, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeShape, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hBtnModeEraser, BS_AUTORADIOBUTTON);

    RestoreButtonType(g_hRadioFontSizeSlotA, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hRadioFontSizeSlotB, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hChkTextReadableBackground, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hRadioTextReadableBackgroundNormal, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hRadioTextReadableBackgroundInverted, BS_AUTORADIOBUTTON);
    RestoreButtonType(g_hChkTextAutoWrap, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkTextVertical, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkPanMouseWheelZoom, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutHeading1, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutBack, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutChar, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutBold, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutItalic, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutStrike, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutUnderline, BS_AUTOCHECKBOX);
    RestoreButtonType(g_hChkShortcutLinkDecor, BS_AUTOCHECKBOX);
    if (hWnd) RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void ApplyOwnerDrawUi(HWND hWnd) {
    static bool s_lastOwnerDraw = false;
    const bool wantOwnerDraw = g_config.ownerDrawUi;
    ApplyThemeToButtons(hWnd);

    auto rebuildMenuBar = [&]() {
        HMENU oldMenu = GetMenu(hWnd);
        if (!oldMenu) oldMenu = g_hMainMenu;

        HMENU bar = BuildMenuBar(); // uses current g_config.ownerDrawUi
        if (!AttachMainMenuBar(hWnd, bar)) return false;

        // Ensure the status text is restored on the new menu.
        RefreshStatusDisplay(hWnd);

        SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        DrawMenuBar(hWnd);

        if (oldMenu && oldMenu != bar) {
            DestroyMainMenuBar(oldMenu);
        }
        return true;
    };

    if (wantOwnerDraw != s_lastOwnerDraw) {
        const bool hasMenu = hWnd && (GetMenu(hWnd) || g_hMainMenu);
        if (!hasMenu || rebuildMenuBar()) {
            s_lastOwnerDraw = wantOwnerDraw;
        }
    }

    if (!g_config.ownerDrawUi) {
        RemoveOwnerDrawButtonsOnly(hWnd);
        return;
    }
    EnableOwnerDrawButton(g_hAnnotShow);
    EnableOwnerDrawButton(g_hBtnModeSelect);
    EnableOwnerDrawButton(g_hBtnModePan);
    EnableOwnerDrawButton(g_hBtnModeMagnifier);
    EnableOwnerDrawButton(g_hBtnModeMarker);
    EnableOwnerDrawButton(g_hBtnModeMarkerFree);
    EnableOwnerDrawButton(g_hBtnModeMarkerLine);
    EnableOwnerDrawButton(g_hBtnModeMarkerArrow);
    EnableOwnerDrawButton(g_hBtnModeMarkerWave);
    EnableOwnerDrawButton(g_hBtnModeText);
    EnableOwnerDrawButton(g_hBtnModeLine);
    EnableOwnerDrawButton(g_hBtnModeArrow);
    EnableOwnerDrawButton(g_hBtnModeWave);
    EnableOwnerDrawButton(g_hBtnModeFreehand);
    EnableOwnerDrawButton(g_hBtnModeShape);
    EnableOwnerDrawButton(g_hBtnModeEraser);
    EnableOwnerDrawButton(g_hRadioFontSizeSlotA);
    EnableOwnerDrawButton(g_hRadioFontSizeSlotB);
    EnableOwnerDrawButton(g_hChkShortcutHeading1);
    EnableOwnerDrawButton(g_hChkShortcutBack);
    EnableOwnerDrawButton(g_hChkShortcutChar);
    EnableOwnerDrawButton(g_hChkShortcutBold);
    EnableOwnerDrawButton(g_hChkShortcutItalic);
    EnableOwnerDrawButton(g_hChkShortcutStrike);
    EnableOwnerDrawButton(g_hChkShortcutUnderline);
    EnableOwnerDrawButton(g_hChkShortcutLinkDecor);
    if (hWnd) RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void EnsureOwnerDrawUi(HWND hWnd) {
    ApplyOwnerDrawUi(hWnd);
    // Restoring native radio styles can discard the previous check state.
    // Reapply it from the preset model after either theme rendering mode.
    SyncToolbarFontSizeCombo();
}



// ---------------------------------------------------------------------
// Listbox selection handlers
// ---------------------------------------------------------------------
enum class DirectorySelectionKind { Lecture, Session };

static const wchar_t* LectureSwitchTitle() {
    if (IsEnglishUi()) return L"Switching lectures";
    return g_config.studentMode ? L"授業切替" : L"上位項目切替";
}

static bool IsSameDirectorySelection(const std::wstring& current, const std::wstring& target) {
    const auto canonicalCurrent = current.empty() ? std::filesystem::path{} : CanonicalOrSelf(current);
    const auto canonicalTarget = CanonicalOrSelf(target);
    return !canonicalCurrent.empty() && canonicalCurrent == canonicalTarget;
}

static bool PrepareSelectedDirectory(HWND hWnd, const std::wstring& target, DirectorySelectionKind kind,
                                     SwitchTimingScope& timing) {
    const bool lecture = kind == DirectorySelectionKind::Lecture;
    const auto result = workspace::PrepareDirectorySwitch({
        [&] {
            RememberCurrentSessionFiles();
            if (!SaveNoteIfDirty(hWnd)) return false;
            timing.Mark(L"SaveNoteIfDirty");
            return true;
        },
        [&] {
            return lecture || workspace::SafeSessionDestination(g_currentLecturePath, target).has_value();
        },
        [&] {
            const wchar_t* label = !lecture ? L"workspace.directory.session.student"
                : g_config.studentMode ? L"workspace.directory.lecture.student" : L"workspace.directory.lecture.parent";
            if (!VerifyWorkspaceWritableForEditing(hWnd) ||
                !VerifyDirReadableWritableForEditing(hWnd, std::filesystem::path(target), label)) {
                return false;
            }
            timing.Mark(L"VerifyWritable");
            return true;
        },
        [&] {
            // Preserve the current PDF endpoint before the switch closes it.
            PreparePendingLinkForPdfSwitch(hWnd);
            if (!file_output::PrepareStagedDiffsForSwitch(hWnd)) return false;
            timing.Mark(L"PrepareStagedDiffsForSwitch");
            return true;
        },
    });

    using workspace::DirectorySwitchResult;
    switch (result) {
    case DirectorySwitchResult::Ready:
        return true;
    case DirectorySwitchResult::NoteSaveStopped:
        timing.SetOutcome(L"cancelled_save_note");
        break;
    case DirectorySwitchResult::UnsafeTarget:
        timing.SetOutcome(L"cancelled_unsafe_dir");
        break;
    case DirectorySwitchResult::UnavailableTarget:
        timing.SetOutcome(L"cancelled_verify_dir");
        break;
    case DirectorySwitchResult::StagedChangesStopped:
        timing.SetOutcome(L"cancelled_stage_before_switch");
        break;
    }
    SyncLeftPaneSelection();
    if (result == DirectorySwitchResult::UnsafeTarget) {
        ShowSoftNotice(hWnd, localization::Text(L"ui.directory_list.folder_read_failed"), SoftNoticeKind::Warning);
    } else if (result == DirectorySwitchResult::StagedChangesStopped ||
               (lecture && result == DirectorySwitchResult::NoteSaveStopped)) {
        const std::wstring title = lecture ? LectureSwitchTitle() : localization::Text(L"main.ui.649c6170d512");
        PromptStayOrOpenDiffManager(hWnd, title.c_str(), localization::Text(L"main.ui.4628424dc46e").c_str());
    }
    return false;
}

static bool ClearDocumentsForDirectorySwitch() {
    if (!KeepCurrentNoteOpenAcrossDirectoryChange()) {
        ClearPdfAndNoteSelection();
        return false;
    }
    ClearPdfState();
    if (g_hPdfView) InvalidateRect(g_hPdfView, nullptr, FALSE);
    return true;
}

static void OnLectureSelChange(HWND hWnd) {
    const std::wstring previousLecturePath = g_currentLecturePath;
    const std::wstring previousSessionPath = g_currentSessionPath;
    const std::wstring previousPdfPath = CurrentLogicalPdfPath();
    const std::wstring previousNotePath = g_currentNotePath;
    const ULONGLONG startTick = preview_trace::TickNow();
    try {
    fault_injection::MaybeThrow(L"OnLectureSelChange:start");
    if (s_ignoreLectureSelChange) return;
    int sel = static_cast<int>(SendMessageW(g_hLectureList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_lectures.size())) return;
    const std::wstring nextLecture = g_lectures[static_cast<size_t>(sel)];
    SwitchTimingScope timing(L"lecture_switch", nextLecture);
    timing.Mark(L"selected");
    if (IsSameDirectorySelection(g_currentLecturePath, nextLecture)) {
        timing.SetOutcome(L"noop_same_path");
        return;
    }
    if (!PrepareSelectedDirectory(hWnd, nextLecture, DirectorySelectionKind::Lecture, timing)) return;
    // Dismiss before clearing documents: a synchronous repaint during the
    // directory switch must not bring startup guidance back.
    DismissPdfStartupGuide();
    {
        ScopedDeferredMainWindowUiRefresh deferredUi(hWnd);
        ScopedDeferredLeftPaneSelection deferredLeftPaneSelection;
        ClearDocumentsForDirectorySwitch();
        g_currentSessionPath.clear();
        g_currentLecturePath = nextLecture;
        LoadSessions(g_currentLecturePath);
        timing.Mark(L"LoadSessions");
        const bool hasLocalSessions = std::any_of(g_sessions.begin(), g_sessions.end(), [&](const auto& session) {
            const auto origin = PinnedSessionLecturePath(session.path);
            return origin.empty() || NormalizePathKeyForList(origin) == NormalizePathKeyForList(g_currentLecturePath);
        });
        if (!hasLocalSessions) {
            // Direct files mode: list PDF/notes directly under the selected lecture directory.
            SessionEntry direct;
            direct.displayName = std::filesystem::path(g_currentLecturePath).filename().wstring();
            direct.path = g_currentLecturePath;
            std::wstring preferredPdf;
            std::wstring preferredNote;
            ApplySessionAutoOpenPreference(direct, preferredPdf, preferredNote);
            LoadFiles(direct, preferredPdf, preferredNote);
            timing.Mark(L"DirectFilesLoadFiles");
            timing.Mark(L"DirectFilesAutoOpenPdf");
            timing.Mark(L"DirectFilesAutoOpenNote");
        } else {
            SendMessageW(g_hPdfList, LB_RESETCONTENT, 0, 0);
            SendMessageW(g_hNoteList, LB_RESETCONTENT, 0, 0);
            g_pdfFiles.clear();
            g_noteFiles.clear();
            AppendPinnedTemporaryFilesToCurrentLists();
            RebuildFileListBox(g_hPdfList, g_pdfFiles);
            RebuildFileListBox(g_hNoteList, g_noteFiles);
            InvalidateRect(g_hPdfList, nullptr, TRUE);
            InvalidateRect(g_hNoteList, nullptr, TRUE);
            timing.Mark(L"ClearFileLists");
        }
        SyncLeftPaneSelection();
        FlushDeferredLeftPaneSelection();
        timing.Mark(L"SyncLeftPaneSelection");
        RefreshMainWindowUiState(hWnd);
        file_output::ScheduleIntegrateAfterSwitch(hWnd);
        ClearHierarchyTemporaryFileDisplaysIfSafe();
        (void)SaveStartupLastOpenTarget();
        timing.Mark(L"ScheduleIntegrateAfterSwitch");
    }
    timing.Mark(L"FlushDeferredMainWindowUiRefresh");
    timing.SetOutcome(L"ok");
    preview_trace::Append(
        L"OnLectureSelChange",
        L"end lecturePath=" + g_currentLecturePath +
        L" sessionCount=" + std::to_wstring(g_sessions.size()) +
        L" pdfCount=" + std::to_wstring(g_pdfFiles.size()) +
        L" noteCount=" + std::to_wstring(g_noteFiles.size()) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("OnLectureSelChange", ex.what());
        RestoreLectureSessionStateAfterException(hWnd, previousLecturePath, previousSessionPath,
                                                previousPdfPath, previousNotePath);
        ReportMainOperationException(hWnd, LectureSwitchTitle());
    } catch (...) {
        AppendMainOperationExceptionLog("OnLectureSelChange", nullptr);
        RestoreLectureSessionStateAfterException(hWnd, previousLecturePath, previousSessionPath,
                                                previousPdfPath, previousNotePath);
        ReportMainOperationException(hWnd, LectureSwitchTitle());
    }
}

static void OnSessionSelChange(HWND hWnd) {
    const std::wstring previousLecturePath = g_currentLecturePath;
    const std::wstring previousSessionPath = g_currentSessionPath;
    const std::wstring previousPdfPath = CurrentLogicalPdfPath();
    const std::wstring previousNotePath = g_currentNotePath;
    const ULONGLONG startTick = preview_trace::TickNow();
    try {
    fault_injection::MaybeThrow(L"OnSessionSelChange:start");
    int sel = static_cast<int>(SendMessageW(g_hSessionList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_sessions.size())) return;
    const auto target = g_sessions[static_cast<size_t>(sel)];
    SwitchTimingScope timing(L"session_switch", target.path);
    timing.Mark(L"selected");
    const auto origin = PinnedSessionLecturePath(target.path);
    if (!origin.empty() && NormalizePathKeyForList(origin) != NormalizePathKeyForList(g_currentLecturePath)) {
        const int lectureIndex = FindLectureIndexByPath(origin);
        const auto selected = lectureIndex >= 0 ? workspace::SafeSessionDestination(origin, target.path) : std::nullopt;
        // Validate before changing context. Missing/replaced/unregistered paths
        // leave the current documents intact; a pin never expands write scope.
        if (!selected || !DirectoryExistsWin32(*selected)) {
            SyncLeftPaneSelection();
            ShowSoftNotice(hWnd, localization::Text(L"ui.directory_list.folder_read_failed"), SoftNoticeKind::Warning);
            return;
        }
        const bool changedLecture = SetListboxSelAndNotify(g_hLectureList, lectureIndex);
        if (!changedLecture) OnLectureSelChange(hWnd);
        if (NormalizePathKeyForList(g_currentLecturePath) != NormalizePathKeyForList(origin)) return;
        const int sessionIndex = FindSessionIndexByPath(target.path);
        if (sessionIndex < 0) return;
        const bool changedSession = SetListboxSelAndNotify(g_hSessionList, sessionIndex);
        if (!changedSession) OnSessionSelChange(hWnd);
        return;
    }
    if (IsSameDirectorySelection(g_currentSessionPath, target.path)) {
        timing.SetOutcome(L"noop_same_path");
        return;
    }
    if (!PrepareSelectedDirectory(hWnd, target.path, DirectorySelectionKind::Session, timing)) return;
    DismissPdfStartupGuide();
    {
        ScopedDeferredMainWindowUiRefresh deferredUi(hWnd);
        ScopedDeferredLeftPaneSelection deferredLeftPaneSelection;
        const bool keepPinnedNote = ClearDocumentsForDirectorySwitch();
        std::wstring preferredPdf;
        std::wstring preferredNote;
        ApplySessionAutoOpenPreference(target, preferredPdf, preferredNote);
        LoadFiles(target, preferredPdf, preferredNote);
        timing.Mark(L"LoadFiles");
        if (!keepPinnedNote) AutoOpenSingleSessionFiles(hWnd);
        (void)SaveStartupLastOpenTarget();
        timing.Mark(L"AutoOpenPdf");
        timing.Mark(L"AutoOpenNote");
        SyncLeftPaneSelection();
        FlushDeferredLeftPaneSelection();
        timing.Mark(L"SyncLeftPaneSelection");
        RefreshMainWindowUiState(hWnd);
        file_output::ScheduleIntegrateAfterSwitch(hWnd);
        timing.Mark(L"ScheduleIntegrateAfterSwitch");
    }
    timing.Mark(L"FlushDeferredMainWindowUiRefresh");
    timing.SetOutcome(L"ok");
    preview_trace::Append(
        L"OnSessionSelChange",
        L"end sessionPath=" + g_currentSessionPath +
        L" pdfCount=" + std::to_wstring(g_pdfFiles.size()) +
        L" noteCount=" + std::to_wstring(g_noteFiles.size()) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("OnSessionSelChange", ex.what());
        RestoreLectureSessionStateAfterException(hWnd, previousLecturePath, previousSessionPath,
                                                previousPdfPath, previousNotePath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.649c6170d512").c_str());
    } catch (...) {
        AppendMainOperationExceptionLog("OnSessionSelChange", nullptr);
        RestoreLectureSessionStateAfterException(hWnd, previousLecturePath, previousSessionPath,
                                                previousPdfPath, previousNotePath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.649c6170d512").c_str());
    }
}

static void OnLectureDblClk(HWND hWnd) {
    OnLectureSelChange(hWnd);
}

static void OnSessionDblClk(HWND hWnd) {
    OnSessionSelChange(hWnd);
}

static bool OpenNoteIfDifferent(HWND hWnd, const std::wstring& path) {
    const std::wstring previousNotePath = g_currentNotePath;
    try {
    fault_injection::MaybeThrow(L"OpenNoteIfDifferent:start");
    if (path.empty()) return false;
    if (!g_currentNotePath.empty() && path == g_currentNotePath) {
        SyncLeftPaneSelection();
        return true;
    }
    ScopedDeferredMainWindowUiRefresh deferredUi(hWnd);
    if (!SaveNoteIfDirty(hWnd)) {
        SyncLeftPaneSelection();
        return PromptStayOrOpenDiffManager(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str(),
                                           localization::Text(L"main.ui.4628424dc46e").c_str());
    }
    if (!VerifyWorkspaceWritableForEditing(hWnd) ||
        !VerifyDirReadableWritableForEditing(hWnd, std::filesystem::path(path).parent_path(),
                                             L"workspace.directory.note")) {
        SyncLeftPaneSelection();
        return false;
    }
    if (!file_output::PrepareStagedDiffsForSwitch(hWnd)) {
        SyncLeftPaneSelection();
        return PromptStayOrOpenDiffManager(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str(),
                                           localization::Text(L"main.ui.4628424dc46e").c_str());
    }
    if (!LoadNoteFile(hWnd, path)) {
        SyncLeftPaneSelection();
        return false;
    }
    SyncBottomPaneAfterNoteLoad(hWnd);
    SyncLeftPaneSelection();
    RefreshMainWindowUiState(hWnd);
    file_output::ScheduleIntegrateAfterSwitch(hWnd);
    return true;
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("OpenNoteIfDifferent", ex.what());
        RestorePreviousNoteAfterException(hWnd, previousNotePath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str());
        return false;
    } catch (...) {
        AppendMainOperationExceptionLog("OpenNoteIfDifferent", nullptr);
        RestorePreviousNoteAfterException(hWnd, previousNotePath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str());
        return false;
    }
}

void SyncBottomPaneAfterNoteLoad(HWND hWnd) {
    const ULONGLONG startTick = preview_trace::TickNow();
    HWND owner = hWnd;
    if (!owner && g_hNoteEdit) {
        owner = GetParent(g_hNoteEdit);
    }
    preview_trace::Append(
        L"SyncBottomPaneAfterNoteLoad",
        L"begin owner=" + preview_trace::Window(owner) +
        L" bottomPanePin=" + std::to_wstring(static_cast<int>(g_bottomPanePin)));
    if (g_bottomPanePin == BottomPanePin::Math) {
        if (owner) {
            LayoutChildren(owner);
            preview_trace::Append(
                L"SyncBottomPaneAfterNoteLoad",
                L"after_layout_children elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        }
        RefreshBottomPaneView();
        preview_trace::Append(
            L"SyncBottomPaneAfterNoteLoad",
            L"after_refresh_bottom_pane elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        if (g_hBottomMath) {
            RedrawWindow(g_hBottomMath, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
            preview_trace::Append(
                L"SyncBottomPaneAfterNoteLoad",
                L"after_bottom_math_redraw elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        }
    }
    preview_trace::Append(
        L"SyncBottomPaneAfterNoteLoad",
        L"end elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}

static void StartAutoOpenedPdfBeforeNote() {
    // Loading a note while the math pane is pinned can change PDF client size.
    // Keep the existing posted fit in that case; never fit guessed geometry.
    if (g_bottomPanePin != BottomPanePin::Math) {
        (void)StartPendingPdfInitialRender(g_hPdfView);
    }
}

void AutoOpenSingleSessionFiles(HWND hWnd) {
    if (IsRestoringStartupLastOpen()) return;
    if (ParseSessionAutoOpenMode(g_config.sessionAutoOpenMode) == SessionAutoOpenMode::Off) {
        return;
    }
    const std::wstring autoOpenPdfPath = SoleCurrentSessionFilePath(g_pdfFiles);
    const std::wstring autoOpenNotePath = SoleCurrentSessionFilePath(g_noteFiles);
    const auto openNote = [&]() {
        if (!autoOpenNotePath.empty()) {
            if (LoadNoteFile(hWnd, autoOpenNotePath)) {
                SyncBottomPaneAfterNoteLoad(hWnd);
            }
        }
    };
    // Preserve the original order if note loading can change PDF geometry.
    const bool noteFirst = g_bottomPanePin == BottomPanePin::Math;
    if (noteFirst) openNote();
    if (!autoOpenPdfPath.empty() && CanOpenPdfListPathInApp(autoOpenPdfPath)) {
        HighlightPdfListPathForPendingOpen(hWnd, autoOpenPdfPath);
        if (!OpenPdfWithAnnotations(hWnd, autoOpenPdfPath)) {
            RestorePdfListSelectionToCurrent();
        } else {
            StartAutoOpenedPdfBeforeNote();
        }
    }
    if (!noteFirst) openNote();
    (void)FocusAutoOpenedSoleNoteForEditing();
}

static bool FocusAutoOpenedSoleNoteForEditing() {
    if (ParseSessionAutoOpenMode(g_config.sessionAutoOpenMode) == SessionAutoOpenMode::Off ||
        !g_hNoteEdit || !IsWindow(g_hNoteEdit)) {
        return false;
    }
    const auto soleNotePath = SoleCurrentSessionFilePath(g_noteFiles);
    if (soleNotePath.empty() || g_currentNotePath.empty() ||
        NormalizePathKey(soleNotePath) != NormalizePathKey(g_currentNotePath)) {
        return false;
    }

    // Focus acquisition is presentation-only.  Preserve the opening hold so
    // the rendered note remains intact until an actual keyboard input starts
    // editing it; never enter Vim normal mode here.
    PreserveRenderedNoteOpeningView();
    SetFocus(g_hNoteEdit);
    TraceCurrentNoteFocusState(L"session_auto_open_note_focus");
    return true;
}

bool OpenPdfIfDifferent(HWND hWnd, const std::wstring& path) {
    const std::wstring previousPdfPath = CurrentLogicalPdfPath();
    try {
    fault_injection::MaybeThrow(L"OpenPdfIfDifferent:start");
    if (path.empty()) return false;
    if (!CurrentLogicalPdfPath().empty() && path == CurrentLogicalPdfPath()) {
        SyncLeftPaneSelection();
        return true;
    }
    ScopedDeferredMainWindowUiRefresh deferredUi(hWnd);
    if (!SaveNoteIfDirty(hWnd)) {
        SyncLeftPaneSelection();
        return PromptStayOrOpenDiffManager(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str(),
                                           localization::Text(L"main.ui.4628424dc46e").c_str());
    }
    if (!VerifyWorkspaceWritableForEditing(hWnd) ||
        !VerifyDirReadableWritableForEditing(hWnd, std::filesystem::path(path).parent_path(),
                                             L"workspace.directory.pdf")) {
        SyncLeftPaneSelection();
        return false;
    }
    if (!file_output::PrepareStagedDiffsForSwitch(hWnd)) {
        SyncLeftPaneSelection();
        return PromptStayOrOpenDiffManager(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str(),
                                           localization::Text(L"main.ui.4628424dc46e").c_str());
    }
    PreparePendingLinkForPdfSwitch(hWnd);
    HighlightPdfListPathForPendingOpen(hWnd, path);
    if (OpenPdfWithAnnotations(hWnd, path)) {
        SyncLeftPaneSelection();
        RefreshMainWindowUiState(hWnd);
        file_output::ScheduleIntegrateAfterSwitch(hWnd);
        return true;
    }
    SyncLeftPaneSelection();
    RestorePdfListSelectionToCurrent();
    return false;
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("OpenPdfIfDifferent", ex.what());
        RestorePreviousPdfAfterException(hWnd, previousPdfPath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str());
        return false;
    } catch (...) {
        AppendMainOperationExceptionLog("OpenPdfIfDifferent", nullptr);
        RestorePreviousPdfAfterException(hWnd, previousPdfPath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str());
        return false;
    }
}

static void OnNoteSelChange(HWND hWnd) {
    const std::wstring previousNotePath = g_currentNotePath;
    try {
    fault_injection::MaybeThrow(L"OnNoteSelChange:start");
    int sel = static_cast<int>(SendMessageW(g_hNoteList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_noteFiles.size())) return;
    const auto& f = g_noteFiles[static_cast<size_t>(sel)];
    if (f.path.empty()) return;
    TraceNoteListActivation(L"selection_change", sel,
                            !g_currentNotePath.empty() && f.path == g_currentNotePath,
                            false);
    if (!g_currentNotePath.empty() && f.path == g_currentNotePath) return;
    SwitchTimingScope timing(L"note_switch", f.path);
    timing.Mark(L"selected");
    // One recovery boundary per selection. Both note and annotation checkpoints
    // precede permission probes; failure leaves the active documents unchanged.
    // Do not repeat SaveNoteIfDirty later: even a clean note needs a full sync.
    if (!file_output::PrepareStagedDiffsForSwitch(hWnd)) {
        timing.SetOutcome(L"cancelled_stage_before_switch");
        SyncLeftPaneSelection();
        PromptStayOrOpenDiffManager(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str(),
                                    localization::Text(L"main.ui.4628424dc46e").c_str());
        return;
    }
    timing.Mark(L"PrepareStagedDiffsForSwitch");
    if (!VerifyWorkspaceWritableForEditing(hWnd) ||
        !VerifyDirReadableWritableForEditing(hWnd, std::filesystem::path(f.path).parent_path(),
                                             L"workspace.directory.note")) {
        timing.SetOutcome(L"cancelled_verify_dir");
        SyncLeftPaneSelection();
        return;
    }
    timing.Mark(L"VerifyWritable");
    {
        ScopedDeferredMainWindowUiRefresh deferredUi(hWnd);
        ScopedDeferredLeftPaneSelection deferredLeftPaneSelection;
        SwitchBackdropGuard blankGuard(hWnd);
        blankGuard.AddWindow(g_hNoteEdit);
        blankGuard.AddWindow(g_hNoteRender);
        blankGuard.Activate();
        if (!LoadNoteFile(hWnd, f.path)) {
            timing.SetOutcome(L"note_load_failed");
            SyncLeftPaneSelection();
            return;
        }
        SyncBottomPaneAfterNoteLoad(hWnd);
        timing.Mark(L"LoadNoteFile");
        SyncLeftPaneSelection();
        FlushDeferredLeftPaneSelection();
        timing.Mark(L"SyncLeftPaneSelection");
        RefreshMainWindowUiState(hWnd);
        file_output::ScheduleIntegrateAfterSwitch(hWnd);
        timing.Mark(L"ScheduleIntegrateAfterSwitch");
    }
    timing.Mark(L"FlushDeferredMainWindowUiRefresh");
    timing.SetOutcome(L"ok");
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("OnNoteSelChange", ex.what());
        RestorePreviousNoteAfterException(hWnd, previousNotePath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str());
    } catch (...) {
        AppendMainOperationExceptionLog("OnNoteSelChange", nullptr);
        RestorePreviousNoteAfterException(hWnd, previousNotePath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.a68e8bfa5e55").c_str());
    }
}

static void OnPdfSelChange(HWND hWnd) {
    const std::wstring previousPdfPath = CurrentLogicalPdfPath();
    try {
    fault_injection::MaybeThrow(L"OnPdfSelChange:start");
    int sel = static_cast<int>(SendMessageW(g_hPdfList, LB_GETCURSEL, 0, 0));
    TracePdfSelectionRoute(L"on_pdf_sel_change_start", hWnd, sel);
    if (sel < 0 || sel >= static_cast<int>(g_pdfFiles.size())) return;
    const auto& f = g_pdfFiles[static_cast<size_t>(sel)];
    if (f.path.empty()) return;
    if (IsOfficeFileListPath(f.path)) {
        TracePdfSelectionRoute(L"office_path_prompt_before", hWnd, sel);
        PromptOfficeFileListAction(hWnd, f.path);
        RestorePdfListSelectionToCurrent();
        SyncLeftPaneSelection();
        TracePdfSelectionRoute(L"office_path_prompt_after", hWnd, sel);
        return;
    }
    if (!CurrentLogicalPdfPath().empty() && f.path == CurrentLogicalPdfPath()) {
        SyncLeftPaneSelection();
        TracePdfSelectionRoute(L"same_pdf_selection", hWnd, sel);
        return;
    }
    SwitchTimingScope timing(L"pdf_switch", f.path);
    timing.Mark(L"selected");
    // Same single checkpoint boundary as note selection, including IME sync.
    if (!file_output::PrepareStagedDiffsForSwitch(hWnd)) {
        timing.SetOutcome(L"cancelled_stage_before_switch");
        SyncLeftPaneSelection();
        PromptStayOrOpenDiffManager(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str(),
                                    localization::Text(L"main.ui.4628424dc46e").c_str());
        return;
    }
    timing.Mark(L"PrepareStagedDiffsForSwitch");
    if (!VerifyWorkspaceWritableForEditing(hWnd) ||
        !VerifyDirReadableWritableForEditing(hWnd, std::filesystem::path(f.path).parent_path(),
                                             L"workspace.directory.pdf")) {
        timing.SetOutcome(L"cancelled_verify_dir");
        SyncLeftPaneSelection();
        return;
    }
    timing.Mark(L"VerifyWritable");
    bool openedPdf = false;
    {
        ScopedDeferredMainWindowUiRefresh deferredUi(hWnd);
        ScopedDeferredLeftPaneSelection deferredLeftPaneSelection;
        PreparePendingLinkForPdfSwitch(hWnd);
        timing.Mark(L"PreparePendingLinkForPdfSwitch");
        TracePdfSelectionRoute(L"open_pdf_before", hWnd, sel);
        if (OpenPdfWithAnnotations(hWnd, f.path)) {
            openedPdf = true;
            TracePdfSelectionRoute(L"open_pdf_success", hWnd, sel);
            timing.Mark(L"OpenPdfWithAnnotations");
            SyncLeftPaneSelection();
            FlushDeferredLeftPaneSelection();
            timing.Mark(L"SyncLeftPaneSelection");
            RefreshMainWindowUiState(hWnd);
            file_output::ScheduleIntegrateAfterSwitch(hWnd);
            timing.Mark(L"ScheduleIntegrateAfterSwitch");
        } else {
            TracePdfSelectionRoute(L"open_pdf_failed", hWnd, sel);
            timing.SetOutcome(L"failed_open_pdf");
            SyncLeftPaneSelection();
            FlushDeferredLeftPaneSelection();
        }
    }
    if (openedPdf) {
        timing.Mark(L"FlushDeferredMainWindowUiRefresh");
        timing.SetOutcome(L"ok");
    } else {
        RestorePdfListSelectionToCurrent();
        TracePdfSelectionRoute(L"open_pdf_failed_restored_selection", hWnd, sel);
    }
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("OnPdfSelChange", ex.what());
        RestorePreviousPdfAfterException(hWnd, previousPdfPath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str());
    } catch (...) {
        AppendMainOperationExceptionLog("OnPdfSelChange", nullptr);
        RestorePreviousPdfAfterException(hWnd, previousPdfPath);
        ReportMainOperationException(hWnd, localization::Text(L"main.ui.325089e3c2a9").c_str());
    }
}

static void OnPdfDblClk(HWND hWnd);
static void OnNoteDblClk(HWND hWnd);

static void OnPdfDblClk(HWND hWnd) {
    OnPdfSelChange(hWnd);
}

static void OnNoteDblClk(HWND hWnd) {
    OnNoteSelChange(hWnd);
}

void ApplyActiveColorForMode(HWND hWnd, ToolMode mode) {
    bool modeHasColor = (mode == ToolMode::TextBox ||
                         mode == ToolMode::MarkerLine ||
                         mode == ToolMode::MarkerArrow ||
                         mode == ToolMode::MarkerWave ||
                         mode == ToolMode::Line ||
                         mode == ToolMode::Arrow ||
                         mode == ToolMode::Wave ||
                         mode == ToolMode::Freehand ||
                         mode == ToolMode::Shape ||
                         mode == ToolMode::MarkerFree ||
                         mode == ToolMode::MarkerTextUnderline ||
                         mode == ToolMode::MarkerTextColor ||
                         mode == ToolMode::MarkerText);
    if (modeHasColor) {
        COLORREF want = ToolColorForMode(mode);
        if (want != g_activeColor) {
            g_activeColor = want;
        }
    }
    if (g_hPdfToolbar) {
        RedrawWindow(g_hPdfToolbar, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    const HWND modeButtons[] = {
        g_hBtnModeSelect,
        g_hBtnModePan,
        g_hBtnModeMagnifier,
        g_hBtnModeMarker,
        g_hBtnModeMarkerFree,
        g_hBtnModeMarkerLine,
        g_hBtnModeMarkerArrow,
        g_hBtnModeMarkerWave,
        g_hBtnModeText,
        g_hBtnModeLine,
        g_hBtnModeArrow,
        g_hBtnModeWave,
        g_hBtnModeFreehand,
        g_hBtnModeShape,
        g_hBtnModeEraser
    };
    for (HWND btn : modeButtons) {
        if (btn) InvalidateThemeButton(btn);
    }
}

enum class WidthProfile { None, LineLike, Arrow, MarkerFree, MarkerText, Eraser };
enum class AlphaProfile { None, Marker, LineLike, ShapeTransparency };

static WidthProfile WidthProfileForMode(ToolMode mode) {
    switch (mode) {
    case ToolMode::MarkerLine:
    case ToolMode::MarkerArrow:
    case ToolMode::MarkerWave:
        return WidthProfile::MarkerFree;
    case ToolMode::Line:
    case ToolMode::Wave:
    case ToolMode::Freehand:
        return WidthProfile::LineLike;
    case ToolMode::Arrow:
        return WidthProfile::Arrow;
    case ToolMode::MarkerFree:
        return WidthProfile::MarkerFree;
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerText:
        return WidthProfile::MarkerText;
    case ToolMode::Eraser:
        return WidthProfile::Eraser;
    default:
        return WidthProfile::None;
    }
}

static double WidthValueForMode(ToolMode mode) {
    return ToolWidthPtForMode(mode);
}

static void SetWidthValueForMode(ToolMode mode, double pt) {
    StoreToolWidthPtForMode(mode, pt);
}

static AlphaProfile AlphaProfileForMode(ToolMode mode) {
    switch (mode) {
    case ToolMode::MarkerText:
    case ToolMode::MarkerTextUnderline:
    case ToolMode::MarkerFree:
    case ToolMode::MarkerLine:
    case ToolMode::MarkerArrow:
    case ToolMode::MarkerWave:
        return AlphaProfile::Marker;
    case ToolMode::Line:
    case ToolMode::Arrow:
    case ToolMode::Wave:
    case ToolMode::Freehand:
        return AlphaProfile::LineLike;
    case ToolMode::Shape:
        return ShapeKindIsOpen(g_shapeKind)?AlphaProfile::LineLike:AlphaProfile::ShapeTransparency;
    default:
        return AlphaProfile::None;
    }
}

static double AlphaValueForMode(ToolMode mode) {
    return ToolAlphaForMode(mode);
}

static void SetAlphaValueForMode(ToolMode mode, double alpha) {
    StoreToolAlphaForMode(mode, alpha);
}

static int SelectedComboPt10(HWND cb) {
    if (!cb) return -1;
    int sel = static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0));
    if (sel < 0) return -1;
    LRESULT data = SendMessageW(cb, CB_GETITEMDATA, sel, 0);
    if (data == CB_ERR) return -1;
    return static_cast<int>(data);
}

static int SelectedComboData(HWND cb) {
    if (!cb) return -1;
    int sel = static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0));
    if (sel < 0) return -1;
    LRESULT data = SendMessageW(cb, CB_GETITEMDATA, sel, 0);
    if (data == CB_ERR) return -1;
    return static_cast<int>(data);
}

bool SyncWidthComboToMode(ToolMode mode) {
    if (!g_hComboWidth) return false;
    WidthProfile profile = WidthProfileForMode(mode);
    static WidthProfile s_profile = WidthProfile::None;

    int before = SelectedComboPt10(g_hComboWidth);
    bool changed = false;

    if (profile != s_profile) {
        SendMessageW(g_hComboWidth, CB_RESETCONTENT, 0, 0);
        auto add = [&](const wchar_t* label, int pt10) {
            double pt = static_cast<double>(pt10) / 10.0;
            std::wstring s = std::wstring(label) + L" (" + FormatSig2(pt) + L"pt)";
            int idx = static_cast<int>(SendMessageW(g_hComboWidth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str())));
            if (idx >= 0) SendMessageW(g_hComboWidth, CB_SETITEMDATA, idx, static_cast<LPARAM>(pt10));
        };
        if (profile == WidthProfile::MarkerFree) {
            add(L"細", 60);
            add(L"中", 80);
            add(L"太", 100);
        } else if (profile == WidthProfile::MarkerText) {
            add(L"細", 20);
            add(L"中", 40);
            add(L"太", 60);
        } else if (profile == WidthProfile::LineLike) {
            add(L"細", 15);
            add(L"中", 25);
            add(L"太", 40);
        } else if (profile == WidthProfile::Arrow) {
            add(L"細", 15);
            add(L"中", 25);
            add(L"太", 40);
            add(L"極太", 60);
        } else if (profile == WidthProfile::Eraser) {
            add(L"細", 20);
            add(L"中", 40);
            add(L"太", 80);
        }
        s_profile = profile;
        changed = true;
    }

    if (profile == WidthProfile::None) return changed;

    int wantPt10 = static_cast<int>(std::llround(WidthValueForMode(mode) * 10.0));
    int count = static_cast<int>(SendMessageW(g_hComboWidth, CB_GETCOUNT, 0, 0));
    int bestIdx = -1;
    int bestDelta = 0;
    for (int i = 0; i < count; ++i) {
        int pt10 = static_cast<int>(SendMessageW(g_hComboWidth, CB_GETITEMDATA, i, 0));
        int delta = std::abs(pt10 - wantPt10);
        if (bestIdx < 0 || delta < bestDelta) {
            bestIdx = i;
            bestDelta = delta;
        }
    }
    if (bestIdx >= 0) {
        SendMessageW(g_hComboWidth, CB_SETCURSEL, bestIdx, 0);
    }

    int after = SelectedComboPt10(g_hComboWidth);
    if (after != before) changed = true;
    return changed;
}

static bool SyncAlphaComboToMode(ToolMode mode) {
    if (!g_hComboMarkerAlpha) return false;
    AlphaProfile profile = AlphaProfileForMode(mode);
    static AlphaProfile s_profile = AlphaProfile::None;
    int before = SelectedComboData(g_hComboMarkerAlpha);

    bool changed = false;
    if (profile != s_profile) {
        SendMessageW(g_hComboMarkerAlpha, CB_RESETCONTENT, 0, 0);
        auto add = [&](const wchar_t* label, double alpha) {
            int permille = static_cast<int>(std::llround(alpha * 1000.0));
            int pct = static_cast<int>(std::llround(alpha * 100.0));
            std::wstring s = std::wstring(label) + L" (" + std::to_wstring(pct) + L"%)";
            int idx = static_cast<int>(SendMessageW(g_hComboMarkerAlpha, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str())));
            if (idx >= 0) SendMessageW(g_hComboMarkerAlpha, CB_SETITEMDATA, idx, static_cast<LPARAM>(permille));
        };
        if (profile != AlphaProfile::None) {
            const wchar_t* labels[] = { L"薄", L"標準", L"濃", L"最大" };
            const int count = ToolAlphaOptionCountForMode(mode,g_shapeKind);
            for (int i = 0; i < count; ++i) {
                add(labels[std::min(i, 3)], ToolAlphaOptionValueForMode(mode, i,g_shapeKind));
            }
        }
        s_profile = profile;
        changed = true;
    }

    if (profile == AlphaProfile::None) return changed;

    int want = static_cast<int>(std::llround(std::clamp(AlphaValueForMode(mode), 0.0, 1.0) * 1000.0));
    int count = static_cast<int>(SendMessageW(g_hComboMarkerAlpha, CB_GETCOUNT, 0, 0));
    int bestIdx = -1;
    int bestDelta = 0;
    for (int i = 0; i < count; ++i) {
        int data = static_cast<int>(SendMessageW(g_hComboMarkerAlpha, CB_GETITEMDATA, i, 0));
        int delta = std::abs(data - want);
        if (bestIdx < 0 || delta < bestDelta) {
            bestIdx = i;
            bestDelta = delta;
        }
    }
    if (bestIdx >= 0) {
        SendMessageW(g_hComboMarkerAlpha, CB_SETCURSEL, bestIdx, 0);
    }
    int after = SelectedComboData(g_hComboMarkerAlpha);
    if (after != before) changed = true;
    return changed;
}

static bool SyncMagnifierShapeCombo(MagnifierShape shape) {
    if (!g_hComboMagnifierShape) return false;
    int before = SelectedComboData(g_hComboMagnifierShape);
    int want = static_cast<int>(shape);
    int count = static_cast<int>(SendMessageW(g_hComboMagnifierShape, CB_GETCOUNT, 0, 0));
    int matchIdx = -1;
    for (int i = 0; i < count; ++i) {
        int data = static_cast<int>(SendMessageW(g_hComboMagnifierShape, CB_GETITEMDATA, i, 0));
        if (data == want) {
            matchIdx = i;
            break;
        }
    }
    if (matchIdx < 0 && count > 0) matchIdx = 0;
    if (matchIdx >= 0) {
        SendMessageW(g_hComboMagnifierShape, CB_SETCURSEL, matchIdx, 0);
    }
    int after = SelectedComboData(g_hComboMagnifierShape);
    return after != before;
}

static bool SyncShapeKindCombo(ShapeKind kind) {
    if (!g_hComboShapeKind) return false;
    int before = SelectedComboData(g_hComboShapeKind);
    int want = static_cast<int>(kind);
    int count = static_cast<int>(SendMessageW(g_hComboShapeKind, CB_GETCOUNT, 0, 0));
    int matchIdx = -1;
    for (int i = 0; i < count; ++i) {
        int data = static_cast<int>(SendMessageW(g_hComboShapeKind, CB_GETITEMDATA, i, 0));
        if (data == want) {
            matchIdx = i;
            break;
        }
    }
    if (matchIdx < 0 && count > 0) matchIdx = 0;
    if (matchIdx >= 0) {
        SendMessageW(g_hComboShapeKind, CB_SETCURSEL, matchIdx, 0);
    }
    int after = SelectedComboData(g_hComboShapeKind);
    return after != before;
}

static std::wstring AnnotMethodLabel(ToolMode mode) {
    switch (mode) {
    case ToolMode::MarkerText: return localization::Text(L"main.ui.a197a17b5eec").c_str();
    case ToolMode::MarkerTextUnderline: return localization::Text(L"main.ui.2ebec217715f").c_str();
    case ToolMode::MarkerTextColor: return localization::Text(L"main.ui.1b5629273abc").c_str();
    case ToolMode::MarkerFree: return localization::Text(L"main.ui.1dbd7c3c1815").c_str();
    case ToolMode::MarkerLine: return localization::Text(L"main.ui.14b07299ccfa").c_str();
    case ToolMode::MarkerArrow: return localization::Text(L"main.ui.79be0fb1524e").c_str();
    case ToolMode::MarkerWave: return localization::Text(L"main.ui.db3af2005413").c_str();
    case ToolMode::Line: return localization::Text(L"main.ui.692c81aaf8cd").c_str();
    case ToolMode::Arrow: return localization::Text(L"main.ui.e12659168d5a").c_str();
    case ToolMode::Wave: return localization::Text(L"main.ui.a13294942cb8").c_str();
    case ToolMode::Freehand: return localization::Text(L"main.ui.1dbd7c3c1815").c_str();
    case ToolMode::Shape: return localization::Text(L"main.ui.92cdd57cf054").c_str();
    default: return localization::Text(L"main.ui.9830ee83e680").c_str();
    }
}

static std::wstring FreehandCorrectionModeLabel(const std::wstring& correction) {
    std::wstring mode = NormalizeFreehandCorrection(correction);
    if (mode == L"auto") return localization::Text(L"main.ui.9957a2dbbd88").c_str();
    if (mode == L"hold") return localization::Text(L"main.ui.278244fc5bc0").c_str();
    if (mode == L"smooth") return localization::Text(L"main.ui.f037f17e4024").c_str();
    return localization::Text(L"main.ui.freehand_correction_off");
}

static void AddAnnotMethodComboItem(HWND combo, const std::wstring& label, int data,
                                    int currentData, int& firstIdx, int& matchIdx) {
    int idx = static_cast<int>(SendMessageW(combo, CB_ADDSTRING, 0,
                                            reinterpret_cast<LPARAM>(label.c_str())));
    if (idx < 0) return;
    SendMessageW(combo, CB_SETITEMDATA, idx, static_cast<LPARAM>(data));
    if (firstIdx < 0) firstIdx = idx;
    if (data == currentData) matchIdx = idx;
}

static std::wstring ShapeDetailLabel(ShapeDetail detail) {
    switch (detail) {
    case ShapeDetail::Line: return localization::Text(L"main.ui.692c81aaf8cd").c_str();
    case ShapeDetail::Arrow: return localization::Text(L"main.ui.e12659168d5a").c_str();
    case ShapeDetail::Wave: return localization::Text(L"main.ui.a13294942cb8").c_str();
    case ShapeDetail::Rectangle: return localization::Text(L"main.ui.9117e6d6ff5f").c_str();
    case ShapeDetail::Ellipse: return localization::Text(L"main.ui.59239acb2316").c_str();
    case ShapeDetail::Triangle: return localization::Text(L"main.ui.b6ccd52bc893").c_str();
    case ShapeDetail::Diamond: return localization::Text(L"main.ui.55914cda2140").c_str();
    case ShapeDetail::Arc: return localization::Text(L"shape.arc.label");
    case ShapeDetail::Star: return localization::Text(L"shape.star.label");
    default: return localization::Text(L"main.ui.692c81aaf8cd").c_str();
    }
}

static bool SyncAnnotMethodCombo(ToolMode mode) {
    if (!g_hComboAnnotMethod) return false;
    AnnotToolFamily family = AnnotToolFamilyForMode(mode);
    if (family != AnnotToolFamily::Marker &&
        family != AnnotToolFamily::Pen &&
        family != AnnotToolFamily::Shape) return false;

    int before = SelectedComboData(g_hComboAnnotMethod);
    if (family == AnnotToolFamily::Shape) {
        const int currentData = static_cast<int>(g_shapeDetail);
        SendMessageW(g_hComboAnnotMethod, WM_SETREDRAW, FALSE, 0);
        SendMessageW(g_hComboAnnotMethod, CB_RESETCONTENT, 0, 0);
        int matchIdx = -1;
        int firstIdx = -1;
        for (ShapeDetail detail : OrderedShapeDetails()) {
            ToolMode target = ToolModeForShapeDetail(detail);
            if (AnnotToolModeUiStateFor(target) != AnnotToolUiState::Enabled) continue;
            AddAnnotMethodComboItem(g_hComboAnnotMethod, ShapeDetailLabel(detail),
                                    static_cast<int>(detail), currentData, firstIdx, matchIdx);
        }
        if (matchIdx < 0) matchIdx = firstIdx;
        if (matchIdx >= 0) SendMessageW(g_hComboAnnotMethod, CB_SETCURSEL, matchIdx, 0);
        SendMessageW(g_hComboAnnotMethod, CB_SETDROPPEDWIDTH, 180, 0);
        SendMessageW(g_hComboAnnotMethod, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(g_hComboAnnotMethod, nullptr, FALSE);
        return SelectedComboData(g_hComboAnnotMethod) != before;
    }

    int currentData = static_cast<int>(mode);
    SendMessageW(g_hComboAnnotMethod, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_hComboAnnotMethod, CB_RESETCONTENT, 0, 0);
    int matchIdx = -1;
    int firstIdx = -1;
    auto appendCandidate = [&](ToolMode candidate) {
        if (AnnotToolFamilyForMode(candidate) != family) return;
        if (AnnotToolModeUiStateFor(candidate) != AnnotToolUiState::Enabled) return;
        AddAnnotMethodComboItem(g_hComboAnnotMethod, AnnotMethodLabel(candidate),
                                static_cast<int>(candidate), currentData, firstIdx, matchIdx);
    };
    for (ToolMode candidate : AnnotToolModeUiOrder()) {
        appendCandidate(candidate);
    }
    if (matchIdx < 0) matchIdx = firstIdx;
    if (matchIdx >= 0) {
        SendMessageW(g_hComboAnnotMethod, CB_SETCURSEL, matchIdx, 0);
    }
    SendMessageW(g_hComboAnnotMethod, CB_SETDROPPEDWIDTH, 180, 0);
    SendMessageW(g_hComboAnnotMethod, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hComboAnnotMethod, nullptr, FALSE);

    int after = SelectedComboData(g_hComboAnnotMethod);
    return after != before;
}

static bool SyncFreehandCorrectionCombo() {
    if (!g_hComboFreehandCorrection) return false;
    int before = SelectedComboData(g_hComboFreehandCorrection);
    SendMessageW(g_hComboFreehandCorrection, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_hComboFreehandCorrection, CB_RESETCONTENT, 0, 0);

    int matchIdx = -1;
    std::wstring current = NormalizeFreehandCorrection(g_config.freehandCorrection);
    for (int i = 0; i < static_cast<int>(std::size(kFreehandCorrectionModes)); ++i) {
        int idx = static_cast<int>(SendMessageW(
            g_hComboFreehandCorrection, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(FreehandCorrectionModeLabel(kFreehandCorrectionModes[i]).c_str())));
        if (idx < 0) continue;
        SendMessageW(g_hComboFreehandCorrection, CB_SETITEMDATA, idx, static_cast<LPARAM>(i));
        if (kFreehandCorrectionModes[i] == current) matchIdx = idx;
    }

    if (matchIdx < 0) matchIdx = 0;
    SendMessageW(g_hComboFreehandCorrection, CB_SETCURSEL, matchIdx, 0);
    SendMessageW(g_hComboFreehandCorrection, CB_SETDROPPEDWIDTH, 160, 0);
    SendMessageW(g_hComboFreehandCorrection, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hComboFreehandCorrection, nullptr, FALSE);

    int after = SelectedComboData(g_hComboFreehandCorrection);
    return after != before;
}

static bool SyncMarkerTextStyleCombo() {
    if (!g_hComboMarkerTextStyle) return false;
    int before = SelectedComboData(g_hComboMarkerTextStyle);
    int want = g_markerTextUnderline ? 1 : 0;
    int count = static_cast<int>(SendMessageW(g_hComboMarkerTextStyle, CB_GETCOUNT, 0, 0));
    int matchIdx = -1;
    for (int i = 0; i < count; ++i) {
        int data = static_cast<int>(SendMessageW(g_hComboMarkerTextStyle, CB_GETITEMDATA, i, 0));
        if (data == want) {
            matchIdx = i;
            break;
        }
    }
    if (matchIdx < 0 && count > 0) matchIdx = 0;
    if (matchIdx >= 0) {
        SendMessageW(g_hComboMarkerTextStyle, CB_SETCURSEL, matchIdx, 0);
    }
    int after = SelectedComboData(g_hComboMarkerTextStyle);
    return after != before;
}


static bool SyncLineDashStyleCombo() {
    if (!g_hComboLineDashStyle) return false;
    const bool shape=g_toolMode==ToolMode::Shape && !ShapeKindIsOpen(g_shapeKind);
    const bool allowDash=true;
    const auto value=ShapeLineStyleFor(shape ? g_config.newShapeBoundary : ShapeBoundary::None,
        allowDash && g_lineDashStyle==L"dash");
    return ui::SyncLineStyleOption(g_hComboLineDashStyle,value,shape,allowDash);
}
static bool SyncShapeDrawModeCombo(ShapeDrawMode mode) {
    if (!g_hComboShapeDrawMode) return false;
    int before = SelectedComboData(g_hComboShapeDrawMode);
    const bool star=g_shapeKind==ShapeKind::Star;
    if (SendMessageW(g_hComboShapeDrawMode,CB_GETCOUNT,0,0)!=(star?3:2)) {
        SendMessageW(g_hComboShapeDrawMode,CB_RESETCONTENT,0,0);
        const std::pair<const wchar_t*,ShapeDrawMode> options[]={{L"ui.layout.9d960f334669",ShapeDrawMode::Fill},{L"ui.layout.645bb2dffd79",ShapeDrawMode::Outline},{L"shape.star.line",ShapeDrawMode::Line}};
        for(const auto& option:options) {
            if(option.second==ShapeDrawMode::Line && !star)continue;
            const auto i=SendMessageW(g_hComboShapeDrawMode,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(localization::Text(option.first).c_str()));
            if(i!=CB_ERR && i!=CB_ERRSPACE)SendMessageW(g_hComboShapeDrawMode,CB_SETITEMDATA,i,static_cast<LPARAM>(option.second));
        }
    }
    if(!star && mode==ShapeDrawMode::Line)g_shapeDrawMode=mode=ShapeDrawMode::Outline;
    int want = static_cast<int>(mode);
    int count = static_cast<int>(SendMessageW(g_hComboShapeDrawMode, CB_GETCOUNT, 0, 0));
    int matchIdx = -1;
    for (int i = 0; i < count; ++i) {
        int data = static_cast<int>(SendMessageW(g_hComboShapeDrawMode, CB_GETITEMDATA, i, 0));
        if (data == want) {
            matchIdx = i;
            break;
        }
    }
    if (matchIdx < 0 && count > 0) matchIdx = 0;
    if (matchIdx >= 0) {
        SendMessageW(g_hComboShapeDrawMode, CB_SETCURSEL, matchIdx, 0);
    }
    int after = SelectedComboData(g_hComboShapeDrawMode);
    return after != before;
}

static bool ImageViewAllowsPdfTool(ToolMode mode) {
    return mode == ToolMode::Select || mode == ToolMode::Pan || mode == ToolMode::Magnifier;
}

// Document/save safety is independent of the annotation bar's visibility policy.
static bool ToolModeAvailableForCurrentPdfView(ToolMode mode) {
    if (!FindAnnotToolDetailDescriptor(mode)) return false;
    if (g_pdf.kind == DocKind::Image && !ImageViewAllowsPdfTool(mode)) return false;
    if (IsSaveTransactionRunning()) return false;
    return true;
}

static bool ToolModeEnabledForCurrentPdfView(ToolMode mode) {
    return AnnotToolModeUiStateFor(mode) == AnnotToolUiState::Enabled &&
           ToolModeAvailableForCurrentPdfView(mode);
}

static AnnotToolUiState EffectiveToolUiStateForCurrentPdfView(ToolMode mode);

static AnnotToolUiState EffectiveToolFamilyUiStateForCurrentPdfView(AnnotToolFamily family) {
    bool anyEnabled = false;
    bool anyDisabled = false;
    for (ToolMode mode : AnnotToolModeUiOrder()) {
        if (AnnotToolFamilyForMode(mode) != family) continue;
        AnnotToolUiState s = EffectiveToolUiStateForCurrentPdfView(mode);
        if (s == AnnotToolUiState::Enabled) anyEnabled = true;
        else if (s == AnnotToolUiState::Disabled) anyDisabled = true;
    }
    if (anyEnabled) return AnnotToolUiState::Enabled;
    if (anyDisabled) return AnnotToolUiState::Disabled;
    return AnnotToolUiState::Hidden;
}

static bool FirstEnabledModeForFamily(AnnotToolFamily family, ToolMode& out) {
    for (ToolMode mode : AnnotToolModeUiOrder()) {
        if (AnnotToolFamilyForMode(mode) != family) continue;
        if (!ToolModeEnabledForCurrentPdfView(mode)) continue;
        out = mode;
        return true;
    }
    return false;
}

static AnnotToolUiState EffectiveToolUiStateForCurrentPdfView(ToolMode mode) {
    AnnotToolUiState state = AnnotToolModeUiStateFor(mode);
    if (state == AnnotToolUiState::Hidden) return state;
    if (g_pdf.kind == DocKind::Image && !ImageViewAllowsPdfTool(mode)) {
        return AnnotToolUiState::Disabled;
    }
    if (IsSaveTransactionRunning()) {
        return AnnotToolUiState::Disabled;
    }
    return state;
}

#include "ui/menus/main_toolbar_ui.cppinc"

// ---------------------------------------------------------------------
// Command handler
// ---------------------------------------------------------------------
static bool ShortcutChkIsChecked(HWND h) {
    return h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static bool IsRichEditControlWindow(HWND hWnd);
static std::wstring GetNoteEditTextForIndexing(HWND hEdit);

[[nodiscard]] static std::wstring GetNoteAssistRangeText(DWORD start, DWORD end) {
    if (!g_hNoteEdit || end <= start || end > static_cast<DWORD>(LONG_MAX)) return {};
    if (IsRichEditControlWindow(g_hNoteEdit)) {
        std::wstring text(static_cast<size_t>(end - start) + 1, L'\0');
        TEXTRANGEW range{{static_cast<LONG>(start), static_cast<LONG>(end)}, text.data()};
        const LRESULT copied = SendMessageW(g_hNoteEdit, EM_GETTEXTRANGE, 0,
                                            reinterpret_cast<LPARAM>(&range));
        if (copied <= 0) return {};
        text.resize(std::min(static_cast<size_t>(copied), text.size() - 1));
        return text;
    }
    const std::wstring text = GetNoteEditTextForIndexing(g_hNoteEdit);
    const size_t first = std::min<size_t>(start, text.size());
    const size_t last = std::min<size_t>(end, text.size());
    return text.substr(first, last - first);
}

[[nodiscard]] static std::wstring GetNoteSelectionText() {
    if (!g_hNoteEdit) return {};
    DWORD start = 0, end = 0;
    SendMessageW(g_hNoteEdit, EM_GETSEL,
                 reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    return GetNoteAssistRangeText(std::min(start, end), std::max(start, end));
}

[[nodiscard]] static std::wstring FrameNoteAssistBlock(std::wstring text, DWORD start, DWORD end) {
    const auto before = start > 0 ? GetNoteAssistRangeText(start - 1, start) : std::wstring{};
    const auto after = end < static_cast<DWORD>(LONG_MAX)
        ? GetNoteAssistRangeText(end, end + 1) : std::wstring{};
    return note::FrameInputAssistBlock(std::move(text),
        before.empty() ? 0 : before.back(), after.empty() ? 0 : after.front());
}

static std::wstring GetShortcutBodyInput() {
    if (!g_hShortcutTagEdit) return {};
    int len = GetWindowTextLengthW(g_hShortcutTagEdit);
    if (len <= 0) return {};
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    int copied = GetWindowTextW(g_hShortcutTagEdit, text.data(), len + 1);
    if (copied < 0) copied = 0;
    text.resize(static_cast<size_t>(copied));
    return text;
}

static void UpdateShortcutHeadingLevelLabel() {
    g_noteShortcutHeadingLevel = std::clamp(g_noteShortcutHeadingLevel, 1, 6);
    if (g_hShortcutHeadingLevelLabel) {
        std::wstring level = std::to_wstring(g_noteShortcutHeadingLevel);
        SetWindowTextW(g_hShortcutHeadingLevelLabel, level.c_str());
    }
}

static std::wstring ReadShortcutIntInput(HWND control) {
    if (!control) return {};
    wchar_t text[64]{};
    GetWindowTextW(control, text, static_cast<int>(std::size(text)));
    return text;
}

static std::wstring ReadShortcutMarginInput() {
    if (!g_hShortcutMarginEdit) return {};
    const int length = GetWindowTextLengthW(g_hShortcutMarginEdit);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(g_hShortcutMarginEdit, text.data(), length + 1);
    text.resize(static_cast<size_t>(std::max(0, copied)));
    return text;
}

static uint32_t ShortcutColorRgb(COLORREF color) {
    return (static_cast<uint32_t>(GetRValue(color)) << 16) |
           (static_cast<uint32_t>(GetGValue(color)) << 8) | GetBValue(color);
}

static note::InputAssistFormat CollectShortcutTagSpec(bool attachLink) {
    note::InputAssistFormattingInput input;
    if (ShortcutChkIsChecked(g_hChkShortcutHeading1)) {
        g_noteShortcutHeadingLevel = std::clamp(g_noteShortcutHeadingLevel, 1, 6);
        input.heading_level = g_noteShortcutHeadingLevel;
    }
    if (ShortcutChkIsChecked(g_hChkShortcutBack)) {
        input.background_rgb = ShortcutColorRgb(g_noteShortcutBackColor);
    }
    if (ShortcutChkIsChecked(g_hChkShortcutChar)) {
        input.text_rgb = ShortcutColorRgb(g_noteShortcutTextColor);
        input.text_color_key = g_config.noteShortcutTextTagKey;
    }
    input.bold = ShortcutChkIsChecked(g_hChkShortcutBold);
    input.italic = ShortcutChkIsChecked(g_hChkShortcutItalic);
    input.strike = ShortcutChkIsChecked(g_hChkShortcutStrike);
    input.underline = ShortcutChkIsChecked(g_hChkShortcutUnderline);
    if (attachLink && g_linkPending.active && !g_linkPending.id.empty()) {
        input.link_id = g_linkPending.id;
        input.decorated_link = ShortcutChkIsChecked(g_hChkShortcutLinkDecor);
    }
    input.indent = ReadShortcutIntInput(g_hShortcutIndentEdit);
    input.margin = ReadShortcutMarginInput();
    input.font_size = ReadShortcutIntInput(g_hShortcutFontSizeEdit);
    return note::BuildInputAssistFormat(std::move(input));
}

[[nodiscard]] static std::wstring BuildNoteShortcutSnippet() {
    if (!g_hNoteEdit) return {};
    const bool attachLink = (g_linkPending.active && !g_linkPending.id.empty());
    const auto format = CollectShortcutTagSpec(attachLink);
    if (format.has_formatting() && !NoteInputAssistSupportsMarkup()) {
        ShowSoftNotice(g_hMainWnd, localization::Text(L"note.input_assist.markdown_only"));
        return {};
    }
    std::wstring body = GetShortcutBodyInput();
    const bool typedBody = !body.empty();
    if (body.empty() && !attachLink) body = GetNoteSelectionText();
    if (body.empty()) {
        // No arbitrary placeholder or line break when there is nothing to insert.
        ShowSoftNotice(g_hMainWnd, localization::Text(L"note.input_assist.need_body"));
        return {};
    }
    std::wstring snippet = note::BuildInputAssistSnippet(body, format);
    if (format.heading_level > 0) {
        DWORD start = 0, end = 0;
        SendMessageW(g_hNoteEdit, EM_GETSEL,
            reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
        if (typedBody) start = end = std::max(start, end);
        snippet = FrameNoteAssistBlock(std::move(snippet), std::min(start, end), std::max(start, end));
    }
    return snippet;
}

static bool IsRichEditControlWindow(HWND hWnd) {
    if (!hWnd) return false;
    wchar_t cls[32]{};
    if (!GetClassNameW(hWnd, cls, static_cast<int>(sizeof(cls) / sizeof(cls[0])))) return false;
    // Accept both "RICHEDIT50W" (MSFTEDIT) and "RichEdit20W" (Riched20) regardless of casing.
    return _wcsnicmp(cls, L"RICHEDIT", 8) == 0;
}

static std::wstring GetNoteEditTextForIndexing(HWND hEdit) {
    if (!hEdit) return {};
    int len = GetWindowTextLengthW(hEdit);
    if (len < 0) len = 0;
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    if (len > 0) {
        int copied = GetWindowTextW(hEdit, text.data(), len + 1);
        if (copied < 0) copied = 0;
        text.resize(static_cast<size_t>(copied));
    } else {
        text.clear();
    }
    if (!IsRichEditControlWindow(hEdit)) return text;

    // RichEdit's internal indices count line breaks as a single '\r', while GetWindowTextW returns CRLF.
    // Normalize to an index-compatible representation by collapsing CRLF -> CR.
    std::wstring normalized;
    normalized.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t ch = text[i];
        normalized.push_back(ch);
        if (ch == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') {
            ++i; // skip '\n'
        }
    }
    return normalized;
}

static bool TryAttachPendingLinkToMarkupTagAtSelection(size_t* outAnchorPos,
                                                       bool* outInsideOpeningTagToken = nullptr) {
    if (!g_hNoteEdit) return false;
    if (!g_linkPending.active || g_linkPending.id.empty()) return false;
    ReleaseNoteChangeSuppressionForUserEdit();
    if (outInsideOpeningTagToken) *outInsideOpeningTagToken = false;
    if (outAnchorPos) *outAnchorPos = 0;

    DWORD selStart = 0, selEnd = 0;
    SendMessageW(g_hNoteEdit, EM_GETSEL,
                 reinterpret_cast<WPARAM>(&selStart),
                 reinterpret_cast<LPARAM>(&selEnd));
    size_t pos = static_cast<size_t>(std::min(selStart, selEnd));

    std::wstring text = GetNoteEditTextForIndexing(g_hNoteEdit);
    pos = std::min(pos, text.size());

    auto token = note::FindMarkupTagTokenAtPos(text, pos);
    if (!token || token->closing) return false;
    if (outInsideOpeningTagToken) *outInsideOpeningTagToken = true;

    std::wstring content = text.substr(token->open + 1, token->close - token->open - 1);
    if (note::IsMathOpeningTagTokenContent(content)) {
        // <math ...> does not apply style stack; attaching link here would be misleading.
        return false;
    }
    std::wstring updatedContent;
    if (!note::UpsertLinkAttributeInsideMarkupTag(content, g_linkPending.id, &updatedContent)) return false;

    const std::wstring replacement = L"<" + updatedContent + L">";
    SendMessageW(g_hNoteEdit, EM_SETSEL,
                 static_cast<WPARAM>(token->open),
                 static_cast<LPARAM>(token->close + 1));
    SendMessageW(g_hNoteEdit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(replacement.c_str()));

    size_t caretPos = token->open + replacement.size();
    SendMessageW(g_hNoteEdit, EM_SETSEL,
                 static_cast<WPARAM>(caretPos),
                 static_cast<LPARAM>(caretPos));
    if (outAnchorPos) *outAnchorPos = caretPos;
    if (HWND parent = GetParent(g_hNoteEdit)) {
        PostMessageW(parent, kMsgNoteOverlayUpdate, 0, static_cast<LPARAM>(CurrentEditRevision()));
    }
    return true;
}

static std::wstring BuildNoteClickLinkSnippet(bool needPrefixBreak, bool rawLikeInsert) {
    if (!g_linkPending.active || g_linkPending.id.empty()) return {};
    (void)rawLikeInsert;
    std::wstring body = GetShortcutBodyInput();
    if (body.empty()) body = localization::Text(L"note.input_assist.link_body");
    auto spec = CollectShortcutTagSpec(true);
    spec.heading_level = 0;
    std::wstring out;
    if (needPrefixBreak) out += L" ";
    out += note::BuildInputAssistSnippet(body, spec);
    return out;
}

[[nodiscard]] static bool HandleNoteAssistShortcutInLoop(HWND owner, const MSG& msg) {
    if (msg.message != WM_KEYDOWN || msg.wParam != VK_RETURN ||
        !g_hShortcutTagEdit || msg.hwnd != g_hShortcutTagEdit ||
        GetFocus() != g_hShortcutTagEdit || GetAncestor(msg.hwnd, GA_ROOT) != owner ||
        (GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
        (GetKeyState(VK_MENU) & 0x8000) != 0 ||
        (GetKeyState(VK_SHIFT) & 0x8000) != 0 ||
        s_shortcutBodyImeComposing || IsImeComposingOnWindow(g_hShortcutTagEdit)) return false;
    if (!IsSaveTransactionRunning()) {
        SendMessageW(owner, WM_COMMAND, MAKEWPARAM(ID_NOTE_SHORTCUT_INPUT, 0), 0);
    }
    return true;
}

static bool InsertSnippetIntoNoteAt(size_t pos, const std::wstring& snippet) {
    return InsertSnippetIntoCurrentNoteAt(pos, snippet);
}

static void OnShortcutColorPick(HWND owner, COLORREF& target, HWND preview) {
    COLORREF picked = target;
    if (PickColorDialog(owner, target, &picked)) {
        if (picked != target) {
            target = picked;
            // Note shortcut colors are independent from the annotation palette.
            PersistConfig();
        }
    } else {
        if (g_hPdfToolbar) {
            RedrawWindow(g_hPdfToolbar, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
    }
    if (preview) InvalidateRect(preview, nullptr, TRUE);
}

// --- Restored functions ---
void ApplySessionAutoOpenPreference(const SessionEntry& session,
                                           std::wstring& preferredPdf,
                                           std::wstring& preferredNote) {
    if (ParseSessionAutoOpenMode(g_config.sessionAutoOpenMode) != SessionAutoOpenMode::View) {
        return;
    }
    if (preferredPdf.empty()) {
        preferredPdf = PreferredPdfForSession(session.path);
    }
    if (preferredNote.empty()) {
        preferredNote = PreferredNoteForSession(session.path);
    }
}

std::filesystem::path LectureLastOpenFilePath() {
    auto settingsDir = LectureSettingsDir();
    if (settingsDir.empty()) return {};
    return settingsDir / workspace_layout::kRecentName / kLectureLastOpenFileName;
}

LectureSortMode ParseLectureSortMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"name") return LectureSortMode::Name;
    if (m == L"manual") return LectureSortMode::Manual;
    if (m == L"recent") return LectureSortMode::Recent;
    return LectureSortMode::Manual;
}

workspace_display::FileLabelKind workspace_display::FileLabelKindForPath(const std::wstring& filePath) {
    const bool hasTemporaryFiles = !s_searchTempPdfKeys.empty() || !s_searchTempNoteKeys.empty() ||
        !s_hierarchyTempPdfKeys.empty() || !s_hierarchyTempNoteKeys.empty() ||
        HasPinnedTemporaryFiles();
    const std::wstring pathKey = hasTemporaryFiles ? NormalizePathKeyForList(filePath) : L"";
    if (pathKey.empty()) return FileLabelKind::Regular;

    if (HasPinnedTemporaryFileKey(pathKey)) return FileLabelKind::Pinned;
    if (s_searchTempPdfKeys.find(pathKey) != s_searchTempPdfKeys.end() ||
        s_searchTempNoteKeys.find(pathKey) != s_searchTempNoteKeys.end()) return FileLabelKind::Search;
    if (s_hierarchyTempPdfKeys.find(pathKey) != s_hierarchyTempPdfKeys.end() ||
        s_hierarchyTempNoteKeys.find(pathKey) != s_hierarchyTempNoteKeys.end()) return FileLabelKind::Hierarchy;
    return FileLabelKind::Regular;
}

#include "app/command_dispatch.cppinc"

// ---------------------------------------------------------------------
// Menu bar
// ---------------------------------------------------------------------
static HWND MainWindowHandle() {
    if (g_hNoteEdit) return GetParent(g_hNoteEdit);
    if (g_hBottomNote) return GetParent(g_hBottomNote);
    if (g_hPdfView) return GetParent(g_hPdfView);
    return nullptr;
}

static void ApplyMainMenuBar(HWND hWnd, const MainMenuStateSnapshot& menuState) {
    if (!hWnd) return;
    const ULONGLONG startTick = preview_trace::TickNow();
    preview_trace::Append(
        L"ApplyMainMenuBar",
        L"begin owner=" + preview_trace::Window(hWnd) +
        L" ownerDrawUi=" + preview_trace::Bool(g_config.ownerDrawUi));
    HMENU oldMenu = GetMenu(hWnd);
    HMENU bar = BuildMenuBarForState(menuState);
    if (!bar) {
        preview_trace::Append(
            L"ApplyMainMenuBar",
            L"abort=build_failed elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return;
    }
    preview_trace::Append(
        L"ApplyMainMenuBar",
        L"after_build_menu elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    if (!AttachMainMenuBar(hWnd, bar)) {
        preview_trace::Append(
            L"ApplyMainMenuBar",
            L"abort=attach_failed elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return;
    }
    RefreshStatusDisplay(hWnd);
    preview_trace::Append(
        L"ApplyMainMenuBar",
        L"after_refresh_status elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    s_lastMainMenuStateSnapshot = menuState;
    preview_trace::Append(
        L"ApplyMainMenuBar",
        L"after_commit_state elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    DrawMenuBar(hWnd);
    preview_trace::Append(
        L"ApplyMainMenuBar",
        L"after_draw_menu elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    if (oldMenu && oldMenu != bar) {
        // Avoid temporarily removing the menu bar; that causes a non-client relayout flicker.
        DestroyMainMenuBar(oldMenu);
    }
    preview_trace::Append(
        L"ApplyMainMenuBar",
        L"end elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}

void RefreshMainMenuBar(HWND hWnd) {
    if (!hWnd) return;
    const ULONGLONG startTick = preview_trace::TickNow();
    preview_trace::Append(
        L"RefreshMainMenuBar",
        L"begin owner=" + preview_trace::Window(hWnd));
    const MainMenuStateSnapshot menuState = CaptureMainMenuStateSnapshot();
    ApplyMainMenuBar(hWnd, menuState);
    preview_trace::Append(
        L"RefreshMainMenuBar",
        L"end elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}

std::wstring BuildStatusDisplayText() {
    std::wstring lecture = g_currentLecturePath.empty()
        ? L"-"
        : LectureDisplayLabelForPath(g_currentLecturePath, g_lectures);
    std::wstring session = L"-";
    if (!g_currentSessionPath.empty()) {
        if (IsDirectFilesSessionPath(g_currentSessionPath, g_currentLecturePath)) {
            session = DirectFilesSessionLabel();
        } else {
            auto it = std::find_if(g_sessions.begin(), g_sessions.end(),
                                   [&](const SessionEntry& item) {
                                       return SessionKey(item) == SessionKeyFromPath(g_currentSessionPath);
                                   });
            if (it != g_sessions.end()) {
                session = SessionDisplayLabelForEntry(*it, g_sessions, g_currentLecturePath);
            } else {
                SessionEntry fallback;
                fallback.displayName = workspace_display::FilenameOrPath(std::filesystem::path(g_currentSessionPath));
                fallback.path = g_currentSessionPath;
                session = SessionDisplayLabelForEntry(fallback, g_sessions, g_currentLecturePath);
            }
        }
    }
    const std::wstring& logicalPdfPath = CurrentLogicalPdfPath();
    std::wstring pdf = FileDisplayLabelForPath(logicalPdfPath, g_pdfFiles);
    if (logicalPdfPath.empty()) pdf = L"-";
    std::wstring note = FileDisplayLabelForPath(g_currentNotePath, g_noteFiles);
    if (g_currentNotePath.empty()) note = L"-";

    std::wstring text;
    if (s_statusDisplayDensity == StatusDisplayDensity::Ellipsis) {
        text = localization::Text(L"main.ui.eb3a8d5b7e71").c_str();
    } else if (s_statusDisplayDensity == StatusDisplayDensity::Endpoints) {
        const std::wstring textId = g_config.studentMode
            ? L"main.status.current_items.endpoints.student"
            : L"main.status.current_items.endpoints.parent";
        text = localization::Format(textId, {
            {L"LECTURE", lecture}, {L"NOTE", note},
        });
    } else {
        const std::wstring textId = g_config.studentMode
            ? L"main.status.current_items.student"
            : L"main.status.current_items.parent";
        text = localization::Format(textId, {
            {L"LECTURE", lecture}, {L"SESSION", session}, {L"PDF", pdf}, {L"NOTE", note},
        });
        std::wstring officeProgress = BuildOfficeConversionProgressStatusText();
        if (!officeProgress.empty()) {
            text += L" | " + officeProgress;
        }
    }
    if (std::wstring saveState = BuildSaveStateStatusText(); !saveState.empty()) {
        text += L" | " + saveState;
    }
    if (document_source_protection::HasRecoveryFailure()) {
        text = localization::Text(L"workspace.source_recovery_failed_status") + L" | " + text;
    } else if (document_source_protection::HasPendingProtection()) {
        const bool missing = !document_source_protection::MissingStagedOriginals().empty();
        text = localization::Text(missing ? L"workspace.source_missing_status"
                                          : L"workspace.source_protection_pending_status") + L" | " + text;
    }
    return text;
}

static bool IsStatusDisplayOnSecondMenuRow(HWND hWnd, HMENU menu) {
    if (!hWnd || !menu) return false;
    RECT firstItem{};
    RECT statusItem{};
    bool foundFirstItem = false;
    bool foundStatusItem = false;
    const int count = GetMenuItemCount(menu);
    for (int index = 0; index < count; ++index) {
        RECT rect{};
        if (!GetMenuItemRect(hWnd, menu, static_cast<UINT>(index), &rect)) continue;
        if (GetMenuItemID(menu, index) == ID_STATUS_DISPLAY) {
            statusItem = rect;
            foundStatusItem = true;
        } else if (!foundFirstItem) {
            firstItem = rect;
            foundFirstItem = true;
        }
    }
    return foundFirstItem && foundStatusItem && statusItem.top > firstItem.top;
}

void RefreshMainWindowUiState(HWND hWnd) {
    HWND owner = g_hMainWnd ? g_hMainWnd : hWnd;
    if (!owner) return;
    // Observe successful opens even when UI refresh/painting is deferred.
    if (!g_currentLecturePath.empty() || !g_currentSessionPath.empty() ||
        g_pdf.kind != DocKind::None || !g_currentNotePath.empty()) {
        DismissPdfStartupGuide();
    }
    if (s_deferredMainWindowUiRefreshDepth > 0) {
        s_deferredMainWindowUiRefreshPending = true;
        s_deferredMainWindowUiRefreshOwner = owner;
        preview_trace::Append(
            L"RefreshMainWindowUiState",
            L"deferred owner=" + preview_trace::Window(owner) +
            L" depth=" + std::to_wstring(s_deferredMainWindowUiRefreshDepth));
        return;
    }
    ClearHierarchyTemporaryFileDisplaysIfSafe();
    const ULONGLONG startTick = preview_trace::TickNow();
    preview_trace::Append(
        L"RefreshMainWindowUiState",
        L"begin owner=" + preview_trace::Window(owner));
    UpdateWindowTitle(owner);
    preview_trace::Append(
        L"RefreshMainWindowUiState",
        L"after_update_title elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    const MainMenuStateSnapshot menuState = CaptureMainMenuStateSnapshot();
    const bool menuChanged =
        !s_lastMainMenuStateSnapshot.has_value() || !(*s_lastMainMenuStateSnapshot == menuState);
    if (menuChanged) {
        preview_trace::Append(
            L"RefreshMainWindowUiState",
            L"menu_changed elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        ApplyMainMenuBar(owner, menuState);
        preview_trace::Append(
            L"RefreshMainWindowUiState",
            L"end menu_refreshed elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return;
    }
    const StatusDisplayStateSnapshot statusState{BuildStatusDisplayText()};
    preview_trace::Append(
        L"RefreshMainWindowUiState",
        L"after_build_status elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    const bool statusChanged =
        !s_lastStatusDisplayStateSnapshot.has_value() || !(*s_lastStatusDisplayStateSnapshot == statusState);
    if (statusChanged) {
        RefreshStatusDisplay(owner);
        preview_trace::Append(
            L"RefreshMainWindowUiState",
            L"after_refresh_status elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    }
    preview_trace::Append(
        L"RefreshMainWindowUiState",
        L"end menuChanged=" + preview_trace::Bool(menuChanged) +
        L" statusChanged=" + preview_trace::Bool(statusChanged) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}

static void DrawShortcutPreview(LPDRAWITEMSTRUCT dis, COLORREF color) {
    if (!dis) return;
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dis->hDC, &dis->rcItem, brush);
    DeleteObject(brush);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
    HGDIOBJ oldPen = SelectObject(dis->hDC, pen);
    HGDIOBJ oldBrush = SelectObject(dis->hDC, GetStockObject(HOLLOW_BRUSH));
    Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top,
              dis->rcItem.right, dis->rcItem.bottom);
    SelectObject(dis->hDC, oldBrush);
    SelectObject(dis->hDC, oldPen);
    DeleteObject(pen);
}

// View-menu selection changes only the current runtime state.  The General
// settings control is the sole owner of the persisted default.
static void SetBottomPaneRuntimeMode(BottomPanePin pin, BottomNoteMode noteMode) {
    g_bottomPanePin = pin;
    g_bottomNoteMode = noteMode;
    UpdateBottomPaneMenuChecks();
    ApplyBottomPaneEdgeStyle();
    if (HWND owner = MainWindowHandle()) {
        LayoutChildren(owner);
    }
    RefreshBottomPaneView();
    if (g_hBottomNote) InvalidateRect(g_hBottomNote, nullptr, FALSE);
    if (g_hBottomRight) InvalidateRect(g_hBottomRight, nullptr, FALSE);
    if (g_hBottomMath) InvalidateRect(g_hBottomMath, nullptr, FALSE);
}

// ---------------------------------------------------------------------
HACCEL BuildAccelerators() {
    ACCEL acc[] = {
        { FCONTROL | FVIRTKEY, static_cast<WORD>('S'), static_cast<WORD>(ID_FILE_SAVE_ALL) },
        { FCONTROL | FVIRTKEY, static_cast<WORD>('F'), static_cast<WORD>(ID_SEARCH) }
    };
    return CreateAcceleratorTableW(acc, static_cast<int>(std::size(acc)));
}


static bool ShouldSuppressAnnotToolShortcutForFocus(const MSG& msg) {
    if (g_pdf.editingText) return true;
    if (IsNoteCmdlineActive() || IsNoteImeComposing()) return true;
    HWND focus = GetFocus();
    if (IsExplicitImeTargetWindow(focus) || IsExplicitImeTargetWindow(msg.hwnd)) return true;
    if (focus && g_hNoteEdit && (focus == g_hNoteEdit || IsChild(g_hNoteEdit, focus))) return true;
    return false;
}

static bool MainLoopShortcutMessageBelongsToOwner(HWND owner, const MSG& msg) {
    if (!owner || !msg.hwnd) return true;
    HWND root = GetAncestor(msg.hwnd, GA_ROOT);
    return !root || root == owner;
}



HWND MainDialogOwner(HWND owner) {
    return owner ? owner : g_hMainWnd;
}

static void ShowMainSoftNotice(HWND owner, const std::wstring& text, SoftNoticeKind kind) {
    ShowSoftNotice(MainDialogOwner(owner), text, kind);
}

void ShowMainMessageDialog(HWND owner, const std::wstring& title,
                           const std::wstring& message, SoftNoticeKind kind,
                           const std::vector<SilentDialogPath>& paths) {
    ShowSilentMessageDialog(MainDialogOwner(owner), title, message, kind, paths);
}

static HWND ResolveManagedAbnormalExitOwner(HWND owner) {
    if (owner && IsWindow(owner)) {
        if (HWND root = GetAncestor(owner, GA_ROOT)) return root;
        return owner;
    }
    return g_hMainWnd;
}

static void ClearManagedAbnormalExitRequest() {
    s_managedAbnormalExit.requested = false;
    s_managedAbnormalExit.triggerTitle.clear();
    s_managedAbnormalExit.triggerMessage.clear();
}

static std::wstring BuildManagedAbnormalExitReportText(bool noteHadDirty,
                                                       bool noteStageOk,
                                                       bool annotHadDirty,
                                                       bool annotStageOk) {
    const bool hasStagedDiffs = file_output::HasAnyStagedDiffs();
    const auto entries = file_output::ListStagedDiffEntries();
    return managed_abnormal_exit::BuildReport({
        IsEnglishUi(), {noteHadDirty, noteStageOk}, {annotHadDirty, annotStageOk},
        hasStagedDiffs, g_workspaceRoot, g_currentNotePath, CurrentLogicalPdfPath(),
        s_managedAbnormalExit.triggerTitle, s_managedAbnormalExit.triggerMessage, entries,
    });
}

bool CanRequestManagedAbnormalExitFromDialog(HWND owner, SoftNoticeKind kind) {
    if (kind == SoftNoticeKind::Info) return false;
    if (IsUiAutomationEnabled()) return false;
    if (s_exitInProgress || s_exitPending) return false;
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return false;
    return ResolveManagedAbnormalExitOwner(owner) == g_hMainWnd;
}

void RequestManagedAbnormalExitFromDialog(HWND owner, const std::wstring& title, const std::wstring& message) {
    if (!CanRequestManagedAbnormalExitFromDialog(owner, SoftNoticeKind::Error) &&
        !CanRequestManagedAbnormalExitFromDialog(owner, SoftNoticeKind::Warning)) {
        return;
    }
    s_managedAbnormalExit.requested = true;
    s_managedAbnormalExit.completed = false;
    s_managedAbnormalExit.reportPending = false;
    s_managedAbnormalExit.exitCode = kManagedAbnormalExitCode;
    s_managedAbnormalExit.triggerTitle = title;
    s_managedAbnormalExit.triggerMessage = message;
    s_managedAbnormalExit.reportText.clear();
    preview_trace::Append(
        L"ManagedAbnormalExit",
        L"requested title=" + title +
        L" message_len=" + std::to_wstring(message.size()));
    AppendCrashLogWide(L"ManagedAbnormalExitRequest",
                       title + L"\n" + message);
    if (g_hMainWnd && IsWindow(g_hMainWnd)) {
        PostMessageW(g_hMainWnd, WM_CLOSE, 0, 0);
    }
}

void ShowManagedAbnormalExitReportIfPending() {
    if (!s_managedAbnormalExit.reportPending) return;
    s_managedAbnormalExit.reportPending = false;
    if (s_managedAbnormalExit.reportText.empty()) return;
    SilentDialogOptions options;
    options.title = localization::Text(L"main.ui.4b7d8c987f44").c_str();
    options.message = s_managedAbnormalExit.reportText;
    options.kind = SoftNoticeKind::Error;
    options.buttons = SilentDialogButtons::Ok;
    options.defaultResult = SilentDialogResult::Ok;
    options.escapeResult = SilentDialogResult::Ok;
    options.preferredWidthPx = 760;
    (void)ShowSilentDialog(nullptr, options);
}

int OverrideExitCodeForManagedAbnormalExit(int defaultCode) {
    return s_managedAbnormalExit.completed ? s_managedAbnormalExit.exitCode : defaultCode;
}

void AppendMainOperationExceptionLog(const char* area, const char* detail) {
    AppendCrashLogLine(area ? area : "main", detail);
}

void ReportMainOperationException(HWND owner, const wchar_t* operation) {
    std::wstring msg = operation ? operation : L"この操作";
    msg += localization::Text(L"main.ui.e4b225206f54").c_str();
    if (IsUiAutomationEnabled()) {
        ShowMainSoftNotice(owner, msg, SoftNoticeKind::Error);
        return;
    }
    ShowMainMessageDialog(owner,
                          localization::Text(L"main.ui.15eea7df3a3d").c_str(),
                          msg,
                          SoftNoticeKind::Error);
}



static void RestorePreviousNoteAfterException(HWND owner, const std::wstring& previousNotePath) {
    try {
        if (!previousNotePath.empty()) {
            if (LoadNoteFile(owner, previousNotePath)) {
                SyncBottomPaneAfterNoteLoad(owner);
            }
        } else {
            ClearNoteEditorSilently(owner, L"");
            g_previewNote.clear();
            RefreshBottomPaneView();
        }
        UpdateWindowTitle(owner);
        RefreshMainMenuBar(owner);
        SyncLeftPaneSelection();
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("RestorePreviousNoteAfterException", ex.what());
        SyncLeftPaneSelection();
    } catch (...) {
        AppendMainOperationExceptionLog("RestorePreviousNoteAfterException", nullptr);
        SyncLeftPaneSelection();
    }
}

static void RestorePreviousPdfAfterException(HWND owner, const std::wstring& previousPdfPath) {
    try {
        if (!previousPdfPath.empty()) {
            OpenPdfWithAnnotations(owner, previousPdfPath);
        } else {
            ClearPdfState();
            if (g_hPdfView) InvalidateRect(g_hPdfView, nullptr, FALSE);
            SyncLeftPaneSelection();
        }
        UpdateWindowTitle(owner);
        RefreshMainMenuBar(owner);
        SyncLeftPaneSelection();
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("RestorePreviousPdfAfterException", ex.what());
        SyncLeftPaneSelection();
    } catch (...) {
        AppendMainOperationExceptionLog("RestorePreviousPdfAfterException", nullptr);
        SyncLeftPaneSelection();
    }
}

static void RestoreLectureSessionStateAfterException(HWND owner,
                                                     const std::wstring& previousLecturePath,
                                                     const std::wstring& previousSessionPath,
                                                     const std::wstring& previousPdfPath,
                                                     const std::wstring& previousNotePath) {
    try {
        if (previousLecturePath.empty()) {
            ClearPdfAndNoteSelection();
            ResetSessionAndFiles();
            g_currentLecturePath.clear();
            g_currentSessionPath.clear();
            UpdateWindowTitle(owner);
            RefreshMainMenuBar(owner);
            SyncLeftPaneSelection();
            return;
        }

        ReloadSessionsAndSelect(previousLecturePath, previousSessionPath, /*reopenFiles=*/false);
        if (!previousPdfPath.empty()) {
            OpenPdfWithAnnotations(owner, previousPdfPath);
        }
        if (!previousNotePath.empty()) {
            if (LoadNoteFile(owner, previousNotePath)) {
                SyncBottomPaneAfterNoteLoad(owner);
            }
        } else {
            ClearNoteEditorSilently(owner, L"");
            g_previewNote.clear();
            RefreshBottomPaneView();
        }
        UpdateWindowTitle(owner);
        RefreshMainMenuBar(owner);
        SyncLeftPaneSelection();
    } catch (const std::exception& ex) {
        AppendMainOperationExceptionLog("RestoreLectureSessionStateAfterException", ex.what());
        SyncLeftPaneSelection();
    } catch (...) {
        AppendMainOperationExceptionLog("RestoreLectureSessionStateAfterException", nullptr);
        SyncLeftPaneSelection();
    }
}

bool ConfirmMainYesNo(HWND owner, const std::wstring& title, const std::wstring& message,
                             SoftNoticeKind kind, SilentDialogResult defaultResult,
                             SilentDialogResult escapeResult) {
    SilentDialogOptions options;
    options.title = title;
    options.message = message;
    options.kind = kind;
    options.buttons = SilentDialogButtons::YesNo;
    options.defaultResult = defaultResult;
    options.escapeResult = escapeResult;
    return ShowSilentDialog(MainDialogOwner(owner), options) == SilentDialogResult::Yes;
}

static void ArchiveWorkspaceLogFiles(HWND owner) {
    SaveOperationGuard guard;
    const WorkspaceLogArchiveResult result = ArchiveWorkspaceLogs();
    if (result.inspectionFailed) {
        ShowMainMessageDialog(owner, DebugMenuLabel(), result.error, SoftNoticeKind::Warning);
        return;
    }
    if (result.empty) {
        ShowMainSoftNotice(owner,
                           localization::Text(L"main.ui.c24eceb143b4").c_str(),
                           SoftNoticeKind::Info);
        return;
    }
    if (!result.ok) {
        std::wstring message = localization::Text(L"main.ui.868fb5d67c29").c_str();
        if (!result.error.empty()) message += L"\n\n" + result.error;
        ShowMainMessageDialog(owner, DebugMenuLabel(), message, SoftNoticeKind::Error);
        return;
    }
    std::wstring msg = localization::Format(L"main.logs.archived", {
        { L"COUNT", std::to_wstring(result.archivedCount) }, { L"FILE", result.archiveFileName }
    });
    ShowMainSoftNotice(owner, msg, SoftNoticeKind::Info);
}

static void DeleteWorkspaceLogFiles(HWND owner) {
    const WorkspaceLogDeletePreview preview = PreviewWorkspaceLogDeletion();
    if (preview.inspectionFailed) {
        ShowMainMessageDialog(owner, DebugMenuLabel(), preview.error, SoftNoticeKind::Warning);
        return;
    }
    if (preview.empty) {
        ShowMainSoftNotice(owner,
                           localization::Text(L"main.ui.c24eceb143b4").c_str(),
                           SoftNoticeKind::Info);
        RefreshMainMenuBar(owner);
        return;
    }

    SilentDialogOptions dialog;
    dialog.title = DebugMenuLabel();
    dialog.kind = SoftNoticeKind::Warning;
    dialog.buttons = SilentDialogButtons::YesNo;
    dialog.defaultResult = SilentDialogResult::No;
    dialog.escapeResult = SilentDialogResult::No;
    dialog.yesLabel = localization::Text(L"main.ui.8deafb711f09").c_str();
    dialog.noLabel = localization::Text(L"main.ui.3672b0b92134").c_str();
    dialog.message = localization::Format(L"main.logs.delete_confirm", {
        { L"COUNT", std::to_wstring(preview.count) }, { L"PATH", preview.directory },
        { L"FILES", preview.displayList }
    });
    if (ShowSilentDialog(owner, dialog) != SilentDialogResult::Yes) {
        return;
    }

    SaveOperationGuard guard;
    WorkspaceLogDeleteResult result = DeleteWorkspaceLogs();
    if (result.inspectionFailed) {
        ShowMainMessageDialog(owner, DebugMenuLabel(), result.error, SoftNoticeKind::Warning);
        return;
    }

    RefreshMainMenuBar(owner);
    if (result.ok) {
        std::wstring msg = localization::Format(L"main.logs.deleted", {
            { L"COUNT", std::to_wstring(result.deletedCount) }
        });
        ShowMainSoftNotice(owner, msg, SoftNoticeKind::Info);
        return;
    }

    std::wstring msg = localization::Format(L"main.logs.deleted_partial", {
        { L"COUNT", std::to_wstring(result.deletedCount) }
    });
    for (const auto& line : result.failures) {
        msg += L"\n- " + line;
    }
    ShowMainMessageDialog(owner, DebugMenuLabel(), msg, SoftNoticeKind::Warning);
}

static bool AreAllDebugLogsEnabled(const AppDebugLogConfig& cfg) {
    return cfg.previewTrace && cfg.switchTiming && cfg.crash && cfg.startupWatchdog && cfg.officeConversion;
}

static void ToggleAllDebugLogs(HWND owner) {
    if (g_workspaceRoot.empty()) {
        ShowMainSoftNotice(owner,
                           localization::Text(L"main.ui.55c168692754").c_str(),
                           SoftNoticeKind::Warning);
        return;
    }

    const bool enable = !AreAllDebugLogsEnabled(g_config.debugLogs);
    WorkspaceConfig next = g_config;
    next.debugLogs.previewTrace = enable;
    next.debugLogs.switchTiming = enable;
    next.debugLogs.crash = enable;
    next.debugLogs.startupWatchdog = enable;
    next.debugLogs.officeConversion = enable;

    const std::filesystem::path configPath = std::filesystem::path(g_workspaceRoot) / L"workspace.json";
    if (!SaveWorkspaceConfigToFile(configPath, next)) {
        ShowMainMessageDialog(owner, DebugMenuLabel(),
                              localization::Text(L"main.ui.897babaee233").c_str(),
                              SoftNoticeKind::Warning);
        return;
    }

    g_config = next;
    RefreshMainMenuBar(owner);
    ShowMainSoftNotice(owner,
                       enable
                           ? (localization::Text(L"main.ui.57f107510879").c_str())
                           : (localization::Text(L"main.ui.9bb2d5b0119e").c_str()),
                       SoftNoticeKind::Info);
}

static std::wstring BuildSaveStateStatusText() {
    // Checkpoint state changes frequently while editing and is recoverable
    // internal state, not a status users need to monitor.  Ctrl+S remains a
    // quiet explicit save operation; errors still receive visual notices.
    return L"";
}

void RefreshStatusDisplay(HWND hWnd) {
    const ULONGLONG startTick = preview_trace::TickNow();
    HMENU menu = GetMenu(hWnd);
    if (!menu) menu = g_hMainMenu;
    if (!menu) {
        preview_trace::Append(
            L"RefreshStatusDisplay",
            L"skip=no_menu elapsed_ms=" + preview_trace::ElapsedMs(startTick));
        return;
    }
    std::wstring text = BuildStatusDisplayText();
    preview_trace::Append(
        L"RefreshStatusDisplay",
        L"after_build_text text_len=" + std::to_wstring(text.size()) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    if (g_config.ownerDrawUi) {
        // Keep the menu item owner-drawn; only update the text payload used by DrawThemedMenuItem.
        UpdateMenuItemText(menu, ID_STATUS_DISPLAY, text);
    } else {
        ModifyMenuW(menu, ID_STATUS_DISPLAY,
                    MF_BYCOMMAND | MF_STRING | MF_DISABLED | MFT_RIGHTJUSTIFY,
                    ID_STATUS_DISPLAY, text.c_str());
    }
    s_lastStatusDisplayStateSnapshot = StatusDisplayStateSnapshot{std::move(text)};
    preview_trace::Append(
        L"RefreshStatusDisplay",
        L"after_modify_menu elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    DrawMenuBar(hWnd);
    while (s_statusDisplayDensity != StatusDisplayDensity::Ellipsis &&
           IsStatusDisplayOnSecondMenuRow(hWnd, menu)) {
        s_statusDisplayDensity = s_statusDisplayDensity == StatusDisplayDensity::Full
            ? StatusDisplayDensity::Endpoints
            : StatusDisplayDensity::Ellipsis;
        text = BuildStatusDisplayText();
        if (g_config.ownerDrawUi) {
            UpdateMenuItemText(menu, ID_STATUS_DISPLAY, text);
        } else {
            ModifyMenuW(menu, ID_STATUS_DISPLAY,
                        MF_BYCOMMAND | MF_STRING | MF_DISABLED | MFT_RIGHTJUSTIFY,
                        ID_STATUS_DISPLAY, text.c_str());
        }
        s_lastStatusDisplayStateSnapshot = StatusDisplayStateSnapshot{std::move(text)};
        DrawMenuBar(hWnd);
        preview_trace::Append(
            L"RefreshStatusDisplay",
            L"reduced_status_after_menu_wrap density=" +
            std::to_wstring(static_cast<int>(s_statusDisplayDensity)));
    }
    preview_trace::Append(
        L"RefreshStatusDisplay",
        L"end elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}


static bool IsOpenItemInList(HWND list, int index) {
    return list && index >= 0 && index == ui::OpenListIndex(list);
}

static bool DrawLeftPaneListItem(const DRAWITEMSTRUCT* dis) {
    if (!dis) return false;
    if (dis->CtlType != ODT_LISTBOX || !dis->hwndItem) return false;
    HWND list = dis->hwndItem;
    if (list != g_hLectureList && list != g_hSessionList &&
        list != g_hPdfList && list != g_hNoteList && list != g_hAnnotList) {
        return false;
    }

    const int idx = static_cast<int>(dis->itemID);
    RECT rc = dis->rcItem;

    COLORREF baseBg = g_theme.panelBg;
    COLORREF baseText = g_theme.panelText;
    const bool isSelected = (dis->itemState & ODS_SELECTED) != 0;
    const bool isOpen = IsOpenItemInList(list, idx);
    const bool isOfficeSource =
        list == g_hPdfList && idx >= 0 && idx < static_cast<int>(g_pdfFiles.size()) &&
        IsOfficeFileListPath(g_pdfFiles[static_cast<size_t>(idx)].path);
    // RefreshAnnotPanel keeps list rows in g_annots order, including after undo
    // and reordering. Highlight all three drawing modes of the star shape.
    const bool isStar = list == g_hAnnotList && idx >= 0 &&
        static_cast<size_t>(idx) < g_annots.size() &&
        g_annots[static_cast<size_t>(idx)].type == Annotation::Type::Shape &&
        g_annots[static_cast<size_t>(idx)].shapeKind == ShapeKind::Star;

    COLORREF openBg = BlendColor(g_theme.selectionBg, g_theme.panelBg, 0.50);
    const COLORREF officeBg = BlendColor(g_theme.panelBg, g_theme.accent, 0.07);
    const COLORREF officeText = BlendColor(g_theme.panelText, g_theme.panelBg, 0.42);

    // Keep the explicit selection colors exact.  An open but unselected item
    // remains a subdued version of that same theme-defined selection color.
    COLORREF bg = baseBg;
    COLORREF text = baseText;
    if (isSelected) {
        bg = g_theme.selectionBg;
        text = g_theme.selectionText;
    } else if (isStar) {
        bg = BlendColor(baseBg, RGB(255, 210, 64), 0.22);
    } else if (isOpen) {
        bg = isOfficeSource ? BlendColor(openBg, officeBg, 0.35) : openBg;
    } else if (isOfficeSource) {
        bg = officeBg;
        text = officeText;
    }

    HBRUSH bgBrush = CreateSolidBrush(bg);
    FillRect(dis->hDC, &rc, bgBrush);
    DeleteObject(bgBrush);

    if (idx >= 0) {
        const auto label = ui::ListBoxText(list, idx);
        if (!label.empty()) {
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, text);
            RECT textRc = rc;
            textRc.left += 6;
            DrawTextW(dis->hDC, label.c_str(), static_cast<int>(label.size()), &textRc,
                      DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }

    if ((dis->itemState & ODS_FOCUS) != 0) {
        DrawFocusRect(dis->hDC, &rc);
    }
    return true;
}



// ---------------------------------------------------------------------
// Main window procedure
// ---------------------------------------------------------------------
#include "ui/core/main_window_proc.cppinc"



#include "app/bootstrap.cppinc"
bool HandleFixedAnnotToolNavigationShortcutInLoop(HWND owner, const MSG& msg) {
    if ((msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) ||
        (msg.lParam & 0x40000000) != 0) {
        return false;
    }
    if (!MainLoopShortcutMessageBelongsToOwner(owner, msg)) return false;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (!ctrl || !alt || shift) return false;
    const bool previous = msg.wParam == VK_LEFT || msg.wParam == VK_UP;
    const bool next = msg.wParam == VK_RIGHT || msg.wParam == VK_DOWN;
    if (!previous && !next) return false;
    if (ShouldSuppressAnnotToolShortcutForFocus(msg)) return false;

    if (msg.wParam == VK_LEFT || msg.wParam == VK_RIGHT) {
        const auto& families = AnnotToolFamilyUiOrder();
        if (families.empty()) return true;
        AnnotToolFamily currentFamily = AnnotToolFamilyForMode(g_toolMode);
        auto it = std::find(families.begin(), families.end(), currentFamily);
        size_t index = it == families.end() ? 0 : static_cast<size_t>(std::distance(families.begin(), it));
        index = previous
            ? (index + families.size() - 1) % families.size()
            : (index + 1) % families.size();
        SelectAnnotToolFamily(owner, families[index], false, false);
        return true;
    }

    AnnotToolFamily family = AnnotToolFamilyForMode(g_toolMode);
    if (family == AnnotToolFamily::Shape) {
        CycleShapeToolFamilyOption(owner, previous);
        return true;
    }
    std::vector<ToolMode> details = EnabledTopOptionModesForFamily(family);
    if (details.size() <= 1) return true;
    auto it = std::find(details.begin(), details.end(), g_toolMode);
    size_t index = it == details.end() ? 0 : static_cast<size_t>(std::distance(details.begin(), it));
    index = previous
        ? (index + details.size() - 1) % details.size()
        : (index + 1) % details.size();
    SelectAnnotToolMode(owner, details[index], false, false);
    return true;
}

bool HandleAnnotToolShortcutInLoop(HWND owner, const MSG& msg) {
    if ((msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) ||
        (msg.lParam & 0x40000000) != 0) {
        return false;
    }
    if (!MainLoopShortcutMessageBelongsToOwner(owner, msg)) return false;
    AnnotToolShortcutBinding binding;
    if (!ResolveAnnotToolShortcut(msg, &binding)) return false;
    if (ShouldSuppressAnnotToolShortcutForFocus(msg)) return false;
    if (binding.targetKind == AnnotToolShortcutTargetKind::Category) {
        SelectAnnotToolFamily(owner, binding.family, false, false);
    } else if (binding.targetKind == AnnotToolShortcutTargetKind::ShapeGroup) {
        (void)SelectLastShapeToolInGroup(owner, binding.mode);
    } else {
        SelectAnnotToolMode(owner, binding.mode, false, false, true);
    }
    return true;
}

bool HandleAnnotColorCycleShortcutInLoop(HWND owner, const MSG& msg) {
    if (msg.message != WM_KEYDOWN || (msg.lParam & 0x40000000) != 0) return false;
    if (!MainLoopShortcutMessageBelongsToOwner(owner, msg)) return false;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (!ctrl || alt || shift) return false;
    const bool next = (msg.wParam == VK_DOWN);
    const bool prev = (msg.wParam == VK_UP);
    if (!next && !prev) return false;
    if (ShouldSuppressAnnotToolShortcutForFocus(msg)) return false;
    return ApplyActivePaletteColorStep(g_hPdfView ? g_hPdfView : owner, next ? 1 : -1, true);
}

bool HandleMainPdfZoomShortcutInLoop(HWND owner, const MSG& msg) {
    if (msg.message != WM_KEYDOWN) return false;
    if ((GetKeyState(VK_CONTROL) & 0x8000) == 0) return false;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) return false;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) return false;
    if (!g_hPdfView || !IsWindow(g_hPdfView) || g_pdf.kind == DocKind::None) return false;
    if (g_pdf.editingText || IsNoteCmdlineActive() || IsNoteImeComposing()) return false;

    HWND targetRoot = msg.hwnd ? GetAncestor(msg.hwnd, GA_ROOT) : nullptr;
    if (owner && targetRoot && targetRoot != owner) return false;
    HWND focus = GetFocus();
    if (IsExplicitImeTargetWindow(focus) || IsExplicitImeTargetWindow(msg.hwnd)) return false;
    if (focus && g_hNoteEdit && (focus == g_hNoteEdit || IsChild(g_hNoteEdit, focus))) return false;

    const bool zoomIn = (msg.wParam == VK_OEM_PLUS) || (msg.wParam == VK_ADD);
    const bool zoomOut = (msg.wParam == VK_OEM_MINUS) || (msg.wParam == VK_SUBTRACT);
    if (!zoomIn && !zoomOut) return false;

    RECT rc{};
    GetClientRect(g_hPdfView, &rc);
    POINT focusPt{ (rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2 };
    const double factor = zoomIn ? 1.15 : (1.0 / 1.15);
    const double base = (std::isfinite(g_pdf.scale) && g_pdf.scale > 0.0) ? g_pdf.scale : 1.0;
    SetPdfScale(g_hPdfView, base * factor, focusPt);
    return true;
}

[[nodiscard]] bool HandleMainApplicationShortcutInLoop(HWND owner, const MSG& msg) {
    using namespace application_shortcuts;
    if ((msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) || !owner || !IsWindowEnabled(owner) ||
        !MainLoopShortcutMessageBelongsToOwner(owner, msg)) return false;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    // AltGr produces Ctrl+Alt as text input on several layouts.
    if (ctrl && alt && (GetKeyState(VK_RMENU) & 0x8000)) return false;
    if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) return false;
    const auto* binding = Resolve(static_cast<UINT>(msg.wParam), ctrl, alt, shift, Surface::Main);
    if (!binding) return false;
    AnnotToolShortcutBinding custom;
    // User assignments predate these defaults. Keep them authoritative rather
    // than silently stealing a chord or rewriting their settings file.
    if (ResolveAnnotToolShortcut(msg, &custom)) return false;
    const HWND focus = GetFocus();
    bool ime = IsNoteImeComposing() || g_pdf.imeComposing;
    if (!ime && focus) {
        if (const HIMC context = ImmGetContext(focus)) {
            const LONG bytes = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0);
            ime = bytes > 0 || bytes == IMM_ERROR_GENERAL;
            ImmReleaseContext(focus, context);
        }
    }
    const bool input = g_pdf.editingText || IsNoteCmdlineActive() || IsExplicitImeTargetWindow(focus) ||
        IsExplicitImeTargetWindow(msg.hwnd) || (focus && g_hNoteEdit && (focus == g_hNoteEdit || IsChild(g_hNoteEdit, focus)));
    if (!MayRun(*binding, input, ime, false)) return false;
    // Consume repeats only for an eligible application command. Native word
    // selection in text fields must keep receiving every repeated arrow key.
    if ((msg.lParam & 0x40000000) != 0) return true;
    if (binding->pdfOnly && g_pdf.kind != DocKind::Pdf) return true;
    int command = 0;
    switch (binding->action) {
    case Action::JumpPage: command = ID_VIEW_JUMP_PAGE; break;
    case Action::FitPage: command = ID_VIEW_FIT_PAGE; break;
    case Action::OpenFile: command = ID_FILE_IMPORT_FILE; break;
    case Action::CloseFile: command = ID_FILE_CLOSE_FOCUSED; break;
    case Action::CloseAll: command = ID_FILE_CLOSE; break;
    case Action::ToggleAnnotations: command = ID_TOOL_TOGGLE_ANNOTS; break;
    case Action::RotateLeft: command = ID_VIEW_ROTATE_PAGE_LEFT; break;
    case Action::RotateRight: command = ID_VIEW_ROTATE_PAGE_RIGHT; break;
    case Action::ResetRotation: command = ID_VIEW_ROTATE_PAGE_RESET; break;
    case Action::Memo: command = ID_WORKSPACE_MEMO; break;
    case Action::Export: command = ID_FILE_EXPORT_COMBINED; break;
    case Action::QuickPdf: command = ID_FILE_EXPORT_PDF_QUICK; break;
    case Action::QuickNote: command = ID_FILE_EXPORT_NOTE_TEXT_QUICK; break;
    default: return false;
    }
    const UINT state = GetMenuState(GetMenu(owner), command, MF_BYCOMMAND);
    if (state != static_cast<UINT>(-1) && (state & (MF_DISABLED | MF_GRAYED))) return true;
    // Reuse the menu's save/recovery guards and ordinary cancel/failure paths.
    SendMessageW(owner, WM_COMMAND, MAKEWPARAM(command, 0), 0);
    return true;
}

#if PDF_NOTE_ENABLE_UI_AUTOMATION
// Test-only doors for main_ui_automation.cpp (declared in
// features/automation/main_automation_access.h). Each forwards to the
// file-local helper of the same name, which keeps internal linkage.
namespace main_automation {
bool SetListboxSelAndNotify(HWND list, int newSel) { return ::SetListboxSelAndNotify(list, newSel); }
bool EnsureListboxSelection(HWND list) { return ::EnsureListboxSelection(list); }
int ListboxItemCount(HWND list) { return ::ListboxItemCount(list); }
std::wstring FirstOpenablePdfListPath() { return ::FirstOpenablePdfListPath(); }
bool RestoreStartupLastOpenSelection(HWND hWnd) { return ::RestoreStartupLastOpenSelection(hWnd); }
void SelectFirstSessionForInitialSample(HWND hWnd) { ::SelectFirstSessionForInitialSample(hWnd); }
bool CloseFileDisplayFromContext(HWND owner, bool isNote, const std::wstring& path) {
    return ::CloseFileDisplayFromContext(owner, isNote, path);
}
EmptyClroDeleteResult DeleteEmptyClroNoteFile(const std::filesystem::path& path, DWORD* outError) {
    return ::DeleteEmptyClroNoteFile(path, outError);
}
bool RemoveTempExternalLecturePath(const std::wstring& lecturePath) {
    return ::RemoveTempExternalLecturePath(lecturePath);
}
void OrganizeCurrentSessionFiles(HWND hWnd) { ::OrganizeCurrentSessionFiles(hWnd); }
bool OpenNoteIfDifferent(HWND hWnd, const std::wstring& path) { return ::OpenNoteIfDifferent(hWnd, path); }
bool InsertSnippetIntoNoteAt(size_t pos, const std::wstring& snippet) {
    return ::InsertSnippetIntoNoteAt(pos, snippet);
}
std::wstring GetShortcutBodyInput() { return ::GetShortcutBodyInput(); }
void FocusNoteEditAtNormalCaret() { ::FocusNoteEditAtNormalCaret(); }
bool HandleNoteAssistShortcutInLoop(HWND owner, const MSG& msg) {
    return ::HandleNoteAssistShortcutInLoop(owner, msg);
}
void DismissNoteInputAssistNotice(HWND owner) { ::DismissNoteInputAssistNotice(owner); }
bool SelectAnnotToolMode(HWND hWnd, ToolMode mode, bool cycleOption, bool reverse, bool direct) {
    return ::SelectAnnotToolMode(hWnd, mode, cycleOption, reverse, direct);
}
bool SelectLastShapeToolInGroup(HWND hWnd, ToolMode group) { return ::SelectLastShapeToolInGroup(hWnd, group); }
bool ToolModeEnabledForCurrentPdfView(ToolMode mode) { return ::ToolModeEnabledForCurrentPdfView(mode); }
bool EnsureToolbarPaletteButtons() { return ::EnsureToolbarPaletteButtons(); }
bool CommitActiveEditsForAppExit(HWND hWnd) { return ::CommitActiveEditsForAppExit(hWnd); }
} // namespace main_automation
#endif
