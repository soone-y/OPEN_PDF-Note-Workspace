#include "ui/listbox_presentation.h"
#include "file_output/file_output.h"
#include "core/workspace_layout.h"
#include "ui/core/save_scroll_pump.h"

#include "bridge/view_bridge.h"
#include "clrop/bridge.h"
#include "clrop/hash.h"
#include "core/annot_commands.h"
#include "core/annot_stage_replay.h"
#include "core/atomic_write.h"
#include "diagnostics/normal_operations.h"
#include "diagnostics/open_work_counters.h"
#include "core/localization.h"
#include "core/open_preferences.h"
#include "core/preview_trace.h"
#include "core/ui_notify.h"
#include "core/text_encoding.h"
#include "core/workspace_relocation.h"
#include "clrop/json.h"
#include "diagnostics/write_checks.h"
#include "note/note_identity.h"
#include "note/note_identity_store.h"
#include "note/note_persistence.h"
#include "note/note_workspace_service.h"
#include "workspace/workspace_actions.h"
#include "workspace/workspace_write_lock.h"
#include "recovery/stage_recovery.h"
#include "recovery/annotation_transfer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>


namespace {

constexpr UINT kAutoStageRetryDelayMs = 2000;
constexpr UINT kAutoStageDeferredWriteDelayMs = 700;
constexpr UINT kAutoStageBlockedPollDelayMs = 250;
constexpr DWORD kAnnotJournalReadRetryDelayMs = 40;
constexpr int kAnnotJournalReadMaxAttempts = 3;
constexpr UINT kNoteStageIdleBaseDelayMs = 20 * 1000;
constexpr UINT kNoteStageIdleMinDelayMs = 6 * 1000;
constexpr UINT kNoteStageIdleStepReduceMs = 2 * 1000;
constexpr int kNoteStageIdleCharsPerStep = 10;
// TODO(recovery-settings): make this retention policy configurable in the
// advanced recovery settings, together with retention days and total-size cap.
constexpr size_t kMaxBackupGenerationsPerFile = 3;

ULONGLONG g_autoStageDirtySinceTick = 0;
ULONGLONG g_autoStageLastEditTick = 0;
ULONGLONG g_autoStagePauseTick = 0;
ULONGLONG g_noteStageLastEditTick = 0;
int g_noteStagePersistedCharCount = 0;
bool g_noteStagePersistedCharCountKnown = false;
std::wstring g_lastNoteTextEncodingError;

struct PreparedNoteStageSnapshot {
  std::wstring targetPath;
  std::string bytes;
  note::SnapshotIdentity identity{};
  uint64_t revision = 0;
};

struct PreparedAnnotStageSnapshot {
  std::wstring targetPath;
  std::vector<Annotation> annotations;
  uint64_t revision = 0;
};

struct NoteJournalSegment {
  std::filesystem::path path;
  std::wstring stageHash;
  uint64_t revision = 0;
};

struct NoteEditJournalSegment {
  std::filesystem::path path;
  std::wstring stageHash;
  uint64_t revision = 0;
};

struct NoteStageState {
  uint64_t appliedJournalRevision = 0;
  uint64_t appliedEditJournalRevision = 0;
  uint64_t blankTailCount = 0;
  std::string textTailBytes;
};

struct NoteByteEdit {
  size_t start = 0;
  std::string deletedBytes;
  std::string insertedBytes;
};

struct ResolvedNoteStageData {
  std::string snapshotBytes;
  std::string committedBytes;
  std::string resolvedBytes;
  NoteStageState state;
};

std::optional<NoteByteEdit> ParseNoteByteEdit(std::string_view bytes,
                                              std::wstring *outErr = nullptr);
bool ApplyNoteByteEdit(std::string *bytes, const NoteByteEdit &edit,
                       std::wstring *outErr = nullptr);
std::wstring TargetHash(const std::wstring &targetPath);
bool EnsureDir(const std::filesystem::path &dir);
void RefreshDirtyUi(HWND owner);

std::optional<PreparedAnnotStageSnapshot> g_preparedAnnotStageSnapshot;
uint64_t g_preparedAutoStageRevision = 0;
HWND g_preparedAutoStageOwner = nullptr;
int g_batchSaveUiDepth = 0;
bool g_batchSaveUiPending = false;
HWND g_batchSaveUiOwner = nullptr;

bool IsAutoStageTimingBlocked() {
  return IsNoteTyping() || IsNoteImeComposing() || g_pdf.editingText ||
         g_pdf.imeComposing;
}

bool UsesAutoStageTimerMode() {
  return NormalizeAutoStageSaveSeconds(g_config.autoSaveSeconds) > 0;
}

bool HasPendingAutoStageWork() { return g_annotsDirty; }

int CurrentNoteEditorCharCount() {
  return CurrentNoteEditorCharacterCount();
}

std::optional<file_output::StagedNoteRestoreViewState>
CaptureCurrentNoteRestoreViewState(const std::wstring &notePath,
                                   uint64_t contentRevision) {
  const auto editorState =
      CaptureCurrentNoteEditorPersistenceState(notePath, contentRevision);
  if (!editorState.has_value()) return std::nullopt;
  file_output::StagedNoteRestoreViewState state{};
  state.contentRevision = editorState->contentRevision;
  state.selectionStart = editorState->selectionStart;
  state.selectionEnd = editorState->selectionEnd;
  state.scrollX = editorState->scrollX;
  state.scrollY = editorState->scrollY;
  state.firstVisibleLine = editorState->firstVisibleLine;
  return state;
}

void RecordPersistedNoteEditorLength() {
  if (g_currentNotePath.empty() ||
      !HasCurrentNoteEditorForPath(g_currentNotePath)) {
    g_noteStagePersistedCharCount = 0;
    g_noteStagePersistedCharCountKnown = false;
    return;
  }
  g_noteStagePersistedCharCount = CurrentNoteEditorCharCount();
  g_noteStagePersistedCharCountKnown = true;
}

void ResetNoteStageEditTracking() { g_noteStageLastEditTick = 0; }

UINT ComputeNoteStageDelayMs() {
  if (!g_noteDirty ||
      (g_currentNotePath.empty() && g_currentSessionPath.empty()))
    return 0;
  const ULONGLONG now = GetTickCount64();
  if (g_noteStageLastEditTick == 0)
    g_noteStageLastEditTick = now;
  if (IsNoteImeComposing())
    return kAutoStageBlockedPollDelayMs;
  if (IsNoteTyping())
    return std::min<UINT>(1000u, kAutoStageBlockedPollDelayMs * 2u);

  int growth = 0;
  if (g_noteStagePersistedCharCountKnown) {
    growth = std::max(0, CurrentNoteEditorCharCount() -
                             g_noteStagePersistedCharCount);
  }
  const int reduceSteps = std::max(0, growth / kNoteStageIdleCharsPerStep);
  const int reducedDelay =
      static_cast<int>(kNoteStageIdleBaseDelayMs) -
      reduceSteps * static_cast<int>(kNoteStageIdleStepReduceMs);
  const UINT delayMs = static_cast<UINT>(
      std::max(static_cast<int>(kNoteStageIdleMinDelayMs), reducedDelay));
  const ULONGLONG deadline =
      g_noteStageLastEditTick + static_cast<ULONGLONG>(delayMs);
  if (deadline <= now)
    return 1;
  const ULONGLONG remaining = deadline - now;
  return static_cast<UINT>(
      std::min<ULONGLONG>(remaining, static_cast<ULONGLONG>(UINT_MAX)));
}

void ResetAutoStageEditTracking() {
  g_autoStageDirtySinceTick = 0;
  g_autoStageLastEditTick = 0;
  g_autoStagePauseTick = 0;
}

void ClearPreparedAutoStageSnapshots() {
  g_preparedAnnotStageSnapshot.reset();
  g_preparedAutoStageRevision = 0;
  g_preparedAutoStageOwner = nullptr;
}

struct ScopedBatchSaveUiRefresh {
  explicit ScopedBatchSaveUiRefresh(HWND owner) {
    ++g_batchSaveUiDepth;
    if (owner)
      g_batchSaveUiOwner = owner;
  }
  ~ScopedBatchSaveUiRefresh() {
    if (g_batchSaveUiDepth <= 0)
      return;
    --g_batchSaveUiDepth;
    if (g_batchSaveUiDepth != 0 || !g_batchSaveUiPending)
      return;
    HWND owner = g_batchSaveUiOwner ? g_batchSaveUiOwner : g_hMainWnd;
    g_batchSaveUiPending = false;
    g_batchSaveUiOwner = nullptr;
    if (owner && !recovery::IsStageRecoveryProcess())
      RefreshMainWindowUiState(owner);
  }
};

void ResumeAutoStageEditTrackingIfPaused() {
  if (g_autoStagePauseTick == 0)
    return;
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG pausedMs =
      (now >= g_autoStagePauseTick) ? (now - g_autoStagePauseTick) : 0;
  if (pausedMs > 0) {
    if (g_autoStageDirtySinceTick != 0)
      g_autoStageDirtySinceTick += pausedMs;
    if (g_autoStageLastEditTick != 0)
      g_autoStageLastEditTick += pausedMs;
  }
  g_autoStagePauseTick = 0;
}

void NoteAutoStageEditActivity() {
  const ULONGLONG now = GetTickCount64();
  ResumeAutoStageEditTrackingIfPaused();
  if (g_autoStageDirtySinceTick == 0 || !HasPendingAutoStageWork()) {
    g_autoStageDirtySinceTick = now;
  }
  g_autoStageLastEditTick = now;
}

UINT ComputeAutoStageDelayMs() {
  if (!HasPendingAutoStageWork() || !UsesAutoStageTimerMode())
    return 0;

  if (IsAutoStageTimingBlocked()) {
    if (g_autoStagePauseTick == 0) {
      g_autoStagePauseTick = GetTickCount64();
    }
    return 250;
  }

  ResumeAutoStageEditTrackingIfPaused();

  const ULONGLONG now = GetTickCount64();
  if (g_autoStageDirtySinceTick == 0)
    g_autoStageDirtySinceTick = now;
  if (g_autoStageLastEditTick == 0)
    g_autoStageLastEditTick = now;

  const int autoSaveSeconds =
      NormalizeAutoStageSaveSeconds(g_config.autoSaveSeconds);
  const ULONGLONG deadline = g_autoStageLastEditTick +
                             static_cast<ULONGLONG>(autoSaveSeconds) * 1000ull;

  if (deadline <= now)
    return 1;
  const ULONGLONG remaining = deadline - now;
  return static_cast<UINT>(
      std::min<ULONGLONG>(remaining, static_cast<ULONGLONG>(UINT_MAX)));
}

HWND NoticeOwner(HWND owner) { return owner ? owner : g_hMainWnd; }

// WM_ENDSESSION is not a safe place for modal UI, retry timers, or integration
// into originals. Keep this flag scoped to the emergency stage-only path.
bool g_systemEndSessionStageSave = false;

class ScopedSystemEndSessionStageSave {
 public:
  ScopedSystemEndSessionStageSave() { g_systemEndSessionStageSave = true; }
  ~ScopedSystemEndSessionStageSave() { g_systemEndSessionStageSave = false; }
  ScopedSystemEndSessionStageSave(const ScopedSystemEndSessionStageSave &) = delete;
  ScopedSystemEndSessionStageSave &operator=(const ScopedSystemEndSessionStageSave &) = delete;
};

void ShowStageSoftNotice(HWND owner, const std::wstring &text,
                         SoftNoticeKind kind = SoftNoticeKind::Info) {
  if (g_systemEndSessionStageSave) return;
  ShowSoftNotice(NoticeOwner(owner), text, kind);
}

void ShowStageMessageDialog(HWND owner, const std::wstring &title,
                            const std::wstring &message,
                            SoftNoticeKind kind = SoftNoticeKind::Error) {
  if (g_systemEndSessionStageSave) return;
  ShowSilentMessageDialog(NoticeOwner(owner), title, message, kind);
}

void TraceSaveFailure(const wchar_t *area, const std::wstring &step,
                      const std::wstring &target = {},
                      const std::filesystem::path &stagePath = {},
                      const std::filesystem::path &destPath = {},
                      const std::wstring &err = {}) {
  std::wstring line = L"fail step=" + step;
  if (!target.empty())
    line += L" target=" + target;
  if (!stagePath.empty())
    line += L" stage=" + stagePath.wstring();
  if (!destPath.empty())
    line += L" dest=" + destPath.wstring();
  if (!err.empty())
    line += L" err=" + err;
  line += L" noteDirty=" + preview_trace::Bool(g_noteDirty);
  line += L" noteNeedsIntegrate=" + preview_trace::Bool(g_noteNeedsIntegrate);
  line += L" annotsDirty=" + preview_trace::Bool(g_annotsDirty);
  line +=
      L" annotsNeedsIntegrate=" + preview_trace::Bool(g_annotsNeedsIntegrate);
  preview_trace::Append(area, line);
}

void TraceAnnotStageTiming(const std::wstring &step, ULONGLONG stepStartTick,
                           ULONGLONG saveStartTick, const std::wstring &pdfPath,
                           size_t annotCount = static_cast<size_t>(-1)) {
  std::wstring line = L"step=" + step;
  line += L" elapsed_ms=" + preview_trace::ElapsedMs(stepStartTick);
  line += L" total_elapsed_ms=" + preview_trace::ElapsedMs(saveStartTick);
  if (!pdfPath.empty())
    line += L" pdfPath=" + pdfPath;
  if (annotCount != static_cast<size_t>(-1)) {
    line += L" annots=" +
            std::to_wstring(static_cast<unsigned long long>(annotCount));
  }
  line +=
      L" revision=" +
      std::to_wstring(static_cast<unsigned long long>(CurrentEditRevision()));
  preview_trace::Append(L"StageSaveAnnotTiming", line);
}

void RefreshSaveTransactionUi(HWND owner) {
  HWND statusOwner = owner ? owner : g_hMainWnd;
  if (!statusOwner)
    return;
  UpdateToolbarUI(statusOwner);
  RefreshStatusDisplay(statusOwner);
  RedrawWindow(statusOwner, nullptr, nullptr,
               RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME | RDW_NOCHILDREN);
  UpdateWindow(statusOwner);
  GdiFlush();
}

struct ScopedSaveTransactionEnd {
  explicit ScopedSaveTransactionEnd(HWND owner) : owner(owner) {}
  ~ScopedSaveTransactionEnd() {
    EndSaveTransaction();
    RefreshSaveTransactionUi(owner);
  }

  HWND owner = nullptr;
};

std::wstring NormalizePathKey(const std::filesystem::path &path) {
  if (path.empty())
    return {};
  std::error_code ec;
  std::filesystem::path canon = std::filesystem::weakly_canonical(path, ec);
  std::wstring out = ec ? path.wstring() : canon.wstring();
  std::replace(out.begin(), out.end(), L'/', L'\\');
  std::transform(out.begin(), out.end(), out.begin(), [](wchar_t ch) {
    return static_cast<wchar_t>(std::towlower(ch));
  });
  return out;
}

bool IsSamePath(const std::filesystem::path &lhs,
                const std::filesystem::path &rhs) {
  if (lhs.empty() || rhs.empty())
    return false;
  return NormalizePathKey(lhs) == NormalizePathKey(rhs);
}

bool IsPathUnderRoot(const std::filesystem::path &path,
                     const std::filesystem::path &root) {
  const std::wstring pathKey = NormalizePathKey(path);
  const std::wstring rootKey = NormalizePathKey(root);
  if (pathKey.empty() || rootKey.empty())
    return false;
  if (pathKey == rootKey)
    return true;
  if (pathKey.size() <= rootKey.size())
    return false;
  if (pathKey.compare(0, rootKey.size(), rootKey) != 0)
    return false;
  const wchar_t next = pathKey[rootKey.size()];
  return next == L'\\' || next == L'/';
}

bool IsUnsupportedPath(const std::filesystem::path &path) {
  const std::wstring w = path.wstring();
  return w.rfind(L"\\\\", 0) == 0;
}

std::wstring SanitizeNoteFileNamePart(std::wstring name) {
  for (wchar_t &ch : name) {
    switch (ch) {
    case L'\\':
    case L'/':
    case L':':
    case L'*':
    case L'?':
    case L'"':
    case L'<':
    case L'>':
    case L'|':
      ch = L'_';
      break;
    default:
      if (ch < 0x20)
        ch = L'_';
      break;
    }
  }
  while (!name.empty() && iswspace(name.front()))
    name.erase(name.begin());
  while (!name.empty() && (iswspace(name.back()) || name.back() == L'.'))
    name.pop_back();
  if (name.empty() || name == L"." || name == L"..")
    return L"note";
  return name;
}

bool NoteCandidateHasStageConflict(const std::filesystem::path &candidate) {
  const auto stageRoot =
      workspace_layout::Unsaved(std::filesystem::path(g_workspaceRoot));
  const auto stageDir =
      stageRoot.empty() ? std::filesystem::path{} : stageRoot / L"note";
  if (stageDir.empty())
    return false;
  const std::wstring prefix =
      L"note_" + TargetHash(candidate.wstring()) + L"_r";
  std::error_code ec;
  if (!std::filesystem::exists(stageDir, ec) || ec)
    return false;
  for (const auto &entry : std::filesystem::directory_iterator(stageDir, ec)) {
    if (ec)
      break;
    std::error_code stEc;
    if (!entry.is_regular_file(stEc) || stEc)
      continue;
    const std::wstring name = entry.path().filename().wstring();
    if (name.rfind(prefix, 0) == 0 &&
        name.find(L".stage") != std::wstring::npos) {
      return true;
    }
  }
  return false;
}

std::wstring DefaultDeferredNoteBaseName() {
  const std::wstring pdfPath = CurrentLogicalPdfPath();
  if (!pdfPath.empty() && !g_currentSessionPath.empty() &&
      IsPathUnderRoot(std::filesystem::path(pdfPath),
                      std::filesystem::path(g_currentSessionPath))) {
    std::wstring base = std::filesystem::path(pdfPath).stem().wstring();
    if (!base.empty())
      return SanitizeNoteFileNamePart(base);
  }

  std::wstring lectureName = L"Lecture";
  if (!g_currentLecturePath.empty()) {
    lectureName =
        std::filesystem::path(g_currentLecturePath).filename().wstring();
  }

  std::wstring sessionName = L"Session";
  if (!g_currentSessionPath.empty()) {
    sessionName =
        std::filesystem::path(g_currentSessionPath).filename().wstring();
  }

  return SanitizeNoteFileNamePart(lectureName + L"_" + sessionName +
                                  localization::Text(L"file_output.default_note_suffix"));
}

std::filesystem::path
ResolveDeferredCurrentNotePath(std::wstring *outErr = nullptr) {
  if (outErr)
    outErr->clear();
  if (!g_currentNotePath.empty())
    return std::filesystem::path(g_currentNotePath);
  if (g_currentSessionPath.empty()) {
    if (outErr) {
      *outErr = localization::Text(g_config.studentMode
          ? L"file_output.note.open_session_before_save.student"
          : L"file_output.note.open_session_before_save.parent");
    }
    return {};
  }

  const std::filesystem::path sessionRoot(g_currentSessionPath);
  const std::filesystem::path noteDir = CurrentNoteDirectory();
  if (!EnsureDir(noteDir)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_folder_create_failed");
    return {};
  }

  const std::wstring baseName = DefaultDeferredNoteBaseName();
  const std::wstring pdfPath = CurrentLogicalPdfPath();
  const bool usePdfName =
      !pdfPath.empty() &&
      IsPathUnderRoot(std::filesystem::path(pdfPath), sessionRoot);
  const std::wstring extension = open_preferences::NewNoteExtension(g_config.newNoteExtension);
  auto makeName = [&](int idx) {
    if (!usePdfName) {
      if (idx == 0)
        return baseName + extension;
      return baseName + L"(" + std::to_wstring(idx) + L")" + extension;
    }
    if (idx <= 1)
      return baseName + extension;
    return baseName + L"_Page" + std::to_wstring(idx) + extension;
  };

  std::error_code ec;
  const int startIdx = usePdfName ? 1 : 0;
  for (int i = startIdx; i < startIdx + 1000; ++i) {
    const std::filesystem::path candidate = noteDir / makeName(i);
    const bool exists = std::filesystem::exists(candidate, ec);
    if (ec) {
      ec.clear();
      continue;
    }
    if (!exists && !NoteCandidateHasStageConflict(candidate)) {
      // A discarded draft can leave a live kernel at this otherwise unused
      // filename. Preserve its text/history and choose another candidate.
      const auto known = note::FindRuntimeNoteIdentityPath(candidate.wstring());
      if (known && note::RuntimeNoteWorkspaceService().FindKernel(*known)) continue;
      if (!BindDeferredNoteEditorToPath(candidate.wstring(), outErr)) return {};
      SyncLeftPaneSelection();
      RefreshDirtyUi(g_hMainWnd);
      return candidate;
    }
  }
  if (outErr)
    *outErr = localization::Text(L"file_output.stage.note_filename_unavailable");
  return {};
}

bool EnsureCurrentNotePathForStageImpl(HWND owner) {
  std::wstring err;
  const auto path = ResolveDeferredCurrentNotePath(&err);
  if (!path.empty())
    return true;
  if (err.empty()) {
    err = localization::Text(L"file_output.stage.87a50c572985");
  }
  ShowStageSoftNotice(owner, err, SoftNoticeKind::Warning);
  return false;
}

void AddIntegratedCurrentNoteToListIfNeeded(HWND owner,
                                            const std::wstring &notePath) {
  if (notePath.empty() ||
      NormalizePathKey(notePath) != NormalizePathKey(g_currentNotePath)) {
    return;
  }
  const std::wstring noteKey = NormalizePathKey(notePath);
  for (const auto &entry : g_noteFiles) {
    if (NormalizePathKey(entry.path) == noteKey) {
      SyncLeftPaneSelection();
      return;
    }
  }

  g_noteFiles.push_back({notePath, false});
  std::sort(g_noteFiles.begin(), g_noteFiles.end(),
            [](const FileEntry &lhs, const FileEntry &rhs) {
              return std::filesystem::path(lhs.path).filename().wstring() <
                     std::filesystem::path(rhs.path).filename().wstring();
            });

  if (g_hNoteList) {
    SendMessageW(g_hNoteList, LB_RESETCONTENT, 0, 0);
    for (const auto &entry : g_noteFiles) {
      const std::wstring label =
          std::filesystem::path(entry.path).filename().wstring();
      SendMessageW(g_hNoteList, LB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(label.c_str()));
    }
    ui::UpdateListBoxHorizontalExtent(g_hNoteList);
  }
  SyncLeftPaneSelection();
  RefreshMainWindowUiState(owner ? owner : g_hMainWnd);
}

// Where a failed atomic replacement leaves the content it could not publish.
std::filesystem::path WorkspaceQuarantineRoot() {
  return workspace_layout::Failed(std::filesystem::path(g_workspaceRoot));
}

std::filesystem::path WorkspaceRecoveryRoot() {
  return workspace_layout::Recovery(std::filesystem::path(g_workspaceRoot));
}

std::filesystem::path StageRoot() {
  return workspace_layout::Unsaved(std::filesystem::path(g_workspaceRoot));
}

std::filesystem::path StageDir(file_output::StagedDiffKind kind) {
  auto root = StageRoot();
  if (root.empty())
    return {};
  return root /
         (kind == file_output::StagedDiffKind::Note ? L"note" : L"clrop");
}

std::filesystem::path BackupDir(file_output::StagedDiffKind kind) {
  auto root = workspace_layout::Backup(std::filesystem::path(g_workspaceRoot));
  if (root.empty())
    return {};
  return root /
         (kind == file_output::StagedDiffKind::Note ? L"note" : L"clrop");
}

std::filesystem::path AnnotJournalDir() {
  auto root = StageRoot();
  if (root.empty())
    return {};
  return root / L"clrop_journal";
}

std::filesystem::path NoteJournalDir() {
  auto root = StageRoot();
  if (root.empty())
    return {};
  return root / L"note_journal";
}

std::filesystem::path NoteStateDir() {
  auto root = StageRoot();
  if (root.empty())
    return {};
  return root / L"note_state";
}

bool EnsureDir(const std::filesystem::path &dir) {
  if (dir.empty())
    return false;
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec)
    return false;
  // A stage folder recreated after a deletion is protected again at once.
  PinWorkspaceManagementFolder(dir);
  return true;
}

// Stage files hold edits that exist nowhere else once their document is
// switched away, so each one is held open (no delete sharing) from the moment
// it is written. Failing to hold never fails the write; REC-05 remains the
// fallback for the open document.
void ProtectStageFile(const std::filesystem::path &path) {
  const auto root = StageRoot();
  if (root.empty() || path.empty())
    return;
  const auto relative = path.lexically_normal().lexically_relative(root);
  if (relative.empty() || *relative.begin() == L"..")
    return;
  DWORD error = ERROR_SUCCESS;
  (void)document_source_protection::AcquireStageFile(path, &error);
}

// The app's own deletion of a stage file releases the hold first.
bool RemoveStageFile(const std::filesystem::path &path, std::error_code &ec) {
  return document_source_protection::RemoveStageFile(path, ec);
}

std::optional<std::string> ReadFileBytes(const std::filesystem::path &path) {
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs)
    return std::nullopt;
  ifs.seekg(0, std::ios::end);
  std::streamsize size = ifs.tellg();
  if (size < 0)
    size = 0;
  ifs.seekg(0, std::ios::beg);
  std::string out(static_cast<size_t>(size), '\0');
  if (size > 0) {
    ifs.read(out.data(), size);
    if (!ifs)
      return std::nullopt;
  }
  return out;
}

std::wstring ReadCurrentNoteText() {
  return ReadCurrentNoteEditorText();
}

bool IsAnnotationSaveBlockedByIme() { return g_pdf.imeComposing; }

void ShowImeBlockedSaveNotice(HWND owner, bool noteTarget) {
  const std::wstring text =
      noteTarget
          ? (localization::Text(L"file_output.stage.68bfa971af08"))
          : localization::Text(L"file_output.annotation.ime_finish");
  ShowStageSoftNotice(owner, text, SoftNoticeKind::Warning);
}

