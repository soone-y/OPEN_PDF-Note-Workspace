// file: pdf_view/pdf_view.h
#pragma once
#include "core/annot_commands.h"
#include "core/app_core.h"
#include "core/ui_automation_build.h"
#include "ui/empty_view_guide.h"

struct PreEditToolbarState {
    bool valid = false;
    ToolMode toolMode = ToolMode::TextBox;
    std::wstring textFontName;
    double textFontPt = 12.0;
    COLORREF textColor = RGB(0, 0, 0);
    bool readableBackground = false;
    bool readableBackgroundInverted = false;
};

#include <string>
#include <string_view>
#include <vector>

// PDF 表示・編集関連 API

void ClearPdfState();
// UI-thread only; remains dismissed until the next application start.
void DismissPdfStartupGuide();
[[nodiscard]] bool ApplyPdfTextBoxWritingMode(HWND pdfWnd, TextWritingMode mode);
void BuildPageCaches(HWND pdfWnd);
bool LoadPdfDocument(HWND pdfWnd, const std::wstring& path);
// UI-thread only, after a successful open with stable client geometry.
// False means deferred/not pending; the existing posted fit remains available.
[[nodiscard]] bool StartPendingPdfInitialRender(HWND pdfWnd);
#if PDF_NOTE_ENABLE_UI_AUTOMATION
// Test-only entry, called with the isolated multi-page automation fixture.
[[nodiscard]] bool RunPdfInitialViewportWorkProbe(HWND pdfWnd, std::wstring* outError);
[[nodiscard]] bool RunPdfScrollStabilityProbe(HWND pdfWnd, std::wstring* trace, std::wstring* outError);
[[nodiscard]] bool RunPdfWorkerConcurrencyProbe(HWND pdfWnd, const std::wstring& alternatePdf,
                                               std::wstring* outError);
// Test-only, disposable UI fixture; no source PDF or staged data is saved.
[[nodiscard]] bool RunPdfTextboxReeditFontProbe(HWND owner, std::wstring* trace, std::wstring* outError);
[[nodiscard]] bool RunPdfLinePlacementProbe(HWND owner, std::wstring* trace, std::wstring* outError);
[[nodiscard]] bool RunPdfPageRotationProbe(HWND owner, const std::wstring& outputDirectory,
                                         std::wstring* trace, std::wstring* outError);
#endif
void SetPdfScale(HWND pdfWnd, double newScale, POINT focusInClient);
// UI-thread view-only action. Keeps the current page/rotation; refuses active
// editing/dragging and invalid viewport geometry without changing the view.
[[nodiscard]] bool FitCurrentPdfPageToView(HWND pdfWnd);
int  PageAtCurrentView();
void SetPdfFlowMode(HWND pdfWnd, const std::wstring& mode);
void ApplyPdfDisplayMode(HWND pdfWnd);
void TickScroll(HWND hwnd);
void JumpToPage(HWND pdfWnd, int index);
void JumpToPdfPoint(HWND pdfWnd, int pageIndex, double xPt, double yPt);
// Build placement for the recovery candidate without entering the normal
// editor, updating history, or staging an annotation.
[[nodiscard]] bool BuildRecoveryPdfTextBox(POINT clientPoint, Annotation *box);
void FinalizeTextBoxAnnotationLayout(Annotation& annotation);
void SetPdfSearchTextMarker(int pageIndex, size_t charStart, size_t charEnd);
void SetPdfSearchPointMarker(int pageIndex, double xPt, double yPt);
void ClearPdfSearchResultMarker();
[[nodiscard]] bool SaveAnnotationsIfDirty(HWND owner);
void MarkAnnotsDirty(HWND owner);
// Annotation undo/redo is intentionally limited to the current session and
// document. Clear it at a document boundary or an isolated local test.
void ClearPdfAnnotationHistory();
void InvalidateAnnotHistoryForPath(const std::wstring& path);
bool LoadAnnotationsForCurrentPdf(HWND owner);
bool OpenPdfWithAnnotations(HWND owner, const std::wstring& path);
[[nodiscard]] bool OpenMovedPdfWithAnnotations(HWND owner, const std::wstring& source,
                                               const std::wstring& destination);
