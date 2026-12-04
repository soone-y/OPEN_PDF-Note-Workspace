#pragma once

// Declarations shared between the translation units that make up the PDF
// view: pdf_view.cpp (with the fragments it still includes),
// annotation_store.cpp and layout_cache.cpp. Not for use outside
// src/pdf_view: callers elsewhere go through pdf_view/pdf_view.h.
//
// Ownership stays where each definition lives; this header only lets a split
// translation unit reach state and helpers it used through textual inclusion
// before. Prefer adding a narrow query (HasPendingPdfRestore) over exposing a
// variable when a unit only needs to look.

#include "pdf_view/pdf_view.h"
#include "core/ui_prompts.h"
#include "clrop/types.h"
#include "pdf_view/text_edit_view_follow.h"
#include "pdf_view/magnifier_render.h"
#include "pdf_view/view_constants.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Shared types

// Page flow direction of the continuous view.
enum class PdfFlowMode { V_TTB, V_BTU, H_LTR, H_RTL };

// A saved reading position for reopening a document.
struct PdfViewRestorePoint {
    std::wstring path;
    int pageIndex = 0;
    double xPt = 0.0;
    double yPt = 0.0;
    std::wstring flowMode;
    double scale = 0.0; // Optional in older position records; zero means unknown.
    std::vector<int> pageRotations; // Additional clockwise quarter turns, before fit/anchor restoration.
};

// Result of one pass of the page cache over the current viewport.
struct PdfVirtualUpdateResult {
    bool changed = false;
    bool pending = false;
    bool invalidated = false;
    bool repaint = false;
};

enum class PdfVirtualUpdateMode {
    Paint,
    Timer,
    Immediate
};

// Size and placement of a new text box at a click.
struct AdaptiveTextPreset {
    double fontPt = 14.0;
    double widthPt = kDefaultTextWidthPt;
    double heightPt = kDefaultTextHeightPt;
};

struct TextBoxClickPlacement {
    AdaptiveTextPreset preset;
    double left = 0.0, top = 0.0;
    TextWritingMode mode = TextWritingMode::Horizontal;
};

// Text box editing: the edited box in page points, and the snapshots the
// text-edit undo history stores.
struct TextBoxEditBounds { double left, top, right, bottom; };

struct TextEditSnapshot {
    std::wstring text;
    std::wstring fontName;
    double fontPt = 0.0;
    size_t caret = 0;
    size_t selStart = 0;
    size_t selEnd = 0;
    TextWritingMode writingMode = TextWritingMode::Horizontal;
    TextBoxEditBounds bounds{};
};

struct TextEditCommand {
    TextEditSnapshot before;
    TextEditSnapshot after;
};

// Why an editing text box is scrolled into view.
enum class TextBoxRevealIntent { TextInput, EditCommand, Layout };

static constexpr size_t kAnnotHistoryLimit = 30;
static constexpr size_t kTextEditHistoryLimit = 100;

// Zoom focus kept across a zoom animation, and an in-progress scrollbar drag.
struct ZoomAnchor {
    bool valid = false;
    int pageIndex = -1;
    double xPt = 0.0;
    double yPt = 0.0;
    POINT focusClient{};
};
struct PdfScrollbarTrackState {
    bool active = false;
    int bar = SB_VERT;
};

// Zoom and render-scale tuning.
static constexpr int kZoomTimerIntervalMs = 24; // debounce heavy rerender after direct zoom feedback
static constexpr double kPdfRenderMinScale = 0.75;

// Timer IDs must be unique per HWND; view_state.cppinc checks the whole set.
static constexpr UINT_PTR kZoomTimerId = 0x2005;
static constexpr UINT_PTR kPdfBitmapRetentionTimerId = 0x2004;

// ---------------------------------------------------------------------------
// pdf_view.cpp: dialogs and notices owned by the PDF view.
void ShowPdfSoftNotice(HWND owner, const std::wstring& text,
                       SoftNoticeKind kind = SoftNoticeKind::Info);