bool EnsureFastLoadedAnnotationsStrongValidatedBeforeSave(
    HWND owner, const std::wstring &pdfPath, std::wstring *outErr = nullptr) {
  if (outErr)
    outErr->clear();
  if (!g_annotsRequireStrongValidation)
    return true;

  auto fail = [&](const std::wstring &reason) {
    std::wstring msg = localization::Text(L"file_output.annotation.strong_validation_blocked");
    if (!reason.empty())
      msg += L"\n" + reason;
    msg += localization::Text(L"file_output.annotation.strong_validation_guidance");
    if (outErr)
      *outErr = msg;
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.98d4f8e406e9"), msg);
    TraceSaveFailure(L"StageSave", L"annot_strong_validation_required", pdfPath,
                     {}, {}, msg);
    return false;
  };

  if (pdfPath.empty()) {
    return fail(localization::Text(L"file_output.stage.01d56c2c0a29"));
  }
  if (!g_annotsLoadedPdfIdValid) {
    return fail(localization::Text(L"file_output.stage.223d87827537"));
  }

  const clrop::PdfId currentId = clrop::ComputePdfId(pdfPath);
  if (currentId.sha256.empty()) {
    return fail(localization::Text(L"file_output.annotation.current_pdf_hash_failed"));
  }
  if (!clrop::PdfIdStrongMatches(g_annotsLoadedPdfId, currentId)) {
    return fail(
        localization::Text(L"file_output.stage.bec1c99445fa"));
  }

  g_annotsLoadedPdfId = currentId;
  g_annotsLoadedPdfIdValid = true;
  g_annotsRequireStrongValidation = false;
  return true;
}

std::string
CaptureCurrentNoteBytes(note::SnapshotIdentity *outIdentity = nullptr) {
  g_lastNoteTextEncodingError.clear();
  if (outIdentity)
    *outIdentity = {};
  std::string textCoreBytes;
  if (CaptureCurrentNoteTextCoreForStorage(g_currentNotePath, &textCoreBytes,
                                           outIdentity, &g_lastNoteTextEncodingError)) {
    return textCoreBytes;
  }
  // The normal path above also detects unrepresentable CP932 edits.  Do not
  // silently fall back to UTF-8 in that case: it would change the user's file
  // format without consent.
  if (!g_lastNoteTextEncodingError.empty()) return {};
  std::string bytes;
  text_encoding::ErrorCode encodingCode = text_encoding::ErrorCode::None;
  if (!text_encoding::EncodeText(ReadCurrentNoteText(), CurrentNoteStorageEncoding(),
                                 &bytes, &g_lastNoteTextEncodingError, &encodingCode)) {
    g_lastNoteTextEncodingError = localization::Text(text_encoding::ErrorTextId(encodingCode));
    return {};
  }
  if (outIdentity) {
    note::SnapshotIdentity current = CaptureCurrentNoteSnapshotIdentity();
    *outIdentity =
        note::BuildSnapshotIdentity(current.note_id, current.content_revision,
                                    current.persistence_revision, bytes);
  }
  return bytes;
}

std::optional<PreparedNoteStageSnapshot>
PrepareNoteStageSnapshotFromCurrentState() {
  PreparedNoteStageSnapshot snapshot;
  snapshot.targetPath = g_currentNotePath;
  snapshot.bytes = CaptureCurrentNoteBytes(&snapshot.identity);
  if (!g_lastNoteTextEncodingError.empty()) return std::nullopt;
  snapshot.revision = CurrentEditRevision();
  return snapshot;
}

std::optional<PreparedAnnotStageSnapshot>
PrepareAnnotStageSnapshotFromCurrentState(std::wstring *outErr = nullptr) {
  const std::wstring pdfPath = CurrentLogicalPdfPath();
  if (pdfPath.empty())
    return std::nullopt;
  PreparedAnnotStageSnapshot snapshot;
  snapshot.targetPath = pdfPath;
  if (!TryBuildCurrentAnnotationSaveSnapshot(&snapshot.annotations)) {
    if (outErr)
      *outErr =
          localization::Text(L"file_output.stage.51079ba38818");
    return std::nullopt;
  }
  snapshot.revision = CurrentEditRevision();
  return snapshot;
}

std::optional<PreparedAnnotStageSnapshot>
ReusePreparedAnnotStageSnapshotIfFresh() {
  if (!g_preparedAnnotStageSnapshot.has_value())
    return std::nullopt;
  const std::wstring pdfPath = CurrentLogicalPdfPath();
  if (pdfPath.empty() || g_preparedAnnotStageSnapshot->targetPath != pdfPath)
    return std::nullopt;
  if (g_preparedAnnotStageSnapshot->revision != CurrentEditRevision())
    return std::nullopt;
  return g_preparedAnnotStageSnapshot;
}

bool PrepareDeferredAutoStageSnapshots(HWND owner) {
  const uint64_t revision = CurrentEditRevision();
  if (g_preparedAutoStageRevision == revision &&
      ((g_annotsDirty && g_preparedAnnotStageSnapshot.has_value()) ||
       !g_annotsDirty)) {
    if (!g_preparedAutoStageOwner)
      g_preparedAutoStageOwner = NoticeOwner(owner);
    return g_preparedAnnotStageSnapshot.has_value() || g_annotsDirty;
  }

  g_preparedAnnotStageSnapshot.reset();
  if (g_annotsDirty) {
    std::vector<AnnotCommand> pendingCommands;
    const std::wstring pdfPath = CurrentLogicalPdfPath();
    const bool canAppendWithoutCheckpoint =
        !pdfPath.empty() && !g_pdf.editingText &&
        CollectPendingAnnotStageCommands(pdfPath, &pendingCommands) &&
        !pendingCommands.empty();
    if (!canAppendWithoutCheckpoint) {
      std::wstring err;
      auto preparedAnnot = PrepareAnnotStageSnapshotFromCurrentState(&err);
      if (!preparedAnnot.has_value()) {
        if (!err.empty())
          ShowStageSoftNotice(owner, err, SoftNoticeKind::Warning);
        return false;
      }
      g_preparedAnnotStageSnapshot = std::move(preparedAnnot);
    }
  }

  g_preparedAutoStageRevision = revision;
  g_preparedAutoStageOwner = NoticeOwner(owner);
  return g_annotsDirty || g_preparedAnnotStageSnapshot.has_value();
}

uint64_t HashPathKey64(const std::wstring &key) {
  constexpr uint64_t kOffset = 1469598103934665603ull;
  constexpr uint64_t kPrime = 1099511628211ull;
  uint64_t hash = kOffset;
  for (wchar_t ch : key) {
    uint16_t value = static_cast<uint16_t>(ch);
    hash ^= static_cast<uint8_t>(value & 0xFFu);
    hash *= kPrime;
    hash ^= static_cast<uint8_t>((value >> 8) & 0xFFu);
    hash *= kPrime;
  }
  return hash;
}

std::wstring Hex64(uint64_t value) {
  static constexpr wchar_t kHex[] = L"0123456789abcdef";
  std::wstring out(16, L'0');
  for (int i = 15; i >= 0; --i) {
    out[static_cast<size_t>(i)] = kHex[value & 0xFu];
    value >>= 4;
  }
  return out;
}

std::wstring TargetHash(const std::wstring &targetPath) {
  return Hex64(
      HashPathKey64(NormalizePathKey(std::filesystem::path(targetPath))));
}

std::optional<uint64_t> ParseUint64(const std::wstring &text);

std::wstring StagePathHash(const std::filesystem::path &stagePath) {
  return Hex64(HashPathKey64(NormalizePathKey(stagePath)));
}

std::wstring NoteJournalFilename(const std::filesystem::path &stagePath,
                                 uint64_t revision) {
  return L"notej_" + StagePathHash(stagePath) + L"_r" +
         std::to_wstring(revision) + L".bin";
}

std::wstring NoteEditJournalFilename(const std::filesystem::path &stagePath,
                                     uint64_t revision) {
  return L"notee_" + StagePathHash(stagePath) + L"_r" +
         std::to_wstring(revision) + L".bin";
}

std::filesystem::path
BuildNoteJournalPath(const std::filesystem::path &stagePath,
                     uint64_t revision) {
  return NoteJournalDir() / NoteJournalFilename(stagePath, revision);
}

std::filesystem::path
BuildNoteEditJournalPath(const std::filesystem::path &stagePath,
                         uint64_t revision) {
  return NoteJournalDir() / NoteEditJournalFilename(stagePath, revision);
}

std::filesystem::path NoteStatePath(const std::filesystem::path &stagePath) {
  return NoteStateDir() / (L"notes_" + StagePathHash(stagePath) + L".state");
}

std::optional<NoteJournalSegment>
ParseNoteJournalSegmentPath(const std::filesystem::path &path) {
  const std::wstring name = path.filename().wstring();
  if (name.size() < 20 || name.rfind(L"notej_", 0) != 0)
    return std::nullopt;
  if (name.size() < 5 || name.substr(name.size() - 4) != L".bin")
    return std::nullopt;
  const size_t revPos = name.find(L"_r", 6);
  if (revPos == std::wstring::npos)
    return std::nullopt;
  const std::wstring hash = name.substr(6, revPos - 6);
  const std::wstring revText =
      name.substr(revPos + 2, name.size() - (revPos + 2) - 4);
  auto revision = ParseUint64(revText);
  if (!revision.has_value())
    return std::nullopt;
  NoteJournalSegment seg;
  seg.path = path;
  seg.stageHash = hash;
  seg.revision = *revision;
  return seg;
}

std::optional<NoteEditJournalSegment>
ParseNoteEditJournalSegmentPath(const std::filesystem::path &path) {
  const std::wstring name = path.filename().wstring();
  if (name.size() < 20 || name.rfind(L"notee_", 0) != 0)
    return std::nullopt;
  if (name.size() < 5 || name.substr(name.size() - 4) != L".bin")
    return std::nullopt;
  const size_t revPos = name.find(L"_r", 6);
  if (revPos == std::wstring::npos)
    return std::nullopt;
  const std::wstring hash = name.substr(6, revPos - 6);
  const std::wstring revText =
      name.substr(revPos + 2, name.size() - (revPos + 2) - 4);
  auto revision = ParseUint64(revText);
  if (!revision.has_value())
    return std::nullopt;
  NoteEditJournalSegment seg;
  seg.path = path;
  seg.stageHash = hash;
  seg.revision = *revision;
  return seg;
}

std::vector<NoteJournalSegment>
ListNoteJournalSegmentsForStage(const std::filesystem::path &stagePath) {
  std::vector<NoteJournalSegment> out;
  const auto dir = NoteJournalDir();
  const std::wstring stageHash = StagePathHash(stagePath);
  std::error_code ec;
  if (dir.empty() || !std::filesystem::exists(dir, ec) || ec)
    return out;
  for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec)
      break;
    if (!entry.is_regular_file(ec) || ec)
      continue;
    auto parsed = ParseNoteJournalSegmentPath(entry.path());
    if (!parsed.has_value())
      continue;
    if (parsed->stageHash != stageHash)
      continue;
    out.push_back(std::move(*parsed));
  }
  std::sort(out.begin(), out.end(),
            [](const NoteJournalSegment &lhs, const NoteJournalSegment &rhs) {
              if (lhs.revision != rhs.revision)
                return lhs.revision < rhs.revision;
              return lhs.path.wstring() < rhs.path.wstring();
            });
  return out;
}

std::vector<NoteEditJournalSegment>
ListNoteEditJournalSegmentsForStage(const std::filesystem::path &stagePath) {
  std::vector<NoteEditJournalSegment> out;
  const auto dir = NoteJournalDir();
  const std::wstring stageHash = StagePathHash(stagePath);
  std::error_code ec;
  if (dir.empty() || !std::filesystem::exists(dir, ec) || ec)
    return out;
  for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec)
      break;
    if (!entry.is_regular_file(ec) || ec)
      continue;
    auto parsed = ParseNoteEditJournalSegmentPath(entry.path());
    if (!parsed.has_value())
      continue;
    if (parsed->stageHash != stageHash)
      continue;
    out.push_back(std::move(*parsed));
  }
  std::sort(
      out.begin(), out.end(),
      [](const NoteEditJournalSegment &lhs, const NoteEditJournalSegment &rhs) {
        if (lhs.revision != rhs.revision)
          return lhs.revision < rhs.revision;
        return lhs.path.wstring() < rhs.path.wstring();
      });
  return out;
}

void DiscardNoteJournalSegmentsForStage(
    const std::filesystem::path &stagePath) {
  for (const auto &seg : ListNoteJournalSegmentsForStage(stagePath)) {
    std::error_code ec;
    RemoveStageFile(seg.path, ec);
  }
  for (const auto &seg : ListNoteEditJournalSegmentsForStage(stagePath)) {
    std::error_code ec;
    RemoveStageFile(seg.path, ec);
  }
}

void DiscardNoteStageArtifactsForStage(const std::filesystem::path &stagePath) {
  if (stagePath.empty())
    return;
  DiscardNoteJournalSegmentsForStage(stagePath);
  std::error_code ec;
  RemoveStageFile(NoteStatePath(stagePath), ec);
}

uint64_t
NextNoteJournalRevisionForStage(const std::filesystem::path &stagePath) {
  uint64_t best = 0;
  for (const auto &seg : ListNoteJournalSegmentsForStage(stagePath)) {
    best = std::max(best, seg.revision);
  }
  return best + 1;
}

uint64_t
NextNoteEditJournalRevisionForStage(const std::filesystem::path &stagePath) {
  uint64_t best = 0;
  for (const auto &seg : ListNoteEditJournalSegmentsForStage(stagePath)) {
    best = std::max(best, seg.revision);
  }
  return best + 1;
}

std::string BuildBlankTailBytes(uint64_t blankTailCount) {
  std::string out;
  if (blankTailCount == 0)
    return out;
  out.reserve(
      static_cast<size_t>(std::min<uint64_t>(blankTailCount, SIZE_MAX / 2)) *
      2u);
  for (uint64_t i = 0; i < blankTailCount; ++i) {
    out += "\r\n";
  }
  return out;
}

bool LoadNoteStageState(const std::filesystem::path &stagePath,
                        NoteStageState *outState,
                        std::wstring *outErr = nullptr) {
  if (outState)
    *outState = {};
  const auto statePath = NoteStatePath(stagePath);
  std::error_code ec;
  if (statePath.empty() || !std::filesystem::exists(statePath, ec) || ec) {
    return true;
  }
  auto bytes = ReadFileBytes(statePath);
  if (!bytes.has_value()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_state_read_failed");
    return false;
  }
  static const std::string kMarker = "\n--DATA--\n";
  const size_t markerPos = bytes->find(kMarker);
  if (markerPos == std::string::npos) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_state_format_invalid");
    return false;
  }

  NoteStageState state;
  std::istringstream iss(bytes->substr(0, markerPos + 1));
  std::string line;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    if (key == "applied_rev") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (!parsed.has_value()) {
        if (outErr)
          *outErr = localization::Text(L"file_output.stage.note_state_applied_revision_invalid");
        return false;
      }
      state.appliedJournalRevision = *parsed;
    } else if (key == "applied_edit_rev") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (!parsed.has_value()) {
        if (outErr)
          *outErr = localization::Text(L"file_output.stage.note_state_applied_edit_revision_invalid");
        return false;
      }
      state.appliedEditJournalRevision = *parsed;
    } else if (key == "blank_tail") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (!parsed.has_value()) {
        if (outErr)
          *outErr = localization::Text(L"file_output.stage.note_state_blank_tail_invalid");
        return false;
      }
      state.blankTailCount = *parsed;
    }
  }
  state.textTailBytes = bytes->substr(markerPos + kMarker.size());
  if (outState)
    *outState = std::move(state);
  return true;
}

