#include "core/app_core.h"

#include "core/preview_trace.h"
#include "ui/listbox_presentation.h"
#include "workspace/directory_labels.h"

namespace {

static int g_deferredLeftPaneSelectionDepth = 0;
static bool g_deferredLeftPaneSelectionPending = false;

static bool ListSelectionNeedsReconcile(HWND hList) {
    if (!hList) return false;
    const int count = static_cast<int>(SendMessageW(hList, LB_GETCOUNT, 0, 0));
    if (count <= 0) return false;
    const int curSel = static_cast<int>(SendMessageW(hList, LB_GETCURSEL, 0, 0));
    return curSel < 0 || curSel >= count;
}

static void SyncLeftPaneSelectionNow() {
    const ULONGLONG startTick = preview_trace::TickNow();
    const bool needLectureReconcile = ListSelectionNeedsReconcile(g_hLectureList);
    const bool needSessionReconcile = ListSelectionNeedsReconcile(g_hSessionList);
    const bool needPdfReconcile = ListSelectionNeedsReconcile(g_hPdfList);
    const bool needNoteReconcile = ListSelectionNeedsReconcile(g_hNoteList);
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"begin lectureCount=" + std::to_wstring(g_lectures.size()) +
        L" sessionCount=" + std::to_wstring(g_sessions.size()) +
        L" pdfCount=" + std::to_wstring(g_pdfFiles.size()) +
        L" noteCount=" + std::to_wstring(g_noteFiles.size()) +
        L" needLectureReconcile=" + preview_trace::Bool(needLectureReconcile) +
        L" needSessionReconcile=" + preview_trace::Bool(needSessionReconcile) +
        L" needPdfReconcile=" + preview_trace::Bool(needPdfReconcile) +
        L" needNoteReconcile=" + preview_trace::Bool(needNoteReconcile));
    // A listbox can still have a valid index even when it points to a file
    // whose opening failed. Always reconcile the logical selection with the
    // successfully open paths; otherwise that failed item remains selected.
    int normalizeCallCount = 0;
    auto normalizePathKey = [&](const std::wstring& path) -> std::wstring {
        if (path.empty()) return L"";
        ++normalizeCallCount;
        return NormalizePathKeyForList(path);
    };
    auto findOpenIndex = [&](const auto& entries, const std::wstring& current, auto pathOf) -> int {
        if (current.empty()) return -1;
        // Enumerated/open paths normally match directly. Resolve aliases only
        // when that in-memory match fails, outside the drawing path.
        for (size_t i = 0; i < entries.size(); ++i)
            if (pathOf(entries[i]) == current) return static_cast<int>(i);
        const auto key = normalizePathKey(current);
        if (key.empty()) return -1;
        for (size_t i = 0; i < entries.size(); ++i)
            if (normalizePathKey(pathOf(entries[i])) == key) return static_cast<int>(i);
        return -1;
    };
    auto ensureSel = [](HWND hList, int idx) {
        if (!hList) return;
        int count = static_cast<int>(SendMessageW(hList, LB_GETCOUNT, 0, 0));
        int targetSel = (idx >= 0 && idx < count) ? idx : -1;
        ui::RememberOpenListIndex(hList, targetSel);
        int curSel = static_cast<int>(SendMessageW(hList, LB_GETCURSEL, 0, 0));
        if (curSel != targetSel) {
            SendMessageW(hList, LB_SETCURSEL, static_cast<WPARAM>(targetSel), 0);
        }
        // Open-item highlighting depends on global current-path state, so repaint
        // even when the logical selection index has not changed.
        InvalidateRect(hList, nullptr, FALSE);
    };

    int lectureIdx = -1;
    const int lectureNormalizeStart = normalizeCallCount;
    if (!g_currentLecturePath.empty()) {
        lectureIdx = findOpenIndex(g_lectures, g_currentLecturePath,
            [](const std::wstring& path) -> const std::wstring& { return path; });
    }
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_match_lecture idx=" + std::to_wstring(lectureIdx) +
        L" normalize_calls=" + std::to_wstring(normalizeCallCount - lectureNormalizeStart) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    ensureSel(g_hLectureList, lectureIdx);
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_ensure_lecture idx=" + std::to_wstring(lectureIdx) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));

    int sessionIdx = -1;
    const int sessionNormalizeStart = normalizeCallCount;
    if (!g_currentSessionPath.empty()) {
        sessionIdx = findOpenIndex(g_sessions, g_currentSessionPath,
            [](const SessionEntry& entry) -> const std::wstring& { return entry.path; });
    }
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_match_session idx=" + std::to_wstring(sessionIdx) +
        L" normalize_calls=" + std::to_wstring(normalizeCallCount - sessionNormalizeStart) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    ensureSel(g_hSessionList, sessionIdx);
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_ensure_session idx=" + std::to_wstring(sessionIdx) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));

    int pdfIdx = -1;
    const std::wstring& logicalPdfPath = CurrentLogicalPdfPath();
    const int pdfNormalizeStart = normalizeCallCount;
    if (!logicalPdfPath.empty()) {
        pdfIdx = findOpenIndex(g_pdfFiles, logicalPdfPath,
            [](const FileEntry& entry) -> const std::wstring& { return entry.path; });
    }
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_match_pdf idx=" + std::to_wstring(pdfIdx) +
        L" normalize_calls=" + std::to_wstring(normalizeCallCount - pdfNormalizeStart) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    ensureSel(g_hPdfList, pdfIdx);
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_ensure_pdf idx=" + std::to_wstring(pdfIdx) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));

    int noteIdx = -1;
    const int noteNormalizeStart = normalizeCallCount;
    if (!g_currentNotePath.empty()) {
        noteIdx = findOpenIndex(g_noteFiles, g_currentNotePath,
            [](const FileEntry& entry) -> const std::wstring& { return entry.path; });
    }
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"after_match_note idx=" + std::to_wstring(noteIdx) +
        L" normalize_calls=" + std::to_wstring(normalizeCallCount - noteNormalizeStart) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
    ensureSel(g_hNoteList, noteIdx);
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"end noteIdx=" + std::to_wstring(noteIdx) +
        L" total_normalize_calls=" + std::to_wstring(normalizeCallCount) +
        L" elapsed_ms=" + preview_trace::ElapsedMs(startTick));
}

} // namespace

void SyncLeftPaneSelection() {
    if (g_deferredLeftPaneSelectionDepth > 0) {
        g_deferredLeftPaneSelectionPending = true;
        preview_trace::Append(
            L"SyncLeftPaneSelection",
            L"deferred depth=" + std::to_wstring(g_deferredLeftPaneSelectionDepth));
        return;
    }
    SyncLeftPaneSelectionNow();
}

void BeginDeferredLeftPaneSelection() {
    ++g_deferredLeftPaneSelectionDepth;
}

void FlushDeferredLeftPaneSelection() {
    if (!g_deferredLeftPaneSelectionPending) return;
    g_deferredLeftPaneSelectionPending = false;
    preview_trace::Append(
        L"SyncLeftPaneSelection",
        L"flush depth=" + std::to_wstring(g_deferredLeftPaneSelectionDepth));
    SyncLeftPaneSelectionNow();
}

void EndDeferredLeftPaneSelection() {
    if (g_deferredLeftPaneSelectionDepth <= 0) return;
    --g_deferredLeftPaneSelectionDepth;
    if (g_deferredLeftPaneSelectionDepth != 0) return;
    FlushDeferredLeftPaneSelection();
}