void ShowPdfMessageDialog(HWND owner, const std::wstring& title,
                          const std::wstring& message, SoftNoticeKind kind,
                          const std::vector<SilentDialogPath>& paths = {});
SilentDialogResult ShowPdfDialog(HWND owner, const SilentDialogOptions& options);
bool ConfirmPdfYesNo(HWND owner, const std::wstring& title, const std::wstring& message,
                     SoftNoticeKind kind, SilentDialogResult defaultResult,
                     SilentDialogResult escapeResult);
void QueuePdfOpenPasswordForNextLoad(const std::string& passwordUtf8);
// Whether a password waits for the next load. The password itself stays in pdf_view.cpp.
bool HasPendingPdfOpenPassword();
void EnsureAnnotationIds(std::vector<Annotation>& annots);
void EnsureAnnotationTextLines(Annotation& ann);

// ---------------------------------------------------------------------------
// navigation.cppinc: flow geometry and the initial-viewport transaction.
PdfFlowMode CurrentFlowMode();
bool PdfSinglePageModeActive();
bool FlowIsVertical(PdfFlowMode mode);
bool FlowPrimaryDirPositive(PdfFlowMode mode);
double FlowCrossPaddingX(PdfFlowMode mode);
double FlowCrossPaddingY(PdfFlowMode mode);
double PageClientLeft(int pageIndex);
double PageClientTop(int pageIndex);
double MaxScrollY(int viewH);
extern pdf_text_edit::ViewFollow g_pdfTextEditViewFollow;

// A UI-thread transaction: reentrant size/paint may update geometry, but must
// not schedule page pixels until initial fit and saved anchor are both final.
extern unsigned g_pdfInitialViewportUpdateDepth;
class PdfInitialViewportUpdateGuard {
public:
    PdfInitialViewportUpdateGuard() noexcept { ++g_pdfInitialViewportUpdateDepth; }
    ~PdfInitialViewportUpdateGuard() { --g_pdfInitialViewportUpdateDepth; }
    PdfInitialViewportUpdateGuard(const PdfInitialViewportUpdateGuard&) = delete;
    PdfInitialViewportUpdateGuard& operator=(const PdfInitialViewportUpdateGuard&) = delete;
};

// ---------------------------------------------------------------------------
// document_io.cppinc
bool LoadImageDocument(HWND pdfWnd, const std::wstring& path);

// ---------------------------------------------------------------------------
// view_state.cppinc: restoring the view of a reopened document, zoom and fit.
void QueuePendingPdfRestoreForPath(const std::wstring& path, bool useOpeningPreference = true);
void SaveLastPdfViewInfoAndQueueRestore(const std::wstring& path, bool useOpeningPreference);
void BuildInitialPdfPageCaches(HWND pdfWnd);
bool ApplyPendingPdfRestore(HWND pdfWnd);
bool HasPendingPdfRestore();
void ClearPendingPdfRestore();
bool BuildCurrentPdfViewRecord(PdfViewRestorePoint& out);
bool ApplyPdfViewAnchor(HWND pdfWnd, int pageIndex, double xPt, double yPt);
std::optional<double> CalcFitWidthScale(HWND pdfWnd, double pageWidthPt);
std::optional<double> CalcFitHeightScale(HWND pdfWnd, double pageHeightPt);
double ComputePdfRenderScale(double displayScale);
void UpdatePendingFitSizeFromPages();
bool ScaleImagePixelsWic(const uint8_t* src, int srcW, int srcH, int srcStride,
                         int destW, int destH, std::vector<uint8_t>& out, std::wstring* err);
extern std::optional<PdfViewRestorePoint> g_pendingPdfRestore;
extern bool g_usePdfOpeningPreference;
extern bool g_restorePdfOpeningAnchor;
extern bool g_zoomAnimating;
extern bool g_pendingInitialFitWidth;
extern double g_pendingInitialFitWidthPt;
extern bool g_pendingInitialFitHeight;
extern double g_pendingInitialFitHeightPt;

