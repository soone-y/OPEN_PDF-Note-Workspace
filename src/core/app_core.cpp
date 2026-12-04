#include <richedit.h>
// file: core/app_core.cpp
#include "core/app_core.h"
#include "core/line_tool_styles.h"
#include "core/localization.h"
#include "core/text_encoding.h"
#include "core/utf8_file_read.h"
#include "note/note_file_policy.h"
#include "core/json_fields.h"
#include "app/startup_instance.h"
#include "core/font_list.h"
#include "core/atomic_write.h"
#include "core/fault_injection.h"
#include "core/preview_trace.h"
#include "core/ui_notify.h"
#include "ui/soft_notice_appearance.h"
#include "settings/settings.h"
#include "core/localization.h"
#include "core/annot_tool_shortcut_runtime.h"
#include "workspace/workspace_actions.h"
#include "workspace/annot_tool_shortcut_store.h"
#include "workspace/managed_config_write.h"
#include "workspace/workspace_config_json.h"
#include "workspace/workspace_config_store.h"
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <cctype>
#include <cstdlib>

using json_fields::ParseJsonStringField;
using json_fields::ReplaceOrInsertJsonStringField;

static HWND AppCoreDialogOwner(HWND owner) {
    return owner ? owner : g_hMainWnd;
}

static void ShowAppCoreSoftNotice(HWND owner, const std::wstring& text,
                                  SoftNoticeKind kind = SoftNoticeKind::Info) {
    ShowSoftNotice(AppCoreDialogOwner(owner), text, kind);
}

void ShowConfigurationMessage(HWND owner, const std::wstring& title,
                                     const std::wstring& message, SoftNoticeKind kind) {
    if (IsUiAutomationEnabled()) {
        // Modal recovery notices are correct for an interactive user but would
        // deadlock a non-interactive verification run before it can record its
        // result. Keep the warning observable without blocking the test flow.
        ShowAppCoreSoftNotice(owner, message, kind);
        return;
    }
    ShowSilentMessageDialog(AppCoreDialogOwner(owner), title, message, kind);
}

static bool ConfirmAppCoreYesNo(HWND owner, const std::wstring& title, const std::wstring& message,
                                SoftNoticeKind kind, SilentDialogResult defaultResult,
                                SilentDialogResult escapeResult) {
    SilentDialogOptions options;
    options.title = title;
    options.message = message;
    options.kind = kind;
    options.buttons = SilentDialogButtons::YesNo;
    options.defaultResult = defaultResult;
    options.escapeResult = escapeResult;
    return ShowSilentDialog(AppCoreDialogOwner(owner), options) == SilentDialogResult::Yes;
}


// ---------------------------------------------------------------------
// Globals definition
// ---------------------------------------------------------------------
HINSTANCE g_hInst = nullptr;

HWND g_hLectureList = nullptr;
HWND g_hSessionList = nullptr;
HWND g_hPdfList = nullptr;
HWND g_hNoteList = nullptr;
HWND g_hMainWnd = nullptr;
HWND g_hPdfView = nullptr;
HWND g_hPdfToolbar = nullptr;
HWND g_hBtnClearAnn = nullptr;
HWND g_hBtnToggleAnn = nullptr;
HWND g_hBtnNewLecture = nullptr;
HWND g_hBtnNewSession = nullptr;
HWND g_hBtnNewNote = nullptr;
HWND g_hBtnToggleLeftPane = nullptr;
HWND g_hBtnModeSelect = nullptr;
HWND g_hBtnModePan = nullptr;
HWND g_hBtnModeMagnifier = nullptr;
HWND g_hBtnModeMarker = nullptr;
HWND g_hBtnModeMarkerFree = nullptr;
HWND g_hBtnModeMarkerLine = nullptr;
HWND g_hBtnModeMarkerArrow = nullptr;
HWND g_hBtnModeMarkerWave = nullptr;
HWND g_hBtnModeText = nullptr;
HWND g_hBtnModeLine = nullptr;
HWND g_hBtnModeArrow = nullptr;
HWND g_hBtnModeWave = nullptr;
HWND g_hBtnModeFreehand = nullptr;
HWND g_hBtnModeShape = nullptr;
HWND g_hBtnModeEraser = nullptr;
HWND g_hComboFont = nullptr;
HWND g_hComboFontSize = nullptr;
HWND g_hComboFontSizeAlt = nullptr;
HWND g_hRadioFontSizeSlotA = nullptr;
HWND g_hRadioFontSizeSlotB = nullptr;
HWND g_hChkTextReadableBackground = nullptr;
HWND g_hRadioTextReadableBackgroundNormal = nullptr;
HWND g_hRadioTextReadableBackgroundInverted = nullptr;
HWND g_hChkTextAutoWrap = nullptr;
HWND g_hChkTextVertical = nullptr;
HWND g_hChkPanMouseWheelZoom = nullptr;
HWND g_hComboStrokeWidth = nullptr;
HWND g_hAnnotShow = nullptr;
HWND g_hAnnotSettings = nullptr;
HWND g_hAnnotClear = nullptr;
HWND g_hAnnotList = nullptr;
HWND g_hAnnotSummary = nullptr;
HWND g_hNoteEdit = nullptr;
HWND g_hNoteRender = nullptr;
HWND g_hBottomNote = nullptr;
HWND g_hBottomMath = nullptr;
HWND g_hBottomRight = nullptr; // legacy alias
HMENU g_hMainMenu = nullptr;
HMENU g_hBottomPaneMenu = nullptr;
HMENU g_hBottomPaneMenuSettings = nullptr;
HMENU g_hScrollDirectionMenu = nullptr;
HACCEL g_hAccel = nullptr;
int g_noteShortcutHeadingLevel = 1;
std::vector<HWND> g_colorButtons;
HWND g_hBtnPaletteCustom = nullptr;