bool SaveNoteStageState(const std::filesystem::path &stagePath,
                        const NoteStageState &state,
                        std::wstring *outErr = nullptr) {
  const auto statePath = NoteStatePath(stagePath);
  if (statePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_state_path_invalid");
    return false;
  }
  const bool stateEmpty = state.appliedJournalRevision == 0 &&
                          state.appliedEditJournalRevision == 0 &&
                          state.blankTailCount == 0 &&
                          state.textTailBytes.empty();
  if (stateEmpty) {
    std::error_code ec;
    RemoveStageFile(statePath, ec);
    return true;
  }
  if (!EnsureDir(statePath.parent_path())) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_state_folder_create_failed");
    return false;
  }
  std::string bytes;
  bytes += "applied_rev=" + std::to_string(state.appliedJournalRevision) + "\n";
  bytes +=
      "applied_edit_rev=" + std::to_string(state.appliedEditJournalRevision) +
      "\n";
  bytes += "blank_tail=" + std::to_string(state.blankTailCount) + "\n";
  bytes += "--DATA--\n";
  bytes += state.textTailBytes;
  std::wstring err;
  if (!write_checks::ObservedWriteBytes(std::filesystem::path{}, statePath, bytes.data(), bytes.size(),
                                      statePath.parent_path(),
                                      WorkspaceQuarantineRoot(), &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  ProtectStageFile(statePath);
  return true;
}

bool WriteNoteJournalSegment(const std::filesystem::path &stagePath,
                             uint64_t revision, std::string_view bytes,
                             std::wstring *outErr = nullptr) {
  if (stagePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_journal_stage_path_invalid");
    return false;
  }
  if (bytes.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_journal_empty");
    return false;
  }
  const auto dir = NoteJournalDir();
  if (!EnsureDir(dir)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_journal_folder_create_failed");
    return false;
  }
  const auto path = BuildNoteJournalPath(stagePath, revision);
  std::wstring err;
  if (!write_checks::ObservedWriteBytes(std::filesystem::path{}, path, bytes.data(), bytes.size(),
                                      path.parent_path(), WorkspaceQuarantineRoot(),
                                      &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  ProtectStageFile(path);
  return true;
}

uint64_t CountTrailingBlankTailPairs(std::string_view bytes) {
  uint64_t count = 0;
  size_t pos = bytes.size();
  while (pos >= 2 && bytes[pos - 2] == '\r' && bytes[pos - 1] == '\n') {
    ++count;
    pos -= 2;
  }
  return count;
}

void DecomposeNoteRemainder(std::string_view remainder,
                            std::string *outJournalAdd,
                            std::string *outTextTail,
                            uint64_t *outBlankTailCount) {
  if (outJournalAdd)
    outJournalAdd->clear();
  if (outTextTail)
    outTextTail->clear();
  if (outBlankTailCount)
    *outBlankTailCount = 0;

  const uint64_t blankTailCount = CountTrailingBlankTailPairs(remainder);
  if (outBlankTailCount)
    *outBlankTailCount = blankTailCount;
  const size_t blankBytes = static_cast<size_t>(std::min<uint64_t>(
                                blankTailCount, remainder.size() / 2u)) *
                            2u;
  const std::string_view noBlank =
      (blankBytes <= remainder.size())
          ? remainder.substr(0, remainder.size() - blankBytes)
          : std::string_view{};

  if (blankTailCount > 0) {
    if (outJournalAdd)
      outJournalAdd->assign(noBlank.begin(), noBlank.end());
    return;
  }

  const size_t crlfPos = noBlank.rfind("\r\n");
  if (crlfPos == std::string_view::npos) {
    if (outTextTail)
      outTextTail->assign(noBlank.begin(), noBlank.end());
    return;
  }
  if (outJournalAdd)
    outJournalAdd->assign(noBlank.begin(),
                          noBlank.begin() + static_cast<ptrdiff_t>(crlfPos));
  if (outTextTail)
    outTextTail->assign(noBlank.begin() + static_cast<ptrdiff_t>(crlfPos),
                        noBlank.end());
}

std::wstring StageExtension(file_output::StagedDiffKind kind) {
  return kind == file_output::StagedDiffKind::Note ? L".stage"
                                                   : L".clrop.stage";
}

std::filesystem::path StageMetaPath(const std::filesystem::path &stagePath) {
  return std::filesystem::path(stagePath.wstring() + L".meta.txt");
}

// Backup and stage metadata are always "<own file>.meta.txt".
static std::filesystem::path OwnFileOfMeta(const std::filesystem::path &metaPath) {
  const std::wstring suffix = L".meta.txt";
  const std::wstring raw = metaPath.wstring();
  if (raw.size() <= suffix.size() ||
      raw.compare(raw.size() - suffix.size(), suffix.size(), suffix) != 0)
    return {};
  return std::filesystem::path(raw.substr(0, raw.size() - suffix.size()));
}

// Legacy metadata holds absolute paths only. When the path it records for
// its own file names that same file at another workspace location, the
// workspace folder was renamed or moved after the record was written.
static std::optional<workspace_relocation::Relocation>
LegacyRecordRelocation(const std::filesystem::path &recordedOwnFile,
                       const std::filesystem::path &actualOwnFile) {
  if (recordedOwnFile.empty() || actualOwnFile.empty())
    return std::nullopt;
  auto relocation =
      workspace_relocation::DetectFromSelfPath(recordedOwnFile, actualOwnFile);
  if (!relocation || !relocation->moved)
    return std::nullopt;
  return relocation;
}

// Record path form (workspace_relocation.h). External folders are written as
// plain absolute paths here; renaming the workspace folder does not move them.
static std::string RecordPathUtf8(const std::filesystem::path &path) {
  return WideToUTF8(workspace_relocation::ToRecordPath(
      path, std::filesystem::path(g_workspaceRoot)));
}

struct StageMeta {
  file_output::StagedDiffKind kind = file_output::StagedDiffKind::Note;
  std::filesystem::path stagePath;
  std::filesystem::path metaPath;
  std::filesystem::path destPath;
  std::wstring targetPath;
  std::optional<bool> destinationExistedAtStage;
  std::optional<uint64_t> destinationFingerprintAtStage;
  std::optional<uint64_t> revision;
  AnnotNumericPrecision annotationNumericPrecision = AnnotNumericPrecision::Legacy12;
  std::optional<uint64_t> noteId;
  std::optional<uint64_t> contentRevision;
  std::optional<uint64_t> basePersistenceRevision;
  std::optional<uint64_t> persistenceRevision;
  std::optional<file_output::StagedNoteRestoreViewState> noteRestoreView;
};

void RetainStagedSource(const StageMeta &meta) {
  // A note checkpoint for a note that did not exist yet has no original to
  // protect; integration creates it. Every other checkpoint (PDF annotations
  // and existing notes) keeps its original protected after the view closes.
  if (meta.kind == file_output::StagedDiffKind::Note &&
      meta.destinationExistedAtStage == false)
    return;
  DWORD error = ERROR_SUCCESS;
  // Checkpoint persistence and physical source protection have separate results.
  // A failed/missing source stays registered for read-only reacquisition, and
  // the existing protection notification reports pending state to the UI.
  (void)document_source_protection::RetainStage(meta.stagePath, meta.targetPath,
                                               &error);
}

bool CaptureStageDestinationObservation(const std::filesystem::path &path,
                                        bool *outExisted,
                                        uint64_t *outFingerprint,
                                        std::wstring *outErr = nullptr) {
  if (outExisted)
    *outExisted = false;
  if (outFingerprint)
    *outFingerprint = 0;
  if (outErr)
    outErr->clear();
  if (path.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_invalid");
    return false;
  }

  const std::wstring openPath = ToExtendedWin32PathIfAbsoluteLocal(path);
  const DWORD attributes = GetFileAttributesW(openPath.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
      return true;
    }
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_inspect_failed");
    return false;
  }
  if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
      (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_not_regular_file");
    return false;
  }

  auto bytes = ReadFileBytes(path);
  if (!bytes.has_value()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_read_failed");
    return false;
  }
  if (outExisted)
    *outExisted = true;
  if (outFingerprint)
    *outFingerprint = note::FingerprintSnapshotBytes(*bytes);
  return true;
}

bool DestinationStillMatchesStageObservation(const StageMeta &meta,
                                             std::wstring *outErr = nullptr) {
  if (!meta.destinationExistedAtStage.has_value() ||
      !meta.destinationFingerprintAtStage.has_value()) {
    if (outErr) {
      *outErr = localization::Text(L"file_output.stage.destination_observation_missing");
    }
    return false;
  }

  bool existsNow = false;
  uint64_t fingerprintNow = 0;
  if (!CaptureStageDestinationObservation(meta.destPath, &existsNow,
                                          &fingerprintNow, outErr)) {
    return false;
  }
  if (existsNow != *meta.destinationExistedAtStage ||
      fingerprintNow != *meta.destinationFingerprintAtStage) {
    if (outErr) {
      *outErr = localization::Text(L"file_output.stage.destination_changed_after_stage");
    }
    return false;
  }
  return true;
}

file_output::StagedNoteRestoreViewState &
EnsureNoteRestoreView(StageMeta &meta) {
  if (!meta.noteRestoreView.has_value())
    meta.noteRestoreView.emplace();
  return *meta.noteRestoreView;
}

std::wstring StageKindName(file_output::StagedDiffKind kind) {
  return kind == file_output::StagedDiffKind::Note ? L"note" : L"clrop";
}

std::optional<uint64_t> ParseUint64(const std::wstring &text) {
  if (text.empty())
    return std::nullopt;
  uint64_t value = 0;
  for (wchar_t ch : text) {
    if (ch < L'0' || ch > L'9')
      return std::nullopt;
    uint64_t digit = static_cast<uint64_t>(ch - L'0');
    if (value > (UINT64_MAX - digit) / 10u)
      return std::nullopt;
    value = value * 10u + digit;
  }
  return value;
}

struct AnnotJournalSegment {
  std::filesystem::path path;
  std::wstring targetHash;
  uint64_t baseRevision = 0;
  uint64_t revision = 0;
};

std::wstring AnnotJournalFilename(const std::wstring &targetPath,
                                  uint64_t baseRevision, uint64_t revision) {
  return L"clropj_" + TargetHash(targetPath) + L"_b" +
         std::to_wstring(baseRevision) + L"_r" + std::to_wstring(revision) +
         L".json";
}

std::filesystem::path BuildAnnotJournalPath(const std::wstring &targetPath,
                                            uint64_t baseRevision,
                                            uint64_t revision) {
  return AnnotJournalDir() /
         AnnotJournalFilename(targetPath, baseRevision, revision);
}

std::optional<AnnotJournalSegment>
ParseAnnotJournalSegmentPath(const std::filesystem::path &path) {
  const std::wstring name = path.filename().wstring();
  if (name.size() < 32 || name.rfind(L"clropj_", 0) != 0)
    return std::nullopt;
  if (name.size() < 6 || name.substr(name.size() - 5) != L".json")
    return std::nullopt;
  const size_t basePos = name.find(L"_b", 7);
  const size_t revPos =
      name.find(L"_r", basePos == std::wstring::npos ? basePos : basePos + 2);
  if (basePos == std::wstring::npos || revPos == std::wstring::npos)
    return std::nullopt;
  const std::wstring hash = name.substr(7, basePos - 7);
  const std::wstring baseText =
      name.substr(basePos + 2, revPos - (basePos + 2));
  const std::wstring revText =
      name.substr(revPos + 2, name.size() - (revPos + 2) - 5);
  auto baseRevision = ParseUint64(baseText);
  auto revision = ParseUint64(revText);
  if (!baseRevision.has_value() || !revision.has_value())
    return std::nullopt;
  AnnotJournalSegment seg;
  seg.path = path;
  seg.targetHash = hash;
  seg.baseRevision = *baseRevision;
  seg.revision = *revision;
  return seg;
}

std::filesystem::path DestinationPathFor(file_output::StagedDiffKind kind,
                                         const std::wstring &targetPath) {
  if (kind == file_output::StagedDiffKind::Note) {
    return std::filesystem::path(targetPath);
  }
  return std::filesystem::path(clrop_bridge::ClropPathForPdf(targetPath));
}

std::filesystem::path BuildStagePath(file_output::StagedDiffKind kind,
                                     const std::wstring &targetPath,
                                     uint64_t revision) {
  const auto dir = StageDir(kind);
  const std::wstring base = StageKindName(kind) + L"_" +
                            TargetHash(targetPath) + L"_r" +
                            std::to_wstring(revision);
  const std::wstring ext = StageExtension(kind);
  std::filesystem::path candidate = dir / (base + ext);
  std::error_code ec;
  for (int suffix = 1; std::filesystem::exists(candidate, ec) && !ec;
       ++suffix) {
    candidate = dir / (base + L"_" + std::to_wstring(suffix) + ext);
    ec.clear();
  }
  return candidate;
}

bool WriteStageMetaFile(const StageMeta &meta, std::wstring *outErr = nullptr) {
  if (meta.metaPath.empty() || meta.stagePath.empty() ||
      meta.targetPath.empty() ||
      (meta.kind == file_output::StagedDiffKind::Clrop &&
       meta.annotationNumericPrecision != AnnotNumericPrecision::Legacy12 &&
       meta.annotationNumericPrecision != AnnotNumericPrecision::RoundTrip17)) {
    if (outErr)
      *outErr = L"Invalid stage meta path.";
    return false;
  }
  std::ostringstream oss;
  oss << "kind=" << WideToUTF8(StageKindName(meta.kind)) << "\n";
  // `target`/`dest`/`stage` stay absolute for older versions; the record-form
  // keys keep the stage usable after the workspace folder is renamed or moved.
  oss << "target=" << WideToUTF8(meta.targetPath) << "\n";
  oss << "dest=" << WideToUTF8(meta.destPath.wstring()) << "\n";
  oss << "target_record=" << RecordPathUtf8(std::filesystem::path(meta.targetPath)) << "\n";
  if (!meta.destPath.empty())
    oss << "dest_record=" << RecordPathUtf8(meta.destPath) << "\n";
  if (meta.destinationExistedAtStage.has_value() &&
      meta.destinationFingerprintAtStage.has_value()) {
    oss << "dest_existed=" << (*meta.destinationExistedAtStage ? 1 : 0) << "\n";
    oss << "dest_fingerprint=" << *meta.destinationFingerprintAtStage << "\n";
  }
  if (meta.revision.has_value()) {
    oss << "rev=" << *meta.revision << "\n";
  }
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    oss << "annotation_numeric_precision=" << static_cast<int>(meta.annotationNumericPrecision) << "\n";
  }
  if (meta.noteId.has_value()) {
    oss << "note_id=" << *meta.noteId << "\n";
  }
  if (meta.contentRevision.has_value()) {
    oss << "content_rev=" << *meta.contentRevision << "\n";
  }
  if (meta.basePersistenceRevision.has_value()) {
    oss << "base_persist_rev=" << *meta.basePersistenceRevision << "\n";
  }
  if (meta.persistenceRevision.has_value()) {
    oss << "persist_rev=" << *meta.persistenceRevision << "\n";
  }
  if (meta.noteRestoreView.has_value()) {
    const auto &restore = *meta.noteRestoreView;
    oss << "restore_content_rev=" << restore.contentRevision << "\n";
    oss << "restore_sel_start=" << restore.selectionStart << "\n";
    oss << "restore_sel_end=" << restore.selectionEnd << "\n";
    oss << "restore_scroll_x=" << restore.scrollX << "\n";
    oss << "restore_scroll_y=" << restore.scrollY << "\n";
    oss << "restore_first_visible_line=" << restore.firstVisibleLine << "\n";
  }
  oss << "stage=" << WideToUTF8(meta.stagePath.wstring()) << "\n";
  std::wstring err;
  const auto preferredTmp = meta.metaPath.parent_path();
  const auto quarantine = WorkspaceQuarantineRoot();
  if (!write_checks::ObservedWriteUtf8(std::filesystem::path{}, meta.metaPath, oss.str(), preferredTmp,
                                     quarantine, &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  ProtectStageFile(meta.stagePath);
  ProtectStageFile(meta.metaPath);
  RetainStagedSource(meta);
  return true;
}

bool UpdateStageMetaContentIdentity(const StageMeta &source,
                                    const note::SnapshotIdentity &identity,
                                    std::string_view bytes,
                                    std::wstring *outErr = nullptr) {
  if (!identity.valid() || identity.content_revision == 0) {
    return true;
  }
  if (identity.content_fingerprint != note::FingerprintSnapshotBytes(bytes)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_text_identity_mismatch");
    return false;
  }
  StageMeta updated = source;
  const auto currentRecord =
      note::FindRuntimeNotePersistenceRecord(identity.note_id);
  if (source.noteId.has_value() && *source.noteId != identity.note_id.value) {
    const auto sourceRecord =
        note::FindRuntimeNotePersistenceRecord(note::NoteId{*source.noteId});
    if (source.basePersistenceRevision.has_value() ||
        source.persistenceRevision.has_value() || sourceRecord.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_identity_target_mismatch");
      return false;
    }
  }
  if (currentRecord.has_value()) {
    updated.noteId = identity.note_id.value;
  } else {
    updated.noteId.reset();
    updated.basePersistenceRevision.reset();
    updated.persistenceRevision.reset();
  }
  updated.contentRevision = identity.content_revision;
  if (auto restore = CaptureCurrentNoteRestoreViewState(
          source.targetPath, identity.content_revision)) {
    updated.noteRestoreView = *restore;
  }
  if (source.contentRevision == updated.contentRevision &&
      source.noteId == updated.noteId &&
      source.basePersistenceRevision == updated.basePersistenceRevision &&
      source.persistenceRevision == updated.persistenceRevision &&
      source.noteRestoreView.has_value() ==
          updated.noteRestoreView.has_value() &&
      (!source.noteRestoreView.has_value() ||
       (source.noteRestoreView->contentRevision ==
            updated.noteRestoreView->contentRevision &&
        source.noteRestoreView->selectionStart ==
            updated.noteRestoreView->selectionStart &&
        source.noteRestoreView->selectionEnd ==
            updated.noteRestoreView->selectionEnd &&
        source.noteRestoreView->scrollX == updated.noteRestoreView->scrollX &&
        source.noteRestoreView->scrollY == updated.noteRestoreView->scrollY &&
        source.noteRestoreView->firstVisibleLine ==
            updated.noteRestoreView->firstVisibleLine))) {
    return true;
  }
  return WriteStageMetaFile(updated, outErr);
}

bool LoadStageMetaFile(const std::filesystem::path &metaPath,
                       StageMeta *outMeta) {
  if (outMeta)
    *outMeta = {};
  auto bytes = ReadFileBytes(metaPath);
  if (!bytes.has_value())
    return false;
  StageMeta meta;
  meta.metaPath = metaPath;
  meta.stagePath = std::filesystem::path(metaPath.wstring().substr(
      0, metaPath.wstring().size() - std::wstring(L".meta.txt").size()));

  std::wstring targetRecord;
  std::wstring destRecord;
  std::istringstream iss(*bytes);
  std::string line;
  bool sawAnnotationPrecision = false;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    if (key == "kind") {
      const std::wstring kind = UTF8ToWide(value);
      meta.kind = (kind == L"clrop") ? file_output::StagedDiffKind::Clrop
                                     : file_output::StagedDiffKind::Note;
    } else if (key == "target") {
      meta.targetPath = UTF8ToWide(value);
    } else if (key == "dest") {
      meta.destPath = std::filesystem::path(UTF8ToWide(value));
    } else if (key == "target_record") {
      targetRecord = UTF8ToWide(value);
    } else if (key == "dest_record") {
      destRecord = UTF8ToWide(value);
    } else if (key == "dest_existed") {
      if (value == "0") {
        meta.destinationExistedAtStage = false;
      } else if (value == "1") {
        meta.destinationExistedAtStage = true;
      } else {
        return false;
      }
    } else if (key == "dest_fingerprint") {
      meta.destinationFingerprintAtStage = ParseUint64(UTF8ToWide(value));
    } else if (key == "rev") {
      meta.revision = ParseUint64(UTF8ToWide(value));
    } else if (key == "annotation_numeric_precision") {
      // Keep an unsupported stage visible, but never replay or rewrite it.
      meta.annotationNumericPrecision = sawAnnotationPrecision || (value != "12" && value != "17")
          ? AnnotNumericPrecision::Unsupported
          : (value == "12" ? AnnotNumericPrecision::Legacy12 : AnnotNumericPrecision::RoundTrip17);
      sawAnnotationPrecision = true;
    } else if (key == "note_id") {
      meta.noteId = ParseUint64(UTF8ToWide(value));
    } else if (key == "content_rev") {
      meta.contentRevision = ParseUint64(UTF8ToWide(value));
    } else if (key == "base_persist_rev") {
      meta.basePersistenceRevision = ParseUint64(UTF8ToWide(value));
    } else if (key == "persist_rev") {
      meta.persistenceRevision = ParseUint64(UTF8ToWide(value));
    } else if (key == "restore_content_rev") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (parsed.has_value())
        EnsureNoteRestoreView(meta).contentRevision = *parsed;
    } else if (key == "restore_sel_start") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (parsed.has_value())
        EnsureNoteRestoreView(meta).selectionStart = *parsed;
    } else if (key == "restore_sel_end") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (parsed.has_value())
        EnsureNoteRestoreView(meta).selectionEnd = *parsed;
    } else if (key == "restore_scroll_x") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (parsed.has_value() && *parsed <= static_cast<uint64_t>(INT_MAX)) {
        EnsureNoteRestoreView(meta).scrollX = static_cast<int>(*parsed);
      }
    } else if (key == "restore_scroll_y") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (parsed.has_value() && *parsed <= static_cast<uint64_t>(INT_MAX)) {
        EnsureNoteRestoreView(meta).scrollY = static_cast<int>(*parsed);
      }
    } else if (key == "restore_first_visible_line") {
      auto parsed = ParseUint64(UTF8ToWide(value));
      if (parsed.has_value() && *parsed <= static_cast<uint64_t>(INT_MAX)) {
        EnsureNoteRestoreView(meta).firstVisibleLine =
            static_cast<int>(*parsed);
      }
    } else if (key == "stage") {
      const auto parsed = std::filesystem::path(UTF8ToWide(value));
      if (!parsed.empty())
        meta.stagePath = parsed;
    }
  }
  const std::filesystem::path ownStage = OwnFileOfMeta(metaPath);
  // Record form: preferred whenever present and resolvable. The stage file is
  // the meta file's own file, wherever the workspace folder is now. If the
  // record keys cannot be resolved, the absolute keys below still apply, so
  // unsaved edits never become invisible.
  const std::filesystem::path workspaceRoot(g_workspaceRoot);
  const auto recordTarget = targetRecord.empty()
      ? std::nullopt
      : workspace_relocation::FromRecordPath(targetRecord, workspaceRoot);
  const auto recordDest = destRecord.empty()
      ? std::nullopt
      : workspace_relocation::FromRecordPath(destRecord, workspaceRoot);
  if (recordTarget && (destRecord.empty() || recordDest) && !ownStage.empty()) {
    meta.targetPath = recordTarget->wstring();
    meta.destPath = recordDest ? *recordDest : std::filesystem::path{};
    meta.stagePath = ownStage;
  } else if (const auto relocation =
                 LegacyRecordRelocation(meta.stagePath, ownStage)) {
    // A legacy stage written before the workspace folder was renamed or
    // moved: its recorded `stage=` names the old location. Read the stage
    // from where it is now and map targets that were inside the previous
    // workspace; never read or write the old location. Applying the stage
    // stays a user action and keeps its destination fingerprint check.
    meta.stagePath = ownStage;
    if (auto target = workspace_relocation::Rebase(
            std::filesystem::path(meta.targetPath), relocation->recordedRoot,
            relocation->currentRoot)) {
      meta.targetPath = target->wstring();
    }
    if (auto dest = workspace_relocation::Rebase(
            meta.destPath, relocation->recordedRoot, relocation->currentRoot)) {
      meta.destPath = *dest;
    }
  }
  if (meta.targetPath.empty())
    return false;
  if (meta.destPath.empty()) {
    meta.destPath = DestinationPathFor(meta.kind, meta.targetPath);
  }
  if (meta.stagePath.empty()) {
    meta.stagePath = std::filesystem::path(metaPath.wstring().substr(
        0, metaPath.wstring().size() - std::wstring(L".meta.txt").size()));
  }
  if (meta.destinationExistedAtStage.has_value() !=
      meta.destinationFingerprintAtStage.has_value()) {
    return false;
  }
  if (meta.kind == file_output::StagedDiffKind::Note) {
    if (meta.noteId.has_value() && *meta.noteId == 0) {
      return false;
    }
    const bool hasPersistenceFields =
        meta.basePersistenceRevision.has_value() ||
        meta.persistenceRevision.has_value();
    if (hasPersistenceFields &&
        (!meta.noteId.has_value() ||
         !meta.basePersistenceRevision.has_value() ||
         !meta.persistenceRevision.has_value() ||
         *meta.basePersistenceRevision == UINT64_MAX ||
         *meta.persistenceRevision != *meta.basePersistenceRevision + 1)) {
      return false;
    }
    if (meta.contentRevision.has_value() && *meta.contentRevision == 0) {
      return false;
    }
  }
  if (outMeta)
    *outMeta = std::move(meta);
  return true;
}

bool RemoveStageAndMeta(const std::filesystem::path &stagePath) {
  if (stagePath.empty())
    return true;
  std::error_code ec;
  RemoveStageFile(stagePath, ec);
  if (ec)
    return false;
  RemoveStageFile(StageMetaPath(stagePath), ec);
  if (ec)
    return false;
  document_source_protection::ReleaseStage(stagePath);
  return true;
}

bool CopyFileWithDirs(const std::filesystem::path &src,
                      const std::filesystem::path &dest,
                      std::wstring *outErr = nullptr) {
  if (src.empty() || dest.empty()) {
    if (outErr)
      *outErr = L"Invalid copy path.";
    return false;
  }
  write_checks::NormalOperation observation({}, dest); // Managed backup path identifies its owner.
  if (!dest.parent_path().empty() && !EnsureDir(dest.parent_path())) {
    if (outErr)
      *outErr = L"Failed to create destination directory.";
    return false;
  }
  std::error_code ec;
  std::filesystem::copy_file(
      src, dest, std::filesystem::copy_options::overwrite_existing, ec);
  if (ec) {
    if (outErr)
      *outErr =
          L"Failed to copy file: " + src.wstring() + L" -> " + dest.wstring();
    return false;
  }
  observation.Success();
  return true;
}

struct BackupMetaInfo {
  file_output::StagedDiffKind kind = file_output::StagedDiffKind::Note;
  std::filesystem::path destPath;
  std::filesystem::path backupPath;
  std::filesystem::path metaPath;
  // A legacy destination mapped from the previous workspace location.
  bool destReinterpreted = false;
};

bool LoadBackupMetaFile(const std::filesystem::path &metaPath,
                        BackupMetaInfo *outMeta) {
  if (outMeta)
    *outMeta = {};
  auto bytes = ReadFileBytes(metaPath);
  if (!bytes.has_value())
    return false;

  BackupMetaInfo meta;
  meta.metaPath = metaPath;
  std::wstring destRecord;
  std::wstring backupName;
  std::istringstream iss(*bytes);
  std::string line;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    if (key == "dest") {
      meta.destPath = std::filesystem::path(UTF8ToWide(value));
    } else if (key == "backup") {
      meta.backupPath = std::filesystem::path(UTF8ToWide(value));
    } else if (key == "dest_record") {
      destRecord = UTF8ToWide(value);
    } else if (key == "backup_name") {
      backupName = UTF8ToWide(value);
    } else if (key == "kind") {
      const std::wstring kind = UTF8ToWide(value);
      meta.kind = (kind == L"clrop") ? file_output::StagedDiffKind::Clrop
                                     : file_output::StagedDiffKind::Note;
    }
  }
  const std::filesystem::path ownBackup = OwnFileOfMeta(metaPath);
  // Record form: written next to the absolute keys that older versions read,
  // and preferred whenever present and resolvable; otherwise the absolute
  // keys below still apply.
  const auto recordBackup = backupName.empty()
      ? std::nullopt
      : workspace_relocation::FromOwnFileName(backupName, metaPath.parent_path());
  const auto recordDest = destRecord.empty()
      ? std::nullopt
      : workspace_relocation::FromRecordPath(destRecord, std::filesystem::path(g_workspaceRoot));
  if (recordBackup && recordDest &&
      workspace_relocation::SameLocation(*recordBackup, ownBackup)) {
    meta.backupPath = *recordBackup;
    meta.destPath = *recordDest;
  } else if (meta.backupPath.empty()) {
    meta.backupPath = ownBackup;
  } else if (const auto relocation =
                 LegacyRecordRelocation(meta.backupPath, ownBackup)) {
    // A legacy record written before the workspace folder was renamed or
    // moved: read the backup from where it is now, map a destination that
    // was inside the previous workspace, and never touch the old location.
    meta.backupPath = ownBackup;
    if (auto dest = workspace_relocation::Rebase(
            meta.destPath, relocation->recordedRoot, relocation->currentRoot)) {
      meta.destPath = *dest;
      meta.destReinterpreted = true;
    }
  }
  if (meta.destPath.empty() || meta.backupPath.empty())
    return false;
  if (outMeta)
    *outMeta = std::move(meta);
  return true;
}

bool DeleteBackupMetaFiles(const std::filesystem::path &backupMetaPath,
                           std::wstring *outErr = nullptr) {
  if (outErr)
    outErr->clear();

  BackupMetaInfo meta;
  if (!LoadBackupMetaFile(backupMetaPath, &meta)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.backup_metadata_read_failed");
    return false;
  }

  std::error_code ec;
  ec.clear();
  if (!meta.backupPath.empty() &&
      std::filesystem::exists(meta.backupPath, ec) && !ec) {
    ec.clear();
    if (!std::filesystem::remove(meta.backupPath, ec) && ec) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.backup_file_delete_failed");
      return false;
    }
  }

  ec.clear();
  if (std::filesystem::exists(meta.metaPath, ec) && !ec) {
    ec.clear();
    if (!std::filesystem::remove(meta.metaPath, ec) && ec) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.backup_metadata_delete_failed");
      return false;
    }
  }
  return true;
}

void TrimBackupGenerationsForDestination(
    file_output::StagedDiffKind kind, const std::filesystem::path &destPath,
    const std::filesystem::path &keepMetaPath) {
  if (destPath.empty())
    return;
  const auto backupDir = BackupDir(kind);
  if (backupDir.empty())
    return;

  std::error_code ec;
  if (!std::filesystem::exists(backupDir, ec) || ec)
    return;

  std::vector<BackupMetaInfo> matches;
  for (const auto &entry : std::filesystem::directory_iterator(backupDir, ec)) {
    if (ec)
      break;
    if (!entry.is_regular_file(ec) || ec)
      continue;
    const auto path = entry.path();
    const std::wstring filename = path.filename().wstring();
    if (filename.size() < 9 ||
        filename.rfind(L".meta.txt") != filename.size() - 9)
      continue;
    BackupMetaInfo meta;
    if (!LoadBackupMetaFile(path, &meta))
      continue;
    if (meta.kind != kind)
      continue;
    if (!IsSamePath(meta.destPath, destPath))
      continue;
    matches.push_back(std::move(meta));
  }

  std::sort(matches.begin(), matches.end(),
            [&](const BackupMetaInfo &lhs, const BackupMetaInfo &rhs) {
              const bool lhsKeep = !keepMetaPath.empty() &&
                                   IsSamePath(lhs.metaPath, keepMetaPath);
              const bool rhsKeep = !keepMetaPath.empty() &&
                                   IsSamePath(rhs.metaPath, keepMetaPath);
              if (lhsKeep != rhsKeep)
                return lhsKeep;

              std::error_code lhsEc;
              std::error_code rhsEc;
              const auto lhsTime =
                  std::filesystem::last_write_time(lhs.metaPath, lhsEc);
              const auto rhsTime =
                  std::filesystem::last_write_time(rhs.metaPath, rhsEc);
              if (!lhsEc && !rhsEc && lhsTime != rhsTime)
                return lhsTime > rhsTime;
              return lhs.metaPath.wstring() > rhs.metaPath.wstring();
            });

  for (size_t i = kMaxBackupGenerationsPerFile; i < matches.size(); ++i) {
    DeleteBackupMetaFiles(matches[i].metaPath, nullptr);
  }
}

// Prepare recovery data without retiring any existing generation. The caller
// may trim only after destination verification and any persistence commit
// succeed; failed or interrupted saves deliberately leave extra backups.
[[nodiscard]] bool CreateBackupIfNeeded(file_output::StagedDiffKind kind,
                          const std::filesystem::path &destPath,
                          std::filesystem::path *outBackupPath,
                          std::filesystem::path *outBackupMetaPath,
                          std::wstring *outErr = nullptr) {
  if (outBackupPath)
    outBackupPath->clear();
  if (outBackupMetaPath)
    outBackupMetaPath->clear();
  if (destPath.empty())
    return true;

  std::error_code ec;
  if (!std::filesystem::exists(destPath, ec) || ec) {
    return true;
  }

  const auto backupDir = BackupDir(kind);
  if (!EnsureDir(backupDir)) {
    if (outErr)
      *outErr = L"Failed to create backup directory.";
    return false;
  }
  std::filesystem::path bak = atomic_write::MakeUniqueDestInDir(
      backupDir,
      std::filesystem::path(destPath.filename().wstring() + L".bak"));
  if (!CopyFileWithDirs(destPath, bak, outErr)) {
    return false;
  }

  std::filesystem::path meta = StageMetaPath(bak);
  std::ostringstream oss;
  oss << "kind=" << WideToUTF8(StageKindName(kind)) << "\n";
  // `dest`/`backup` stay absolute for older versions; the record-form keys
  // keep the backup usable after the workspace folder is renamed or moved.
  oss << "dest=" << WideToUTF8(destPath.wstring()) << "\n";
  oss << "backup=" << WideToUTF8(bak.wstring()) << "\n";
  oss << "dest_record=" << RecordPathUtf8(destPath) << "\n";
  oss << "backup_name=" << WideToUTF8(bak.filename().wstring()) << "\n";
  std::wstring err;
  if (!write_checks::ObservedWriteUtf8(std::filesystem::path{}, meta, oss.str(), meta.parent_path(),
                                     WorkspaceQuarantineRoot(), &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  if (outBackupPath)
    *outBackupPath = bak;
  if (outBackupMetaPath)
    *outBackupMetaPath = meta;
  return true;
}

bool AtomicWriteVerified(const std::filesystem::path &destPath,
                         std::string_view bytes,
                         const std::filesystem::path &observationRoot,
                         std::wstring *outErr = nullptr) {
  if (destPath.empty()) {
    if (outErr)
      *outErr = L"Destination path is empty.";
    return false;
  }
  write_checks::NormalOperation observation(observationRoot, destPath);
  write_checks::IgnoreNormalOperations ignore;
  std::wstring err;
  // The workspace root also bounds the write, so a note, PDF or annotation
  // file published into a lecture folder is checked for reparse points below
  // the root at write time, not only when the folder was listed.
  if (!write_checks::ObservedWriteBytes(observationRoot, destPath, bytes.data(), bytes.size(),
                                      destPath.parent_path(),
                                      WorkspaceQuarantineRoot(), &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  auto written = ReadFileBytes(destPath);
  if (!written.has_value() || *written != bytes) {
    if (outErr)
      *outErr = L"Written file verification failed: " + destPath.wstring();
    return false;
  }
  observation.Success();
  return true;
}

bool DeleteResolvedEmptyClropDestination(const StageMeta &meta,
                                         std::wstring *outErr = nullptr) {
  if (meta.kind != file_output::StagedDiffKind::Clrop ||
      meta.destPath.empty() || meta.targetPath.empty() ||
      !IsSamePath(meta.destPath,
                  DestinationPathFor(file_output::StagedDiffKind::Clrop,
                                     meta.targetPath))) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.empty_annotation_destination_invalid");
    return false;
  }

  const std::wstring openPath = ToExtendedWin32PathIfAbsoluteLocal(meta.destPath);
  const DWORD attributes = GetFileAttributesW(openPath.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
      return true;
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.empty_annotation_inspect_failed");
    return false;
  }
  if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
      (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.empty_annotation_destination_not_regular_file");
    return false;
  }

  std::error_code ec;
  if (!std::filesystem::is_regular_file(meta.destPath, ec) || ec) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.empty_annotation_destination_not_regular_file");
    return false;
  }
  if (!std::filesystem::remove(meta.destPath, ec) || ec) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.empty_annotation_delete_failed");
    return false;
  }
  return true;
}

void RefreshDirtyUi(HWND owner) {
  if (recovery::IsStageRecoveryProcess()) return;
  if (g_batchSaveUiDepth > 0) {
    g_batchSaveUiPending = true;
    if (owner)
      g_batchSaveUiOwner = owner;
    return;
  }
  RefreshMainWindowUiState(owner);
  UpdateAnnotPanelSummary();
}

std::vector<StageMeta> LoadAllStageMeta(file_output::StagedDiffKind kind) {
  std::vector<StageMeta> out;
  const auto dir = StageDir(kind);
  std::error_code ec;
  if (dir.empty() || !std::filesystem::exists(dir, ec) || ec)
    return out;
  for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec)
      break;
    if (!entry.is_regular_file(ec) || ec)
      continue;
    const auto path = entry.path();
    const std::wstring filename = path.filename().wstring();
    if (filename.size() < 9 ||
        filename.rfind(L".meta.txt") != filename.size() - 9)
      continue;
    StageMeta meta;
    if (!LoadStageMetaFile(path, &meta))
      continue;
    std::error_code existsEc;
    if (!std::filesystem::exists(meta.stagePath, existsEc) || existsEc)
      continue;
    meta.kind = kind;
    // Also adopt checkpoints from earlier processes before displaying or saving
    // them. Their originals need protection even if no document view is opened.
    RetainStagedSource(meta);
    out.push_back(std::move(meta));
  }
  return out;
}

