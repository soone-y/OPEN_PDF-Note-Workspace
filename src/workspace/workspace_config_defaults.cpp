#include "core/app_core.h"
#include "core/line_tool_styles.h"

#include "core/localization.h"

#include <algorithm>
#include <optional>

namespace {

static std::optional<bool> QuerySystemTouchpadInvertVertical() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\PrecisionTouchPad",
                      0,
                      KEY_READ,
                      &hKey) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    LONG res = RegQueryValueExW(hKey, L"ScrollDirection", nullptr, &type,
                                reinterpret_cast<LPBYTE>(&value), &size);
    RegCloseKey(hKey);
    if (res != ERROR_SUCCESS || type != REG_DWORD) return std::nullopt;
    if (value == 0 || value == 1) {
        // 1 = down motion scrolls up (natural); 0 = down motion scrolls down.
        return value == 1;
    }
    return std::nullopt;
}

} // namespace

WorkspaceConfig DefaultWorkspaceConfig() {
    WorkspaceConfig cfg;
    cfg.classesDir = kDefaultClassesDir;
    cfg.cacheDir = kDefaultCacheDir;
    cfg.showAnnots = true;
    cfg.pdfFlowMode = L"v_ttb";
    cfg.pdfBitmapBudgetMiB = kPdfBitmapBudgetMiBDefault;
    cfg.pdfSinglePageMode = false;
    cfg.showPdfPageOverlay = true;
    cfg.showPdfZoomOverlay = true;
    cfg.emptyViewGuideMode = 0;
    cfg.panMouseWheelZoom = false;
    cfg.touchpadScrollStabilization = true;
    cfg.mouseWheelInvertVertical = false;
    cfg.mouseWheelInvertHorizontal = false;
    if (auto sys = QuerySystemTouchpadInvertVertical()) {
        cfg.touchpadInvertVertical = *sys;
        cfg.touchpadInvertHorizontal = *sys;
    } else {
        cfg.touchpadInvertVertical = false;
        cfg.touchpadInvertHorizontal = false;
    }
    cfg.leftWidth = g_leftWidth;
    cfg.rightWidth = g_rightWidth;
    cfg.topHeight = g_topHeight;
    cfg.windowWidth = 0;
    cfg.windowHeight = 0;
    cfg.defaultWindowWidth = 0;
    cfg.defaultWindowHeight = 0;
    cfg.leftSplit1 = 0;
    cfg.leftSplit2 = 0;
    cfg.defaultLeftWidth = 0;
    cfg.defaultRightWidth = 0;
    cfg.defaultTopHeight = 0;
    cfg.defaultLeftSplit1 = 0;
    cfg.defaultLeftSplit2 = 0;
    cfg.leftPaneCollapsed = false;
    cfg.language = L"ja";
    cfg.bottomPanePin = L"note";
    cfg.bottomNoteMode = L"legacy";
    cfg.notePlacement = L"bottom";
    cfg.colorTone = L"default";
    cfg.toneVariant = L"pure";
    cfg.quickAnnotPopupPlacement = L"auto";
    cfg.ownerDrawUi = false;
    cfg.useNativeFileDialogs = false;
    cfg.developerMode = false;
    cfg.studentMode = true;
    cfg.showMathList = true;
    cfg.downKeyLastLineAction = L"lineend";
    cfg.leftRightLineMoveAction = L"allow";
    cfg.autoPairBrackets = true;
    cfg.fullWidthParenCaretInside = false;
    cfg.fullWidthParenCancelNextLeft = false;
    cfg.noteFontPt = (g_noteFontPt > 1.0) ? g_noteFontPt : 10.0;
    cfg.noteFontName = g_noteFontName.empty() ? GetDefaultFontFaceName() : g_noteFontName;
    cfg.noteRenderFontPt = cfg.noteFontPt;
    cfg.noteRenderFontName = g_noteRenderFontName.empty() ? cfg.noteFontName : g_noteRenderFontName;
    cfg.noteRenderJpFontName = g_noteRenderJpFontName.empty() ? cfg.noteRenderFontName : g_noteRenderJpFontName;
    cfg.noteSystem = L"legacy";
    cfg.lectureSortMode = L"manual";
    cfg.sessionSortMode = L"numeric_asc";
    cfg.sessionNumberingMode = L"count";
    cfg.sessionFileLayout = L"separate_directories";
    cfg.sessionAutoOpenMode = L"edit";
    cfg.sessionAutoOpenPairLinked = false;
    cfg.noteRenderEnabled = true;
    cfg.noteRawOnly = false;
    cfg.noteRenderMath = true;
    cfg.noteWrapEnabled = true;
    cfg.noteVimModeEnabled = true;
    cfg.noteVimCaretLineRawTextVisible = false;
    cfg.noteVimClickEntersInsertMode = true;
    cfg.noteOverlayRefreshDelayMs = 400;
    cfg.noteFullReparseDelayMs = 900;
    cfg.noteMathMarginTopPercent = 75;
    cfg.noteMathSupSubGapSupPercent = 0;
    cfg.noteInlineMathVerticalAlignment = 2;
    cfg.noteGridEnabled = false;
    cfg.noteGridPitch = 24;
    cfg.selectionStyle = L"windows";
    cfg.noteBgColor = RGB(255, 255, 255);
    cfg.noteFgColor = RGB(0, 0, 0);
    cfg.noteBgSource = L"explicit";
    cfg.noteBgThemeName.clear();
    cfg.noteShortcutBackColor = RGB(0xFF, 0xF7, 0xE8);
    cfg.noteShortcutTextColor = RGB(0x00, 0xAA, 0x7B);
    cfg.noteShortcutTextTagKey = L"char";
    cfg.noteShortcutHeadingArrowInvert = false;
    cfg.noteCustomTagKey = L"c";
    cfg.noteCustomTagBold = false;
    cfg.noteCustomTagItalic = false;
    cfg.noteCustomTagUnderline = true;
    cfg.noteCustomTagStrike = false;
    cfg.noteCustomTagBackColor = false;
    cfg.noteCustomTagTextColor = false;
    cfg.noteCustomTagPresetMasks.fill(0);
    cfg.noteFontCustomization = 0;
    cfg.noteFontDigitTarget = 0;
    cfg.autoSaveSeconds = kDefaultAutoSaveSeconds;
    cfg.autoIntegrateSeconds = kAutoIntegrateModeOffSwitchExit;
    cfg.autoIntegrateCustomMinutes = kAutoIntegrateCustomMinutesDefault;
    cfg.clroNamePattern = localization::Text(L"workspace.default_note_pattern");
    cfg.textFontName = g_textFontName.empty() ? L"Meiryo" : g_textFontName;
    cfg.textFontPt = (g_textFontPt > 1.0) ? g_textFontPt : 14.0;
    cfg.textFontUseA4Scale = g_textFontUseA4Scale;
    cfg.textFontActiveSizeSlot = std::clamp(g_textFontActiveSizeSlot, 0, 1);
    cfg.textFontPtSlotA = (g_textFontPtSlotA > 1.0) ? g_textFontPtSlotA : cfg.textFontPt;
    cfg.textFontPtSlotB = (g_textFontPtSlotB > 1.0) ? g_textFontPtSlotB : 20.0;
    cfg.textFontUseA4ScaleSlotA = g_textFontUseA4ScaleSlotA;
    cfg.textFontUseA4ScaleSlotB = g_textFontUseA4ScaleSlotB;
    cfg.textBoxReadableBackground = g_textBoxReadableBackground;
    cfg.textBoxReadableBackgroundInverted = g_textBoxReadableBackgroundInverted;
    cfg.textBoxAutoWrap = g_textBoxAutoWrap;
    cfg.textBoxVertical = g_textBoxVertical;
    annot_tool_styles::SaveForNewWorkspace(cfg);
    const auto& lineStyles = line_tool_styles::Current();
    cfg.lineToolsShareStyle = true;
    cfg.lineWidthPt = (lineStyles.line.widthPt > 0.0) ? lineStyles.line.widthPt : 2.5;
    cfg.arrowWidthPt = (lineStyles.arrow.widthPt > 0.0) ? lineStyles.arrow.widthPt : cfg.lineWidthPt;
    cfg.arrowHead = ArrowHeadToString(g_arrowHead);
    cfg.waveWidthPt = (lineStyles.wave.widthPt > 0.0) ? lineStyles.wave.widthPt : cfg.lineWidthPt;
    cfg.lineDashStyle = (g_lineDashStyle == L"dash") ? L"dash" : L"solid";
    cfg.markerTextUnderline = g_markerTextUnderline;
    cfg.lineAlpha = std::clamp(lineStyles.line.alpha, 0.05, 1.0);
    cfg.arrowAlpha = std::clamp(lineStyles.arrow.alpha, 0.05, 1.0);
    cfg.waveAlpha = std::clamp(lineStyles.wave.alpha, 0.05, 1.0);
    cfg.lineColor = lineStyles.line.color;
    cfg.arrowColor = lineStyles.arrow.color;
    cfg.waveColor = lineStyles.wave.color;
    cfg.paletteCustomColor = g_paletteCustomColor;
    cfg.magnifierShape = MagnifierShapeToString(MagnifierShape::Circle);
    cfg.magnifierZoom = 2.0;
    cfg.magnifierSizeDip = 120;
    cfg.magnifierPosition = MagnifierPositionToString(MagnifierPosition::Center);
    cfg.shapeDetail = UTF8ToWide(ShapeDetailKey(g_shapeDetail));
    cfg.shapeKind = ShapeKindToString(g_shapeKind);
    cfg.shapeDrawMode = ShapeDrawModeToString(g_shapeDrawMode);
    cfg.annotLastMarkerDetail = L"marker_text";
    cfg.annotLastPenDetail = L"freehand";
    cfg.annotLastShapePresentation = L"stroke";
    cfg.annotLastShapeGeometry = L"line";
    cfg.annotLastShapeDetail = L"line";
    cfg.freehandCorrection = L"auto";
    cfg.freehandCorrectionStyle = L"auto";
    cfg.freehandCorrectionFill = L"off";
    cfg.shortcuts.clear();
    cfg.markFontPx = 0;
    cfg.headingFontPx = 0;
    cfg.markColor = -1;
    cfg.headingColor = -1;
    cfg.headingBold = true;
    cfg.headingUnderline = true;
    cfg.headingLeftBar = true;
    return cfg;
}