PdfViewState g_pdf;
std::recursive_mutex g_pdfiumMutex;
std::wstring g_workspaceRoot;
std::wstring g_currentNotePath;
std::wstring g_currentSessionPath;
bool g_noteNormalMode = false;
DWORD g_noteNormalCaret = 0;
bool g_noteVimModeEnabled = true;
bool g_noteVimCaretLineRawTextVisible = false;
bool g_noteVimClickEntersInsertMode = true;
bool g_noteDirty = false;
bool g_noteNeedsIntegrate = false;
bool g_annotsDirty = false;
bool g_annotsNeedsIntegrate = false;
bool g_annotsRequireStrongValidation = false;
bool g_annotsLoadedPdfIdValid = false;
clrop::PdfId g_annotsLoadedPdfId;
std::vector<HighlightRange> g_highlightRanges;
COLORREF g_highlightMarkColor = RGB(255, 245, 200);
COLORREF g_highlightHeadingColor = RGB(220, 240, 255);
int g_markFontPx = 0;
int g_headingFontPx = 0;
std::wstring g_previewNote;
BottomPanePin g_bottomPanePin = BottomPanePin::Note;
BottomNoteMode g_bottomNoteMode = BottomNoteMode::Legacy;
NotePlacement g_notePlacement = NotePlacement::Bottom;

std::vector<std::unique_ptr<NodeData>> g_nodeStore;
std::vector<ShortcutItem> g_shortcuts;
std::vector<Annotation> g_annots;
std::vector<std::wstring> g_lectures;
std::vector<SessionEntry> g_sessions;
std::vector<FileEntry> g_pdfFiles;
std::vector<FileEntry> g_noteFiles;
WorkspaceConfig g_config;


int g_leftWidth  = kDefaultLeftPane;
int g_rightWidth = kDefaultRightPane;
int g_topHeight  = 520;
int g_leftSplit1 = 0;
int g_leftSplit2 = 0;
bool g_leftPaneCollapsed = false;
bool g_draggingLeft  = false;
bool g_draggingRight = false;
bool g_draggingHoriz = false;
bool g_draggingLeftTop = false;
bool g_draggingLeftMid = false;
POINT g_dragStart{};
int g_leftStart  = 0;
int g_rightStart = 0;
int g_topStart   = 0;
int g_leftSplitStart1 = 0;
int g_leftSplitStart2 = 0;
double g_scrollVelocity = 0.0;
bool g_showAnnots = true;
bool g_readableTextOverlay = false;
bool g_showMathList = true;
ToolMode g_toolMode = ToolMode::Select;
MagnifierShape g_magnifierShape = MagnifierShape::Circle;
double g_magnifierZoom = 2.0;
int g_magnifierSizeDip = 120;
MagnifierPosition g_magnifierPosition = MagnifierPosition::Center;
ShapeKind g_shapeKind = ShapeKind::Rectangle;
// The first visible Shape-family entry is Stroke > Line. Keep the runtime
// default aligned with that order until a workspace selection is restored.
ShapeDrawMode g_shapeDrawMode = ShapeDrawMode::Outline;
ShapeDetail g_shapeDetail = ShapeDetail::Line;
ShapeToolSelection g_shapeToolSelection{};
ToolMode g_markerGroupMode = ToolMode::MarkerText;
ToolMode g_penGroupMode = ToolMode::Freehand;
ToolMode g_shapeGroupMode = ToolMode::Line;