std::vector<StageMeta> LoadAllStageMeta() {
  auto note = LoadAllStageMeta(file_output::StagedDiffKind::Note);
  auto clrop = LoadAllStageMeta(file_output::StagedDiffKind::Clrop);
  note.insert(note.end(), std::make_move_iterator(clrop.begin()),
              std::make_move_iterator(clrop.end()));
  return note;
}

std::optional<StageMeta> FindLatestStageMeta(file_output::StagedDiffKind kind,
                                             const std::wstring &targetPath) {
  const std::wstring targetKey =
      NormalizePathKey(std::filesystem::path(targetPath));
  std::optional<StageMeta> best;
  std::filesystem::file_time_type bestTime{};
  for (auto &meta : LoadAllStageMeta(kind)) {
    if (NormalizePathKey(std::filesystem::path(meta.targetPath)) != targetKey)
      continue;
    std::error_code ec;
    const auto mtime = std::filesystem::last_write_time(meta.stagePath, ec);
    const uint64_t rev = meta.revision.value_or(0);
    const uint64_t bestRev = best.has_value() ? best->revision.value_or(0) : 0;
    if (!best.has_value() || rev > bestRev ||
        (rev == bestRev && !ec && mtime > bestTime)) {
      best = meta;
      if (!ec)
        bestTime = mtime;
    }
  }
  return best;
}

std::vector<AnnotJournalSegment>
ListAnnotJournalSegmentsForTarget(const std::wstring &targetPath) {
  std::vector<AnnotJournalSegment> out;
  const auto dir = AnnotJournalDir();
  const std::wstring targetHash = TargetHash(targetPath);
  std::error_code ec;
  if (dir.empty() || !std::filesystem::exists(dir, ec) || ec)
    return out;
  for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec)
      break;
    if (!entry.is_regular_file(ec) || ec)
      continue;
    auto parsed = ParseAnnotJournalSegmentPath(entry.path());
    if (!parsed.has_value())
      continue;
    if (parsed->targetHash != targetHash)
      continue;
    out.push_back(std::move(*parsed));
  }
  std::sort(out.begin(), out.end(),
            [](const AnnotJournalSegment &lhs, const AnnotJournalSegment &rhs) {
              if (lhs.baseRevision != rhs.baseRevision)
                return lhs.baseRevision < rhs.baseRevision;
              if (lhs.revision != rhs.revision)
                return lhs.revision < rhs.revision;
              return lhs.path.wstring() < rhs.path.wstring();
            });
  return out;
}

void DiscardAnnotJournalSegmentsForTarget(
    const std::wstring &targetPath,
    std::optional<uint64_t> keepBaseRevision = std::nullopt) {
  for (const auto &seg : ListAnnotJournalSegmentsForTarget(targetPath)) {
    if (keepBaseRevision.has_value() && seg.baseRevision == *keepBaseRevision)
      continue;
    std::error_code ec;
    RemoveStageFile(seg.path, ec);
  }
}

void DiscardAnnotJournalSegmentsForBase(const std::wstring &targetPath,
                                        uint64_t baseRevision) {
  for (const auto &seg : ListAnnotJournalSegmentsForTarget(targetPath)) {
    if (seg.baseRevision != baseRevision)
      continue;
    std::error_code ec;
    RemoveStageFile(seg.path, ec);
  }
}

bool LoadResolvedStageAnnotationsForMeta(
    const StageMeta &meta, std::vector<Annotation> *outAnnotations,
    std::wstring *outErr = nullptr) {
  if (!outAnnotations || meta.kind != file_output::StagedDiffKind::Clrop)
    return false;
  if (meta.stagePath.empty() || meta.targetPath.empty() ||
      (meta.annotationNumericPrecision != AnnotNumericPrecision::Legacy12 &&
       meta.annotationNumericPrecision != AnnotNumericPrecision::RoundTrip17)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_stage_metadata_invalid");
    return false;
  }

  // Publish only the complete checkpoint + journal replay. On failure, keep
  // the caller state and all recovery files unchanged.
  std::vector<Annotation> resolved;
  bool mismatch = false;
  std::wstring err;
  clrop::PdfId loadedId{};
  if (!clrop_bridge::LoadAnnotations(
          meta.stagePath.wstring(), meta.targetPath, resolved, mismatch,
          &loadedId, err, clrop_bridge::LoadAnnotationsValidation::Strong)) {
    if (outErr) {
      *outErr = err.empty()
                    ? localization::Text(L"file_output.stage.annotation_checkpoint_read_failed")
                    : err;
      *outErr += L"\ncheckpoint path: " + meta.stagePath.wstring();
    }
    return false;
  }
  if (mismatch) {
    if (outErr) {
      *outErr =
          localization::Text(L"file_output.stage.annotation_checkpoint_pdf_mismatch");
      *outErr += L"\ncheckpoint path: " + meta.stagePath.wstring();
    }
    return false;
  }

  annot_stage_replay::State replay(resolved.size(), meta.annotationNumericPrecision);
  const uint64_t baseRevision = meta.revision.value_or(0);
  for (const auto &seg : ListAnnotJournalSegmentsForTarget(meta.targetPath)) {
    if (seg.baseRevision != baseRevision || seg.revision <= baseRevision)
      continue;
    std::vector<AnnotCommand> commands;
    std::wstring parseErr;
    size_t lastByteCount = 0;
    bool loadedCommands = false;
    bool readFailed = false;
    for (int attempt = 1; attempt <= kAnnotJournalReadMaxAttempts; ++attempt) {
      auto bytes = ReadFileBytes(seg.path);
      if (!bytes.has_value()) {
        readFailed = true;
      } else {
        readFailed = false;
        lastByteCount = bytes->size();
        parseErr.clear();
        if (DeserializeAnnotCommandsJson(*bytes, &commands, &parseErr)) {
          loadedCommands = true;
          break;
        }
      }
      if (attempt < kAnnotJournalReadMaxAttempts) {
        Sleep(kAnnotJournalReadRetryDelayMs * static_cast<DWORD>(attempt));
      }
    }
    if (!loadedCommands) {
      if (outErr) {
        *outErr = readFailed
                      ? localization::Text(L"file_output.stage.annotation_journal_read_failed")
                      : (parseErr.empty()
                             ? localization::Text(L"file_output.stage.annotation_journal_parse_failed")
                             : parseErr);
        *outErr += L"\njournal path: " + seg.path.wstring();
        *outErr += L"\nbytes: " + std::to_wstring(lastByteCount);
        *outErr +=
            L"\nattempts: " + std::to_wstring(kAnnotJournalReadMaxAttempts);
      }
      return false;
    }
    for (size_t commandIndex = 0; commandIndex < commands.size(); ++commandIndex) {
      if (!replay.Apply(&resolved, commands[commandIndex])) {
        if (outErr) {
          *outErr = localization::Text(
              L"file_output.stage.annotation_journal_precondition_failed");
          *outErr += L"\njournal path: " + seg.path.wstring();
          *outErr += L"\ncommand: " + std::to_wstring(commandIndex + 1);
        }
        return false;
      }
    }
  }
  outAnnotations->swap(resolved);
  return true;
}

void PopulateLatestFlags(std::vector<file_output::StagedDiffEntry> *entries) {
  if (!entries)
    return;
  for (auto &entry : *entries)
    entry.isLatest = false;
  for (auto kind : {file_output::StagedDiffKind::Note,
                    file_output::StagedDiffKind::Clrop}) {
    std::vector<size_t> idxs;
    for (size_t i = 0; i < entries->size(); ++i) {
      if ((*entries)[i].kind == kind)
        idxs.push_back(i);
    }
    std::vector<std::wstring> targets;
    for (size_t idx : idxs) {
      targets.push_back(
          NormalizePathKey(std::filesystem::path((*entries)[idx].targetPath)));
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    for (const auto &targetKey : targets) {
      size_t bestIdx = static_cast<size_t>(-1);
      uint64_t bestRev = 0;
      std::filesystem::file_time_type bestTime{};
      for (size_t idx : idxs) {
        auto &entry = (*entries)[idx];
        if (NormalizePathKey(std::filesystem::path(entry.targetPath)) !=
            targetKey)
          continue;
        std::error_code ec;
        const auto mtime =
            std::filesystem::last_write_time(entry.stagePath, ec);
        const uint64_t rev = entry.revision.value_or(0);
        if (bestIdx == static_cast<size_t>(-1) || rev > bestRev ||
            (rev == bestRev && !ec && mtime > bestTime)) {
          bestIdx = idx;
          bestRev = rev;
          if (!ec)
            bestTime = mtime;
        }
      }
      if (bestIdx != static_cast<size_t>(-1)) {
        (*entries)[bestIdx].isLatest = true;
      }
    }
  }
}

enum class PersistedSnapshotMatch {
  None,
  Original,
  Stage,
};

void ClearCurrentNoteEditorModifiedFlag(const std::wstring &notePath) {
  MarkCurrentNoteEditorPersisted(notePath);
}

bool LoadResolvedStageNoteDataForMeta(const StageMeta &meta,
                                      ResolvedNoteStageData *outData,
                                      std::wstring *outErr = nullptr) {
  if (outData)
    *outData = {};
  if (meta.kind != file_output::StagedDiffKind::Note ||
      meta.stagePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_stage_metadata_invalid");
    return false;
  }
  auto snapshotBytes = ReadFileBytes(meta.stagePath);
  if (!snapshotBytes.has_value()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_checkpoint_read_failed");
    return false;
  }

  NoteStageState state;
  if (!LoadNoteStageState(meta.stagePath, &state, outErr)) {
    return false;
  }

  ResolvedNoteStageData data;
  data.snapshotBytes = std::move(*snapshotBytes);
  data.committedBytes = data.snapshotBytes;
  for (const auto &seg : ListNoteJournalSegmentsForStage(meta.stagePath)) {
    if (seg.revision == 0 || seg.revision > state.appliedJournalRevision)
      continue;
    auto segBytes = ReadFileBytes(seg.path);
    if (!segBytes.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_journal_read_failed");
      return false;
    }
    data.committedBytes += *segBytes;
  }
  data.state = std::move(state);
  data.resolvedBytes = data.committedBytes;
  data.resolvedBytes += data.state.textTailBytes;
  data.resolvedBytes += BuildBlankTailBytes(data.state.blankTailCount);
  for (const auto &seg : ListNoteEditJournalSegmentsForStage(meta.stagePath)) {
    if (seg.revision == 0 ||
        seg.revision > data.state.appliedEditJournalRevision)
      continue;
    auto segBytes = ReadFileBytes(seg.path);
    if (!segBytes.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_edit_journal_read_failed");
      return false;
    }
    auto edit = ParseNoteByteEdit(*segBytes, outErr);
    if (!edit.has_value())
      return false;
    if (!ApplyNoteByteEdit(&data.resolvedBytes, *edit, outErr))
      return false;
  }
  if (outData)
    *outData = std::move(data);
  return true;
}

PersistedSnapshotMatch
MatchNoteBytesToPersistedState(const std::wstring &notePath,
                               std::string_view bytes,
                               bool *outHasLatestStage = nullptr) {
  if (outHasLatestStage)
    *outHasLatestStage = false;
  if (notePath.empty())
    return PersistedSnapshotMatch::None;

  const auto latestStage =
      FindLatestStageMeta(file_output::StagedDiffKind::Note, notePath);
  if (latestStage.has_value()) {
    if (outHasLatestStage)
      *outHasLatestStage = true;
    ResolvedNoteStageData resolved;
    if (LoadResolvedStageNoteDataForMeta(*latestStage, &resolved) &&
        resolved.resolvedBytes == bytes) {
      return PersistedSnapshotMatch::Stage;
    }
  }

  auto fileBytes = ReadFileBytes(std::filesystem::path(notePath));
  if (fileBytes.has_value() && *fileBytes == bytes) {
    return PersistedSnapshotMatch::Original;
  }
  return PersistedSnapshotMatch::None;
}

bool DiscardDeferredEmptyNotePersistenceIfNeeded(HWND owner,
                                                 const std::wstring &notePath,
                                                 std::string_view bytes) {
  if (notePath.empty() || !bytes.empty())
    return false;

  const std::wstring noteKey =
      NormalizePathKey(std::filesystem::path(notePath));
  for (const auto &entry : g_noteFiles) {
    if (NormalizePathKey(std::filesystem::path(entry.path)) == noteKey) {
      return false;
    }
  }

  std::error_code existsEc;
  if (std::filesystem::exists(std::filesystem::path(notePath), existsEc) &&
      !existsEc) {
    return false;
  }

  file_output::DiscardOtherStagedNoteFilesFor(notePath, {});
  g_noteDirty = false;
  g_noteNeedsIntegrate = false;
  RecordPersistedNoteEditorLength();
  ResetNoteStageEditTracking();
  ClearCurrentNoteEditorModifiedFlag(notePath);
  RefreshCurrentNoteFileSnapshot();
  file_output::ConfigureAutoStageSaveScheduling(owner);
  RefreshDirtyUi(owner);
  return true;
}

bool LoadAnnotationSnapshotForCompare(const std::filesystem::path &clropPath,
                                      const std::wstring &pdfPath,
                                      std::vector<Annotation> *out) {
  if (!out || clropPath.empty() || pdfPath.empty())
    return false;
  bool mismatch = false;
  std::wstring err;
  out->clear();
  return clrop_bridge::LoadAnnotations(
      clropPath.wstring(), pdfPath, *out, mismatch, nullptr, err,
      clrop_bridge::LoadAnnotationsValidation::None);
}

bool AnnotationCompareNearlyEqual(double a, double b, double epsilon = 1e-6) {
  double scale = std::max({1.0, std::abs(a), std::abs(b)});
  return std::abs(a - b) <= epsilon * scale;
}

bool AnnotationCompareEqual(const Annotation &a, const Annotation &b) {
  if (a.type != b.type)
    return false;
  if (a.pageIndex != b.pageIndex)
    return false;
  if (!AnnotationCompareNearlyEqual(a.x1, b.x1) ||
      !AnnotationCompareNearlyEqual(a.y1, b.y1) ||
      !AnnotationCompareNearlyEqual(a.x2, b.x2) ||
      !AnnotationCompareNearlyEqual(a.y2, b.y2)) {
    return false;
  }
  if (!AnnotationCompareNearlyEqual(a.width, b.width) ||
      !AnnotationCompareNearlyEqual(a.alpha, b.alpha) ||
      !AnnotationCompareNearlyEqual(a.fontPt, b.fontPt)) {
    return false;
  }
  if (a.color != b.color)
    return false;
  if (a.text != b.text || a.textLines != b.textLines)
    return false;
  if (a.fontName != b.fontName)
    return false;
  if (a.writingMode != b.writingMode)
    return false;
  if (a.contentRotation != b.contentRotation)
    return false;
  if (a.backgroundAssistMode != b.backgroundAssistMode)
    return false;
  if (a.type == Annotation::Type::MarkerText && a.markerDisplayMode != b.markerDisplayMode)
    return false;
  if (a.linkId != b.linkId || a.linkNotePath != b.linkNotePath)
    return false;
  if (a.mathKind != b.mathKind)
    return false;
  if (a.shapeKind != b.shapeKind)
    return false;
  if (a.shapeDrawMode != b.shapeDrawMode || a.shapeBoundary != b.shapeBoundary)
    return false;
  if (a.arrowHead != b.arrowHead)
    return false;
  if (!AnnotationCompareNearlyEqual(a.shapeAngle,b.shapeAngle)) return false;
  if (!AnnotationCompareNearlyEqual(a.shapeRotation, b.shapeRotation))
    return false;
  if (a.path.size() != b.path.size())
    return false;
  for (size_t i = 0; i < a.path.size(); ++i) {
    if (!AnnotationCompareNearlyEqual(a.path[i].x, b.path[i].x) ||
        !AnnotationCompareNearlyEqual(a.path[i].y, b.path[i].y)) {
      return false;
    }
  }
  if (a.dash.size() != b.dash.size())
    return false;
  for (size_t i = 0; i < a.dash.size(); ++i) {
    if (!AnnotationCompareNearlyEqual(a.dash[i], b.dash[i]))
      return false;
  }
  if (a.quads.size() != b.quads.size())
    return false;
  for (size_t i = 0; i < a.quads.size(); ++i) {
    if (!AnnotationCompareNearlyEqual(a.quads[i], b.quads[i]))
      return false;
  }
  return true;
}

bool AnnotationVectorsEqual(const std::vector<Annotation> &lhs,
                            const std::vector<Annotation> &rhs) {
  if (lhs.size() != rhs.size())
    return false;
  for (size_t i = 0; i < lhs.size(); ++i) {
    if (!AnnotationCompareEqual(lhs[i], rhs[i]))
      return false;
  }
  return true;
}

std::optional<NoteByteEdit> ComputeNoteByteEdit(std::string_view before,
                                                std::string_view after) {
  size_t prefix = 0;
  const size_t minSize = std::min(before.size(), after.size());
  while (prefix < minSize && before[prefix] == after[prefix]) {
    ++prefix;
  }
  size_t beforeTail = before.size();
  size_t afterTail = after.size();
  while (beforeTail > prefix && afterTail > prefix &&
         before[beforeTail - 1] == after[afterTail - 1]) {
    --beforeTail;
    --afterTail;
  }
  NoteByteEdit edit;
  edit.start = prefix;
  edit.deletedBytes.assign(before.substr(prefix, beforeTail - prefix));
  edit.insertedBytes.assign(after.substr(prefix, afterTail - prefix));
  if (edit.deletedBytes.empty() && edit.insertedBytes.empty())
    return std::nullopt;
  return edit;
}

bool ApplyNoteByteEdit(std::string *bytes, const NoteByteEdit &edit,
                       std::wstring *outErr) {
  if (!bytes)
    return false;
  if (edit.start > bytes->size() ||
      edit.deletedBytes.size() > bytes->size() - edit.start) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_range_invalid");
    return false;
  }
  if (bytes->compare(edit.start, edit.deletedBytes.size(), edit.deletedBytes) !=
      0) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_delete_mismatch");
    return false;
  }
  bytes->replace(edit.start, edit.deletedBytes.size(), edit.insertedBytes);
  return true;
}

std::string SerializeNoteByteEdit(const NoteByteEdit &edit) {
  std::string bytes;
  bytes += "NEDJ1\n";
  bytes += "start=" + std::to_string(edit.start) + "\n";
  bytes += "delete_len=" + std::to_string(edit.deletedBytes.size()) + "\n";
  bytes += "insert_len=" + std::to_string(edit.insertedBytes.size()) + "\n";
  bytes += "--DATA--\n";
  bytes += edit.deletedBytes;
  bytes += edit.insertedBytes;
  return bytes;
}

std::optional<NoteByteEdit> ParseNoteByteEdit(std::string_view bytes,
                                              std::wstring *outErr) {
  static const std::string kMarker = "\n--DATA--\n";
  const size_t markerPos = bytes.find(kMarker);
  if (markerPos == std::string_view::npos) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_format_invalid");
    return std::nullopt;
  }
  std::istringstream iss(std::string(bytes.substr(0, markerPos + 1)));
  std::string line;
  size_t start = 0;
  size_t deleteLen = 0;
  size_t insertLen = 0;
  bool hasStart = false;
  bool hasDeleteLen = false;
  bool hasInsertLen = false;
  if (!std::getline(iss, line) || line != "NEDJ1") {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_header_invalid");
    return std::nullopt;
  }
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = line.substr(0, eq);
    const std::string value = line.substr(eq + 1);
    auto parsed = ParseUint64(UTF8ToWide(value));
    if (!parsed.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_edit_journal_number_invalid");
      return std::nullopt;
    }
    if (key == "start") {
      start = static_cast<size_t>(*parsed);
      hasStart = true;
    } else if (key == "delete_len") {
      deleteLen = static_cast<size_t>(*parsed);
      hasDeleteLen = true;
    } else if (key == "insert_len") {
      insertLen = static_cast<size_t>(*parsed);
      hasInsertLen = true;
    }
  }
  const size_t dataStart = markerPos + kMarker.size();
  if (!hasStart || !hasDeleteLen || !hasInsertLen ||
      deleteLen > bytes.size() - dataStart ||
      insertLen > bytes.size() - dataStart - deleteLen) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_size_invalid");
    return std::nullopt;
  }
  NoteByteEdit edit;
  edit.start = start;
  edit.deletedBytes.assign(bytes.substr(dataStart, deleteLen));
  edit.insertedBytes.assign(bytes.substr(dataStart + deleteLen, insertLen));
  return edit;
}

bool WriteNoteEditJournalSegment(const std::filesystem::path &stagePath,
                                 uint64_t revision, const NoteByteEdit &edit,
                                 std::wstring *outErr = nullptr) {
  if (stagePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_stage_path_invalid");
    return false;
  }
  const auto dir = NoteJournalDir();
  if (!EnsureDir(dir)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_edit_journal_folder_create_failed");
    return false;
  }
  const std::string bytes = SerializeNoteByteEdit(edit);
  const auto path = BuildNoteEditJournalPath(stagePath, revision);
  std::wstring err;
  if (!write_checks::ObservedWriteBytes(std::filesystem::path{}, path, bytes.data(), bytes.size(),
                                      path.parent_path(), WorkspaceQuarantineRoot(),
                                      &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  ProtectStageFile(path);
  return true;
}

bool StageResolvedContentMatchesOriginal(const StageMeta &meta) {
  if (meta.targetPath.empty())
    return false;

  if (meta.kind == file_output::StagedDiffKind::Note) {
    auto originalBytes = ReadFileBytes(std::filesystem::path(meta.targetPath));
    if (!originalBytes.has_value())
      return false;

    ResolvedNoteStageData resolved;
    if (!LoadResolvedStageNoteDataForMeta(meta, &resolved))
      return false;
    return resolved.resolvedBytes == *originalBytes;
  }

  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    std::vector<Annotation> staged;
    if (!LoadResolvedStageAnnotationsForMeta(meta, &staged))
      return false;

    const std::filesystem::path clropPath(
        clrop_bridge::ClropPathForPdf(meta.targetPath));
    std::error_code existsEc;
    const bool clropExists = !clropPath.empty() &&
                             std::filesystem::exists(clropPath, existsEc) &&
                             !existsEc;
    if (!clropExists) {
      return staged.empty();
    }

    std::vector<Annotation> original;
    if (!LoadAnnotationSnapshotForCompare(clropPath, meta.targetPath,
                                          &original))
      return false;
    return AnnotationVectorsEqual(staged, original);
  }

  return false;
}

PersistedSnapshotMatch
MatchAnnotationSnapshotToPersistedState(const std::wstring &pdfPath,
                                        const std::vector<Annotation> &annots,
                                        bool *outHasLatestStage = nullptr) {
  if (outHasLatestStage)
    *outHasLatestStage = false;
  if (pdfPath.empty())
    return PersistedSnapshotMatch::None;

  const auto latestStage =
      FindLatestStageMeta(file_output::StagedDiffKind::Clrop, pdfPath);
  if (latestStage.has_value()) {
    if (outHasLatestStage)
      *outHasLatestStage = true;
    std::vector<Annotation> staged;
    if (LoadResolvedStageAnnotationsForMeta(*latestStage, &staged) &&
        AnnotationVectorsEqual(staged, annots)) {
      return PersistedSnapshotMatch::Stage;
    }
  }

  const std::filesystem::path clropPath(clrop_bridge::ClropPathForPdf(pdfPath));
  std::error_code existsEc;
  const bool clropExists = !clropPath.empty() &&
                           std::filesystem::exists(clropPath, existsEc) &&
                           !existsEc;
  if (!clropExists) {
    return annots.empty() ? PersistedSnapshotMatch::Original
                          : PersistedSnapshotMatch::None;
  }

  std::vector<Annotation> loaded;
  if (LoadAnnotationSnapshotForCompare(clropPath, pdfPath, &loaded) &&
      AnnotationVectorsEqual(loaded, annots)) {
    return PersistedSnapshotMatch::Original;
  }
  return PersistedSnapshotMatch::None;
}

void UpdateCurrentIntegrateFlags() {
  if (!g_currentNotePath.empty()) {
    g_noteNeedsIntegrate =
        FindLatestStageMeta(file_output::StagedDiffKind::Note,
                            g_currentNotePath)
            .has_value();
    if (!g_noteNeedsIntegrate)
      g_noteDirty = false;
  }
  const std::wstring logicalPdfPath = CurrentLogicalPdfPath();
  if (!logicalPdfPath.empty()) {
    g_annotsNeedsIntegrate =
        FindLatestStageMeta(file_output::StagedDiffKind::Clrop, logicalPdfPath)
            .has_value();
    if (!g_annotsNeedsIntegrate)
      g_annotsDirty = false;
  }
}

uint64_t NextRevisionFor(file_output::StagedDiffKind kind,
                         const std::wstring &targetPath) {
  uint64_t best = CurrentEditRevision();
  for (const auto &meta : LoadAllStageMeta(kind)) {
    if (NormalizePathKey(std::filesystem::path(meta.targetPath)) !=
        NormalizePathKey(std::filesystem::path(targetPath))) {
      continue;
    }
    best = std::max(best, meta.revision.value_or(0));
  }
  if (kind == file_output::StagedDiffKind::Clrop) {
    for (const auto &seg : ListAnnotJournalSegmentsForTarget(targetPath)) {
      best = std::max(best, seg.revision);
    }
  }
  return best + 1;
}

// Leaves the manual recovery procedure next to the checkpoints so a user who
// finds this folder in Explorer can rescue work without the app. Best effort:
// a failure never blocks the checkpoint it accompanies.
void EnsureStageRecoveryReadme() {
  static bool written = false;
  if (written)
    return;
  const auto root = StageRoot();
  if (root.empty())
    return;
  std::wstring text = localization::Text(L"recovery.manual_readme");
  std::wstring crlf;
  crlf.reserve(text.size() + text.size() / 16);
  for (const wchar_t ch : text) {
    if (ch == L'\n') crlf += L'\r';
    crlf += ch;
  }
  const std::string bytes = "\xEF\xBB\xBF" + WideToUTF8(crlf);
  const auto path = root / L"README_RECOVERY.txt";
  std::string existing;
  if (ReadFileBytesWin32(path, existing) && existing == bytes) {
    written = true;
    return;
  }
  std::wstring err;
  written = write_checks::ObservedWriteBytes(std::filesystem::path{}, path,
                                             bytes.data(), bytes.size(), root,
                                             WorkspaceQuarantineRoot(), &err);
}

std::optional<StageMeta> StageNoteSnapshotWithBytes(
    const std::wstring &notePath, std::string_view bytes,
    const note::SnapshotIdentity *sourceIdentity = nullptr,
    std::wstring *outErr = nullptr) {
  if (notePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_not_open");
    return std::nullopt;
  }
  const auto dir = StageDir(file_output::StagedDiffKind::Note);
  if (!EnsureDir(dir)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_stage_folder_create_failed");
    return std::nullopt;
  }
  EnsureStageRecoveryReadme();

  StageMeta meta;
  meta.kind = file_output::StagedDiffKind::Note;
  meta.targetPath = notePath;
  meta.destPath = std::filesystem::path(notePath);
  meta.revision = NextRevisionFor(meta.kind, meta.targetPath);
  bool destinationExisted = false;
  uint64_t destinationFingerprint = 0;
  if (!CaptureStageDestinationObservation(meta.destPath, &destinationExisted,
                                          &destinationFingerprint, outErr)) {
    return std::nullopt;
  }
  meta.destinationExistedAtStage = destinationExisted;
  meta.destinationFingerprintAtStage = destinationFingerprint;
  std::string textCoreBytes;
  note::SnapshotIdentity textCoreIdentity;
  std::wstring storageEncodingError;
  const bool textCoreMatches =
      CaptureCurrentNoteTextCoreForStorage(notePath, &textCoreBytes,
                                           &textCoreIdentity, &storageEncodingError) &&
      note::FingerprintSnapshotBytes(textCoreBytes) ==
          note::FingerprintSnapshotBytes(bytes);
  if (!storageEncodingError.empty()) {
    if (outErr) *outErr = storageEncodingError;
    return std::nullopt;
  }
  std::wstring identityErr;
  const note::NoteIdentity identity =
      note::ResolveRuntimeNoteIdentityPath(notePath, &identityErr);
  if (!identity.note_id.valid()) {
    if (outErr)
      *outErr = identityErr.empty() ? localization::Text(L"file_output.stage.note_identity_unavailable")
                                    : identityErr;
    return std::nullopt;
  }
  const uint64_t snapshotFingerprint = note::FingerprintSnapshotBytes(bytes);
  auto applyContentIdentity = [&](const note::SnapshotIdentity &candidate) {
    if (!candidate.valid() || candidate.content_revision == 0 ||
        candidate.note_id != identity.note_id ||
        candidate.content_fingerprint != snapshotFingerprint) {
      return;
    }
    meta.contentRevision = candidate.content_revision;
  };
  if (sourceIdentity) {
    applyContentIdentity(*sourceIdentity);
  }
  if (textCoreMatches) {
    applyContentIdentity(textCoreIdentity);
  }
  if (const auto durableRecord =
          note::FindRuntimeNotePersistenceRecord(identity.note_id)) {
    meta.noteId = identity.note_id.value;
    uint64_t basePersistenceRevision = durableRecord->persistence_revision;
    std::string diskBytes;
    if (ReadFileBytesWin32(meta.destPath, diskBytes)) {
      basePersistenceRevision = note::ObserveRuntimeNoteDiskSnapshot(
          identity.note_id, note::FingerprintSnapshotBytes(diskBytes),
          &identityErr);
      if (basePersistenceRevision == 0 && !identityErr.empty()) {
        if (outErr)
          *outErr = identityErr;
        return std::nullopt;
      }
    }
    if (basePersistenceRevision == UINT64_MAX) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_revision_limit");
      return std::nullopt;
    }
    meta.basePersistenceRevision = basePersistenceRevision;
    meta.persistenceRevision = basePersistenceRevision + 1;
  }
  meta.noteRestoreView = CaptureCurrentNoteRestoreViewState(
      meta.targetPath, meta.contentRevision.value_or(0));
  meta.stagePath = BuildStagePath(meta.kind, meta.targetPath, *meta.revision);
  meta.metaPath = StageMetaPath(meta.stagePath);

  std::wstring err;
  if (!write_checks::ObservedWriteBytes(std::filesystem::path{},
          meta.stagePath, bytes.data(), bytes.size(),
          meta.stagePath.parent_path(), WorkspaceQuarantineRoot(), &err)) {
    if (outErr)
      *outErr = err;
    return std::nullopt;
  }
  if (!WriteStageMetaFile(meta, &err)) {
    RemoveStageAndMeta(meta.stagePath);
    if (outErr)
      *outErr = err;
    return std::nullopt;
  }
  return meta;
}