// ---------------------------------------------------------------------------
// layout_cache.cpp: page layout, scroll clamping, render worker and caches.
void UpdatePageLayout(HWND pdfWnd);
void ClampPdfScroll(int viewH, int viewW, bool observeTravel = true);
PdfVirtualUpdateResult UpdatePdfVirtualScrollCaches(
    HWND pdfWnd, PdfVirtualUpdateMode mode = PdfVirtualUpdateMode::Immediate);
PdfVirtualUpdateResult ApplyPdfVirtualRenderResults(HWND hwnd);
void InvalidatePdfRenderGeneration();
void MarkPdfVirtualScrollInput();
void MarkPdfVirtualViewportChange();
void ShutdownPdfVirtualRenderWorker();
void StopPdfBitmapRetentionTimer();
bool EnsurePdfPageTextCoverage(int pageIndex);
// Whether a text-coverage render is still queued for the worker.
bool HasQueuedPdfTextCoverageJob();
bool EnsurePdfPageCoordinates(int pageIndex);
page_rotation::Point PdfPointForView(const PageCache& page, double x, double y);
bool LoadPdfPageCharBoxes(int pageIndex, std::vector<PageCache::CharBox>& out);
bool LoadPdfPageReadableGlyphs(int pageIndex, std::vector<PageCache::ReadableGlyph>& out);
bool LoadPdfPageReadablePaths(int pageIndex, std::vector<PageCache::ReadablePath>& out);
void EvictPageBitmap(PageCache& page);
void EvictPageCharBoxes(PageCache& page);
extern bool g_pdfVirtualRenderTimerArmed;
extern HWND g_pdfVirtualRenderTimerHwnd;
extern ULONGLONG g_pdfBitmapRetentionDeadline;
extern HWND g_pdfBitmapRetentionTimerHwnd;

// ---------------------------------------------------------------------------
// annotation_edit.cppinc: the annotation being edited and history flags.
void ResetEditOriginal();
std::wstring BuildMismatchMessage(const clrop::PdfId& fileId, const clrop::PdfId& current);
extern std::vector<AnnotCommand> g_annotUndo;
extern std::vector<AnnotCommand> g_annotRedo;
extern std::vector<AnnotCommand> g_pendingAnnotStageCommands;
extern std::wstring g_pendingAnnotStageTargetPath;
extern bool g_pendingAnnotStageCommandsValid;
extern bool g_annotHistoryDirty;
extern bool g_annotHistoryLoadWarned;

// ---------------------------------------------------------------------------
// annotation_store.cpp: annotation history persistence.
bool LoadAnnotHistoryForCurrentPdf();
bool SaveAnnotHistoryIfNeeded();
// The fast identity of the open PDF that annotation files are matched against.
clrop::PdfId BuildCurrentOpenPdfFastId();

// ---------------------------------------------------------------------------
// Text box editing and annotation edit history, shared by annotation_edit.cpp
// and the view (grouped by the file that defines each item).
// pdf_view.cpp
[[nodiscard]] TextBoxEditBounds InitialTextBoxEditBounds(const PageCache& page, double anchorX,
    double anchorY, double width, double height, int contentRotation);