WNDPROC g_oldNoteProc = nullptr;
std::wstring g_currentLecturePath;
std::wstring g_textFontName;
double g_textFontPt = 14.0;
bool g_textFontUseA4Scale = true;
int g_textFontActiveSizeSlot = 0;
double g_textFontPtSlotA = 14.0;
double g_textFontPtSlotB = 20.0;
bool g_textFontUseA4ScaleSlotA = true;
bool g_textFontUseA4ScaleSlotB = true;
bool g_textBoxReadableBackground = false;
bool g_textBoxReadableBackgroundInverted = false;
bool g_textBoxAutoWrap = true;
bool g_textBoxVertical = false;
SavedToolbarState g_preEditToolbarState;
ArrowHead g_arrowHead = ArrowHead::Single;
bool g_markerTextUnderline = false;
std::wstring g_lineDashStyle = L"solid";
std::wstring g_noteFontName;
double g_noteFontPt = 10.0;
std::wstring g_noteRenderFontName;
std::wstring g_noteRenderJpFontName;
double g_noteRenderFontPt = 10.0;
NoteSystem g_noteSystem = NoteSystem::Legacy;
bool g_noteRenderEnabled = true;
bool g_noteRawOnly = false;
bool g_noteRenderMath = true;
bool g_noteWrapEnabled = true;
bool g_noteGridEnabled = false;
int g_noteGridPitch = 24;
COLORREF g_noteBgColor = RGB(255, 255, 255);
COLORREF g_noteFgColor = RGB(0, 0, 0);
COLORREF g_noteShortcutBackColor = RGB(0xFF, 0xF7, 0xE8);
COLORREF g_noteShortcutTextColor = RGB(0x00, 0xAA, 0x7B);

// ---------------------------------------------------------------------
// Utility helpers (moved from original)
// ---------------------------------------------------------------------
std::string WideToUTF8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                  nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                        s.data(), len, nullptr, nullptr);
    return s;
}

std::wstring UTF8ToWide(const std::string& s) {
    return text_encoding::DecodeUtf8WithReplacement(s);
}

bool IsEnglishUi() {
    return localization::IsEnglishBuild();
}

void UpdateLinkModeButtonState(bool active) {
    const std::wstring label = localization::Text(active ? L"link.active" : L"link.idle");
    if (g_hBtnShortcutPdfLink) {
        SetWindowTextW(g_hBtnShortcutPdfLink, label.c_str());
    }
}

void UpdateWindowTitle(HWND hWnd) {
    const auto& ui = GetUiText();
    std::wstring title = ui.appTitle;
    if (!HasOfficeConversionFeature()) {
        title += L" Lite";
    }
    const std::wstring& logicalPdfPath = CurrentLogicalPdfPath();

    auto appendField = [&title](bool useDoublePipe, std::wstring_view label, const std::wstring& value) {
        if (value.empty()) return false;
        title += useDoublePipe ? L" || " : L" | ";
        title += label;
        title += L":";
        title += value;
        return true;
    };

    appendField(true, L"WS", g_workspaceRoot);

    bool detailStarted = false;
    detailStarted |= appendField(!detailStarted, L"Lec", std::filesystem::path(g_currentLecturePath).filename().wstring());
    detailStarted |= appendField(!detailStarted, L"Ses", std::filesystem::path(g_currentSessionPath).filename().wstring());
    detailStarted |= appendField(!detailStarted, L"PDF", std::filesystem::path(logicalPdfPath).filename().wstring());
    detailStarted |= appendField(!detailStarted, L"Note", std::filesystem::path(g_currentNotePath).filename().wstring());

    if (g_noteDirty || g_annotsDirty || g_noteNeedsIntegrate || g_annotsNeedsIntegrate) title += L"*";
    SetWindowTextW(hWnd, title.c_str());
}

const std::wstring& CurrentLogicalPdfPath() {
    return g_pdf.path;
}

FPDF_DOCUMENT CurrentLogicalPdfDocument() {
    return g_pdf.doc;
}

const std::vector<Annotation>* CurrentLogicalPdfAnnotations() {
    return &g_annots;
}