struct NoteStageAppendPlan {
  StageMeta meta;
  NoteStageState nextState;
  std::string journalAddBytes;
};

struct NoteStageEditPlan {
  StageMeta meta;
  NoteStageState nextState;
  NoteByteEdit edit;
};

bool TryBuildNoteStageAppendPlan(const StageMeta &meta,
                                 std::string_view currentBytes,
                                 NoteStageAppendPlan *outPlan,
                                 std::wstring *outErr = nullptr) {
  if (outPlan)
    *outPlan = {};
  ResolvedNoteStageData resolved;
  if (!LoadResolvedStageNoteDataForMeta(meta, &resolved, outErr)) {
    return false;
  }
  if (currentBytes.size() < resolved.committedBytes.size() ||
      currentBytes.compare(0, resolved.committedBytes.size(),
                           resolved.committedBytes) != 0) {
    return false;
  }

  NoteStageAppendPlan plan;
  plan.meta = meta;
  plan.nextState = resolved.state;

  const std::string_view remainder =
      currentBytes.substr(resolved.committedBytes.size());
  DecomposeNoteRemainder(remainder, &plan.journalAddBytes,
                         &plan.nextState.textTailBytes,
                         &plan.nextState.blankTailCount);
  if (!plan.journalAddBytes.empty()) {
    plan.nextState.appliedJournalRevision =
        NextNoteJournalRevisionForStage(meta.stagePath);
  }
  if (outPlan)
    *outPlan = std::move(plan);
  return true;
}

bool ApplyNoteStageAppendPlan(const NoteStageAppendPlan &plan,
                              std::wstring *outErr = nullptr) {
  if (plan.meta.stagePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_stage_path_invalid");
    return false;
  }
  if (!plan.journalAddBytes.empty()) {
    if (!WriteNoteJournalSegment(plan.meta.stagePath,
                                 plan.nextState.appliedJournalRevision,
                                 plan.journalAddBytes, outErr)) {
      return false;
    }
  }
  return SaveNoteStageState(plan.meta.stagePath, plan.nextState, outErr);
}

bool TryBuildNoteStageEditPlan(const StageMeta &meta,
                               std::string_view currentBytes,
                               NoteStageEditPlan *outPlan,
                               std::wstring *outErr = nullptr) {
  if (outPlan)
    *outPlan = {};
  ResolvedNoteStageData resolved;
  if (!LoadResolvedStageNoteDataForMeta(meta, &resolved, outErr)) {
    return false;
  }
  auto edit = ComputeNoteByteEdit(resolved.resolvedBytes, currentBytes);
  if (!edit.has_value())
    return false;

  NoteStageEditPlan plan;
  plan.meta = meta;
  plan.nextState = resolved.state;
  plan.nextState.appliedEditJournalRevision =
      NextNoteEditJournalRevisionForStage(meta.stagePath);
  plan.edit = std::move(*edit);
  if (outPlan)
    *outPlan = std::move(plan);
  return true;
}

bool ApplyNoteStageEditPlan(const NoteStageEditPlan &plan,
                            std::wstring *outErr = nullptr) {
  if (plan.meta.stagePath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_stage_path_invalid");
    return false;
  }
  if (!WriteNoteEditJournalSegment(plan.meta.stagePath,
                                   plan.nextState.appliedEditJournalRevision,
                                   plan.edit, outErr)) {
    return false;
  }
  return SaveNoteStageState(plan.meta.stagePath, plan.nextState, outErr);
}

std::optional<StageMeta>
StageAnnotationCheckpointWithData(const std::wstring &pdfPath,
                                  const std::vector<Annotation> &src,
                                  std::wstring *outErr = nullptr) {
  if (pdfPath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.pdf_not_open");
    return std::nullopt;
  }
  const auto precisionStage = FindLatestStageMeta(file_output::StagedDiffKind::Clrop, pdfPath);
  if (precisionStage && !annot_stage_replay::IsCheckpointPrecision(precisionStage->annotationNumericPrecision)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_stage_metadata_invalid");
    return std::nullopt;
  }
  const auto dir = StageDir(file_output::StagedDiffKind::Clrop);
  if (!EnsureDir(dir)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_stage_folder_create_failed");
    return std::nullopt;
  }
  EnsureStageRecoveryReadme();
  StageMeta meta;
  meta.kind = file_output::StagedDiffKind::Clrop;
  meta.annotationNumericPrecision = AnnotNumericPrecision::RoundTrip17;
  meta.targetPath = pdfPath;
  meta.destPath = std::filesystem::path(clrop_bridge::ClropPathForPdf(pdfPath));
  meta.revision = NextRevisionFor(meta.kind, meta.targetPath);
  bool destinationExisted = false;
  uint64_t destinationFingerprint = 0;
  if (!CaptureStageDestinationObservation(meta.destPath, &destinationExisted,
                                          &destinationFingerprint, outErr)) {
    return std::nullopt;
  }
  meta.destinationExistedAtStage = destinationExisted;
  meta.destinationFingerprintAtStage = destinationFingerprint;
  meta.stagePath = BuildStagePath(meta.kind, meta.targetPath, *meta.revision);
  meta.metaPath = StageMetaPath(meta.stagePath);

  std::wstring err;
  if (!clrop_bridge::SaveAnnotations(meta.stagePath.wstring(), pdfPath, src,
                                     err)) {
    if (outErr)
      *outErr = err;
    return std::nullopt;
  }
  if (!WriteStageMetaFile(meta, &err)) {
    RemoveStageAndMeta(meta.stagePath);
    if (outErr)
      *outErr = err;
    return std::nullopt;
  }
  return meta;
}

bool WriteAnnotJournalSegment(const std::wstring &pdfPath,
                              uint64_t baseRevision,
                              const std::vector<AnnotCommand> &commands,
                              std::wstring *outErr = nullptr) {
  if (pdfPath.empty() || commands.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_journal_empty");
    return false;
  }
  const auto dir = AnnotJournalDir();
  if (!EnsureDir(dir)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_journal_folder_create_failed");
    return false;
  }
  std::string json;
  if (!SerializeAnnotCommandsJson(commands, &json)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_journal_serialize_failed");
    return false;
  }
  const uint64_t revision =
      NextRevisionFor(file_output::StagedDiffKind::Clrop, pdfPath);
  const auto path = BuildAnnotJournalPath(pdfPath, baseRevision, revision);
  std::wstring err;
  if (!write_checks::ObservedWriteUtf8(std::filesystem::path{}, path, json, path.parent_path(),
                                     WorkspaceQuarantineRoot(), &err)) {
    if (outErr)
      *outErr = err;
    return false;
  }
  ProtectStageFile(path);
  return true;
}

bool TryAppendPendingAnnotJournal(const std::wstring &pdfPath,
                                  std::wstring *outErr = nullptr) {
  std::vector<AnnotCommand> pendingCommands;
  const auto latestStage =
      FindLatestStageMeta(file_output::StagedDiffKind::Clrop, pdfPath);
  if (pdfPath.empty() || !latestStage.has_value() ||
      !annot_stage_replay::IsCheckpointPrecision(latestStage->annotationNumericPrecision) ||
      !latestStage->revision.has_value() || g_pdf.editingText ||
      !CollectPendingAnnotStageCommands(pdfPath, &pendingCommands) ||
      pendingCommands.empty()) {
    return false;
  }
  return WriteAnnotJournalSegment(pdfPath, *latestStage->revision,
                                  pendingCommands, outErr);
}

struct NotePersistenceCommitPlan {
  note::NoteId noteId{};
  uint64_t expectedBaseRevision = 0;
  uint64_t committedRevision = 0;
  uint64_t contentFingerprint = 0;
  bool persistenceCommitRequired = false;
  bool destinationAlreadyWritten = false;
};

bool PrepareNotePersistenceCommit(const StageMeta &meta,
                                  std::string_view resolvedBytes,
                                  NotePersistenceCommitPlan *outPlan,
                                  std::wstring *outErr) {
  if (outPlan)
    *outPlan = {};
  std::wstring identityErr;
  const note::NoteIdentity identity =
      note::ResolveRuntimeNoteIdentityPath(meta.targetPath, &identityErr);
  if (!identity.note_id.valid()) {
    if (outErr)
      *outErr = identityErr.empty() ? localization::Text(L"file_output.stage.note_identity_unavailable")
                                    : identityErr;
    return false;
  }

  const uint64_t resolvedFingerprint =
      note::FingerprintSnapshotBytes(resolvedBytes);
  uint64_t currentRevision = 0;
  uint64_t currentFingerprint = 0;
  std::string diskBytes;
  const bool destinationExists = RegularFileExistsWin32(meta.destPath);
  if (destinationExists) {
    if (!ReadFileBytesWin32(meta.destPath, diskBytes)) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_destination_read_failed");
      return false;
    }
    currentFingerprint = note::FingerprintSnapshotBytes(diskBytes);
  }

  const auto currentRecord =
      note::FindRuntimeNotePersistenceRecord(identity.note_id);
  if (!currentRecord.has_value()) {
    if (meta.noteId.has_value() && *meta.noteId != identity.note_id.value) {
      const auto stageRecord =
          note::FindRuntimeNotePersistenceRecord(note::NoteId{*meta.noteId});
      if (meta.basePersistenceRevision.has_value() ||
          meta.persistenceRevision.has_value() || stageRecord.has_value()) {
        if (outErr)
          *outErr = localization::Text(L"file_output.stage.note_identity_destination_mismatch");
        return false;
      }
    }
    if (outPlan) {
      outPlan->noteId = identity.note_id;
      outPlan->contentFingerprint = resolvedFingerprint;
      outPlan->destinationAlreadyWritten =
          destinationExists && currentFingerprint == resolvedFingerprint;
    }
    return true;
  }

  if (meta.noteId.has_value() && *meta.noteId != identity.note_id.value) {
    const auto stageRecord =
        note::FindRuntimeNotePersistenceRecord(note::NoteId{*meta.noteId});
    if (meta.basePersistenceRevision.has_value() ||
        meta.persistenceRevision.has_value() || stageRecord.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.note_identity_destination_mismatch");
      return false;
    }
  }

  if (destinationExists) {
    currentRevision = note::ObserveRuntimeNoteDiskSnapshot(
        identity.note_id, currentFingerprint, &identityErr);
    if (currentRevision == 0 && !identityErr.empty()) {
      if (outErr)
        *outErr = identityErr;
      return false;
    }
  } else {
    currentRevision = currentRecord->persistence_revision;
  }

  const uint64_t expectedBase =
      meta.basePersistenceRevision.value_or(currentRevision);
  uint64_t committed = meta.persistenceRevision.value_or(0);
  if (!meta.persistenceRevision.has_value() && expectedBase != UINT64_MAX) {
    committed = expectedBase + 1;
  }
  const note::NotePersistenceObservation observation{
      identity.note_id,
      destinationExists,
      currentRevision,
      currentFingerprint,
  };
  const note::NotePersistenceCommitIntent intent{
      identity.note_id,
      expectedBase,
      committed,
      resolvedFingerprint,
  };
  const note::NotePersistenceCommitDecision decision =
      note::ResolveNotePersistenceCommit(observation, intent);
  if (decision == note::NotePersistenceCommitDecision::InvalidInput) {
    if (outErr) {
      if (intent.expected_base_revision == UINT64_MAX) {
        *outErr = localization::Text(L"file_output.stage.note_revision_limit");
      } else {
        *outErr = localization::Text(L"file_output.stage.note_commit_observation_invalid");
      }
    }
    return false;
  }
  if (decision == note::NotePersistenceCommitDecision::Conflict) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_changed_after_stage");
    return false;
  }

  if (outPlan) {
    outPlan->noteId = identity.note_id;
    outPlan->expectedBaseRevision = expectedBase;
    outPlan->committedRevision = committed;
    outPlan->contentFingerprint = resolvedFingerprint;
    outPlan->persistenceCommitRequired = true;
    outPlan->destinationAlreadyWritten =
        decision == note::NotePersistenceCommitDecision::AlreadyWritten;
  }
  return true;
}

bool IntegrateStageMetaToDestination(HWND owner, const StageMeta &meta,
                                     bool discardOtherIfLatest,
                                     std::wstring *outErr = nullptr,
                                     bool skipBackup = false) {
  const ULONGLONG startTick = preview_trace::TickNow();
  preview_trace::Append(L"IntegrateStage",
                        L"begin dest=" + meta.destPath.wstring());
  PumpSaveScrollMessages(owner);
  if (meta.destPath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_invalid");
    TraceSaveFailure(L"IntegrateStage", L"dest_empty", meta.targetPath,
                     meta.stagePath, meta.destPath, outErr ? *outErr : L"");
    return false;
  }
  if (IsUnsupportedPath(meta.destPath)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_unsupported_path");
    TraceSaveFailure(L"IntegrateStage", L"unsupported_path", meta.targetPath,
                     meta.stagePath, meta.destPath, outErr ? *outErr : L"");
    return false;
  }
  std::string bytesToWrite;
  bool deleteEmptyClrop = false;
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    std::vector<Annotation> resolved;
    const ULONGLONG resolveStartTick = preview_trace::TickNow();
    if (!LoadResolvedStageAnnotationsForMeta(meta, &resolved, outErr)) {
      TraceSaveFailure(L"IntegrateStage", L"resolve_clrop_failed",
                       meta.targetPath, meta.stagePath, meta.destPath,
                       outErr ? *outErr : L"");
      return false;
    }
    preview_trace::Append(L"IntegrateStage",
                          L"resolve_clrop elapsed_ms=" +
                              preview_trace::ElapsedMs(resolveStartTick));
    deleteEmptyClrop = resolved.empty();
    if (!deleteEmptyClrop) {
      std::wstring serializeErr;
      const ULONGLONG serializeStartTick = preview_trace::TickNow();
      if (!clrop_bridge::SerializeAnnotations(meta.targetPath, resolved,
                                              bytesToWrite, serializeErr)) {
        if (outErr)
          *outErr = serializeErr;
        TraceSaveFailure(L"IntegrateStage", L"serialize_clrop_failed",
                         meta.targetPath, meta.stagePath, meta.destPath,
                         serializeErr);
        return false;
      }
      preview_trace::Append(L"IntegrateStage",
                            L"serialize_clrop elapsed_ms=" +
                                preview_trace::ElapsedMs(serializeStartTick));
    }
  } else if (meta.kind == file_output::StagedDiffKind::Note) {
    ResolvedNoteStageData resolved;
    if (!LoadResolvedStageNoteDataForMeta(meta, &resolved, outErr)) {
      TraceSaveFailure(L"IntegrateStage", L"resolve_note_failed",
                       meta.targetPath, meta.stagePath, meta.destPath,
                       outErr ? *outErr : L"");
      return false;
    }
    bytesToWrite = std::move(resolved.resolvedBytes);
  } else {
    auto stageBytes = ReadFileBytes(meta.stagePath);
    if (!stageBytes.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.stage_read_failed");
      TraceSaveFailure(L"IntegrateStage", L"read_stage_failed", meta.targetPath,
                       meta.stagePath, meta.destPath, outErr ? *outErr : L"");
      return false;
    }
    bytesToWrite = std::move(*stageBytes);
  }
  PumpSaveScrollMessages(owner);

  NotePersistenceCommitPlan notePersistence;
  if (meta.kind == file_output::StagedDiffKind::Note &&
      !PrepareNotePersistenceCommit(meta, bytesToWrite, &notePersistence,
                                    outErr)) {
    TraceSaveFailure(L"IntegrateStage", L"note_revision_conflict",
                     meta.targetPath, meta.stagePath, meta.destPath,
                     outErr ? *outErr : L"");
    return false;
  }

  std::filesystem::path backupMetaPath;
  std::wstring backupErr;
  if (!notePersistence.destinationAlreadyWritten && !skipBackup &&
      !CreateBackupIfNeeded(meta.kind, meta.destPath, nullptr, &backupMetaPath,
                            &backupErr)) {
    if (outErr)
      *outErr = backupErr;
    TraceSaveFailure(L"IntegrateStage", L"backup_failed", meta.targetPath,
                     meta.stagePath, meta.destPath, backupErr);
    return false;
  }
  PumpSaveScrollMessages(owner);

  std::wstring writeErr;
  if (!notePersistence.destinationAlreadyWritten) {
    if (!DestinationStillMatchesStageObservation(meta, &writeErr)) {
      if (outErr)
        *outErr = writeErr;
      TraceSaveFailure(L"IntegrateStage", L"destination_generation_conflict",
                       meta.targetPath, meta.stagePath, meta.destPath, writeErr);
      return false;
    }
    const ULONGLONG writeStartTick = preview_trace::TickNow();
    const bool atomicWriteOk = deleteEmptyClrop
        ? DeleteResolvedEmptyClropDestination(meta, &writeErr)
        : recovery::IsStageRecoveryProcess() && meta.kind == file_output::StagedDiffKind::Note
        ? recovery::WriteStageRecoveryOriginalNote(
              meta.destPath, bytesToWrite,
              meta.destinationExistedAtStage.value_or(false),
              meta.destinationFingerprintAtStage.value_or(0), &writeErr)
        : AtomicWriteVerified(meta.destPath, bytesToWrite, std::filesystem::path(g_workspaceRoot), &writeErr);
    preview_trace::Append(
        L"IntegrateStage",
        std::wstring(deleteEmptyClrop ? L"delete_empty_clrop"
                                      : L"atomic_write_verified") +
            L" elapsed_ms=" + preview_trace::ElapsedMs(writeStartTick));
    if (!atomicWriteOk) {
      if (outErr)
        *outErr = writeErr;
      TraceSaveFailure(L"IntegrateStage",
                       deleteEmptyClrop ? L"delete_empty_clrop_failed"
                                        : L"atomic_write_verify_failed",
                       meta.targetPath, meta.stagePath, meta.destPath,
                       writeErr);
      return false;
    }
  }
  PumpSaveScrollMessages(owner);

  if (meta.kind == file_output::StagedDiffKind::Note &&
      notePersistence.persistenceCommitRequired &&
      !note::CommitRuntimeNotePersistence(
          notePersistence.noteId, notePersistence.expectedBaseRevision,
          notePersistence.committedRevision, notePersistence.contentFingerprint,
          &writeErr)) {
    if (outErr)
      *outErr = writeErr;
    TraceSaveFailure(L"IntegrateStage", L"note_revision_commit_failed",
                     meta.targetPath, meta.stagePath, meta.destPath, writeErr);
    return false;
  }
  if (meta.kind == file_output::StagedDiffKind::Note) {
    RefreshCurrentNotePersistenceIdentity(meta.targetPath);
  }

  if (!backupMetaPath.empty()) {
    TrimBackupGenerationsForDestination(meta.kind, meta.destPath, backupMetaPath);
  }

  const auto latest = FindLatestStageMeta(meta.kind, meta.targetPath);
  const bool integratedWasLatest =
      latest.has_value() && IsSamePath(latest->stagePath, meta.stagePath);
  RemoveStageAndMeta(meta.stagePath);
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    DiscardAnnotJournalSegmentsForBase(meta.targetPath,
                                       meta.revision.value_or(0));
  } else if (meta.kind == file_output::StagedDiffKind::Note) {
    DiscardNoteStageArtifactsForStage(meta.stagePath);
  }
  if (discardOtherIfLatest && integratedWasLatest) {
    if (meta.kind == file_output::StagedDiffKind::Note) {
      file_output::DiscardOtherStagedNoteFilesFor(meta.targetPath, {});
    } else {
      file_output::DiscardOtherStagedClropFilesForPdf(meta.targetPath, {});
    }
  }
  UpdateCurrentIntegrateFlags();
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    InvalidateAnnotHistoryForPath(meta.destPath.wstring());
  } else if (meta.kind == file_output::StagedDiffKind::Note &&
             NormalizePathKey(meta.targetPath) ==
                 NormalizePathKey(g_currentNotePath)) {
    AddIntegratedCurrentNoteToListIfNeeded(owner, meta.targetPath);
    RefreshCurrentNoteFileSnapshot();
    ClearCurrentNoteUndoHistory();
  }
  RefreshDirtyUi(owner);
  preview_trace::Append(L"IntegrateStage",
                        L"end elapsed_ms=" +
                            preview_trace::ElapsedMs(startTick));
  return true;
}

struct BackgroundSaveWorkerResult {
  bool ok = true;
  std::wstring error;
  std::filesystem::path failedStage;
  std::vector<file_output::StagedDiffEntry> integrated;
  uint64_t snapshotRevision = 0;
  ULONGLONG startTick = 0;
};

StageMeta StageMetaFromEntry(const file_output::StagedDiffEntry &entry) {
  const std::filesystem::path metaPath =
      entry.metaPath.empty() ? StageMetaPath(entry.stagePath) : entry.metaPath;
  StageMeta persisted;
  if (LoadStageMetaFile(metaPath, &persisted) &&
      IsSamePath(persisted.stagePath, entry.stagePath)) {
    return persisted;
  }
  if (RegularFileExistsWin32(metaPath))
    return {};
  StageMeta meta;
  meta.kind = entry.kind;
  meta.stagePath = entry.stagePath;
  meta.metaPath = metaPath;
  meta.destPath = entry.destPath;
  meta.targetPath = entry.targetPath;
  meta.revision = entry.revision;
  return meta;
}