void BeginPdfTextInputAccessibility(HWND hwnd) noexcept;
bool CanonicalizeAnnotation(Annotation& annotation);
void ClearEditSelection();
void ClearTextBoxRasterCache();
void EnablePdfViewIme(HWND hwnd);
void EnsureAnnotationId(Annotation& ann, const std::vector<Annotation>& annots, int selfIndex = -1);
int FindAnnotIndexByIdOrFallback(const std::wstring& id, int fallbackIndex);
bool HitTestEditCaretFromClientPoint(const POINT& pt, size_t* outEditIndex, bool clampToOuter);
Annotation ProjectAnnotationForView(const Annotation& source);
void RecalcEditingTextboxSize(bool includeComp);
void SetAnnotationInputBasis(Annotation& annotation);
void UpdateImeWindowPosition(HWND hwnd, bool updateCandidate);
// navigation.cppinc
bool EnsureEditingTextBoxVisible(HWND hwnd, const wchar_t* reason, TextBoxRevealIntent intent = TextBoxRevealIntent::TextInput);
bool GetEditingTextBoxClientRect(RECT* out);
void InvalidateEditingTextBoxRect(HWND hwnd, const RECT* before = nullptr);
// interaction_overlay.cppinc
bool HitTestPagePoint(const POINT& pt, int& pageIndex, double& pdfX, double& pdfY, double& pageTopOut);
// view_state.cppinc
double ResolveAdaptiveTextFontPtForPage(int pageIndex, double preferredBasePt);
// history_reveal.cppinc
void RevealAnnotationHistoryCommand(HWND hwnd, const AnnotCommand& command, bool undo);
void RevealEditingTextHistory(HWND hwnd);
// annotation_edit.cppinc
void BeginTextEdit(HWND hwnd, int pageIndex, double anchorX, double anchorY, double wPt, double hPt, const std::wstring& text, const std::wstring& fontName, double fontPt, int contentRotation = 0, TextWritingMode writingMode = TextWritingMode::Horizontal, const POINT* caretClick = nullptr);
void ClearTextEditHistory();
bool FinalizePendingTextEditChange();
void RecordAnnotAdd(int index, const Annotation& ann, bool revealLatest = true);
void RecordAnnotRemove(int index, const Annotation& ann);
void RecordAnnotUpdate(int beforeIndex, int afterIndex, const Annotation& before, const Annotation& after);
void RecordTextEditChange();
bool RedoAnnotCommand(HWND owner);
bool RedoTextEdit(HWND hwnd);
bool TryCaptureTextEditSnapshot(TextEditSnapshot* out);
bool UndoAnnotCommand(HWND owner);
bool UndoTextEdit(HWND hwnd);
void EnsurePdfViewFocus(HWND hwnd);
std::wstring NormalizeMathAnnotText(const Annotation& ann);
extern bool g_editingExistingAnnot;
extern Annotation g_editingOriginal;
extern int g_editingOriginalIndex;
extern std::optional<TextEditSnapshot> g_pendingTextEditBefore;
extern std::vector<TextEditCommand> g_textEditUndo;
extern std::vector<TextEditCommand> g_textEditRedo;