// ---------------------------------------------------------------------
// list / file helpers
// ---------------------------------------------------------------------
bool IsPdfFile(const std::filesystem::path& p) {
    auto ext = p.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    return ext == L".pdf";
}

bool IsImageFile(const std::filesystem::path& p) {
    auto ext = p.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    return ext == L".png" || ext == L".jpg" || ext == L".jpeg";
}

bool IsPdfOrImageFile(const std::filesystem::path& p) {
    return IsPdfFile(p) || IsImageFile(p);
}

bool IsNoteFile(const std::filesystem::path& p) {
    if (note::IsStandardNotePath(p)) return true;
    return note::IsAdditionalNotePath(p, g_config.additionalNoteExtensions);
}

const std::vector<AnnotToolShortcutBinding>& AnnotToolShortcutBindings() {
    return annot_tool_shortcut_runtime::Current();
}

bool ResolveAnnotToolShortcut(const MSG& msg, AnnotToolShortcutBinding* outBinding) {
    if (outBinding) *outBinding = AnnotToolShortcutBinding{};
    if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
    const UINT vk = static_cast<UINT>(msg.wParam);
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const AnnotToolShortcutBinding* binding =
        annot_tool_shortcut_runtime::Find(annot_tool_shortcut_runtime::Current(), vk, ctrl, alt, shift);
    if (!binding) return false;
    if (outBinding) *outBinding = *binding;
    return true;
}

void SyncUserToolShortcutsToRuntime() {
    annot_tool_shortcut_runtime::Publish(
        annot_tool_shortcut_store::LoadOrDefault(std::filesystem::path(g_workspaceRoot)));
}

bool ReplaceAnnotToolShortcutBindings(const std::vector<AnnotToolShortcutBinding>& bindings) {
    auto accepted = annot_tool_shortcut_store::Save(std::filesystem::path(g_workspaceRoot), bindings);
    if (!accepted) return false;
    annot_tool_shortcut_runtime::Publish(std::move(*accepted));
    // The empty-view guide reads accepted runtime bindings on its next paint.
    if (g_hPdfView) InvalidateRect(g_hPdfView, nullptr, FALSE);
    return true;
}

COLORREF ToolColorForMode(ToolMode mode) {
    return annot_tool_styles::ColorForMode(mode).value_or(g_activeColor);
}

void SyncLegacyShapeStateFromDetail() {
    if (ShapeDetailUsesBox(g_shapeDetail)) {
        g_shapeKind = ShapeKindForShapeDetail(g_shapeDetail);
    }
    g_shapeGroupMode = ToolModeForShapeDetail(g_shapeDetail);
    g_shapeToolSelection = ShapeToolSelectionForMode(g_shapeGroupMode, g_shapeDrawMode);
}

WorkspaceConfig LoadWorkspaceConfig(const std::wstring& root) {
    return workspace_config_store::Load(root, g_workspaceRoot);
}

bool SaveWorkspaceConfigToFile(const std::filesystem::path& path, const WorkspaceConfig& cfg) {
    return workspace_config_store::SaveToFile(path, cfg, g_workspaceRoot);
}

void SaveWorkspaceConfig(const std::wstring& root, const WorkspaceConfig& cfg) {
    (void)workspace_config_store::Save(std::filesystem::path(root), cfg, g_workspaceRoot);
}