bool WriteStageMetaToDestinationOnWorker(const StageMeta &meta,
                                         const std::filesystem::path &observationRoot,
                                         std::wstring *outErr = nullptr) {
  if (meta.destPath.empty()) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_invalid");
    TraceSaveFailure(L"BackgroundSave", L"dest_empty", meta.targetPath,
                     meta.stagePath, meta.destPath, outErr ? *outErr : L"");
    return false;
  }
  if (IsUnsupportedPath(meta.destPath)) {
    if (outErr)
      *outErr = localization::Text(L"file_output.stage.destination_unsupported_path");
    TraceSaveFailure(L"BackgroundSave", L"unsupported_path", meta.targetPath,
                     meta.stagePath, meta.destPath, outErr ? *outErr : L"");
    return false;
  }

  std::string bytesToWrite;
  bool deleteEmptyClrop = false;
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    std::vector<Annotation> resolved;
    if (!LoadResolvedStageAnnotationsForMeta(meta, &resolved, outErr)) {
      TraceSaveFailure(L"BackgroundSave", L"resolve_clrop_failed",
                       meta.targetPath, meta.stagePath, meta.destPath,
                       outErr ? *outErr : L"");
      return false;
    }
    deleteEmptyClrop = resolved.empty();
    if (!deleteEmptyClrop) {
      std::wstring serializeErr;
      if (!clrop_bridge::SerializeAnnotations(meta.targetPath, resolved,
                                              bytesToWrite, serializeErr)) {
        if (outErr)
          *outErr = serializeErr;
        TraceSaveFailure(L"BackgroundSave", L"serialize_clrop_failed",
                         meta.targetPath, meta.stagePath, meta.destPath,
                         serializeErr);
        return false;
      }
    }
  } else if (meta.kind == file_output::StagedDiffKind::Note) {
    ResolvedNoteStageData resolved;
    if (!LoadResolvedStageNoteDataForMeta(meta, &resolved, outErr)) {
      TraceSaveFailure(L"BackgroundSave", L"resolve_note_failed",
                       meta.targetPath, meta.stagePath, meta.destPath,
                       outErr ? *outErr : L"");
      return false;
    }
    bytesToWrite = std::move(resolved.resolvedBytes);
  } else {
    auto stageBytes = ReadFileBytes(meta.stagePath);
    if (!stageBytes.has_value()) {
      if (outErr)
        *outErr = localization::Text(L"file_output.stage.stage_read_failed");
      TraceSaveFailure(L"BackgroundSave", L"read_stage_failed", meta.targetPath,
                       meta.stagePath, meta.destPath, outErr ? *outErr : L"");
      return false;
    }
    bytesToWrite = std::move(*stageBytes);
  }

  NotePersistenceCommitPlan notePersistence;
  if (meta.kind == file_output::StagedDiffKind::Note &&
      !PrepareNotePersistenceCommit(meta, bytesToWrite, &notePersistence,
                                    outErr)) {
    TraceSaveFailure(L"BackgroundSave", L"note_revision_conflict",
                     meta.targetPath, meta.stagePath, meta.destPath,
                     outErr ? *outErr : L"");
    return false;
  }

  std::filesystem::path backupMetaPath;
  std::wstring backupErr;
  if (!notePersistence.destinationAlreadyWritten &&
      !CreateBackupIfNeeded(meta.kind, meta.destPath, nullptr, &backupMetaPath,
                            &backupErr)) {
    if (outErr)
      *outErr = backupErr;
    TraceSaveFailure(L"BackgroundSave", L"backup_failed", meta.targetPath,
                     meta.stagePath, meta.destPath, backupErr);
    return false;
  }

  std::wstring writeErr;
  if (!notePersistence.destinationAlreadyWritten) {
    if (!DestinationStillMatchesStageObservation(meta, &writeErr)) {
      if (outErr)
        *outErr = writeErr;
      TraceSaveFailure(L"BackgroundSave", L"destination_generation_conflict",
                       meta.targetPath, meta.stagePath, meta.destPath, writeErr);
      return false;
    }
    const bool writeOk = deleteEmptyClrop
        ? DeleteResolvedEmptyClropDestination(meta, &writeErr)
        : AtomicWriteVerified(meta.destPath, bytesToWrite, observationRoot, &writeErr);
    if (!writeOk) {
      if (outErr)
        *outErr = writeErr;
      TraceSaveFailure(L"BackgroundSave",
                       deleteEmptyClrop ? L"delete_empty_clrop_failed"
                                        : L"atomic_write_verify_failed",
                       meta.targetPath, meta.stagePath, meta.destPath, writeErr);
      return false;
    }
  }
  if (meta.kind == file_output::StagedDiffKind::Note &&
      notePersistence.persistenceCommitRequired &&
      !note::CommitRuntimeNotePersistence(
          notePersistence.noteId, notePersistence.expectedBaseRevision,
          notePersistence.committedRevision, notePersistence.contentFingerprint,
          &writeErr)) {
    if (outErr)
      *outErr = writeErr;
    TraceSaveFailure(L"BackgroundSave", L"note_revision_commit_failed",
                     meta.targetPath, meta.stagePath, meta.destPath, writeErr);
    return false;
  }
  if (!backupMetaPath.empty()) {
    TrimBackupGenerationsForDestination(meta.kind, meta.destPath, backupMetaPath);
  }
  return true;
}

void CleanupIntegratedStageOnUiThread(
    const file_output::StagedDiffEntry &entry) {
  const StageMeta meta = StageMetaFromEntry(entry);
  const auto latest = FindLatestStageMeta(meta.kind, meta.targetPath);
  const bool integratedWasLatest =
      latest.has_value() && IsSamePath(latest->stagePath, meta.stagePath);

  RemoveStageAndMeta(meta.stagePath);
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    DiscardAnnotJournalSegmentsForBase(meta.targetPath,
                                       meta.revision.value_or(0));
  } else if (meta.kind == file_output::StagedDiffKind::Note) {
    DiscardNoteStageArtifactsForStage(meta.stagePath);
  }
  if (integratedWasLatest) {
    if (meta.kind == file_output::StagedDiffKind::Note) {
      file_output::DiscardOtherStagedNoteFilesFor(meta.targetPath, {});
    } else {
      file_output::DiscardOtherStagedClropFilesForPdf(meta.targetPath, {});
    }
  }
  if (meta.kind == file_output::StagedDiffKind::Clrop) {
    InvalidateAnnotHistoryForPath(meta.destPath.wstring());
  } else if (meta.kind == file_output::StagedDiffKind::Note) {
    AddIntegratedCurrentNoteToListIfNeeded(g_hMainWnd, meta.targetPath);
    RefreshCurrentNotePersistenceIdentity(meta.targetPath);
  }
}

bool StageDeferredCurrentNoteForExplicitSave(HWND owner) {
  if (!g_currentNotePath.empty())
    return true;
  if (g_currentSessionPath.empty())
    return true;
  if (!SynchronizeActiveNoteEditorToKernel(owner)) {
    TraceSaveFailure(L"StageSave", L"deferred_note_editor_sync_failed",
                     g_currentNotePath);
    ShowImeBlockedSaveNotice(owner, true);
    return false;
  }
  if (!EnsureCurrentNotePathForStageImpl(owner)) {
    TraceSaveFailure(L"StageSave", L"deferred_note_explicit_path_failed",
                     g_currentNotePath);
    return false;
  }

  note::SnapshotIdentity editorIdentity;
  const std::string editorBytes = CaptureCurrentNoteBytes(&editorIdentity);
  if (DiscardDeferredEmptyNotePersistenceIfNeeded(owner, g_currentNotePath,
                                                  editorBytes)) {
    return true;
  }
  std::wstring err;
  bool hasLatestStage = false;
  const PersistedSnapshotMatch match = MatchNoteBytesToPersistedState(
      g_currentNotePath, editorBytes, &hasLatestStage);
  if (match != PersistedSnapshotMatch::None) {
    if (match == PersistedSnapshotMatch::Stage) {
      const auto latest = FindLatestStageMeta(file_output::StagedDiffKind::Note,
                                              g_currentNotePath);
      if (latest.has_value() &&
          !UpdateStageMetaContentIdentity(*latest, editorIdentity, editorBytes,
                                          &err)) {
        TraceSaveFailure(L"StageSave", L"deferred_note_identity_commit_failed",
                         g_currentNotePath, latest->stagePath, latest->destPath,
                         err);
        ShowStageMessageDialog(
            owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
        return false;
      }
    }
    g_noteDirty = false;
    g_noteNeedsIntegrate = hasLatestStage;
    RecordPersistedNoteEditorLength();
    ResetNoteStageEditTracking();
    ClearCurrentNoteEditorModifiedFlag(g_currentNotePath);
    file_output::NotifyAutoIntegrateStageSaved(owner);
    file_output::ConfigureAutoStageSaveScheduling(owner);
    RefreshDirtyUi(owner);
    return true;
  }

  auto meta = StageNoteSnapshotWithBytes(g_currentNotePath, editorBytes,
                                         &editorIdentity, &err);
  if (!meta.has_value()) {
    TraceSaveFailure(L"StageSave", L"deferred_note_explicit_checkpoint_failed",
                     g_currentNotePath, {}, {}, err);
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
    return false;
  }
  file_output::DiscardOtherStagedNoteFilesFor(g_currentNotePath,
                                              meta->stagePath);
  g_noteDirty = false;
  g_noteNeedsIntegrate = true;
  RecordPersistedNoteEditorLength();
  ResetNoteStageEditTracking();
  ClearCurrentNoteEditorModifiedFlag(g_currentNotePath);
  file_output::NotifyAutoIntegrateStageSaved(owner);
  file_output::ConfigureAutoStageSaveScheduling(owner);
  RefreshDirtyUi(owner);
  return true;
}

} // namespace