// ---------------------------------------------------------------------------
// Painting, zoom, scrollbar tracking, shape rotation and document loading,
// shared by render.cpp, zoom_flow.cpp, history_reveal.cpp,
// shape_rotation_interaction.cpp, document_io.cpp and the view.
// settings.cpp; declared here to keep settings.h out of the PDF view.
void UpdateScrollDirectionMenuChecks();
// shape_rotation_interaction.cppinc
// The annotation to paint while its rotation is being dragged.
const Annotation& ShapeRotationForPaint(const Annotation& view,Annotation& preview);
void BindShapeRotation(HWND hwnd,int index);
bool IsShapeRotationHandle(HWND hwnd,const POINT& pt);
void ResetShapeRotation(HWND hwnd);
bool ShapeRotationMessage(HWND hwnd,UINT msg,WPARAM key,LPARAM value);
bool ShapeRotationPointerDown(HWND hwnd,const POINT& pt,bool ctrlDown);
bool ShapeRotationPointerMove(HWND hwnd,const POINT& pt);
bool ShapeRotationPointerUp(HWND hwnd,const POINT& pt);
void DrawShapeRotationHandles(HDC dc);
// render.cppinc
void CancelPdfScrollbarTrack(HWND hwnd);
void ReleasePdfPaintBackBuffer();
void RenderPdf(HWND hwnd, HDC hdc, const RECT& client, const RECT& paintRequest);
void StartPdfScrollbarTrack(HWND hwnd, int bar, double target);
bool TryGetPdfScrollbarPointTarget(HWND hwnd, int bar, double minPos, double maxPos, double* outTarget);
extern PdfScrollbarTrackState g_pdfScrollbarTrack;
// zoom_flow.cppinc
void StepPdfZoomAnimation(HWND pdfWnd);
bool TryApplyInitialFitHeight(HWND pdfWnd);
bool TryApplyInitialFitWidth(HWND pdfWnd);
void ApplyPdfScaleDirect(HWND pdfWnd, double newScale, POINT focusInClient, bool renderPages);
// pdf_view.cpp
std::optional<std::string> ConsumePendingPdfOpenPasswordUtf8();
HWND PdfDialogOwner(HWND owner);
bool PromptPdfOpenFailureReload(HWND owner, const std::wstring& title, const std::wstring& message);
void CommitTextEditing(HWND hwnd, bool commit);
bool ShouldShowEmptyViewGuide();
void SetEditingAnnotationBounds(Annotation& annotation);
// view_state.cppinc
bool LoadImagePixelsWic(const std::wstring& path, std::vector<uint8_t>& pixels, int& outW, int& outH, int& outStride, double& outDpiX, double& outDpiY, std::wstring* err);
void RestorePendingPdfPageRotations();
double MaxPageHeightPtAround(int centerIndex, int radius = 1);
double MaxPageWidthPtAround(int centerIndex, int radius = 1);
double NormalizeZoomScaleValue(double scale);
void StopPdfZoomAnimation(HWND pdfWnd);
extern ZoomAnchor g_zoomAnchor;
extern double g_zoomTargetScale;
// navigation.cppinc
std::wstring NormalizeFlowModeString(const std::wstring& mode);
PdfFlowMode ParsePdfFlowMode(const std::wstring& mode);
double MinScrollY(int viewH);
double DocToClientX(double docX);
double DocToClientY(double docY);
double PdfPtToDocX(int pageIndex, double xPt);
double PdfPtToDocY(int pageIndex, double yPt);
// interaction_overlay.cppinc
void DrawAnnotations(HDC hdc, const RECT& client, const pdf_magnifier::Transform& paint = {});
void DrawEraserHitVisualization(HDC hdc, const RECT& client);
void DrawInProgress(HDC hdc, const RECT& client);
void DrawMagnifierLens(HDC hdc, const RECT& client);
void DrawPdfSearchResultMarker(HDC hdc, const RECT& client);
void DrawReadableTextOverlay(HDC hdc, const RECT& client);
void DrawTextBoxHoverCaret(HDC hdc, const RECT& client);
void DrawTextSelection(HDC hdc);
bool HitTestAnnotationForMove(const POINT& pt, Annotation::Type preferred, int& outIndex);
bool PtRectToClientRect(int pageIndex, double x1, double y1, double x2, double y2, RECT& out);

// ---------------------------------------------------------------------------
// Layout units, scrolling, selection colors and saved view records, shared by
// view_state.cpp and the view.
// view_state.cppinc
[[nodiscard]] bool TrySaveLastPdfViewInfo(const std::vector<int>& savedTurns);
[[nodiscard]] TextBoxClickPlacement NewTextBoxPlacement(int pageIndex, double x, double y);
void AddPrimaryScroll(double delta, int viewH, int viewW);
int CaretThicknessForLineHeight(int lineHeightClient);
PanAxisLock DetectPanAxisLock(int dx, int dy);
std::filesystem::path LastPdfViewFilePath();
int LayoutPadPx();
double LayoutPxToPt(int px);
double LayoutToClientScale();
int MeasureTextLineHeightPx(double fontPt, const std::wstring& fontName, double scale);
double NewTextBoxTopFromClickY(double clickYpt, double fontPt, const std::wstring& fontName, double scale);
double PrimaryPageScrollAmount(int viewH, int viewW);
int PtToLayoutPx(double pt);
bool ReadPdfViewRecordForPath(const std::wstring& path, PdfViewRestorePoint& out);
COLORREF SelectionFillColor();
double ZoomInputBaseScale();
SelectionStyleMode GetSelectionStyleMode();
AdaptiveTextPreset ComputeAdaptiveTextPresetForPage(int pageIndex, double preferredBasePt);
// input.cppinc
[[nodiscard]] double TextBoxReeditLineHeightPt(const Annotation& ann);