bool TryPersistConfig() {
    if (ShapeDetailIsLinear(g_shapeDetail)) {
        g_config.lastLinearShapeDetail = g_shapeDetail;
    }
    if (!g_workspaceRoot.empty()) {
        g_config.leftWidth  = g_leftWidth;
        g_config.rightWidth = g_rightWidth;
        g_config.topHeight  = g_topHeight;
        g_config.leftSplit1 = g_leftSplit1;
        g_config.leftSplit2 = g_leftSplit2;
        g_config.leftPaneCollapsed = g_leftPaneCollapsed;
        g_config.showAnnots = g_showAnnots;
        g_config.notePlacement = NotePlacementToString(g_notePlacement);
        g_config.textFontName = g_textFontName;
        if (std::clamp(g_textFontActiveSizeSlot, 0, 1) == 1) {
            g_textFontPtSlotB = g_textFontPt;
            g_textFontUseA4ScaleSlotB = g_textFontUseA4Scale;
        } else {
            g_textFontPtSlotA = g_textFontPt;
            g_textFontUseA4ScaleSlotA = g_textFontUseA4Scale;
        }
        g_config.textFontPt = g_textFontPt;
        g_config.textFontUseA4Scale = g_textFontUseA4Scale;
        g_config.textFontActiveSizeSlot = std::clamp(g_textFontActiveSizeSlot, 0, 1);
        g_config.textFontPtSlotA = g_textFontPtSlotA;
        g_config.textFontPtSlotB = g_textFontPtSlotB;
        g_config.textFontUseA4ScaleSlotA = g_textFontUseA4ScaleSlotA;
        g_config.textFontUseA4ScaleSlotB = g_textFontUseA4ScaleSlotB;
        g_config.textBoxReadableBackground = g_textBoxReadableBackground;
        g_config.textBoxReadableBackgroundInverted = g_textBoxReadableBackgroundInverted;
        g_config.textBoxAutoWrap = g_textBoxAutoWrap;
        g_config.textBoxVertical = g_textBoxVertical;
        g_config.noteFontName = g_noteFontName;
        g_config.noteFontPt = g_noteFontPt;
        g_config.noteRenderFontName = g_noteRenderFontName;
        g_config.noteRenderJpFontName = g_noteRenderJpFontName;
        g_config.noteRenderFontPt = g_noteRenderFontPt;
        g_config.noteSystem = NoteSystemToString(g_noteSystem);
        g_config.noteRenderEnabled = g_noteRenderEnabled;
        g_config.noteRawOnly = g_noteRawOnly;
        g_config.noteRenderMath = g_noteRenderMath;
        g_config.noteWrapEnabled = g_noteWrapEnabled;
        g_config.noteVimModeEnabled = g_noteVimModeEnabled;
        g_config.noteVimCaretLineRawTextVisible = g_noteVimCaretLineRawTextVisible;
        g_config.noteVimClickEntersInsertMode = g_noteVimClickEntersInsertMode;
        g_config.noteGridEnabled = g_noteGridEnabled;
        g_config.noteGridPitch = g_noteGridPitch;
        if (workspace_config_json::NormalizeNoteBgSource(g_config.noteBgSource) == L"explicit") {
            g_config.noteBgColor = g_noteBgColor;
        }
        g_config.noteFgColor = g_noteFgColor;
        g_config.noteShortcutBackColor = g_noteShortcutBackColor;
        g_config.noteShortcutTextColor = g_noteShortcutTextColor;
        line_tool_styles::SaveToConfig(g_config);
        annot_tool_styles::SaveToConfig(g_config);
        g_config.arrowHead = ArrowHeadToString(g_arrowHead);
        g_config.lineDashStyle = workspace_config_json::NormalizeLineDashStyle(g_lineDashStyle);
        g_config.markerTextUnderline = g_markerTextUnderline;
        g_config.paletteCustomColor = g_paletteCustomColor;
        g_config.magnifierShape = MagnifierShapeToString(g_magnifierShape);
        g_config.magnifierZoom = std::clamp(g_magnifierZoom, 1.25, 4.0);
        g_config.magnifierSizeDip = std::clamp(g_magnifierSizeDip, 80, 240);
        g_config.magnifierPosition = MagnifierPositionToString(g_magnifierPosition);
        SyncLegacyShapeStateFromDetail();
        g_config.shapeDetail = UTF8ToWide(ShapeDetailKey(g_shapeDetail));
        g_config.shapeKind = ShapeKindToString(g_shapeKind);
        g_config.shapeDrawMode = ShapeDrawModeToString(g_shapeDrawMode);
        g_config.annotLastMarkerDetail = UTF8ToWide(AnnotToolModeKey(g_markerGroupMode));
        g_config.annotLastPenDetail = UTF8ToWide(AnnotToolModeKey(g_penGroupMode));
        g_config.annotLastShapePresentation = UTF8ToWide(ShapeToolPresentationKey(g_shapeToolSelection.presentation));
        g_config.annotLastShapeGeometry = UTF8ToWide(ShapeToolGeometryKey(g_shapeToolSelection.geometry));
        g_config.annotLastShapeDetail = UTF8ToWide(AnnotToolModeKey(g_shapeGroupMode));
        g_config.showMathList = g_showMathList;
        static std::wstring s_lastPersistConfigErrorPath;
        static DWORD s_lastPersistConfigErrorTick = 0;
        const std::filesystem::path configPath = std::filesystem::path(g_workspaceRoot) / L"workspace.json";
        if (!workspace_config_store::Save(std::filesystem::path(g_workspaceRoot), g_config, g_workspaceRoot)) {
            DWORD now = GetTickCount();
            const std::wstring key = configPath.wstring();
            if (key != s_lastPersistConfigErrorPath || (now - s_lastPersistConfigErrorTick) >= 10000) {
                s_lastPersistConfigErrorPath = key;
                s_lastPersistConfigErrorTick = now;
                std::wstring msg = localization::Format(L"core.workspace_settings.save_failed",
                                                        {{L"PATH", configPath.filename().wstring()}});
                ShowAppCoreSoftNotice(g_hMainWnd, msg, SoftNoticeKind::Warning);
            }
            return false;
        }
        fault_injection::MaybePauseForCrashTest(L"settings_after_workspace_write");
        return true;
    }
    return false;
}