namespace file_output {

bool EnsureCurrentNotePathForStage(HWND owner) {
  return EnsureCurrentNotePathForStageImpl(owner);
}

bool SaveNoteFile(HWND owner) {
  SaveOperationGuard guard;
  ScopedBatchSaveUiRefresh batchUi(owner);
  if (g_currentNotePath.empty()) {
    ShowStageSoftNotice(owner,
                        localization::Text(L"file_output.stage.eb5c57ff8257"),
                        SoftNoticeKind::Warning);
    return false;
  }
  if (!SynchronizeActiveNoteEditorToKernel(owner)) {
    ShowImeBlockedSaveNotice(owner, true);
    return false;
  }
  if (!SaveNoteIfDirty(owner)) {
    return false;
  }

  const auto latestStage =
      FindLatestStageMeta(StagedDiffKind::Note, g_currentNotePath);
  if (!latestStage.has_value()) {
    g_noteDirty = false;
    g_noteNeedsIntegrate = false;
    RecordPersistedNoteEditorLength();
    ResetNoteStageEditTracking();
    ClearCurrentNoteEditorModifiedFlag(g_currentNotePath);
    RefreshCurrentNoteFileSnapshot();
    ClearCurrentNoteUndoHistory();
    RefreshDirtyUi(owner);
    return true;
  }

  std::wstring err;
  if (!IntegrateStageMetaToDestination(owner, *latestStage,
                                       /*discardOtherIfLatest=*/true, &err)) {
    ShowStageMessageDialog(owner, localization::Text(L"file_output.stage.650ae0a61de3"),
                           err);
    return false;
  }
  g_noteDirty = false;
  g_noteNeedsIntegrate = false;
  RecordPersistedNoteEditorLength();
  ResetNoteStageEditTracking();
  ClearCurrentNoteEditorModifiedFlag(g_currentNotePath);
  RefreshCurrentNoteFileSnapshot();
  ClearCurrentNoteUndoHistory();
  RefreshDirtyUi(owner);
  return true;
}

bool SaveNoteIfDirty(HWND owner) {
  open_work::Record(open_work::Kind::NoteStageCheck);
  const ULONGLONG saveStartTick = preview_trace::TickNow();
  SaveOperationGuard guard;
  // Saving is an observation boundary. Reconcile a deferred RichEdit or IME
  // mutation before consulting dirty state so every save and switch sees the
  // same document kernel as undo/redo.
  if (!SynchronizeActiveNoteEditorToKernel(owner)) {
    TraceSaveFailure(L"StageSave", L"note_editor_sync_failed",
                     g_currentNotePath);
    ShowImeBlockedSaveNotice(owner, true);
    return false;
  }
  if (g_currentNotePath.empty() && !g_noteDirty)
    return true;
  if (g_currentNotePath.empty() && !EnsureCurrentNotePathForStageImpl(owner)) {
    TraceSaveFailure(L"StageSave", L"deferred_note_path_failed",
                     g_currentNotePath);
    return false;
  }
  if (!g_noteDirty) {
    bool reprotect = false;
    if (g_noteNeedsIntegrate) {
      const std::string editorBytes = CaptureCurrentNoteBytes();
      if (DiscardDeferredEmptyNotePersistenceIfNeeded(owner, g_currentNotePath,
                                                      editorBytes)) {
        return true;
      }
      auto currentBytes =
          ReadFileBytes(std::filesystem::path(g_currentNotePath));
      if ((!currentBytes.has_value() || *currentBytes != editorBytes) &&
          !FindLatestStageMeta(file_output::StagedDiffKind::Note,
                               g_currentNotePath)
               .has_value()) {
        // REC-05: the checkpoint disappeared after it was written (external
        // deletion). The editor still holds the change, so write a new
        // checkpoint from memory instead of reporting nothing to save.
        preview_trace::Append(L"StageSave", L"note_stage_missing_reprotect");
        g_noteDirty = true;
        reprotect = true;
      } else if (currentBytes.has_value() && *currentBytes == editorBytes) {
        auto latestStage = FindLatestStageMeta(
            file_output::StagedDiffKind::Note, g_currentNotePath);
        if (latestStage.has_value()) {
          DiscardStagedDiff(latestStage->stagePath);
        }
        DiscardRedundantStagedNoteFilesMatchingOriginal(g_currentNotePath);
        g_noteNeedsIntegrate =
            FindLatestStageMeta(file_output::StagedDiffKind::Note,
                                g_currentNotePath)
                .has_value();
        ClearCurrentNoteEditorModifiedFlag(g_currentNotePath);
      }
    }
    if (!reprotect) {
      ConfigureAutoStageSaveScheduling(owner);
      return true;
    }
  }
  auto prepared = PrepareNoteStageSnapshotFromCurrentState();
  if (!prepared.has_value()) {
    TraceSaveFailure(L"StageSave", L"prepare_note_snapshot_failed",
                     g_currentNotePath);
    if (!g_lastNoteTextEncodingError.empty()) {
      ShowStageMessageDialog(owner, localization::Text(L"file_output.stage.650ae0a61de3"),
                             g_lastNoteTextEncodingError, SoftNoticeKind::Warning);
    }
    return false;
  }
  if (DiscardDeferredEmptyNotePersistenceIfNeeded(owner, prepared->targetPath,
                                                  prepared->bytes)) {
    return true;
  }

  std::wstring err;
  bool hasLatestStage = false;
  const PersistedSnapshotMatch match = MatchNoteBytesToPersistedState(
      prepared->targetPath, prepared->bytes, &hasLatestStage);
  if (match != PersistedSnapshotMatch::None) {
    if (match == PersistedSnapshotMatch::Stage) {
      const auto latest = FindLatestStageMeta(file_output::StagedDiffKind::Note,
                                              prepared->targetPath);
      if (latest.has_value() &&
          !UpdateStageMetaContentIdentity(*latest, prepared->identity,
                                          prepared->bytes, &err)) {
        TraceSaveFailure(L"StageSave", L"note_identity_commit_failed",
                         prepared->targetPath, latest->stagePath,
                         latest->destPath, err);
        ShowStageMessageDialog(
            owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
        return false;
      }
    }
    if (match == PersistedSnapshotMatch::Original) {
      if (hasLatestStage && g_noteNeedsIntegrate) {
        auto latestStage = FindLatestStageMeta(
            file_output::StagedDiffKind::Note, prepared->targetPath);
        if (latestStage.has_value()) {
          DiscardStagedDiff(latestStage->stagePath);
        }
      }
      DiscardRedundantStagedNoteFilesMatchingOriginal(prepared->targetPath);
      hasLatestStage = FindLatestStageMeta(file_output::StagedDiffKind::Note,
                                           prepared->targetPath)
                           .has_value();
    }
    g_noteDirty = false;
    g_noteNeedsIntegrate = hasLatestStage;
    RecordPersistedNoteEditorLength();
    ResetNoteStageEditTracking();
    ClearCurrentNoteEditorModifiedFlag(prepared->targetPath);
    NotifyAutoIntegrateStageSaved(owner);
    ConfigureAutoStageSaveScheduling(owner);
    RefreshDirtyUi(owner);
    return true;
  }

  const auto latestStage = FindLatestStageMeta(
      file_output::StagedDiffKind::Note, prepared->targetPath);
  if (latestStage.has_value()) {
    NoteStageEditPlan editPlan;
    if (TryBuildNoteStageEditPlan(*latestStage, prepared->bytes, &editPlan) &&
        ApplyNoteStageEditPlan(editPlan, &err)) {
      if (!UpdateStageMetaContentIdentity(editPlan.meta, prepared->identity,
                                          prepared->bytes, &err)) {
        TraceSaveFailure(L"StageSave", L"note_edit_identity_commit_failed",
                         prepared->targetPath, latestStage->stagePath,
                         latestStage->destPath, err);
        ShowStageMessageDialog(
            owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
        return false;
      }
      g_noteDirty = false;
      g_noteNeedsIntegrate = true;
      RecordPersistedNoteEditorLength();
      ResetNoteStageEditTracking();
      ClearCurrentNoteEditorModifiedFlag(prepared->targetPath);
      NotifyAutoIntegrateStageSaved(owner);
      ConfigureAutoStageSaveScheduling(owner);
      RefreshDirtyUi(owner);
      return true;
    }
    if (!err.empty()) {
      TraceSaveFailure(L"StageSave", L"note_edit_journal_failed",
                       prepared->targetPath, latestStage->stagePath,
                       latestStage->destPath, err);
      ShowStageMessageDialog(
          owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
      return false;
    }

    NoteStageAppendPlan plan;
    if (TryBuildNoteStageAppendPlan(*latestStage, prepared->bytes, &plan) &&
        ApplyNoteStageAppendPlan(plan, &err)) {
      if (!UpdateStageMetaContentIdentity(plan.meta, prepared->identity,
                                          prepared->bytes, &err)) {
        TraceSaveFailure(L"StageSave", L"note_append_identity_commit_failed",
                         prepared->targetPath, latestStage->stagePath,
                         latestStage->destPath, err);
        ShowStageMessageDialog(
            owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
        return false;
      }
      g_noteDirty = false;
      g_noteNeedsIntegrate = true;
      RecordPersistedNoteEditorLength();
      ResetNoteStageEditTracking();
      ClearCurrentNoteEditorModifiedFlag(prepared->targetPath);
      NotifyAutoIntegrateStageSaved(owner);
      ConfigureAutoStageSaveScheduling(owner);
      RefreshDirtyUi(owner);
      return true;
    }
    if (!err.empty()) {
      TraceSaveFailure(L"StageSave", L"note_append_failed",
                       prepared->targetPath, latestStage->stagePath,
                       latestStage->destPath, err);
      ShowStageMessageDialog(
          owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
      return false;
    }
  }

  auto meta = StageNoteSnapshotWithBytes(prepared->targetPath, prepared->bytes,
                                         &prepared->identity, &err);
  if (!meta.has_value()) {
    TraceSaveFailure(L"StageSave", L"note_checkpoint_failed",
                     prepared->targetPath, {}, {}, err);
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.ae847b4a0d43"), err);
    return false;
  }
  DiscardOtherStagedNoteFilesFor(prepared->targetPath, meta->stagePath);
  g_noteDirty = false;
  g_noteNeedsIntegrate = true;
  RecordPersistedNoteEditorLength();
  ResetNoteStageEditTracking();
  ClearCurrentNoteEditorModifiedFlag(prepared->targetPath);
  NotifyAutoIntegrateStageSaved(owner);
  ConfigureAutoStageSaveScheduling(owner);
  RefreshDirtyUi(owner);
  preview_trace::Append(L"StageSave",
                        L"note_end elapsed_ms=" +
                            preview_trace::ElapsedMs(saveStartTick));
  return true;
}

bool SaveAnnotationsIfDirty(HWND owner) {
  const ULONGLONG saveStartTick = preview_trace::TickNow();
  SaveOperationGuard guard;
  const std::wstring pdfPath = CurrentLogicalPdfPath();
  TraceAnnotStageTiming(L"begin dirty=" + preview_trace::Bool(g_annotsDirty) +
                            L" editingText=" +
                            preview_trace::Bool(g_pdf.editingText),
                        saveStartTick, saveStartTick, pdfPath, g_annots.size());
  if (pdfPath.empty()) {
    TraceAnnotStageTiming(L"skip=no_pdf_path", saveStartTick, saveStartTick,
                          pdfPath, g_annots.size());
    return true;
  }
  if (IsAnnotationSaveBlockedByIme()) {
    TraceAnnotStageTiming(L"abort=ime_blocked", saveStartTick, saveStartTick,
                          pdfPath, g_annots.size());
    TraceSaveFailure(L"StageSave", L"annot_ime_blocked", pdfPath);
    ShowImeBlockedSaveNotice(owner, false);
    return false;
  }
  if (!g_annotsDirty && !g_pdf.editingText) {
    if (g_annotsNeedsIntegrate &&
        !FindLatestStageMeta(StagedDiffKind::Clrop, pdfPath).has_value()) {
      // REC-05: the checkpoint disappeared after it was written (external
      // deletion). Re-protect the in-memory annotations; the snapshot path
      // below drops the pending flag if they match the original.
      TraceAnnotStageTiming(L"reprotect=stage_missing", saveStartTick,
                            saveStartTick, pdfPath, g_annots.size());
      g_annotsDirty = true;
    } else {
      TraceAnnotStageTiming(L"skip=clean", saveStartTick, saveStartTick,
                            pdfPath, g_annots.size());
      ConfigureAutoStageSaveScheduling(owner);
      return true;
    }
  }

  std::wstring err;
  ULONGLONG stepStartTick = preview_trace::TickNow();
  const auto precisionStage = FindLatestStageMeta(StagedDiffKind::Clrop, pdfPath);
  if (precisionStage && !annot_stage_replay::IsCheckpointPrecision(precisionStage->annotationNumericPrecision)) {
    // Do not turn an unsupported checkpoint into a new snapshot or discard its
    // journals through the match-to-original fallback. Keep dirty/pending state.
    err = localization::Text(L"file_output.stage.annotation_stage_metadata_invalid");
    ShowStageMessageDialog(owner, localization::Text(L"file_output.stage.98d4f8e406e9"), err);
    return false;
  }
  const bool strongValidated =
      EnsureFastLoadedAnnotationsStrongValidatedBeforeSave(owner, pdfPath,
                                                           &err);
  TraceAnnotStageTiming(L"after_strong_validation ok=" +
                            preview_trace::Bool(strongValidated),
                        stepStartTick, saveStartTick, pdfPath, g_annots.size());
  if (!strongValidated) {
    return false;
  }

  stepStartTick = preview_trace::TickNow();
  const bool journalAppended = TryAppendPendingAnnotJournal(pdfPath, &err);
  TraceAnnotStageTiming(L"after_journal_append appended=" +
                            preview_trace::Bool(journalAppended),
                        stepStartTick, saveStartTick, pdfPath, g_annots.size());
  if (journalAppended) {
    g_annotsDirty = false;
    g_annotsNeedsIntegrate = true;
    g_preparedAnnotStageSnapshot.reset();
    ClearPendingAnnotStageCommands(pdfPath);
    NotifyAutoIntegrateStageSaved(owner);
    ConfigureAutoStageSaveScheduling(owner);
    RefreshDirtyUi(owner);
    TraceAnnotStageTiming(L"end journal_appended", saveStartTick, saveStartTick,
                          pdfPath, g_annots.size());
    return true;
  }
  if (!err.empty()) {
    TraceSaveFailure(L"StageSave", L"annot_journal_append_failed", pdfPath, {},
                     {}, err);
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.98d4f8e406e9"), err);
    return false;
  }

  stepStartTick = preview_trace::TickNow();
  auto prepared = ReusePreparedAnnotStageSnapshotIfFresh();
  std::wstring snapshotSource = L"reused";
  if (!prepared.has_value()) {
    snapshotSource = L"prepared";
    prepared = PrepareAnnotStageSnapshotFromCurrentState(&err);
  }
  TraceAnnotStageTiming(L"after_prepare_snapshot source=" + snapshotSource +
                            L" ok=" + preview_trace::Bool(prepared.has_value()),
                        stepStartTick, saveStartTick, pdfPath,
                        prepared.has_value() ? prepared->annotations.size()
                                             : g_annots.size());
  if (!prepared.has_value()) {
    if (!err.empty()) {
      TraceSaveFailure(L"StageSave", L"prepare_annot_snapshot_failed", pdfPath,
                       {}, {}, err);
      ShowStageMessageDialog(
          owner, localization::Text(L"file_output.stage.98d4f8e406e9"),
          err);
      return false;
    }
    ConfigureAutoStageSaveScheduling(owner);
    return true;
  }

  bool hasLatestStage = false;
  stepStartTick = preview_trace::TickNow();
  const PersistedSnapshotMatch match = MatchAnnotationSnapshotToPersistedState(
      prepared->targetPath, prepared->annotations, &hasLatestStage);
  TraceAnnotStageTiming(L"after_match_persisted match=" +
                            std::to_wstring(static_cast<int>(match)) +
                            L" hasLatestStage=" +
                            preview_trace::Bool(hasLatestStage),
                        stepStartTick, saveStartTick, prepared->targetPath,
                        prepared->annotations.size());
  if (match != PersistedSnapshotMatch::None) {
    if (match == PersistedSnapshotMatch::Original) {
      if (hasLatestStage && g_annotsNeedsIntegrate) {
        auto latestStage = FindLatestStageMeta(
            file_output::StagedDiffKind::Clrop, prepared->targetPath);
        if (latestStage.has_value()) {
          DiscardStagedDiff(latestStage->stagePath);
        }
      }
      DiscardRedundantStagedClropFilesMatchingOriginal(prepared->targetPath);
      hasLatestStage = FindLatestStageMeta(file_output::StagedDiffKind::Clrop,
                                           prepared->targetPath)
                           .has_value();
      ClearPendingAnnotStageCommands(prepared->targetPath);
    }
    g_annotsDirty = false;
    g_annotsNeedsIntegrate = hasLatestStage;
    g_preparedAnnotStageSnapshot.reset();
    NotifyAutoIntegrateStageSaved(owner);
    ConfigureAutoStageSaveScheduling(owner);
    RefreshDirtyUi(owner);
    TraceAnnotStageTiming(L"end matched_persisted", saveStartTick,
                          saveStartTick, prepared->targetPath,
                          prepared->annotations.size());
    return true;
  }

  stepStartTick = preview_trace::TickNow();
  auto meta = StageAnnotationCheckpointWithData(prepared->targetPath,
                                                prepared->annotations, &err);
  TraceAnnotStageTiming(L"after_checkpoint ok=" +
                            preview_trace::Bool(meta.has_value()),
                        stepStartTick, saveStartTick, prepared->targetPath,
                        prepared->annotations.size());
  if (!meta.has_value()) {
    TraceSaveFailure(L"StageSave", L"annot_checkpoint_failed",
                     prepared->targetPath, {}, {}, err);
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.98d4f8e406e9"), err);
    return false;
  }
  stepStartTick = preview_trace::TickNow();
  DiscardAnnotJournalSegmentsForTarget(prepared->targetPath);
  TraceAnnotStageTiming(L"after_discard_journal", stepStartTick, saveStartTick,
                        prepared->targetPath, prepared->annotations.size());
  g_annotsDirty = false;
  g_annotsNeedsIntegrate = true;
  g_preparedAnnotStageSnapshot.reset();
  ClearPendingAnnotStageCommands(prepared->targetPath);
  NotifyAutoIntegrateStageSaved(owner);
  ConfigureAutoStageSaveScheduling(owner);
  RefreshDirtyUi(owner);
  TraceAnnotStageTiming(L"end checkpoint_saved", saveStartTick, saveStartTick,
                        prepared->targetPath, prepared->annotations.size());
  preview_trace::Append(L"StageSave",
                        L"annot_end elapsed_ms=" +
                            preview_trace::ElapsedMs(saveStartTick));
  return true;
}

bool PreserveUnsavedChangesForSystemEndSession(HWND owner) noexcept {
  ScopedSystemEndSessionStageSave silentScope;
  try {
    // Do not call RunSaveAndIntegrateTransaction here: WM_ENDSESSION may be
    // followed by termination immediately, so originals must remain untouched.
    const bool noteOk = SaveNoteIfDirty(owner);
    const bool annotOk = SaveAnnotationsIfDirty(owner);
    preview_trace::Append(
        L"SystemEndSessionStage",
        L"note_ok=" + preview_trace::Bool(noteOk) +
            L" annot_ok=" + preview_trace::Bool(annotOk));
    return noteOk && annotOk;
  } catch (...) {
    preview_trace::Append(L"SystemEndSessionStage", L"exception");
    return false;
  }
}

void ConfigureNoteStageSaveScheduling(HWND owner) {
  if (g_systemEndSessionStageSave) return;
  HWND target = NoticeOwner(owner);
  if (!target)
    return;

  if (!g_noteDirty ||
      (g_currentNotePath.empty() && g_currentSessionPath.empty())) {
    ResetNoteStageEditTracking();
    KillTimer(target, kNoteStageSaveTimerId);
    return;
  }

  const UINT delayMs = ComputeNoteStageDelayMs();
  if (delayMs > 0) {
    SetTimer(target, kNoteStageSaveTimerId, delayMs, nullptr);
    return;
  }
  KillTimer(target, kNoteStageSaveTimerId);
}

void ConfigureAutoStageSaveScheduling(HWND owner) {
  if (g_systemEndSessionStageSave) return;
  HWND target = NoticeOwner(owner);
  if (!target)
    return;

  ConfigureNoteStageSaveScheduling(target);

  if (!HasPendingAutoStageWork() || !UsesAutoStageTimerMode()) {
    ResetAutoStageEditTracking();
    KillTimer(target, kAutoSaveTimerId);
    KillTimer(target, kAutoSaveExecuteTimerId);
    ClearPreparedAutoStageSnapshots();
    return;
  }

  const UINT delayMs = ComputeAutoStageDelayMs();
  if (delayMs > 0) {
    SetTimer(target, kAutoSaveTimerId, delayMs, nullptr);
    return;
  }
  KillTimer(target, kAutoSaveTimerId);
}

void NotifyNoteStageEdit(HWND owner) {
  if (HWND target = NoticeOwner(owner))
    KillTimer(target, kAutoIntegrateTimerId);
  if (g_currentNotePath.empty() && g_currentSessionPath.empty())
    return;
  g_noteStageLastEditTick = GetTickCount64();
  if (!g_noteStagePersistedCharCountKnown &&
      HasCurrentNoteEditorForPath(g_currentNotePath)) {
    g_noteStagePersistedCharCount = CurrentNoteEditorCharCount();
    g_noteStagePersistedCharCountKnown = true;
  }
  ConfigureAutoStageSaveScheduling(owner);
}

void ResetNoteStageSaveTracking(HWND owner) {
  RecordPersistedNoteEditorLength();
  ResetNoteStageEditTracking();
  ConfigureAutoStageSaveScheduling(owner);
}

void NotifyAutoStageSaveStep(HWND owner) {
  if (HWND target = NoticeOwner(owner))
    KillTimer(target, kAutoIntegrateTimerId);
  if (!UsesAutoStageTimerMode())
    return;
  NoteAutoStageEditActivity();
  ConfigureAutoStageSaveScheduling(owner);
}

void ScheduleAutoStageSaveRetry(HWND owner) {
  HWND target = NoticeOwner(owner);
  if (!target)
    return;
  KillTimer(target, kAutoSaveExecuteTimerId);
  SetTimer(target, kAutoSaveTimerId, kAutoStageRetryDelayMs, nullptr);
}

void HandleNoteStageSaveTimer(HWND owner) {
  HWND target = NoticeOwner(owner);
  if (target)
    KillTimer(target, kNoteStageSaveTimerId);
  if (!g_noteDirty ||
      (g_currentNotePath.empty() && g_currentSessionPath.empty())) {
    ConfigureAutoStageSaveScheduling(owner);
    return;
  }
  if (IsNoteImeComposing() || IsNoteTyping()) {
    ConfigureAutoStageSaveScheduling(owner);
    return;
  }
  if (!file_output::SaveNoteIfDirty(owner) && target) {
    TraceSaveFailure(L"AutoStage", L"note_timer_save_failed_retry",
                     g_currentNotePath);
    SetTimer(target, kNoteStageSaveTimerId, kAutoStageRetryDelayMs, nullptr);
  }
}

void HandleAutoStageSaveTimer(HWND owner) {
  HWND target = NoticeOwner(owner);
  if (target)
    KillTimer(target, kAutoSaveTimerId);
  if (!HasPendingAutoStageWork()) {
    ConfigureAutoStageSaveScheduling(owner);
    return;
  }
  if (ShouldDeferBackgroundSaveForActiveInput()) {
    if (target)
      SetTimer(target, kAutoSaveTimerId, kAutoStageBlockedPollDelayMs, nullptr);
    return;
  }
  if (!PrepareDeferredAutoStageSnapshots(owner)) {
    TraceSaveFailure(L"AutoStage", L"prepare_deferred_snapshot_failed",
                     CurrentLogicalPdfPath());
    ScheduleAutoStageSaveRetry(owner);
    return;
  }
  if (target)
    SetTimer(target, kAutoSaveExecuteTimerId, kAutoStageDeferredWriteDelayMs,
             nullptr);
}

void HandleDeferredAutoStageSaveTimer(HWND owner) {
  HWND target = NoticeOwner(owner ? owner : g_preparedAutoStageOwner);
  if (target)
    KillTimer(target, kAutoSaveExecuteTimerId);
  if (ShouldDeferBackgroundSaveForActiveInput()) {
    if (target)
      SetTimer(target, kAutoSaveExecuteTimerId, kAutoStageBlockedPollDelayMs,
               nullptr);
    return;
  }
  if (HasPendingAutoStageWork() &&
      CurrentEditRevision() != g_preparedAutoStageRevision) {
    if (!PrepareDeferredAutoStageSnapshots(target)) {
      TraceSaveFailure(L"AutoStage", L"refresh_deferred_snapshot_failed",
                       CurrentLogicalPdfPath());
      ScheduleAutoStageSaveRetry(target);
      return;
    }
    if (target)
      SetTimer(target, kAutoSaveExecuteTimerId, kAutoStageDeferredWriteDelayMs,
               nullptr);
    return;
  }
  if (!g_preparedAnnotStageSnapshot.has_value()) {
    if (g_annotsDirty) {
      if (!file_output::SaveAnnotationsIfDirty(target)) {
        TraceSaveFailure(L"AutoStage", L"direct_annot_save_failed_retry",
                         CurrentLogicalPdfPath());
        ScheduleAutoStageSaveRetry(target);
      }
      return;
    }
    ConfigureAutoStageSaveScheduling(target);
    return;
  }

  SaveOperationGuard guard;
  bool ok = true;
  bool uiNeedsRefresh = false;

  if (ok && g_preparedAnnotStageSnapshot.has_value()) {
    std::wstring err;
    if (!EnsureFastLoadedAnnotationsStrongValidatedBeforeSave(
            target, g_preparedAnnotStageSnapshot->targetPath, &err)) {
      ok = false;
    }
  }

  if (ok && g_preparedAnnotStageSnapshot.has_value()) {
    std::wstring err;
    bool hasLatestStage = false;
    const PersistedSnapshotMatch match =
        MatchAnnotationSnapshotToPersistedState(
            g_preparedAnnotStageSnapshot->targetPath,
            g_preparedAnnotStageSnapshot->annotations, &hasLatestStage);
    if (match != PersistedSnapshotMatch::None) {
      if (match == PersistedSnapshotMatch::Original) {
        if (hasLatestStage && g_annotsNeedsIntegrate) {
          auto latestStage =
              FindLatestStageMeta(file_output::StagedDiffKind::Clrop,
                                  g_preparedAnnotStageSnapshot->targetPath);
          if (latestStage.has_value()) {
            DiscardStagedDiff(latestStage->stagePath);
          }
        }
        DiscardRedundantStagedClropFilesMatchingOriginal(
            g_preparedAnnotStageSnapshot->targetPath);
        hasLatestStage =
            FindLatestStageMeta(file_output::StagedDiffKind::Clrop,
                                g_preparedAnnotStageSnapshot->targetPath)
                .has_value();
        ClearPendingAnnotStageCommands(
            g_preparedAnnotStageSnapshot->targetPath);
      }
      if (CurrentLogicalPdfPath() == g_preparedAnnotStageSnapshot->targetPath) {
        g_annotsDirty = false;
        g_annotsNeedsIntegrate = hasLatestStage;
        uiNeedsRefresh = true;
      }
    } else {
      auto meta = StageAnnotationCheckpointWithData(
          g_preparedAnnotStageSnapshot->targetPath,
          g_preparedAnnotStageSnapshot->annotations, &err);
      if (!meta.has_value()) {
        TraceSaveFailure(L"AutoStage", L"deferred_annot_checkpoint_failed",
                         g_preparedAnnotStageSnapshot->targetPath, {}, {}, err);
        ShowStageMessageDialog(
            target, localization::Text(L"file_output.stage.98d4f8e406e9"),
            err);
        ok = false;
      } else {
        DiscardAnnotJournalSegmentsForTarget(
            g_preparedAnnotStageSnapshot->targetPath);
        ClearPendingAnnotStageCommands(
            g_preparedAnnotStageSnapshot->targetPath);
      }
      if (ok &&
          CurrentLogicalPdfPath() == g_preparedAnnotStageSnapshot->targetPath) {
        g_annotsDirty = false;
        g_annotsNeedsIntegrate = true;
        uiNeedsRefresh = true;
      }
    }
  }

  if (!ok) {
    TraceSaveFailure(L"AutoStage", L"deferred_write_failed_retry",
                     CurrentLogicalPdfPath());
    ScheduleAutoStageSaveRetry(target);
    return;
  }

  ClearPreparedAutoStageSnapshots();
  NotifyAutoIntegrateStageSaved(target);
  ConfigureAutoStageSaveScheduling(target);
  if (uiNeedsRefresh) {
    RefreshDirtyUi(target);
  }
}

bool PrepareStagedDiffsForSwitch(HWND owner) {
  // Switching must remain responsive.  Persist only the small recoverable
  // work checkpoint here; original-file integration is reserved for explicit
  // Save Work, normal exit, and pre-output processing.
  return file_output::SaveNoteIfDirty(owner) &&
         file_output::SaveAnnotationsIfDirty(owner);
}

void ScheduleIntegrateAfterSwitch(HWND owner) {
  // Kept as a call-site boundary during the transition from the former
  // automatic-integration setting.  A switch never starts original writes.
  if (HWND target = NoticeOwner(owner))
    KillTimer(target, kAutoIntegrateTimerId);
}

void ConfigureAutoIntegrateScheduling(HWND owner) {
  // Never integrate originals on a timer.  Internal checkpoints are still
  // automatic, while integration has deliberate user-visible boundaries.
  if (HWND target = NoticeOwner(owner))
    KillTimer(target, kAutoIntegrateTimerId);
}

void NotifyAutoIntegrateStageSaved(HWND owner) {
  ConfigureAutoIntegrateScheduling(owner);
}

void HandleAutoIntegrateTimer(HWND owner) {
  if (HWND target = NoticeOwner(owner))
    KillTimer(target, kAutoIntegrateTimerId);
}

bool ShouldDeferBackgroundSaveForActiveInput() {
  return IsAutoStageTimingBlocked();
}

bool IntegrateStagedNoteAndAnnotations(HWND owner) {
  const ULONGLONG startTick = preview_trace::TickNow();
  ScopedBatchSaveUiRefresh batchUi(owner);
  preview_trace::Append(
      L"IntegrateStage",
      L"begin noteDirty=" + preview_trace::Bool(g_noteDirty) +
          L" noteNeedsIntegrate=" + preview_trace::Bool(g_noteNeedsIntegrate) +
          L" annotsDirty=" + preview_trace::Bool(g_annotsDirty) +
          L" annotsNeedsIntegrate=" +
          preview_trace::Bool(g_annotsNeedsIntegrate));
  PumpSaveScrollMessages(owner);
  if (!file_output::SaveNoteIfDirty(owner)) {
    TraceSaveFailure(L"IntegrateStage", L"pre_stage_note_failed",
                     g_currentNotePath);
    return false;
  }
  PumpSaveScrollMessages(owner);
  preview_trace::Append(L"IntegrateStage",
                        L"after_stage_note elapsed_ms=" +
                            preview_trace::ElapsedMs(startTick));
  if (!file_output::SaveAnnotationsIfDirty(owner)) {
    TraceSaveFailure(L"IntegrateStage", L"pre_stage_annot_failed",
                     CurrentLogicalPdfPath());
    return false;
  }
  PumpSaveScrollMessages(owner);
  preview_trace::Append(L"IntegrateStage",
                        L"after_stage_annotations elapsed_ms=" +
                            preview_trace::ElapsedMs(startTick));
  bool ok = true;
  auto entries = ListStagedDiffEntries();
  size_t latestCount = 0;
  size_t integratedCount = 0;
  for (const auto &entry : entries) {
    if (entry.isLatest)
      ++latestCount;
  }
  preview_trace::Append(L"IntegrateStage",
                        L"after_list entries=" +
                            std::to_wstring(entries.size()) + L" latest=" +
                            std::to_wstring(latestCount) + L" elapsed_ms=" +
                            preview_trace::ElapsedMs(startTick));
  for (const auto &entry : entries) {
    if (!entry.isLatest)
      continue;
    PumpSaveScrollMessages(owner);
    if (!IntegrateStagedDiff(owner, entry.stagePath)) {
      TraceSaveFailure(L"IntegrateStage", L"entry_failed", entry.targetPath,
                       entry.stagePath, entry.destPath);
      ok = false;
      break;
    }
    ++integratedCount;
    PumpSaveScrollMessages(owner);
  }
  ConfigureAutoIntegrateScheduling(owner);
  preview_trace::Append(L"IntegrateStage",
                        L"end ok=" + preview_trace::Bool(ok) + L" integrated=" +
                            std::to_wstring(integratedCount) + L" latest=" +
                            std::to_wstring(latestCount) + L" elapsed_ms=" +
                            preview_trace::ElapsedMs(startTick));
  return ok;
}

[[nodiscard]] static bool RunSaveAndIntegrateTransactionImpl(HWND owner, bool explicitSave) {
  const ULONGLONG startTick = preview_trace::TickNow();
  std::wstring workspaceLockError;
  WorkspaceOperationLock workspaceLock(std::filesystem::path(g_workspaceRoot), &workspaceLockError);
  if (!workspaceLock.acquired()) {
    ShowStageSoftNotice(owner,
                        localization::Text(L"file_output.stage.3eadb65a6c46"),
                        SoftNoticeKind::Warning);
    return false;
  }
  uint64_t snapshotRevision = 0;
  if (!TryBeginSaveTransaction(&snapshotRevision)) {
    ShowStageSoftNotice(owner,
                        localization::Text(L"file_output.stage.08543c01da1c"),
                        SoftNoticeKind::Warning);
    return false;
  }

  bool ok = true;
  int iteration = 0;
  ScopedSaveTransactionEnd transactionEnd(owner);
  SaveOperationGuard guard;
  if (HWND statusOwner = owner ? owner : g_hMainWnd) {
    UpdateToolbarUI(statusOwner);
    RefreshStatusDisplay(statusOwner);
    RedrawWindow(statusOwner, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME | RDW_NOCHILDREN);
    UpdateWindow(statusOwner);
    GdiFlush();
  }
  PumpSaveScrollMessages(owner);
  ScopedBatchSaveUiRefresh batchUi(owner);
  for (;;) {
    ++iteration;
    PumpSaveScrollMessages(owner);
    if (explicitSave && !StageDeferredCurrentNoteForExplicitSave(owner)) {
      ok = false;
      TraceSaveFailure(L"SaveTransaction",
                       L"deferred_note_explicit_stage_failed",
                       g_currentNotePath);
      break;
    }
    ok = IntegrateStagedNoteAndAnnotations(owner);
    PumpSaveScrollMessages(owner);
    preview_trace::Append(L"SaveTransaction",
                          L"iteration=" + std::to_wstring(iteration) + L" ok=" +
                              preview_trace::Bool(ok) + L" elapsed_ms=" +
                              preview_trace::ElapsedMs(startTick));
    if (!ok) {
      TraceSaveFailure(L"SaveTransaction", L"iteration_failed",
                       CurrentLogicalPdfPath());
      break;
    }
    if (!ShouldRunQueuedSaveTransaction(snapshotRevision))
      break;
    snapshotRevision = CurrentEditRevision();
  }
  preview_trace::Append(L"SaveTransaction",
                        L"end ok=" + preview_trace::Bool(ok) + L" iterations=" +
                            std::to_wstring(iteration) + L" elapsed_ms=" +
                            preview_trace::ElapsedMs(startTick));
  return ok;
}

bool RunSaveAndIntegrateTransaction(HWND owner) {
  return RunSaveAndIntegrateTransactionImpl(owner, true);
}

bool RunSaveAndIntegrateTransactionForExit(HWND owner) {
  // IntegrateStagedNoteAndAnnotations still calls SaveNoteIfDirty, including
  // synchronization and path allocation for a real deferred edit.
  return RunSaveAndIntegrateTransactionImpl(owner, false);
}

SaveTransactionStartResult
StartBackgroundSaveAndIntegrateTransaction(HWND owner) {
  const ULONGLONG startTick = preview_trace::TickNow();
  uint64_t snapshotRevision = 0;
  if (!TryBeginSaveTransaction(&snapshotRevision)) {
    RequestQueuedSaveTransaction();
    ShowStageSoftNotice(
        owner,
        localization::Text(L"file_output.stage.55cb5f0aad2a"),
        SoftNoticeKind::Info);
    return SaveTransactionStartResult::Failed;
  }

  EnterSaveOperation();
  auto finishNow = [&]() {
    EndSaveTransaction();
    LeaveSaveOperation();
    RefreshSaveTransactionUi(owner);
  };

  preview_trace::Append(
      L"BackgroundSave",
      L"begin noteDirty=" + preview_trace::Bool(g_noteDirty) +
          L" noteNeedsIntegrate=" + preview_trace::Bool(g_noteNeedsIntegrate) +
          L" annotsDirty=" + preview_trace::Bool(g_annotsDirty) +
          L" annotsNeedsIntegrate=" +
          preview_trace::Bool(g_annotsNeedsIntegrate));
  RefreshSaveTransactionUi(owner);

  {
    ScopedBatchSaveUiRefresh batchUi(owner);
    if (!StageDeferredCurrentNoteForExplicitSave(owner)) {
      TraceSaveFailure(L"BackgroundSave", L"pre_stage_deferred_note_failed",
                       g_currentNotePath);
      finishNow();
      return SaveTransactionStartResult::Failed;
    }
    if (!file_output::SaveNoteIfDirty(owner)) {
      TraceSaveFailure(L"BackgroundSave", L"pre_stage_note_failed",
                       g_currentNotePath);
      finishNow();
      return SaveTransactionStartResult::Failed;
    }
    if (!file_output::SaveAnnotationsIfDirty(owner)) {
      TraceSaveFailure(L"BackgroundSave", L"pre_stage_annot_failed",
                       CurrentLogicalPdfPath());
      finishNow();
      return SaveTransactionStartResult::Failed;
    }
  }

  auto allEntries = ListStagedDiffEntries();
  std::vector<StagedDiffEntry> latestEntries;
  latestEntries.reserve(allEntries.size());
  for (const auto &entry : allEntries) {
    if (entry.isLatest)
      latestEntries.push_back(entry);
  }
  if (latestEntries.empty()) {
    ConfigureAutoIntegrateScheduling(owner);
    preview_trace::Append(L"BackgroundSave",
                          L"complete_sync_no_entries elapsed_ms=" +
                              preview_trace::ElapsedMs(startTick));
    finishNow();
    return SaveTransactionStartResult::CompletedSynchronously;
  }

  HWND postOwner = owner ? owner : g_hMainWnd;
  auto *result = new BackgroundSaveWorkerResult();
  result->snapshotRevision = snapshotRevision;
  result->startTick = startTick;
  result->integrated.reserve(latestEntries.size());
  const size_t workerEntryCount = latestEntries.size();

  try {
    std::thread([postOwner, entries = std::move(latestEntries),
                 observationRoot = std::filesystem::path(g_workspaceRoot),
                 result]() mutable {
      try {
        for (const auto &entry : entries) {
          std::wstring err;
          if (!WriteStageMetaToDestinationOnWorker(StageMetaFromEntry(entry),
                                                   observationRoot, &err)) {
            result->ok = false;
            result->failedStage = entry.stagePath;
            result->error =
                err.empty()
                    ? (localization::Text(L"file_output.stage.09fe64f5550a"))
                    : err;
            break;
          }
          result->integrated.push_back(entry);
        }
      } catch (const std::exception &ex) {
        result->ok = false;
        result->error = UTF8ToWide(ex.what());
        preview_trace::Append(L"BackgroundSave", L"worker_exception=std");
      } catch (...) {
        result->ok = false;
        result->error =
            localization::Text(L"file_output.stage.9f7f7c9438b0");
        preview_trace::Append(L"BackgroundSave", L"worker_exception=unknown");
      }

      if (!PostMessageW(postOwner, kMsgBackgroundSaveComplete, 0,
                        reinterpret_cast<LPARAM>(result))) {
        EndSaveTransaction();
        LeaveSaveOperation();
        delete result;
      }
    }).detach();
  } catch (const std::exception &ex) {
    preview_trace::Append(L"BackgroundSave", L"start_exception=std");
    delete result;
    finishNow();
    return SaveTransactionStartResult::Failed;
  } catch (...) {
    preview_trace::Append(L"BackgroundSave", L"start_exception=unknown");
    delete result;
    finishNow();
    return SaveTransactionStartResult::Failed;
  }

  preview_trace::Append(
      L"BackgroundSave",
      L"worker_started entries=" + std::to_wstring(workerEntryCount) +
          L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
  return SaveTransactionStartResult::Started;
}

BackgroundSaveCompletion
CompleteBackgroundSaveAndIntegrateTransaction(HWND owner, void *rawResult) {
  BackgroundSaveCompletion completion;
  std::unique_ptr<BackgroundSaveWorkerResult> result(
      static_cast<BackgroundSaveWorkerResult *>(rawResult));
  if (!result) {
    completion.error = localization::Text(L"file_output.stage.c9ebbfd632f7");
    EndSaveTransaction();
    LeaveSaveOperation();
    RefreshSaveTransactionUi(owner);
    return completion;
  }

  for (const auto &entry : result->integrated) {
    CleanupIntegratedStageOnUiThread(entry);
    if (entry.kind == StagedDiffKind::Note &&
        NormalizePathKey(entry.targetPath) ==
            NormalizePathKey(g_currentNotePath)) {
      RefreshCurrentNoteFileSnapshot();
      ClearCurrentNoteUndoHistory();
    }
    ++completion.integratedCount;
  }

  UpdateCurrentIntegrateFlags();
  RefreshDirtyUi(owner);
  ConfigureAutoIntegrateScheduling(owner);
  completion.ok = result->ok;
  completion.error = result->error;
  completion.failedStage = result->failedStage;

  const bool shouldRunQueued =
      result->ok && ShouldRunQueuedSaveTransaction(result->snapshotRevision);
  EndSaveTransaction();
  LeaveSaveOperation();
  RefreshSaveTransactionUi(owner);

  preview_trace::Append(
      L"BackgroundSave",
      L"complete ok=" + preview_trace::Bool(result->ok) + L" integrated=" +
          std::to_wstring(completion.integratedCount) + L" queued=" +
          preview_trace::Bool(shouldRunQueued) + L" elapsed_ms=" +
          preview_trace::ElapsedMs(result->startTick));

  if (shouldRunQueued) {
    SaveTransactionStartResult restart =
        StartBackgroundSaveAndIntegrateTransaction(owner);
    completion.restarted = (restart == SaveTransactionStartResult::Started);
    if (restart == SaveTransactionStartResult::Failed) {
      completion.ok = false;
      if (completion.error.empty()) {
        completion.error = localization::Text(L"file_output.stage.4f542c0796ef");
      }
    }
  }
  return completion;
}

bool HasAnyStagedDiffs() { return !ListStagedDiffEntries().empty(); }

std::wstring FormatStagedDiffLocationSummary(size_t maxEntries) {
  const auto entries = ListStagedDiffEntries();
  if (entries.empty())
    return L"";
  if (maxEntries == 0)
    maxEntries = entries.size();

  size_t noteCount = 0;
  size_t clropCount = 0;
  for (const auto &entry : entries) {
    if (entry.kind == StagedDiffKind::Note) {
      ++noteCount;
    } else if (entry.kind == StagedDiffKind::Clrop) {
      ++clropCount;
    }
  }

  std::wstring text = localization::Format(L"file_output.stage.summary",
      {{L"NOTES", std::to_wstring(noteCount)}, {L"ANNOTATIONS", std::to_wstring(clropCount)}});

  const size_t limit = std::min(maxEntries, entries.size());
  for (size_t i = 0; i < limit; ++i) {
    const auto &entry = entries[i];
    text += L" - ";
    text += (entry.kind == StagedDiffKind::Note)
                ? (localization::Text(L"file_output.stage.2a24383f6ef0"))
                : (localization::Text(L"file_output.stage.22de7cf76020"));
    if (!entry.isLatest) {
      text += localization::Text(L"file_output.stage.e17aa4bbf6fc");
    }
    if (entry.revision.has_value()) {
      text += L" rev=" + std::to_wstring(*entry.revision);
    }
    text += localization::Text(L"file_output.stage.adf2e7abc906");
    text += entry.targetPath.empty() ? L"(unknown)" : entry.targetPath;
    text += localization::Text(L"file_output.stage.7bb8982158fc");
    text += entry.stagePath.empty() ? L"(unknown)" : entry.stagePath.wstring();
    if (!entry.destPath.empty() &&
        entry.destPath.wstring() != entry.targetPath) {
      text += localization::Text(L"file_output.stage.3a9a7aaa1fb2");
      text += entry.destPath.wstring();
    }
    text += L"\n";
  }
  if (entries.size() > limit) {
    text += localization::Format(L"file_output.stage.summary_more",
                                 {{L"COUNT", std::to_wstring(entries.size() - limit)}});
  }
  return text;
}

bool HasPendingOrStagedDiffsUnderPath(const std::filesystem::path &root) {
  if (root.empty())
    return false;
  if (g_noteDirty && !g_currentNotePath.empty() &&
      IsPathUnderRoot(std::filesystem::path(g_currentNotePath), root)) {
    return true;
  }
  if ((g_noteDirty || g_noteNeedsIntegrate) && g_currentNotePath.empty() &&
      !g_currentSessionPath.empty() &&
      IsPathUnderRoot(std::filesystem::path(g_currentSessionPath), root)) {
    return true;
  }
  if ((g_noteNeedsIntegrate || g_annotsDirty || g_annotsNeedsIntegrate) &&
      !CurrentLogicalPdfPath().empty() &&
      IsPathUnderRoot(std::filesystem::path(CurrentLogicalPdfPath()), root)) {
    return true;
  }
  if ((g_annotsDirty || g_annotsNeedsIntegrate) &&
      !CurrentLogicalPdfPath().empty()) {
    const auto clropPath = std::filesystem::path(
        clrop_bridge::ClropPathForPdf(CurrentLogicalPdfPath()));
    if (IsPathUnderRoot(clropPath, root))
      return true;
  }
  for (const auto &entry : ListStagedDiffEntries()) {
    if (IsPathUnderRoot(entry.stagePath, root) ||
        IsPathUnderRoot(entry.destPath, root) ||
        IsPathUnderRoot(std::filesystem::path(entry.targetPath), root)) {
      return true;
    }
  }
  return false;
}

bool DiscardAllStagedDiffs(HWND owner) {
  for (const auto &entry : ListStagedDiffEntries()) {
    if (!RemoveStageAndMeta(entry.stagePath))
      return false;
    if (entry.kind == StagedDiffKind::Note) {
      DiscardNoteStageArtifactsForStage(entry.stagePath);
    }
  }
  const auto noteJournalDir = NoteJournalDir();
  std::error_code ec;
  if (!noteJournalDir.empty() && std::filesystem::exists(noteJournalDir, ec) &&
      !ec) {
    for (const auto &entry :
         std::filesystem::directory_iterator(noteJournalDir, ec)) {
      if (ec)
        break;
      if (!entry.is_regular_file(ec) || ec)
        continue;
      RemoveStageFile(entry.path(), ec);
      ec.clear();
    }
  }
  const auto noteStateDir = NoteStateDir();
  ec.clear();
  if (!noteStateDir.empty() && std::filesystem::exists(noteStateDir, ec) &&
      !ec) {
    for (const auto &entry :
         std::filesystem::directory_iterator(noteStateDir, ec)) {
      if (ec)
        break;
      if (!entry.is_regular_file(ec) || ec)
        continue;
      RemoveStageFile(entry.path(), ec);
      ec.clear();
    }
  }
  const auto journalDir = AnnotJournalDir();
  ec.clear();
  if (!journalDir.empty() && std::filesystem::exists(journalDir, ec) && !ec) {
    for (const auto &entry :
         std::filesystem::directory_iterator(journalDir, ec)) {
      if (ec)
        break;
      if (!entry.is_regular_file(ec) || ec)
        continue;
      RemoveStageFile(entry.path(), ec);
      ec.clear();
    }
  }
  UpdateCurrentIntegrateFlags();
  RefreshDirtyUi(owner);
  ConfigureAutoStageSaveScheduling(owner);
  ConfigureAutoIntegrateScheduling(owner);
  return true;
}

std::vector<StagedDiffEntry> ListStagedDiffEntries() {
  open_work::Record(open_work::Kind::StagedDiffListRead);
  std::vector<StagedDiffEntry> entries;
  for (const auto &meta : LoadAllStageMeta()) {
    StagedDiffEntry entry;
    entry.kind = meta.kind;
    entry.stagePath = meta.stagePath;
    entry.metaPath = meta.metaPath;
    entry.destPath = meta.destPath;
    entry.targetPath = meta.targetPath;
    entry.revision = meta.revision;
    entry.noteRestoreView = meta.noteRestoreView;
    entries.push_back(std::move(entry));
  }
  PopulateLatestFlags(&entries);
  std::sort(entries.begin(), entries.end(),
            [](const StagedDiffEntry &lhs, const StagedDiffEntry &rhs) {
              if (lhs.kind != rhs.kind) {
                return lhs.kind < rhs.kind;
              }
              const std::wstring lhsKey =
                  NormalizePathKey(std::filesystem::path(lhs.targetPath));
              const std::wstring rhsKey =
                  NormalizePathKey(std::filesystem::path(rhs.targetPath));
              if (lhsKey != rhsKey)
                return lhsKey < rhsKey;
              const uint64_t lhsRev = lhs.revision.value_or(0);
              const uint64_t rhsRev = rhs.revision.value_or(0);
              if (lhsRev != rhsRev)
                return lhsRev > rhsRev;
              return lhs.stagePath.wstring() < rhs.stagePath.wstring();
            });
  return entries;
}

recovery::Inspection InspectStagedDiff(const std::filesystem::path &stagePath) {
  recovery::Inspection result;
  result.stagePath = stagePath;
  result.failure = recovery::Failure::Metadata;
  // A stage selected in the active workspace is the only authority here.
  // Do not follow a metadata-provided stage path or scan arbitrary folders.
  const bool noteStage = IsSamePath(stagePath.parent_path(), StageDir(StagedDiffKind::Note));
  result.isNote = noteStage;
  if ((!noteStage && !IsSamePath(stagePath.parent_path(), StageDir(StagedDiffKind::Clrop))) ||
      !write_checks::IsSafeLocalPath(stagePath)) return result;
  StageMeta meta;
  result.artifacts = {stagePath, StageMetaPath(stagePath)};
  if (!LoadStageMetaFile(StageMetaPath(stagePath), &meta) ||
      !IsSamePath(meta.stagePath, stagePath) ||
      (meta.kind == StagedDiffKind::Note) != noteStage ||
      !write_checks::IsSafeLocalPath(meta.targetPath) ||
      !write_checks::IsSafeLocalPath(meta.destPath)) return result;
  result.isNote = noteStage;
  result.targetPath = meta.targetPath;
  result.destination = meta.destPath;
  result.failure = recovery::Failure::None;
  if (!noteStage) {
    if (!annot_stage_replay::IsCheckpointPrecision(meta.annotationNumericPrecision)) {
      result.failure = recovery::Failure::Unsupported;
      return result;
    }
    bool mismatch = false;
    clrop::Document checkpoint;
    clrop::LoadFileFailureKind failure{};
    if (!clrop::LoadClropFile(stagePath.wstring(), checkpoint, result.diagnostic, &failure)) {
      result.failure = failure == clrop::LoadFileFailureKind::Read
          ? recovery::Failure::Read : recovery::Failure::Parse;
      return result;
    }
    if (!clrop_bridge::LoadAnnotations(stagePath.wstring(), meta.targetPath,
          result.annotations, mismatch, nullptr, result.diagnostic,
          clrop_bridge::LoadAnnotationsValidation::Strong) ||
        !annot_stage_replay::ValidList(result.annotations)) {
      result.failure = recovery::Failure::Parse;
      result.annotations.clear();
      return result;
    }
    result.hasCandidate = true;
    result.precision = meta.annotationNumericPrecision;
    annot_stage_replay::State replay(result.annotations.size(), result.precision);
    bool blocked = mismatch;
    if (mismatch) result.failure = recovery::Failure::TargetMismatch;
    for (const auto& segment : ListAnnotJournalSegmentsForTarget(meta.targetPath)) {
      if (segment.baseRevision != meta.revision.value_or(0) || segment.revision <= segment.baseRevision) continue;
      result.artifacts.push_back(segment.path);
      const auto bytes = ReadFileBytes(segment.path);
      std::vector<AnnotCommand> commands;
      if (!bytes || !DeserializeAnnotCommandsJson(*bytes, &commands, &result.diagnostic)) {
        if (result.failure == recovery::Failure::None)
          result.failure = bytes ? recovery::Failure::Parse : recovery::Failure::Read;
        result.incomplete = true;
        // Later operations depend on this unreadable segment. Retain files,
        // never pretend that applying a later segment repairs the missing one.
        break;
      }
      for (const auto& command : commands) {
        if (!blocked && !replay.Apply(&result.annotations, command)) {
          result.failure = recovery::Failure::AnnotationConflict;
          blocked = true;
        }
        if (blocked) result.remainingAnnotations.push_back(command);
      }
    }
    // A modern operation applied over a legacy checkpoint must not inherit
    // the older tolerance when a later operation is reviewed.
    result.replayState = replay;
  } else {
    const auto bytes = ReadFileBytes(stagePath);
    if (!bytes) { result.failure = recovery::Failure::Read; return result; }
    result.noteBytes = *bytes;
    result.hasCandidate = text_encoding::DecodeUtf8Strict(result.noteBytes).has_value();
    if (!result.hasCandidate) { result.failure = recovery::Failure::Parse; return result; }
    NoteStageState state;
    if (PathExistsWin32(NoteStatePath(stagePath))) result.artifacts.push_back(NoteStatePath(stagePath));
    if (!LoadNoteStageState(stagePath, &state, &result.diagnostic)) {
      result.failure = recovery::Failure::Parse;
      result.incomplete = true;
      return result;
    }
    uint64_t expected = 1;
    for (const auto& segment : ListNoteJournalSegmentsForStage(stagePath)) {
      if (!segment.revision || segment.revision > state.appliedJournalRevision) continue;
      result.artifacts.push_back(segment.path);
      const auto part = ReadFileBytes(segment.path);
      if (segment.revision != expected || !part) {
        result.failure = part ? recovery::Failure::MissingData : recovery::Failure::Read;
        result.incomplete = true;
        return result;
      }
      result.noteBytes += *part;
      ++expected;
    }
    if (expected - 1 != state.appliedJournalRevision) {
      result.failure = recovery::Failure::MissingData; result.incomplete = true; return result;
    }
    result.noteBytes += state.textTailBytes;
    result.noteBytes += BuildBlankTailBytes(state.blankTailCount);
    expected = 1;
    bool blocked = false;
    for (const auto& segment : ListNoteEditJournalSegmentsForStage(stagePath)) {
      if (!segment.revision || segment.revision > state.appliedEditJournalRevision) continue;
      result.artifacts.push_back(segment.path);
      const auto part = ReadFileBytes(segment.path);
      const auto edit = part ? ParseNoteByteEdit(*part, &result.diagnostic) : std::nullopt;
      if (segment.revision != expected || !edit) {
        if (result.failure == recovery::Failure::None)
          result.failure = !part ? recovery::Failure::Read : recovery::Failure::MissingData;
        result.incomplete = true; return result;
      }
      recovery::NoteEdit operation{{edit->start}, edit->deletedBytes, edit->insertedBytes};
      if (!blocked && !recovery::ApplyNoteEdit(&result.noteBytes, operation)) {
        result.failure = recovery::Failure::NoteConflict; blocked = true;
      }
      if (blocked) result.remainingNoteEdits.push_back(std::move(operation));
      ++expected;
    }
    if (expected - 1 != state.appliedEditJournalRevision) {
      result.failure = recovery::Failure::MissingData; result.incomplete = true;
    }
    if (!text_encoding::DecodeUtf8Strict(result.noteBytes)) {
      result.hasCandidate = false; result.failure = recovery::Failure::Parse;
    }
  }
  if (result.failure == recovery::Failure::None &&
      !DestinationStillMatchesStageObservation(meta, &result.diagnostic)) {
    bool exists = false; uint64_t fingerprint = 0;
    result.failure = CaptureStageDestinationObservation(meta.destPath, &exists, &fingerprint)
        ? recovery::Failure::DestinationChanged : recovery::Failure::Read;
  }
  return result;
}

bool PromoteStagedDiff(const std::filesystem::path &stagePath) {
  if (stagePath.empty())
    return false;
  StageMeta meta;
  if (!LoadStageMetaFile(StageMetaPath(stagePath), &meta))
    return false;
  if (meta.kind == StagedDiffKind::Clrop) {
    return false;
  }
  meta.stagePath = stagePath;
  meta.metaPath = StageMetaPath(stagePath);
  meta.revision = NextRevisionFor(meta.kind, meta.targetPath);
  std::wstring err;
  return WriteStageMetaFile(meta, &err);
}

bool IntegrateStagedDiff(HWND owner, const std::filesystem::path &stagePath, bool forceSkipBackup) {
  SaveOperationGuard guard;
  if (stagePath.empty())
    return false;
  StageMeta meta;
  if (!LoadStageMetaFile(StageMetaPath(stagePath), &meta)) {
    TraceSaveFailure(L"IntegrateStage", L"load_meta_failed", {}, stagePath);
    recovery::RequestStageRecovery(owner, stagePath);
    return false;
  }
  meta.stagePath = stagePath;
  meta.metaPath = StageMetaPath(stagePath);
  std::wstring err;
  
  auto doSkipBackup = [&]() -> bool {
    SilentDialogOptions confirm;
    confirm.title = localization::Text(L"file_output.stage.fb7328ca4c1c");
    confirm.message = localization::Text(L"file_output.stage.skip_backup_confirm");
    confirm.kind = SoftNoticeKind::Warning;
    confirm.buttons = SilentDialogButtons::YesNo;
    confirm.defaultResult = SilentDialogResult::No;
    confirm.escapeResult = SilentDialogResult::No;
    
    if (ShowSilentDialog(owner, confirm) == SilentDialogResult::Yes) {
      if (!IntegrateStageMetaToDestination(owner, meta,
                                           /*discardOtherIfLatest=*/true,
                                           &err, /*skipBackup=*/true)) {
        ShowSilentMessageDialog(owner, localization::Text(L"file_output.stage.0affa81c15a4"),
                                (localization::Text(L"file_output.stage.12b4c3118ba7")) +
                                    err,
                                SoftNoticeKind::Error);
        return false;
      }
      return true;
    }
    return false;
  };
  
  if (forceSkipBackup) {
    return doSkipBackup();
  }

  if (!IntegrateStageMetaToDestination(owner, meta,
                                       /*discardOtherIfLatest=*/true, &err)) {
    recovery::RequestStageRecovery(owner, stagePath);
    return false;
  }
  return true;
}

bool DiscardStagedDiff(const std::filesystem::path &stagePath) {
  if (stagePath.empty())
    return false;
  StageMeta meta;
  if (!LoadStageMetaFile(StageMetaPath(stagePath), &meta)) {
    if (!RemoveStageAndMeta(stagePath))
      return false;
    DiscardNoteStageArtifactsForStage(stagePath);
    return true;
  }
  if (!RemoveStageAndMeta(stagePath))
    return false;
  if (meta.kind == StagedDiffKind::Clrop) {
    DiscardAnnotJournalSegmentsForBase(meta.targetPath,
                                       meta.revision.value_or(0));
  } else if (meta.kind == StagedDiffKind::Note) {
    DiscardNoteStageArtifactsForStage(stagePath);
  }
  UpdateCurrentIntegrateFlags();
  return true;
}

std::filesystem::path StagedClropPathForPdf(const std::wstring &pdfPath) {
  auto latest = FindLatestStageMeta(StagedDiffKind::Clrop, pdfPath);
  return latest.has_value() ? latest->stagePath : std::filesystem::path{};
}

std::optional<StagedNoteSnapshotRef>
FindLatestStagedNoteSnapshotFor(const std::wstring &notePath) {
  auto latest = FindLatestStageMeta(StagedDiffKind::Note, notePath);
  if (!latest.has_value())
    return std::nullopt;
  uint64_t noteId = latest->noteId.value_or(0);
  const uint64_t contentRevision = latest->contentRevision.value_or(0);
  uint64_t basePersistenceRevision =
      latest->basePersistenceRevision.value_or(0);
  uint64_t persistenceRevision = latest->persistenceRevision.value_or(0);
  if (!latest->persistenceRevision.has_value()) {
    const note::NoteIdentity identity =
        note::ResolveRuntimeNoteIdentityPath(notePath);
    if (identity.note_id.valid()) {
      noteId = identity.note_id.value;
      if (const auto record =
              note::FindRuntimeNotePersistenceRecord(identity.note_id)) {
        basePersistenceRevision = record->persistence_revision;
        if (basePersistenceRevision != UINT64_MAX) {
          persistenceRevision = basePersistenceRevision + 1;
        }
      }
    }
  }
  return StagedNoteSnapshotRef{
      latest->stagePath,   noteId,
      contentRevision,     basePersistenceRevision,
      persistenceRevision, latest->noteRestoreView,
  };
}

std::filesystem::path
FindLatestStagedNotePathFor(const std::wstring &notePath) {
  const auto latest = FindLatestStagedNoteSnapshotFor(notePath);
  return latest.has_value() ? latest->stagePath : std::filesystem::path{};
}

std::filesystem::path
FindLatestStagedClropPathForPdf(const std::wstring &pdfPath) {
  auto latest = FindLatestStageMeta(StagedDiffKind::Clrop, pdfPath);
  return latest.has_value() ? latest->stagePath : std::filesystem::path{};
}

bool LoadResolvedStagedNoteBytes(const std::wstring &notePath,
                                 const std::filesystem::path &stagePath,
                                 std::string *outBytes, std::wstring *outErr) {
  if (outBytes)
    outBytes->clear();
  StageMeta meta;
  if (!stagePath.empty()) {
    if (!LoadStageMetaFile(StageMetaPath(stagePath), &meta)) {
      if (outErr)
      *outErr = localization::Text(L"file_output.stage.metadata_read_failed");
      return false;
    }
    meta.stagePath = stagePath;
    meta.metaPath = StageMetaPath(stagePath);
  } else {
    auto latest = FindLatestStageMeta(StagedDiffKind::Note, notePath);
    if (!latest.has_value()) {
      if (outErr)
      *outErr = localization::Text(L"file_output.stage.note_stage_not_found");
      return false;
    }
    meta = *latest;
  }
  ResolvedNoteStageData data;
  if (!LoadResolvedStageNoteDataForMeta(meta, &data, outErr)) {
    return false;
  }
  if (outBytes)
    *outBytes = std::move(data.resolvedBytes);
  return true;
}

bool LoadResolvedStagedAnnotations(const std::wstring &pdfPath,
                                   const std::filesystem::path &stagePath,
                                   std::vector<Annotation> *outAnnotations,
                                   std::wstring *outErr) {
  if (!outAnnotations)
    return false;
  open_work::Record(open_work::Kind::PdfStagedAnnotationsRead);
  StageMeta meta;
  if (!stagePath.empty()) {
    if (!LoadStageMetaFile(StageMetaPath(stagePath), &meta)) {
      if (outErr)
      *outErr = localization::Text(L"file_output.stage.metadata_read_failed");
      return false;
    }
    meta.stagePath = stagePath;
    meta.metaPath = StageMetaPath(stagePath);
  } else {
    auto latest = FindLatestStageMeta(StagedDiffKind::Clrop, pdfPath);
    if (!latest.has_value()) {
      if (outErr)
      *outErr = localization::Text(L"file_output.stage.annotation_stage_not_found");
      return false;
    }
    meta = *latest;
  }
  return LoadResolvedStageAnnotationsForMeta(meta, outAnnotations, outErr);
}

void DiscardOtherStagedNoteFilesFor(
    const std::wstring &notePath, const std::filesystem::path &keepStagePath) {
  const std::wstring targetKey =
      NormalizePathKey(std::filesystem::path(notePath));
  for (const auto &entry : ListStagedDiffEntries()) {
    if (entry.kind != StagedDiffKind::Note)
      continue;
    if (NormalizePathKey(std::filesystem::path(entry.targetPath)) != targetKey)
      continue;
    if (!keepStagePath.empty() && IsSamePath(entry.stagePath, keepStagePath))
      continue;
    RemoveStageAndMeta(entry.stagePath);
    DiscardNoteStageArtifactsForStage(entry.stagePath);
  }
}

void DiscardRedundantStagedNoteFilesMatchingOriginal(
    const std::wstring &notePath) {
  const std::wstring targetKey =
      NormalizePathKey(std::filesystem::path(notePath));
  for (const auto &entry : ListStagedDiffEntries()) {
    if (entry.kind != StagedDiffKind::Note)
      continue;
    if (NormalizePathKey(std::filesystem::path(entry.targetPath)) != targetKey)
      continue;

    StageMeta meta;
    if (!LoadStageMetaFile(entry.metaPath, &meta))
      continue;
    meta.stagePath = entry.stagePath;
    meta.metaPath = entry.metaPath;
    if (!StageResolvedContentMatchesOriginal(meta))
      continue;

    RemoveStageAndMeta(entry.stagePath);
    DiscardNoteStageArtifactsForStage(entry.stagePath);
  }
}

void DiscardOtherStagedClropFilesForPdf(
    const std::wstring &pdfPath, const std::filesystem::path &keepStagePath) {
  const std::wstring targetKey =
      NormalizePathKey(std::filesystem::path(pdfPath));
  std::optional<uint64_t> keepRevision;
  for (const auto &entry : ListStagedDiffEntries()) {
    if (entry.kind != StagedDiffKind::Clrop)
      continue;
    if (NormalizePathKey(std::filesystem::path(entry.targetPath)) != targetKey)
      continue;
    if (!keepStagePath.empty() && IsSamePath(entry.stagePath, keepStagePath)) {
      keepRevision = entry.revision;
      continue;
    }
    RemoveStageAndMeta(entry.stagePath);
  }
  DiscardAnnotJournalSegmentsForTarget(pdfPath, keepRevision);
}

void DiscardRedundantStagedClropFilesMatchingOriginal(
    const std::wstring &pdfPath) {
  const std::wstring targetKey =
      NormalizePathKey(std::filesystem::path(pdfPath));
  for (const auto &entry : ListStagedDiffEntries()) {
    if (entry.kind != StagedDiffKind::Clrop)
      continue;
    if (NormalizePathKey(std::filesystem::path(entry.targetPath)) != targetKey)
      continue;

    StageMeta meta;
    if (!LoadStageMetaFile(entry.metaPath, &meta))
      continue;
    meta.stagePath = entry.stagePath;
    meta.metaPath = entry.metaPath;
    if (!StageResolvedContentMatchesOriginal(meta))
      continue;

    RemoveStageAndMeta(entry.stagePath);
    DiscardAnnotJournalSegmentsForBase(meta.targetPath,
                                       meta.revision.value_or(0));
  }
}

bool RestoreFromBackupMeta(HWND owner,
                           const std::filesystem::path &backupMetaPath,
                           std::filesystem::path *outDest) {
  SaveOperationGuard guard;
  if (outDest)
    outDest->clear();
  BackupMetaInfo meta;
  if (!LoadBackupMetaFile(backupMetaPath, &meta)) {
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.5c4b18ff1f3d"),
        localization::Text(L"file_output.stage.792b99e266d0"));
    return false;
  }
  if (meta.destReinterpreted) {
    // The destination was mapped from where the workspace folder was when
    // this backup was made. Show the mapped path before writing to it.
    SilentDialogOptions confirm;
    confirm.title = localization::Text(L"file_output.stage.5c4b18ff1f3d");
    confirm.message = localization::Text(L"file_output.stage.backup_relocated_confirm");
    confirm.kind = SoftNoticeKind::Warning;
    confirm.buttons = SilentDialogButtons::OkCancel;
    confirm.okLabel = localization::Text(L"file_output.stage.backup_relocated_restore");
    confirm.cancelLabel = localization::Text(L"file_output.stage.backup_relocated_cancel");
    confirm.defaultResult = SilentDialogResult::Cancel;
    confirm.escapeResult = SilentDialogResult::Cancel;
    confirm.paths.push_back({localization::Text(L"file_output.stage.backup_relocated_destination"),
                             meta.destPath.wstring()});
    if (ShowSilentDialog(owner, confirm) != SilentDialogResult::Ok)
      return false;
  }
  auto backupBytes = ReadFileBytes(meta.backupPath);
  if (!backupBytes.has_value()) {
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.5c4b18ff1f3d"),
        localization::Text(L"file_output.stage.631e5fb971b2"));
    return false;
  }
  std::filesystem::path newBackupMetaPath;
  std::wstring err;
  if (!CreateBackupIfNeeded(meta.kind, meta.destPath, nullptr, &newBackupMetaPath, &err)) {
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.5c4b18ff1f3d"), err);
    return false;
  }
  if (!AtomicWriteVerified(meta.destPath, *backupBytes, std::filesystem::path(g_workspaceRoot), &err)) {
    ShowStageMessageDialog(
        owner, localization::Text(L"file_output.stage.5c4b18ff1f3d"), err);
    return false;
  }
  if (!newBackupMetaPath.empty()) {
    TrimBackupGenerationsForDestination(meta.kind, meta.destPath, newBackupMetaPath);
  }
  if (outDest)
    *outDest = meta.destPath;
  return true;
}

bool DeleteBackupMeta(const std::filesystem::path &backupMetaPath,
                      std::wstring *outErr) {
  SaveOperationGuard guard;
  return DeleteBackupMetaFiles(backupMetaPath, outErr);
}

std::filesystem::path BackupMetaDestination(const std::filesystem::path &backupMetaPath) {
  BackupMetaInfo meta;
  if (!LoadBackupMetaFile(backupMetaPath, &meta))
    return {};
  return meta.destPath;
}

#include "file_output_stage_recovery.cppinc"

} // namespace file_output