void CommitActiveTextEditing(bool commit);
void ClearPdfTextSelection();
void ClearPdfAnnotationSelection();
void ClearAnnotationSelection();
int GetActiveSelectedAnnotationIndex();
void InsertAnnotAt(const Annotation& ann, int index);
bool ApplyActiveColorToSelectedAnnotation(HWND hwnd);
bool DeleteAnnotationAtIndex(HWND owner, int index);
bool DuplicateAnnotationAtIndex(HWND owner, int index);
bool ReorderAnnotationAtIndex(HWND owner, int index, bool bringToFront);
bool UpdateAnnotationAtIndex(HWND owner, int index, const Annotation& after);
#if PDF_NOTE_ENABLE_UI_AUTOMATION
[[nodiscard]] bool RunAnnotationPageTargetProbe(HWND owner, const std::wstring& outputDirectory,
                                               std::wstring* trace, std::wstring* outError);
#endif
// Converts a recognized freehand stroke to a shape/line using the active
// correction policy. Returns false when the stroke should remain freehand.
bool TryCorrectFreehandAnnotation(const Annotation& source, Annotation* corrected);
void ClearAllAnnotationsWithUndo(HWND owner);
bool AddMathAnnotationFromTextAtPoint(HWND pdfWnd, const std::wstring& rawText, MathKind kind, const POINT& screenPt);
bool AddMathAnnotationFromText(HWND pdfWnd, const std::wstring& rawText, MathKind kind);
bool FinalizePendingPdfLinkMarkers(HWND owner, const std::wstring& linkId, const std::wstring& notePath);
bool DiscardPendingPdfLinkMarkers(const std::wstring& linkId);
void SaveLastPdfViewInfo();
bool MovePdfViewInfoPath(const std::wstring& oldPath, const std::wstring& newPath);
void ClearLastPdfViewInfo();

// Undo/redo is document-local and may only change the focused PDF view.
bool CanExecutePdfUndoRedoFromFocus(bool undo);
bool ExecutePdfUndoRedoFromFocus(HWND owner, bool undo);

// 注釈・モード
void SetModeButtons();

// PdfView ウィンドウプロシージャ
LRESULT CALLBACK PdfViewProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

// A host other than the main window (the recovery review) replaces the
// main app's empty-view shortcut guide with its own state and usage while
// no document is shown. nullptr keeps the main app's guide.
using PdfEmptyGuideProvider = empty_view_guide::Content (*)();
extern PdfEmptyGuideProvider g_pdfEmptyGuideProvider;
// Paints behind pages and guidance (the recovery review's watermark).
using PdfHostBackgroundPainter = void (*)(HDC dc, const RECT &area);
extern PdfHostBackgroundPainter g_pdfHostBackgroundPainter;

// インラインテキスト編集を終了（commit=trueなら確定、falseなら破棄）
void EndInlineTextEditing(HWND pdfWnd, bool commit);

// アクティブな PDF TextBox へ clipboard の Unicode text を貼り付ける。
// 成功時は本文・selectionを一つのローカル編集履歴として記録する。
bool PasteClipboardIntoActivePdfTextBox(HWND pdfWnd);

enum class PdfPageRotationMode { Temporary, Saved };

// Saved rotations use the displayed angle as their starting point.
[[nodiscard]] bool RotateCurrentPdfPageView(HWND pdfWnd, int quarterTurns, bool reset = false,
    PdfPageRotationMode mode = PdfPageRotationMode::Temporary);

// Adds the same quarter turn to every page, retaining per-page differences.
[[nodiscard]] bool RotateAllPdfPagesView(HWND pdfWnd, int quarterTurns, bool reset = false,
    PdfPageRotationMode mode = PdfPageRotationMode::Temporary);

// Rotates from the current page through the last page in document order.
[[nodiscard]] bool RotateRemainingPdfPagesView(HWND pdfWnd, int quarterTurns, bool reset = false,
    PdfPageRotationMode mode = PdfPageRotationMode::Temporary);