void PersistConfig() {
    (void)TryPersistConfig();
}

const UiText& GetUiText() {
    return localization::ApplicationUiText(g_config.studentMode);
}

// workspace.jsonのclassDirをチェックし、ずれていればユーザーに選択を促す
void CheckAndPromptClassdirMismatch(HWND hWnd, const std::wstring& workspaceRoot) {
    std::filesystem::path wsjson = std::filesystem::path(workspaceRoot) / L"workspace.json";
    if (!std::filesystem::exists(wsjson)) return;
    
    std::wstring readErr;
    std::string wsjson_str;
    if (!utf8_file::ReadLimited(wsjson, workspace_config_json::kMaxWorkspaceJsonBytes, &wsjson_str, &readErr)) {
        return;
    }
    auto classdir = ParseJsonStringField(wsjson_str, "classesDir");
    if (!classdir) return;
    
    // setup側のディレクトリ名を取得
    std::wstring setupClassdir = std::filesystem::path(workspaceRoot).filename().wstring();
    std::wstring currentClassdir = UTF8ToWide(*classdir);
    
    // ずれている場合のみ処理
    if (currentClassdir == setupClassdir) return;
    
    // ずれている場合、ユーザーに選択を促す
    std::wstring message = L"workspace.jsonのclassesDirが異なります。\n\n";
    message += L"setup.json側: " + setupClassdir + L"\n";
    message += L"workspace.json側: " + currentClassdir + L"\n\n";
    message += L"workspace.jsonを更新して合わせますか？\n";
    
    if (ConfirmAppCoreYesNo(hWnd, L"classDirの確認", message, SoftNoticeKind::Warning,
                            SilentDialogResult::No, SilentDialogResult::No)) {
        // workspace.jsonのclassesDirをsetup側のディレクトリ名に更新
        std::string newWsjson = wsjson_str;
        if (ReplaceOrInsertJsonStringField(newWsjson, "classesDir", WideToUTF8(setupClassdir)) &&
            json_fields::IsSyntacticallyValidJsonLite(newWsjson)) {
            std::wstring werr;
            if (workspace_config::AtomicWriteUtf8WithWorkspaceDirs(wsjson, newWsjson, std::filesystem::path(workspaceRoot), &werr)) {
                ShowAppCoreSoftNotice(hWnd, L"workspace.json の classesDir を更新しました。",
                                      SoftNoticeKind::Info);
            }
        }
    }
}


ui::SoftNoticeAppearance ui::CurrentSoftNoticeAppearance() {
    return {g_hUIFont, g_theme.accent, g_theme.panelBg, g_theme.buttonBorder, g_theme.panelText};
}

// --- Global Beep Filter ---
static HHOOK g_hBeepFilterHook = nullptr;

static LRESULT CALLBACK BeepFilterHookProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code >= 0 && wParam == PM_REMOVE) {
        MSG* msg = reinterpret_cast<MSG*>(lParam);
        if (msg->message == WM_CHAR && (msg->wParam == L'\r' || msg->wParam == 27)) {
            wchar_t cls[64]{};
            if (GetClassNameW(msg->hwnd, cls, 63)) {
                if (_wcsicmp(cls, L"Edit") == 0) {
                    LONG_PTR style = GetWindowLongPtrW(msg->hwnd, GWL_STYLE);
                    if ((style & ES_MULTILINE) == 0) {
                        msg->message = WM_NULL;
                    } else if (msg->wParam == 27) {
                        msg->message = WM_NULL;
                    }
                }
            }
        }
    }
    return CallNextHookEx(g_hBeepFilterHook, code, wParam, lParam);
}

void InstallGlobalBeepFilter() {
    if (!g_hBeepFilterHook) {
        g_hBeepFilterHook = SetWindowsHookExW(WH_GETMESSAGE, BeepFilterHookProc, nullptr, GetCurrentThreadId());
    }
}
