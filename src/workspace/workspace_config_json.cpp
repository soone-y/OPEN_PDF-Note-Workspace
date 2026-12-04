#include "workspace/workspace_config_json.h"

#include "core/app_core.h"
#include "core/config_json_values.h"
#include "core/json_fields.h"
#include "core/json_string.h"
#include "theme/theme_calculation.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <regex>
#include <set>
#include <sstream>

namespace workspace_config_json {
using config_json_values::ColorToHex;
using config_json_values::ParseJsonBoolField;
using config_json_values::ParseJsonColor;
using config_json_values::ParseJsonColorField;
using config_json_values::ParseJsonDoubleField;
using config_json_values::ParseJsonIntField;
using json_fields::ParseJsonArrayElements;
using json_fields::ParseJsonStringArrayField;
using json_fields::ParseJsonStringField;

namespace {

static std::wstring NormalizeLectureSortMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"name" || m == L"manual" || m == L"recent") return m;
    return L"manual";
}

static std::wstring NormalizeSessionSortMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"numeric_desc" || m == L"desc" || m == L"number_desc") return L"numeric_desc";
    if (m == L"name" || m == L"lexical") return L"name";
    return L"numeric_asc";
}

static std::wstring NormalizeSessionNumberingMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"max_number" || m == L"max" || m == L"maximum") return L"max_number";
    return L"count";
}

static std::wstring NormalizeSessionFileLayout(const std::wstring& layout) {
    std::wstring value = layout;
    std::transform(value.begin(), value.end(), value.begin(), ::towlower);
    if (value == L"session_root" || value == L"root" || value == L"flat") return L"session_root";
    return L"separate_directories";
}

static std::wstring NormalizeSessionAutoOpenMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"off" || m == L"edit" || m == L"view") return m;
    return L"off";
}

static std::wstring NormalizeSelectionStyle(const std::wstring& style) {
    std::wstring s = style;
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    if (s == L"theme" || s == L"themed" || s == L"tone") return L"theme";
    if (s == L"legacy" || s == L"classic") return L"windows";
    return L"windows";
}

static std::wstring NormalizeShortcutTextTagKey(const std::wstring& key) {
    std::wstring v = key;
    std::transform(v.begin(), v.end(), v.begin(), ::towlower);
    if (v == L"c") return L"c";
    return L"char";
}

static std::wstring NormalizeNoteCustomTagKey(const std::wstring& key) {
    std::wstring v = key;
    std::transform(v.begin(), v.end(), v.begin(), ::towlower);
    if (v.empty()) return L"c";
    for (wchar_t ch : v) {
        if (!(iswalnum(ch) || ch == L'_' || ch == L'-')) return L"c";
    }
    return v;
}

static std::wstring NormalizePdfFlowMode(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"v_ttb" || m == L"v_btu" || m == L"h_ltr" || m == L"h_rtl") return m;
    return L"v_ttb";
}

static std::wstring ColorVisionThemeFromLegacyToneVariant(const std::wstring& value) {
    std::wstring v = value;
    std::transform(v.begin(), v.end(), v.begin(), ::towlower);
    if (v == L"cvd_red_green" || v == L"red_green" || v == L"protan_deutan") return L"cvd_red_green";
    if (v == L"cvd_blue_yellow" || v == L"blue_yellow" || v == L"tritan") return L"cvd_blue_yellow";
    if (v == L"cvd_monochrome" || v == L"monochrome" || v == L"achromatopsia") return L"cvd_monochrome";
    return L"";
}

} // namespace

std::wstring NormalizeLineDashStyle(const std::wstring& mode) {
    std::wstring m = mode;
    std::transform(m.begin(), m.end(), m.begin(), ::towlower);
    if (m == L"dash" || m == L"dashed" || m == L"broken") return L"dash";
    return L"solid";
}

std::wstring NormalizeNoteBgSource(const std::wstring& source) {
    std::wstring s = source;
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    if (s == L"theme" || s == L"theme_current" || s == L"theme-follow") return L"theme_current";
    if (s == L"theme_named" || s == L"theme_name" || s == L"theme_fixed") return L"theme_named";
    if (s == L"explicit" || s == L"color") return L"explicit";
    return L"explicit";
}

void Apply(const std::string& json, WorkspaceConfig& cfg) {
    if (auto s = ParseJsonStringField(json, "classesDir")) {
        cfg.classesDir = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "cacheDir")) {
        cfg.cacheDir = UTF8ToWide(*s);
    }
    if (auto b = ParseJsonBoolField(json, "showAnnots")) {
        cfg.showAnnots = *b;
    }
    if (auto s = ParseJsonStringField(json, "pdfFlowMode")) {
        cfg.pdfFlowMode = NormalizePdfFlowMode(UTF8ToWide(*s));
    }
    if (auto v = ParseJsonIntField(json, "pdfBitmapBudgetMiB")) {
        cfg.pdfBitmapBudgetMiB = std::clamp(*v, kPdfBitmapBudgetMiBMin, kPdfBitmapBudgetMiBMax);
    }
    if (auto b = ParseJsonBoolField(json, "pdfSinglePageMode")) {
        cfg.pdfSinglePageMode = *b;
    }
    if (auto b = ParseJsonBoolField(json, "showPdfPageOverlay")) {
        cfg.showPdfPageOverlay = *b;
    }
    if (auto b = ParseJsonBoolField(json, "showPdfZoomOverlay")) {
        cfg.showPdfZoomOverlay = *b;
    }
    if (auto v = ParseJsonIntField(json, "emptyViewGuideMode")) {
        cfg.emptyViewGuideMode = *v >= 0 && *v <= 2 ? *v : 0;
    }
    if (auto b = ParseJsonBoolField(json, "panMouseWheelZoom")) {
        cfg.panMouseWheelZoom = *b;
    }
    if (auto b = ParseJsonBoolField(json, "mouseWheelInvertVertical")) {
        cfg.mouseWheelInvertVertical = *b;
    }
    if (auto b = ParseJsonBoolField(json, "mouseWheelInvertHorizontal")) {
        cfg.mouseWheelInvertHorizontal = *b;
    }
    if (auto b = ParseJsonBoolField(json, "touchpadInvertVertical")) {
        cfg.touchpadInvertVertical = *b;
    }
    if (auto b = ParseJsonBoolField(json, "touchpadInvertHorizontal")) {
        cfg.touchpadInvertHorizontal = *b;
    }
    if (auto b = ParseJsonBoolField(json, "touchpadScrollStabilization")) {
        cfg.touchpadScrollStabilization = *b;
    }
    if (auto b = ParseJsonBoolField(json, "ownerDrawUi")) {
        cfg.ownerDrawUi = *b;
    }
    if (auto b = ParseJsonBoolField(json, "useNativeFileDialogs")) {
        cfg.useNativeFileDialogs = *b;
    }
    if (auto b = ParseJsonBoolField(json, "developerMode")) {
        cfg.developerMode = *b;
    }
    if (auto b = ParseJsonBoolField(json, "studentMode")) {
        cfg.studentMode = *b;
    }
    if (auto b = ParseJsonBoolField(json, "exportStandardTextAnnots")) {
        cfg.exportStandardTextAnnots = *b;
    }
    if (auto v = ParseJsonIntField(json, "quickPdfScalePercent")) {
        cfg.quickPdfScalePercent = std::clamp(*v, 13, 800);
    }
    if (auto b = ParseJsonBoolField(json, "quickPdfStandardTextAnnots")) {
        cfg.quickPdfStandardTextAnnots = *b;
    }
    if (auto b = ParseJsonBoolField(json, "quickPdfMatchPdfPaneTextLayout")) {
        cfg.quickPdfMatchPdfPaneTextLayout = *b;
    }
    if (auto b = ParseJsonBoolField(json, "quickPdfKeepPageRotation")) {
        cfg.quickPdfKeepPageRotation = *b;
    }
    if (auto b = ParseJsonBoolField(json, "quickPdfEmbedEditableData")) {
        cfg.quickPdfEmbedEditableData = *b;
    }
    if (auto v = ParseJsonIntField(json, "quickPdfTextColorMode")) {
        cfg.quickPdfTextColorMode = *v >= 0 && *v <= 3 ? *v : 0;
    }
    if (auto v = ParseJsonIntField(json, "quickPdfTextColorBackground")) {
        if (*v >= 0 && *v <= 0xffffff) cfg.quickPdfTextColorBackground = static_cast<COLORREF>(*v);
    }
    if (auto b = ParseJsonBoolField(json, "quickNoteStripMarkup")) {
        cfg.quickNoteStripMarkup = *b;
    }
    if (auto b = ParseJsonBoolField(json, "quickNoteIncludeComments")) {
        cfg.quickNoteIncludeComments = *b;
    }
    if (auto b = ParseJsonBoolField(json, "quickNoteMathPlaceholder")) {
        cfg.quickNoteMathPlaceholder = *b;
    }
    if (auto s = ParseJsonStringField(json, "quickNoteMathPlaceholderText")) {
        std::wstring value = TrimWhitespace(UTF8ToWide(*s));
        if (value.size() > 512) value.resize(512);
        if (!value.empty()) cfg.quickNoteMathPlaceholderText = std::move(value);
    }
    if (auto b = ParseJsonBoolField(json, "debugLogPreviewTrace")) {
        cfg.debugLogs.previewTrace = *b;
    }
    if (auto b = ParseJsonBoolField(json, "debugLogSwitchTiming")) {
        cfg.debugLogs.switchTiming = *b;
    }
    if (auto b = ParseJsonBoolField(json, "debugLogCrash")) {
        cfg.debugLogs.crash = *b;
    }
    if (auto b = ParseJsonBoolField(json, "debugLogStartupWatchdog")) {
        cfg.debugLogs.startupWatchdog = *b;
    }
    if (auto b = ParseJsonBoolField(json, "debugLogOfficeConversion")) {
        cfg.debugLogs.officeConversion = *b;
    }
    if (auto v = ParseJsonIntField(json, "leftWidth"))  cfg.leftWidth  = *v;
    if (auto v = ParseJsonIntField(json, "rightWidth")) cfg.rightWidth = *v;
    if (auto v = ParseJsonIntField(json, "topHeight"))  cfg.topHeight  = *v;
    if (auto v = ParseJsonIntField(json, "windowWidth")) {
        if (*v > 0) cfg.windowWidth = *v;
    }
    if (auto v = ParseJsonIntField(json, "windowHeight")) {
        if (*v > 0) cfg.windowHeight = *v;
    }
    if (auto v = ParseJsonIntField(json, "defaultWindowWidth")) {
        if (*v > 0) cfg.defaultWindowWidth = *v;
    }
    if (auto v = ParseJsonIntField(json, "defaultWindowHeight")) {
        if (*v > 0) cfg.defaultWindowHeight = *v;
    }
    if (auto v = ParseJsonIntField(json, "leftSplit1")) cfg.leftSplit1 = *v;
    if (auto v = ParseJsonIntField(json, "leftSplit2")) cfg.leftSplit2 = *v;
    if (auto v = ParseJsonIntField(json, "defaultLeftWidth"))  cfg.defaultLeftWidth  = *v;
    if (auto v = ParseJsonIntField(json, "defaultRightWidth")) cfg.defaultRightWidth = *v;
    if (auto v = ParseJsonIntField(json, "defaultTopHeight"))  cfg.defaultTopHeight  = *v;
    if (auto v = ParseJsonIntField(json, "defaultLeftSplit1")) cfg.defaultLeftSplit1 = *v;
    if (auto v = ParseJsonIntField(json, "defaultLeftSplit2")) cfg.defaultLeftSplit2 = *v;
    if (auto b = ParseJsonBoolField(json, "leftPaneCollapsed")) cfg.leftPaneCollapsed = *b;
    if (auto s = ParseJsonStringField(json, "language")) {
        cfg.language = UTF8ToWide(*s);
    }
    if (auto v = ParseJsonIntField(json, "markFontPx")) cfg.markFontPx = *v;
    if (auto v = ParseJsonIntField(json, "headingFontPx")) cfg.headingFontPx = *v;
    if (auto c = ParseJsonColor(json, "markColor")) cfg.markColor = *c;
    if (auto c = ParseJsonColor(json, "headingColor")) cfg.headingColor = *c;
    if (auto b = ParseJsonBoolField(json, "headingBold")) cfg.headingBold = *b;
    if (auto b = ParseJsonBoolField(json, "headingUnderline")) cfg.headingUnderline = *b;
    if (auto b = ParseJsonBoolField(json, "headingLeftBar")) cfg.headingLeftBar = *b;
    if (auto s = ParseJsonStringField(json, "bottomPanePin")) {
        cfg.bottomPanePin = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "bottomNoteMode")) {
        cfg.bottomNoteMode = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "notePlacement")) {
        cfg.notePlacement = NotePlacementToString(ParseNotePlacement(UTF8ToWide(*s)));
    }
    if (auto s = ParseJsonStringField(json, "colorTone")) {
        cfg.colorTone = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "toneVariant")) {
        const std::wstring rawToneVariant = UTF8ToWide(*s);
        if (const std::wstring colorVisionTheme = ColorVisionThemeFromLegacyToneVariant(rawToneVariant);
            !colorVisionTheme.empty()) {
            cfg.colorTone = colorVisionTheme;
            cfg.toneVariant = L"pure";
        } else {
            cfg.toneVariant = theme::NormalizeToneVariant(rawToneVariant);
        }
    }
    if (auto s = ParseJsonStringField(json, "quickAnnotPopupPlacement")) {
        cfg.quickAnnotPopupPlacement = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "lectureSortMode")) {
        cfg.lectureSortMode = NormalizeLectureSortMode(UTF8ToWide(*s));
    }
    cfg.lecturePriorities.clear();
    for (const auto& item : ParseJsonArrayElements(json, "lecturePriorities")) {
        const auto name = ParseJsonStringField(item, "name");
        const auto priority = ParseJsonIntField(item, "priority");
        if (name && !name->empty() && priority && *priority >= 0 && *priority <= 9999) {
            cfg.lecturePriorities[UTF8ToWide(*name)] = *priority;
        }
    }
    if (auto s = ParseJsonStringField(json, "sessionSortMode")) {
        cfg.sessionSortMode = NormalizeSessionSortMode(UTF8ToWide(*s));
    }
    if (auto s = ParseJsonStringField(json, "sessionNumberingMode")) {
        cfg.sessionNumberingMode = NormalizeSessionNumberingMode(UTF8ToWide(*s));
    }
    if (auto s = ParseJsonStringField(json, "sessionFileLayout")) {
        cfg.sessionFileLayout = NormalizeSessionFileLayout(UTF8ToWide(*s));
    }
    if (auto s = ParseJsonStringField(json, "sessionAutoOpenMode")) {
        cfg.sessionAutoOpenMode = NormalizeSessionAutoOpenMode(UTF8ToWide(*s));
    }
    if (auto b = ParseJsonBoolField(json, "sessionAutoOpenPairLinked")) {
        cfg.sessionAutoOpenPairLinked = *b;
    }
    if (auto b = ParseJsonBoolField(json, "restoreLastSession")) cfg.restoreLastSession = *b;
    if (auto b = ParseJsonBoolField(json, "exportNormalizeClroSyntax")) cfg.exportNormalizeClroSyntax = *b;
    if (auto value = ParseJsonStringField(json, "newNoteExtension"))
        cfg.newNoteExtension = open_preferences::NewNoteExtension(UTF8ToWide(*value));
    if (auto value = ParseJsonStringField(json, "pdfOpenViewMode"))
        cfg.pdfOpenViewMode = open_preferences::PdfViewMode(UTF8ToWide(*value));
    if (auto b = ParseJsonBoolField(json, "startupSelectFirstSession")) {
        cfg.startupSelectFirstSession = *b;
    }
    if (auto s = ParseJsonStringField(json, "selectionStyle")) {
        cfg.selectionStyle = NormalizeSelectionStyle(UTF8ToWide(*s));
    }
    if (auto v = ParseJsonIntField(json, "pointerOffsetX")) {
        cfg.pointerOffsetX = std::clamp(*v, -20, 20);
    }
    if (auto v = ParseJsonIntField(json, "pointerOffsetY")) {
        cfg.pointerOffsetY = std::clamp(*v, -20, 20);
    }
    if (auto b = ParseJsonBoolField(json, "showMathList")) {
        cfg.showMathList = *b;
    }
    bool hasDownKeyAction = false;
    if (auto s = ParseJsonStringField(json, "downKeyLastLineAction")) {
        cfg.downKeyLastLineAction = DownKeyLastLineActionToString(
            ParseDownKeyLastLineAction(UTF8ToWide(*s)));
        hasDownKeyAction = true;
    }
    if (!hasDownKeyAction) {
        if (auto b = ParseJsonBoolField(json, "downKeyLastLineInsertNewline")) {
            cfg.downKeyLastLineAction = *b ? L"newline" : L"lineend";
        }
    }
    if (auto s = ParseJsonStringField(json, "leftRightLineMoveAction")) {
        cfg.leftRightLineMoveAction = LeftRightLineMoveActionToString(
            ParseLeftRightLineMoveAction(UTF8ToWide(*s)));
    }
    if (auto b = ParseJsonBoolField(json, "autoPairBrackets")) {
        cfg.autoPairBrackets = *b;
    }
    if (auto b = ParseJsonBoolField(json, "fullWidthParenCaretInside")) {
        cfg.fullWidthParenCaretInside = *b;
    }
    if (auto b = ParseJsonBoolField(json, "fullWidthParenCancelNextLeft")) {
        cfg.fullWidthParenCancelNextLeft = *b;
    }
    if (auto v = ParseJsonDoubleField(json, "noteFontPt")) {
        cfg.noteFontPt = std::clamp(*v, 6.0, 32.0);
    }
    if (auto s = ParseJsonStringField(json, "noteFontName")) {
        cfg.noteFontName = UTF8ToWide(*s);
    }
    if (auto v = ParseJsonDoubleField(json, "noteRenderFontPt")) {
        cfg.noteRenderFontPt = std::clamp(*v, 6.0, 32.0);
    }
    if (auto s = ParseJsonStringField(json, "noteRenderFontName")) {
        cfg.noteRenderFontName = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "noteRenderJpFontName")) {
        cfg.noteRenderJpFontName = UTF8ToWide(*s);
    }
    if (auto s = ParseJsonStringField(json, "noteSystem")) {
        cfg.noteSystem = UTF8ToWide(*s);
    }
    if (auto b = ParseJsonBoolField(json, "noteRenderEnabled")) {
        cfg.noteRenderEnabled = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteRawOnly")) {
        cfg.noteRawOnly = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteRenderMath")) {
        cfg.noteRenderMath = *b;
    }
    if (auto b = ParseJsonBoolField(json, "clroAsciiOnly")) cfg.clroAsciiOnly = *b;
    if (auto b = ParseJsonBoolField(json, "noteQuoteLazyContinuation")) cfg.noteQuoteLazyContinuation = *b;
    if (auto b = ParseJsonBoolField(json, "clroListBodyAlignment")) cfg.clroListBodyAlignment = *b;
    if (auto b = ParseJsonBoolField(json, "clroListImplicitContinuation")) cfg.clroListImplicitContinuation = *b;
    // Legacy semantic continuation wins if a manually edited file enables both.
    cfg.SetClroListImplicitContinuation(cfg.clroListImplicitContinuation);
    if (auto b = ParseJsonBoolField(json, "noteWrapEnabled")) {
        cfg.noteWrapEnabled = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteVimModeEnabled")) {
        cfg.noteVimModeEnabled = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteVimCaretLineRawTextVisible")) {
        cfg.noteVimCaretLineRawTextVisible = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteVimClickEntersInsertMode")) {
        cfg.noteVimClickEntersInsertMode = *b;
    }
    if (auto v = ParseJsonIntField(json, "noteOverlayRefreshDelayMs")) {
        cfg.noteOverlayRefreshDelayMs = std::clamp(*v, 100, 2000);
    }
    if (auto v = ParseJsonIntField(json, "noteFullReparseDelayMs")) {
        cfg.noteFullReparseDelayMs = std::clamp(*v, 250, 5000);
    }
    if (auto v = ParseJsonIntField(json, "noteMathMarginTopPercent")) {
        cfg.noteMathMarginTopPercent = std::clamp(*v, 5, 95);
    }
    if (auto v = ParseJsonIntField(json, "noteBottomSpaceMode")) {
        cfg.noteBottomSpaceMode = std::clamp(*v, 0, 2);
    }
    if (auto v = ParseJsonIntField(json, "noteBottomSpaceFixedDip")) {
        cfg.noteBottomSpaceFixedDip = std::clamp(*v, 0, 2000);
    }
    if (auto v = ParseJsonIntField(json, "noteBottomSpaceFontPercent")) {
        cfg.noteBottomSpaceFontPercent = std::clamp(*v, 0, 2000);
    }
    if (auto v = ParseJsonIntField(json, "noteBottomSpaceViewportPercent")) {
        cfg.noteBottomSpaceViewportPercent = std::clamp(*v, 0, 90);
    }
    if (auto v = ParseJsonIntField(json, "noteMathSupSubGapSupPercent")) {
        cfg.noteMathSupSubGapSupPercent = (*v <= 0) ? 0 : std::clamp(*v, 5, 95);
    }
    if (auto v = ParseJsonIntField(json, "noteInlineMathVerticalAlignment")) {
        cfg.noteInlineMathVerticalAlignment = std::clamp(*v, 0, 2);
    }
    if (auto b = ParseJsonBoolField(json, "noteGridEnabled")) {
        cfg.noteGridEnabled = *b;
    }
    if (auto v = ParseJsonIntField(json, "noteGridPitch")) {
        cfg.noteGridPitch = std::clamp(*v, 4, 256);
    }
    if (auto c = ParseJsonColorField(json, "noteBgColor")) cfg.noteBgColor = *c;
    if (auto c = ParseJsonColorField(json, "noteFgColor")) cfg.noteFgColor = *c;
    if (auto s = ParseJsonStringField(json, "noteBgSource")) {
        cfg.noteBgSource = NormalizeNoteBgSource(UTF8ToWide(*s));
    }
    if (auto s = ParseJsonStringField(json, "noteBgThemeName")) {
        cfg.noteBgThemeName = UTF8ToWide(*s);
    }
    if (auto c = ParseJsonColorField(json, "noteShortcutBackColor")) cfg.noteShortcutBackColor = *c;
    if (auto c = ParseJsonColorField(json, "noteShortcutTextColor")) cfg.noteShortcutTextColor = *c;
    if (auto s = ParseJsonStringField(json, "noteShortcutTextTagKey")) {
        cfg.noteShortcutTextTagKey = NormalizeShortcutTextTagKey(UTF8ToWide(*s));
    }
    if (auto b = ParseJsonBoolField(json, "noteShortcutHeadingArrowInvert")) {
        cfg.noteShortcutHeadingArrowInvert = *b;
    }
    if (auto s = ParseJsonStringField(json, "noteCustomTagKey")) {
        cfg.noteCustomTagKey = NormalizeNoteCustomTagKey(UTF8ToWide(*s));
    }
    if (auto b = ParseJsonBoolField(json, "noteCustomTagBold")) {
        cfg.noteCustomTagBold = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteCustomTagItalic")) {
        cfg.noteCustomTagItalic = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteCustomTagUnderline")) {
        cfg.noteCustomTagUnderline = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteCustomTagStrike")) {
        cfg.noteCustomTagStrike = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteCustomTagBackColor")) {
        cfg.noteCustomTagBackColor = *b;
    }
    if (auto b = ParseJsonBoolField(json, "noteCustomTagTextColor")) {
        cfg.noteCustomTagTextColor = *b;
    }
    for (int i = 0; i < kNoteCustomTagPresetCount; ++i) {
        std::string key = "noteCustomTag" + std::to_string(i + 1) + "Mask";
        if (auto v = ParseJsonIntField(json, key.c_str())) {
            cfg.noteCustomTagPresetMasks[static_cast<size_t>(i)] =
                (*v & kNoteCustomTagStyleAllMask);
        }
    }
    if (auto v = ParseJsonIntField(json, "noteFontCustomization")) {
        cfg.noteFontCustomization = std::clamp(*v, 0, 2);
    }
    if (auto v = ParseJsonIntField(json, "noteFontDigitTarget")) {
        cfg.noteFontDigitTarget = std::clamp(*v, 0, 1);
    }
    if (auto v = ParseJsonIntField(json, "autoSaveSeconds")) {
        cfg.autoSaveSeconds = NormalizeAutoStageSaveSeconds(*v);
    }
    if (auto v = ParseJsonIntField(json, "autoIntegrateSeconds")) {
        cfg.autoIntegrateSeconds = *v;
    }
    if (auto v = ParseJsonIntField(json, "autoIntegrateCustomMinutes")) {
        cfg.autoIntegrateCustomMinutes = std::clamp(*v, kAutoIntegrateCustomMinutesMin, kAutoIntegrateCustomMinutesMax);
    }
    if (auto s = ParseJsonStringField(json, "clroNamePattern")) {
        cfg.clroNamePattern = UTF8ToWide(*s);
    }
    cfg.additionalNoteExtensions.clear();
    for (const auto& extension : ParseJsonStringArrayField(json, "additionalNoteExtensions")) {
        cfg.additionalNoteExtensions.push_back(UTF8ToWide(extension));
    }
    if (auto s = ParseJsonStringField(json, "textFontName")) {
        cfg.textFontName = UTF8ToWide(*s);
    }
    if (auto v = ParseJsonDoubleField(json, "textFontPt")) {
        cfg.textFontPt = std::clamp(*v, 6.0, 96.0);
        cfg.textFontPtSlotA = cfg.textFontPt;
    }
    if (auto b = ParseJsonBoolField(json, "textFontUseA4Scale")) {
        cfg.textFontUseA4Scale = *b;
        cfg.textFontUseA4ScaleSlotA = cfg.textFontUseA4Scale;
    }
    if (auto v = ParseJsonIntField(json, "textFontActiveSizeSlot")) {
        cfg.textFontActiveSizeSlot = std::clamp(*v, 0, 1);
    }
    if (auto v = ParseJsonDoubleField(json, "textFontPtSlotA")) {
        cfg.textFontPtSlotA = std::clamp(*v, 6.0, 96.0);
    }
    if (auto v = ParseJsonDoubleField(json, "textFontPtSlotB")) {
        cfg.textFontPtSlotB = std::clamp(*v, 6.0, 96.0);
    }
    if (auto b = ParseJsonBoolField(json, "textFontUseA4ScaleSlotA")) {
        cfg.textFontUseA4ScaleSlotA = *b;
    }
    if (auto b = ParseJsonBoolField(json, "textFontUseA4ScaleSlotB")) {
        cfg.textFontUseA4ScaleSlotB = *b;
    }
    if (auto b = ParseJsonBoolField(json, "textBoxReadableBackground")) {
        cfg.textBoxReadableBackground = *b;
    }
    if (auto b = ParseJsonBoolField(json, "textBoxReadableBackgroundInverted")) {
        cfg.textBoxReadableBackgroundInverted = *b;
    }
    if (auto b = ParseJsonBoolField(json, "textBoxAutoWrap")) {
        cfg.textBoxAutoWrap = *b;
    }
    if (auto b = ParseJsonBoolField(json, "textBoxVertical")) {
        cfg.textBoxVertical = *b;
    }
    if (cfg.textFontActiveSizeSlot == 1) {
        cfg.textFontPt = cfg.textFontPtSlotB;
        cfg.textFontUseA4Scale = cfg.textFontUseA4ScaleSlotB;
    } else {
        cfg.textFontPt = cfg.textFontPtSlotA;
        cfg.textFontUseA4Scale = cfg.textFontUseA4ScaleSlotA;
    }
    if (auto b = ParseJsonBoolField(json, "lineToolsShareStyle")) {
        cfg.lineToolsShareStyle = *b;
    }
    if (auto v = ParseJsonDoubleField(json, "lineWidthPt")) {
        cfg.lineWidthPt = std::clamp(*v, 0.5, 24.0);
    }
    if (auto v = ParseJsonDoubleField(json, "arrowWidthPt")) {
        cfg.arrowWidthPt = std::clamp(*v, 0.5, 24.0);
    }
    if (auto s = ParseJsonStringField(json, "arrowHead")) {
        cfg.arrowHead = ArrowHeadToString(ParseArrowHead(UTF8ToWide(*s)));
    }
    if (auto v = ParseJsonDoubleField(json, "waveWidthPt")) {
        cfg.waveWidthPt = std::clamp(*v, 0.5, 24.0);
    }
    if (auto s = ParseJsonStringField(json, "lineDashStyle")) {
        cfg.lineDashStyle = NormalizeLineDashStyle(UTF8ToWide(*s));
    }
    if (auto v = ParseJsonDoubleField(json, "freehandWidthPt")) {
        cfg.freehandWidthPt = std::clamp(*v, 0.5, 24.0);
    }
    if (auto v = ParseJsonDoubleField(json, "markerFreeWidthPt")) {
        cfg.markerFreeWidthPt = std::clamp(*v, 1.0, 80.0);
    }
    if (auto v = ParseJsonDoubleField(json, "markerTextWidthPt")) {
        cfg.markerTextWidthPt = std::clamp(*v, 1.0, 80.0);
    }
    if (auto b = ParseJsonBoolField(json, "markerTextUnderline")) {
        cfg.markerTextUnderline = *b;
    }
    if (const auto value = ParseJsonStringField(json,"newShapeBoundary")) {
        ShapeBoundary boundary;
        if (ParseShapeBoundary(*value,boundary)) cfg.newShapeBoundary = boundary;
    }
    if (const auto value = ParseJsonStringField(json, "newShapeBlendMode")) {
        AnnotationBlendMode mode;
        if (ParseAnnotationBlendMode(*value, mode)) cfg.newShapeBlendMode = mode;
    }
    for (const auto& field : {std::pair<const char*, MarkerDisplayMode*>{"newMarkerDisplayMode", &cfg.newMarkerDisplayMode}}) {
        if (const auto value = ParseJsonStringField(json, field.first)) {
            MarkerDisplayMode mode;
            if (ParseMarkerDisplayMode(*value, mode) && mode != MarkerDisplayMode::Inherit)
                *field.second = mode;
        }
    }
    if (auto v = ParseJsonDoubleField(json, "eraserWidthPt")) {
        cfg.eraserWidthPt = std::clamp(*v, 1.0, 80.0);
    }
    if (auto v = ParseJsonDoubleField(json, "markerAlpha")) {
        cfg.markerAlpha = std::clamp(*v, 0.05, 1.0);
    }
    if (auto v = ParseJsonDoubleField(json, "lineAlpha")) {
        cfg.lineAlpha = std::clamp(*v, 0.05, 1.0);
    }
    if (auto v = ParseJsonDoubleField(json, "arrowAlpha")) {
        cfg.arrowAlpha = std::clamp(*v, 0.05, 1.0);
    }
    if (auto v = ParseJsonDoubleField(json, "waveAlpha")) {
        cfg.waveAlpha = std::clamp(*v, 0.05, 1.0);
    }
    if (auto v = ParseJsonDoubleField(json, "freehandAlpha")) {
        cfg.freehandAlpha = std::clamp(*v, 0.05, 1.0);
    }
    if (auto v = ParseJsonDoubleField(json, "shapeAlpha")) {
        cfg.shapeAlpha = std::clamp(*v, 0.0, 1.0);
    }
    if (auto c = ParseJsonColorField(json, "textColor")) cfg.textColor = *c;
    if (auto c = ParseJsonColorField(json, "lineColor")) cfg.lineColor = *c;
    if (auto c = ParseJsonColorField(json, "arrowColor")) {
        cfg.arrowColor = *c;
    }
    if (auto c = ParseJsonColorField(json, "waveColor")) {
        cfg.waveColor = *c;
    }
    if (auto c = ParseJsonColorField(json, "freehandColor")) cfg.freehandColor = *c;
    if (auto c = ParseJsonColorField(json, "markerFreeColor")) cfg.markerFreeColor = *c;
    if (auto c = ParseJsonColorField(json, "markerTextColor")) cfg.markerTextColor = *c;
    if (auto c = ParseJsonColorField(json, "shapeColor")) cfg.shapeColor = *c;
    if (auto c = ParseJsonColorField(json, "paletteCustomColor")) cfg.paletteCustomColor = *c;
    if (auto s = ParseJsonStringField(json, "magnifierShape")) {
        cfg.magnifierShape = MagnifierShapeToString(ParseMagnifierShape(UTF8ToWide(*s)));
    }
    if (auto v = ParseJsonDoubleField(json, "magnifierZoom")) {
        cfg.magnifierZoom = std::clamp(*v, 1.25, 4.0);
    }
    if (auto v = ParseJsonIntField(json, "magnifierSizeDip")) {
        cfg.magnifierSizeDip = std::clamp(*v, 80, 240);
    }
    if (auto s = ParseJsonStringField(json, "magnifierPosition")) {
        cfg.magnifierPosition = MagnifierPositionToString(ParseMagnifierPosition(UTF8ToWide(*s)));
    }
    const bool hasShapeDetail = ParseJsonStringField(json, "shapeDetail").has_value();
    if (auto s = ParseJsonStringField(json, "shapeDetail")) {
        ShapeDetail parsed{};
        if (ShapeDetailFromKey(*s, parsed)) {
            cfg.shapeDetail = UTF8ToWide(ShapeDetailKey(parsed));
        }
    }
    if (auto s = ParseJsonStringField(json, "shapeKind")) {
        cfg.shapeKind = ShapeKindToString(ParseShapeKind(UTF8ToWide(*s)));
    }
    if (auto s = ParseJsonStringField(json, "shapeDrawMode")) {
        cfg.shapeDrawMode = ShapeDrawModeToString(ParseShapeDrawMode(UTF8ToWide(*s)));
    }
    if (auto s = ParseJsonStringField(json, "annotLastMarkerDetail")) cfg.annotLastMarkerDetail = UTF8ToWide(*s);
    if (auto s = ParseJsonStringField(json, "annotLastPenDetail")) cfg.annotLastPenDetail = UTF8ToWide(*s);
    if (auto s = ParseJsonStringField(json, "annotLastShapePresentation")) cfg.annotLastShapePresentation = UTF8ToWide(*s);
    if (auto s = ParseJsonStringField(json, "annotLastShapeGeometry")) cfg.annotLastShapeGeometry = UTF8ToWide(*s);
    if (auto s = ParseJsonStringField(json, "annotLastShapeDetail")) cfg.annotLastShapeDetail = UTF8ToWide(*s);
    const auto legacyDetailKey = [](const std::optional<int>& value, const wchar_t* fallback) {
        if (!value) return std::wstring(fallback);
        switch (*value) {
        case static_cast<int>(ToolMode::MarkerText): return std::wstring(L"marker_text");
        case static_cast<int>(ToolMode::MarkerTextUnderline): return std::wstring(L"marker_text_underline");
        case static_cast<int>(ToolMode::MarkerTextColor): return std::wstring(L"marker_text_color");
        case static_cast<int>(ToolMode::MarkerFree): return std::wstring(L"marker_free");
        case static_cast<int>(ToolMode::MarkerLine): return std::wstring(L"marker_line");
        case static_cast<int>(ToolMode::MarkerArrow): return std::wstring(L"marker_arrow");
        case static_cast<int>(ToolMode::MarkerWave): return std::wstring(L"marker_wave");
        case static_cast<int>(ToolMode::Freehand): return std::wstring(L"freehand");
        case static_cast<int>(ToolMode::Line): return std::wstring(L"line");
        case static_cast<int>(ToolMode::Arrow): return std::wstring(L"arrow");
        case static_cast<int>(ToolMode::Wave): return std::wstring(L"wave");
        case static_cast<int>(ToolMode::Shape): return std::wstring(L"shape");
        default: return std::wstring(fallback);
        }
    };
    if (!ParseJsonStringField(json, "annotLastMarkerDetail")) {
        cfg.annotLastMarkerDetail = legacyDetailKey(ParseJsonIntField(json, "annotLastMarkerMode"), L"marker_text");
    }
    if (!ParseJsonStringField(json, "annotLastPenDetail")) {
        cfg.annotLastPenDetail = legacyDetailKey(ParseJsonIntField(json, "annotLastPenMode"), L"freehand");
    }
    if (!ParseJsonStringField(json, "annotLastShapeDetail")) {
        cfg.annotLastShapeDetail = legacyDetailKey(ParseJsonIntField(json, "annotLastShapeMode"), L"line");
    }
    const bool hasShapePresentation = ParseJsonStringField(json, "annotLastShapePresentation").has_value();
    const bool hasShapeGeometry = ParseJsonStringField(json, "annotLastShapeGeometry").has_value();
    if (!hasShapePresentation || !hasShapeGeometry) {
        ToolMode legacyShapeMode = ToolMode::Line;
        if (!AnnotToolModeFromKey(WideToUTF8(cfg.annotLastShapeDetail), legacyShapeMode) ||
            AnnotToolFamilyForMode(legacyShapeMode) != AnnotToolFamily::Shape) {
            legacyShapeMode = ToolMode::Line;
        }
        const ShapeToolSelection selection = ShapeToolSelectionForMode(
            legacyShapeMode, ParseShapeDrawMode(cfg.shapeDrawMode));
        cfg.annotLastShapePresentation = UTF8ToWide(ShapeToolPresentationKey(selection.presentation));
        cfg.annotLastShapeGeometry = UTF8ToWide(ShapeToolGeometryKey(selection.geometry));
    }
    if (!hasShapeDetail) {
        ToolMode legacyShapeMode = ToolMode::Line;
        if (!AnnotToolModeFromKey(WideToUTF8(cfg.annotLastShapeDetail), legacyShapeMode) ||
            AnnotToolFamilyForMode(legacyShapeMode) != AnnotToolFamily::Shape) {
            legacyShapeMode = ToolMode::Line;
        }
        cfg.shapeDetail = UTF8ToWide(ShapeDetailKey(
            ShapeDetailForLegacyState(legacyShapeMode, ParseShapeKind(cfg.shapeKind))));
    }
    ShapeDetail linearDetail{};
    const auto storedLinearDetail = ParseJsonStringField(json, "lastLinearShapeDetail");
    if ((storedLinearDetail && ShapeDetailFromKey(*storedLinearDetail, linearDetail) &&
         ShapeDetailIsLinear(linearDetail)) ||
        (ShapeDetailFromKey(WideToUTF8(cfg.shapeDetail), linearDetail) && ShapeDetailIsLinear(linearDetail))) {
        cfg.lastLinearShapeDetail = linearDetail;
    }
    if (auto s = ParseJsonStringField(json, "freehandCorrection")) {
        cfg.freehandCorrection = NormalizeFreehandCorrection(UTF8ToWide(*s));
    }
    if (auto s = ParseJsonStringField(json, "freehandCorrectionStyle")) {
        cfg.freehandCorrectionStyle = NormalizeFreehandCorrectionStyle(UTF8ToWide(*s));
    }
    if (auto s = ParseJsonStringField(json, "freehandCorrectionFill")) {
        cfg.freehandCorrectionFill = NormalizeFreehandCorrectionFill(UTF8ToWide(*s));
    }
    // NOTE: shortcuts are no longer loaded from workspace.json.

}

std::optional<std::string> Serialize(const WorkspaceConfig& cfg,
                                     const std::wstring& defaultFontFace) {
    std::ostringstream ofs;
    if (!ofs) return std::nullopt;
    ofs << "{\n";
    ofs << "  \"classesDir\": \"" << json_string::Escape(WideToUTF8(cfg.classesDir)) << "\",\n";
    ofs << "  \"cacheDir\": \""   << json_string::Escape(WideToUTF8(cfg.cacheDir))   << "\",\n";
    ofs << "  \"showAnnots\": "   << (cfg.showAnnots ? "true" : "false") << ",\n";
    ofs << "  \"pdfFlowMode\": \"" << json_string::Escape(WideToUTF8(NormalizePdfFlowMode(cfg.pdfFlowMode))) << "\",\n";
    ofs << "  \"pdfBitmapBudgetMiB\": " << std::clamp(cfg.pdfBitmapBudgetMiB, kPdfBitmapBudgetMiBMin, kPdfBitmapBudgetMiBMax) << ",\n";
    ofs << "  \"pdfSinglePageMode\": " << (cfg.pdfSinglePageMode ? "true" : "false") << ",\n";
    ofs << "  \"showPdfPageOverlay\": " << (cfg.showPdfPageOverlay ? "true" : "false") << ",\n";
    ofs << "  \"showPdfZoomOverlay\": " << (cfg.showPdfZoomOverlay ? "true" : "false") << ",\n";
    ofs << "  \"emptyViewGuideMode\": " << (cfg.emptyViewGuideMode >= 0 && cfg.emptyViewGuideMode <= 2 ? cfg.emptyViewGuideMode : 0) << ",\n";
    ofs << "  \"panMouseWheelZoom\": " << (cfg.panMouseWheelZoom ? "true" : "false") << ",\n";
    ofs << "  \"mouseWheelInvertVertical\": " << (cfg.mouseWheelInvertVertical ? "true" : "false") << ",\n";
    ofs << "  \"mouseWheelInvertHorizontal\": " << (cfg.mouseWheelInvertHorizontal ? "true" : "false") << ",\n";
    ofs << "  \"touchpadInvertVertical\": " << (cfg.touchpadInvertVertical ? "true" : "false") << ",\n";
    ofs << "  \"touchpadInvertHorizontal\": " << (cfg.touchpadInvertHorizontal ? "true" : "false") << ",\n";
    ofs << "  \"touchpadScrollStabilization\": " << (cfg.touchpadScrollStabilization ? "true" : "false") << ",\n";
    ofs << "  \"ownerDrawUi\": "  << (cfg.ownerDrawUi ? "true" : "false") << ",\n";
    ofs << "  \"useNativeFileDialogs\": " << (cfg.useNativeFileDialogs ? "true" : "false") << ",\n";
    ofs << "  \"developerMode\": " << (cfg.developerMode ? "true" : "false") << ",\n";
    ofs << "  \"studentMode\": " << (cfg.studentMode ? "true" : "false") << ",\n";
    ofs << "  \"exportStandardTextAnnots\": " << (cfg.exportStandardTextAnnots ? "true" : "false") << ",\n";
    ofs << "  \"quickPdfScalePercent\": " << std::clamp(cfg.quickPdfScalePercent, 13, 800) << ",\n";
    ofs << "  \"quickPdfStandardTextAnnots\": " << (cfg.quickPdfStandardTextAnnots ? "true" : "false") << ",\n";
    ofs << "  \"quickPdfMatchPdfPaneTextLayout\": " << (cfg.quickPdfMatchPdfPaneTextLayout ? "true" : "false") << ",\n";
    ofs << "  \"quickPdfKeepPageRotation\": " << (cfg.quickPdfKeepPageRotation ? "true" : "false") << ",\n";
    ofs << "  \"quickPdfEmbedEditableData\": " << (cfg.quickPdfEmbedEditableData ? "true" : "false") << ",\n";
    ofs << "  \"quickPdfTextColorMode\": " << cfg.quickPdfTextColorMode << ",\n";
    ofs << "  \"quickPdfTextColorBackground\": " << cfg.quickPdfTextColorBackground << ",\n";
    ofs << "  \"quickNoteStripMarkup\": " << (cfg.quickNoteStripMarkup ? "true" : "false") << ",\n";
    ofs << "  \"quickNoteIncludeComments\": " << (cfg.quickNoteIncludeComments ? "true" : "false") << ",\n";
    ofs << "  \"quickNoteMathPlaceholder\": " << (cfg.quickNoteMathPlaceholder ? "true" : "false") << ",\n";
    ofs << "  \"quickNoteMathPlaceholderText\": \""
        << json_string::Escape(WideToUTF8(cfg.quickNoteMathPlaceholderText)) << "\",\n";
    ofs << "  \"debugLogPreviewTrace\": " << (cfg.debugLogs.previewTrace ? "true" : "false") << ",\n";
    ofs << "  \"debugLogSwitchTiming\": " << (cfg.debugLogs.switchTiming ? "true" : "false") << ",\n";
    ofs << "  \"debugLogCrash\": " << (cfg.debugLogs.crash ? "true" : "false") << ",\n";
    ofs << "  \"debugLogStartupWatchdog\": " << (cfg.debugLogs.startupWatchdog ? "true" : "false") << ",\n";
    ofs << "  \"debugLogOfficeConversion\": " << (cfg.debugLogs.officeConversion ? "true" : "false") << ",\n";
    ofs << "  \"leftWidth\": "    << cfg.leftWidth  << ",\n";
    ofs << "  \"rightWidth\": "   << cfg.rightWidth << ",\n";
    ofs << "  \"topHeight\": "    << cfg.topHeight  << ",\n";
    if (cfg.windowWidth > 0)  ofs << "  \"windowWidth\": "  << cfg.windowWidth  << ",\n";
    if (cfg.windowHeight > 0) ofs << "  \"windowHeight\": " << cfg.windowHeight << ",\n";
    if (cfg.defaultWindowWidth > 0) {
        ofs << "  \"defaultWindowWidth\": " << cfg.defaultWindowWidth << ",\n";
    }
    if (cfg.defaultWindowHeight > 0) {
        ofs << "  \"defaultWindowHeight\": " << cfg.defaultWindowHeight << ",\n";
    }
    if (cfg.leftSplit1 > 0) ofs << "  \"leftSplit1\": " << cfg.leftSplit1 << ",\n";
    if (cfg.leftSplit2 > 0) ofs << "  \"leftSplit2\": " << cfg.leftSplit2 << ",\n";
    if (cfg.defaultLeftWidth > 0)  ofs << "  \"defaultLeftWidth\": "  << cfg.defaultLeftWidth << ",\n";
    if (cfg.defaultRightWidth > 0) ofs << "  \"defaultRightWidth\": " << cfg.defaultRightWidth << ",\n";
    if (cfg.defaultTopHeight > 0)  ofs << "  \"defaultTopHeight\": "  << cfg.defaultTopHeight << ",\n";
    if (cfg.defaultLeftSplit1 > 0) ofs << "  \"defaultLeftSplit1\": " << cfg.defaultLeftSplit1 << ",\n";
    if (cfg.defaultLeftSplit2 > 0) ofs << "  \"defaultLeftSplit2\": " << cfg.defaultLeftSplit2 << ",\n";
    ofs << "  \"leftPaneCollapsed\": " << (cfg.leftPaneCollapsed ? "true" : "false") << ",\n";
    ofs << "  \"language\": \""   << json_string::Escape(WideToUTF8(cfg.language.empty() ? L"ja" : cfg.language)) << "\",\n";
    if (cfg.markFontPx > 0) ofs << "  \"markFontPx\": " << cfg.markFontPx << ",\n";
    if (cfg.headingFontPx > 0) ofs << "  \"headingFontPx\": " << cfg.headingFontPx << ",\n";
    if (cfg.markColor >= 0) {
        char buf[8]{};
        std::snprintf(buf, sizeof(buf), "%06X", cfg.markColor & 0xFFFFFF);
        ofs << "  \"markColor\": \"#" << buf << "\",\n";
    }
    if (cfg.headingColor >= 0) {
        char buf[8]{};
        std::snprintf(buf, sizeof(buf), "%06X", cfg.headingColor & 0xFFFFFF);
        ofs << "  \"headingColor\": \"#" << buf << "\",\n";
    }
    ofs << "  \"headingBold\": " << (cfg.headingBold ? "true" : "false") << ",\n";
    ofs << "  \"headingUnderline\": " << (cfg.headingUnderline ? "true" : "false") << ",\n";
    ofs << "  \"headingLeftBar\": " << (cfg.headingLeftBar ? "true" : "false") << ",\n";
    ofs << "  \"bottomPanePin\": \"" << json_string::Escape(WideToUTF8(cfg.bottomPanePin.empty() ? L"note" : cfg.bottomPanePin)) << "\",\n";
    ofs << "  \"bottomNoteMode\": \"" << json_string::Escape(WideToUTF8(cfg.bottomNoteMode.empty() ? L"legacy" : cfg.bottomNoteMode)) << "\",\n";
    ofs << "  \"notePlacement\": \"" << json_string::Escape(WideToUTF8(NotePlacementToString(ParseNotePlacement(cfg.notePlacement)))) << "\",\n";
    ofs << "  \"colorTone\": \"" << json_string::Escape(WideToUTF8(cfg.colorTone.empty() ? L"default" : cfg.colorTone)) << "\",\n";
    ofs << "  \"toneVariant\": \"" << json_string::Escape(WideToUTF8(theme::NormalizeToneVariant(cfg.toneVariant))) << "\",\n";
    ofs << "  \"quickAnnotPopupPlacement\": \"" << json_string::Escape(WideToUTF8(cfg.quickAnnotPopupPlacement.empty() ? L"auto" : cfg.quickAnnotPopupPlacement)) << "\",\n";
    ofs << "  \"lectureSortMode\": \"" << json_string::Escape(WideToUTF8(NormalizeLectureSortMode(cfg.lectureSortMode))) << "\",\n";
    ofs << "  \"lecturePriorities\": [";
    bool firstPriority = true;
    for (const auto& [name, priority] : cfg.lecturePriorities) {
        if (name.empty() || priority < 0 || priority > 9999) continue;
        if (!firstPriority) ofs << ",";
        ofs << "{\"name\":\"" << json_string::Escape(WideToUTF8(name))
            << "\",\"priority\":" << priority << "}";
        firstPriority = false;
    }
    ofs << "],\n";
    ofs << "  \"sessionSortMode\": \"" << json_string::Escape(WideToUTF8(NormalizeSessionSortMode(cfg.sessionSortMode))) << "\",\n";
    ofs << "  \"sessionNumberingMode\": \"" << json_string::Escape(WideToUTF8(NormalizeSessionNumberingMode(cfg.sessionNumberingMode))) << "\",\n";
    ofs << "  \"sessionFileLayout\": \"" << json_string::Escape(WideToUTF8(NormalizeSessionFileLayout(cfg.sessionFileLayout))) << "\",\n";
    ofs << "  \"sessionAutoOpenMode\": \"" << json_string::Escape(WideToUTF8(NormalizeSessionAutoOpenMode(cfg.sessionAutoOpenMode))) << "\",\n";
    ofs << "  \"sessionAutoOpenPairLinked\": " << (cfg.sessionAutoOpenPairLinked ? "true" : "false") << ",\n";
    ofs << "  \"restoreLastSession\": " << (cfg.restoreLastSession ? "true" : "false") << ",\n";
    ofs << "  \"exportNormalizeClroSyntax\": " << (cfg.exportNormalizeClroSyntax ? "true" : "false") << ",\n";
    ofs << "  \"newNoteExtension\": \"" << WideToUTF8(open_preferences::NewNoteExtension(cfg.newNoteExtension)) << "\",\n";
    ofs << "  \"pdfOpenViewMode\": \"" << WideToUTF8(open_preferences::PdfViewMode(cfg.pdfOpenViewMode)) << "\",\n";
    ofs << "  \"startupSelectFirstSession\": " << (cfg.startupSelectFirstSession ? "true" : "false") << ",\n";
    ofs << "  \"selectionStyle\": \"" << json_string::Escape(WideToUTF8(NormalizeSelectionStyle(cfg.selectionStyle))) << "\",\n";
    ofs << "  \"pointerOffsetX\": " << std::clamp(cfg.pointerOffsetX, -20, 20) << ",\n";
    ofs << "  \"pointerOffsetY\": " << std::clamp(cfg.pointerOffsetY, -20, 20) << ",\n";
    ofs << "  \"showMathList\": " << (cfg.showMathList ? "true" : "false") << ",\n";
    ofs << "  \"downKeyLastLineAction\": \"" << json_string::Escape(WideToUTF8(DownKeyLastLineActionToString(
        ParseDownKeyLastLineAction(cfg.downKeyLastLineAction)))) << "\",\n";
    ofs << "  \"leftRightLineMoveAction\": \"" << json_string::Escape(WideToUTF8(LeftRightLineMoveActionToString(
        ParseLeftRightLineMoveAction(cfg.leftRightLineMoveAction)))) << "\",\n";
    ofs << "  \"autoPairBrackets\": " << (cfg.autoPairBrackets ? "true" : "false") << ",\n";
    ofs << "  \"fullWidthParenCaretInside\": " << (cfg.fullWidthParenCaretInside ? "true" : "false") << ",\n";
    ofs << "  \"fullWidthParenCancelNextLeft\": " << (cfg.fullWidthParenCancelNextLeft ? "true" : "false") << ",\n";
    ofs << "  \"noteFontName\": \"" << json_string::Escape(WideToUTF8(cfg.noteFontName.empty() ? defaultFontFace : cfg.noteFontName)) << "\",\n";
    ofs << "  \"noteFontPt\": " << cfg.noteFontPt << ",\n";
    ofs << "  \"noteRenderFontName\": \"" << json_string::Escape(WideToUTF8(cfg.noteRenderFontName.empty() ? cfg.noteFontName : cfg.noteRenderFontName)) << "\",\n";
    ofs << "  \"noteRenderJpFontName\": \"" << json_string::Escape(WideToUTF8(cfg.noteRenderJpFontName.empty() ? cfg.noteRenderFontName : cfg.noteRenderJpFontName)) << "\",\n";
    ofs << "  \"noteRenderFontPt\": " << cfg.noteRenderFontPt << ",\n";
    ofs << "  \"noteSystem\": \"" << json_string::Escape(WideToUTF8(cfg.noteSystem.empty() ? L"legacy" : cfg.noteSystem)) << "\",\n";
    ofs << "  \"noteRenderEnabled\": " << (cfg.noteRenderEnabled ? "true" : "false") << ",\n";
    ofs << "  \"noteRawOnly\": " << (cfg.noteRawOnly ? "true" : "false") << ",\n";
    ofs << "  \"noteRenderMath\": " << (cfg.noteRenderMath ? "true" : "false") << ",\n";
    ofs << "  \"clroAsciiOnly\": " << (cfg.clroAsciiOnly ? "true" : "false") << ",\n";
    ofs << "  \"noteQuoteLazyContinuation\": " << (cfg.noteQuoteLazyContinuation ? "true" : "false") << ",\n";
    ofs << "  \"clroListImplicitContinuation\": " << (cfg.clroListImplicitContinuation ? "true" : "false") << ",\n";
    ofs << "  \"clroListBodyAlignment\": " << (cfg.clroListBodyAlignment && !cfg.clroListImplicitContinuation ? "true" : "false") << ",\n";
    ofs << "  \"noteWrapEnabled\": " << (cfg.noteWrapEnabled ? "true" : "false") << ",\n";
    ofs << "  \"noteVimModeEnabled\": " << (cfg.noteVimModeEnabled ? "true" : "false") << ",\n";
    ofs << "  \"noteVimCaretLineRawTextVisible\": " << (cfg.noteVimCaretLineRawTextVisible ? "true" : "false") << ",\n";
    ofs << "  \"noteVimClickEntersInsertMode\": " << (cfg.noteVimClickEntersInsertMode ? "true" : "false") << ",\n";
    ofs << "  \"noteOverlayRefreshDelayMs\": " << std::clamp(cfg.noteOverlayRefreshDelayMs, 100, 2000) << ",\n";
    ofs << "  \"noteFullReparseDelayMs\": " << std::clamp(cfg.noteFullReparseDelayMs, 250, 5000) << ",\n";
    ofs << "  \"noteMathMarginTopPercent\": " << std::clamp(cfg.noteMathMarginTopPercent, 5, 95) << ",\n";
    ofs << "  \"noteBottomSpaceMode\": " << std::clamp(cfg.noteBottomSpaceMode, 0, 2) << ",\n";
    ofs << "  \"noteBottomSpaceFixedDip\": " << std::clamp(cfg.noteBottomSpaceFixedDip, 0, 2000) << ",\n";
    ofs << "  \"noteBottomSpaceFontPercent\": " << std::clamp(cfg.noteBottomSpaceFontPercent, 0, 2000) << ",\n";
    ofs << "  \"noteBottomSpaceViewportPercent\": " << std::clamp(cfg.noteBottomSpaceViewportPercent, 0, 90) << ",\n";
    ofs << "  \"noteMathSupSubGapSupPercent\": "
        << ((cfg.noteMathSupSubGapSupPercent <= 0) ? 0 : std::clamp(cfg.noteMathSupSubGapSupPercent, 5, 95)) << ",\n";
    ofs << "  \"noteInlineMathVerticalAlignment\": "
        << std::clamp(cfg.noteInlineMathVerticalAlignment, 0, 2) << ",\n";
    ofs << "  \"noteGridEnabled\": " << (cfg.noteGridEnabled ? "true" : "false") << ",\n";
    ofs << "  \"noteGridPitch\": " << cfg.noteGridPitch << ",\n";
    ofs << "  \"noteBgColor\": \"" << ColorToHex(cfg.noteBgColor) << "\",\n";
    ofs << "  \"noteFgColor\": \"" << ColorToHex(cfg.noteFgColor) << "\",\n";
    ofs << "  \"noteBgSource\": \"" << json_string::Escape(WideToUTF8(NormalizeNoteBgSource(cfg.noteBgSource))) << "\",\n";
    ofs << "  \"noteBgThemeName\": \"" << json_string::Escape(WideToUTF8(cfg.noteBgThemeName)) << "\",\n";
    ofs << "  \"noteShortcutBackColor\": \"" << ColorToHex(cfg.noteShortcutBackColor) << "\",\n";
    ofs << "  \"noteShortcutTextColor\": \"" << ColorToHex(cfg.noteShortcutTextColor) << "\",\n";
    ofs << "  \"noteShortcutTextTagKey\": \"" << json_string::Escape(WideToUTF8(NormalizeShortcutTextTagKey(cfg.noteShortcutTextTagKey))) << "\",\n";
    ofs << "  \"noteShortcutHeadingArrowInvert\": " << (cfg.noteShortcutHeadingArrowInvert ? "true" : "false") << ",\n";
    ofs << "  \"noteCustomTagKey\": \"" << json_string::Escape(WideToUTF8(NormalizeNoteCustomTagKey(cfg.noteCustomTagKey))) << "\",\n";
    ofs << "  \"noteCustomTagBold\": " << (cfg.noteCustomTagBold ? "true" : "false") << ",\n";
    ofs << "  \"noteCustomTagItalic\": " << (cfg.noteCustomTagItalic ? "true" : "false") << ",\n";
    ofs << "  \"noteCustomTagUnderline\": " << (cfg.noteCustomTagUnderline ? "true" : "false") << ",\n";
    ofs << "  \"noteCustomTagStrike\": " << (cfg.noteCustomTagStrike ? "true" : "false") << ",\n";
    ofs << "  \"noteCustomTagBackColor\": " << (cfg.noteCustomTagBackColor ? "true" : "false") << ",\n";
    ofs << "  \"noteCustomTagTextColor\": " << (cfg.noteCustomTagTextColor ? "true" : "false") << ",\n";
    for (int i = 0; i < kNoteCustomTagPresetCount; ++i) {
        int mask = cfg.noteCustomTagPresetMasks[static_cast<size_t>(i)] & kNoteCustomTagStyleAllMask;
        ofs << "  \"noteCustomTag" << (i + 1) << "Mask\": " << mask << ",\n";
    }
    ofs << "  \"noteFontCustomization\": " << cfg.noteFontCustomization << ",\n";
    ofs << "  \"noteFontDigitTarget\": " << cfg.noteFontDigitTarget << ",\n";
    ofs << "  \"autoSaveSeconds\": " << cfg.autoSaveSeconds << ",\n";
    ofs << "  \"autoIntegrateSeconds\": " << cfg.autoIntegrateSeconds << ",\n";
    ofs << "  \"autoIntegrateCustomMinutes\": " << cfg.autoIntegrateCustomMinutes << ",\n";
    if (!cfg.clroNamePattern.empty()) {
        ofs << "  \"clroNamePattern\": \"" << json_string::Escape(WideToUTF8(cfg.clroNamePattern)) << "\",\n";
    }
    ofs << "  \"additionalNoteExtensions\": [";
    for (size_t i = 0; i < cfg.additionalNoteExtensions.size(); ++i) {
        if (i != 0) ofs << ", ";
        ofs << "\"" << json_string::Escape(WideToUTF8(cfg.additionalNoteExtensions[i])) << "\"";
    }
    ofs << "],\n";
    ofs << "  \"textFontName\": \"" << json_string::Escape(WideToUTF8(cfg.textFontName.empty() ? defaultFontFace : cfg.textFontName)) << "\",\n";
    ofs << "  \"textFontPt\": " << cfg.textFontPt << ",\n";
    ofs << "  \"textFontUseA4Scale\": " << (cfg.textFontUseA4Scale ? "true" : "false") << ",\n";
    ofs << "  \"textFontActiveSizeSlot\": " << std::clamp(cfg.textFontActiveSizeSlot, 0, 1) << ",\n";
    ofs << "  \"textFontPtSlotA\": " << std::clamp(cfg.textFontPtSlotA, 6.0, 96.0) << ",\n";
    ofs << "  \"textFontPtSlotB\": " << std::clamp(cfg.textFontPtSlotB, 6.0, 96.0) << ",\n";
    ofs << "  \"textFontUseA4ScaleSlotA\": " << (cfg.textFontUseA4ScaleSlotA ? "true" : "false") << ",\n";
    ofs << "  \"textFontUseA4ScaleSlotB\": " << (cfg.textFontUseA4ScaleSlotB ? "true" : "false") << ",\n";
    ofs << "  \"textBoxReadableBackground\": " << (cfg.textBoxReadableBackground ? "true" : "false") << ",\n";
    ofs << "  \"textBoxReadableBackgroundInverted\": " << (cfg.textBoxReadableBackgroundInverted ? "true" : "false") << ",\n";
    ofs << "  \"textBoxAutoWrap\": " << (cfg.textBoxAutoWrap ? "true" : "false") << ",\n";
    ofs << "  \"textBoxVertical\": " << (cfg.textBoxVertical ? "true" : "false") << ",\n";
    ofs << "  \"lineToolsShareStyle\": " << (cfg.lineToolsShareStyle ? "true" : "false") << ",\n";
    ofs << "  \"lineWidthPt\": " << cfg.lineWidthPt << ",\n";
    ofs << "  \"arrowWidthPt\": " << cfg.arrowWidthPt << ",\n";
    ofs << "  \"arrowHead\": \"" << json_string::Escape(WideToUTF8(ArrowHeadToString(ParseArrowHead(cfg.arrowHead)))) << "\",\n";
    ofs << "  \"waveWidthPt\": " << cfg.waveWidthPt << ",\n";
    ofs << "  \"lineDashStyle\": \"" << json_string::Escape(WideToUTF8(NormalizeLineDashStyle(cfg.lineDashStyle))) << "\",\n";
    ofs << "  \"freehandWidthPt\": " << cfg.freehandWidthPt << ",\n";
    ofs << "  \"markerFreeWidthPt\": " << cfg.markerFreeWidthPt << ",\n";
    ofs << "  \"markerTextWidthPt\": " << cfg.markerTextWidthPt << ",\n";
    ofs << "  \"markerTextUnderline\": " << (cfg.markerTextUnderline ? "true" : "false") << ",\n";
    ofs << "  \"newMarkerDisplayMode\": \"" << MarkerDisplayModeName(cfg.newMarkerDisplayMode) << "\",\n";
    ofs << "  \"newShapeBlendMode\": \"" << AnnotationBlendModeName(cfg.newShapeBlendMode) << "\",\n";
    ofs << "  \"newShapeBoundary\": \"" << ShapeBoundaryName(cfg.newShapeBoundary) << "\",\n";
    ofs << "  \"eraserWidthPt\": " << cfg.eraserWidthPt << ",\n";
    ofs << "  \"markerAlpha\": " << cfg.markerAlpha << ",\n";
    ofs << "  \"lineAlpha\": " << std::clamp(cfg.lineAlpha, 0.05, 1.0) << ",\n";
    ofs << "  \"arrowAlpha\": " << std::clamp(cfg.arrowAlpha, 0.05, 1.0) << ",\n";
    ofs << "  \"waveAlpha\": " << std::clamp(cfg.waveAlpha, 0.05, 1.0) << ",\n";
    ofs << "  \"freehandAlpha\": " << std::clamp(cfg.freehandAlpha, 0.05, 1.0) << ",\n";
    ofs << "  \"shapeAlpha\": " << std::clamp(cfg.shapeAlpha, 0.0, 1.0) << ",\n";
    ofs << "  \"textColor\": \"" << ColorToHex(cfg.textColor) << "\",\n";
    ofs << "  \"lineColor\": \"" << ColorToHex(cfg.lineColor) << "\",\n";
    ofs << "  \"arrowColor\": \"" << ColorToHex(cfg.arrowColor) << "\",\n";
    ofs << "  \"waveColor\": \"" << ColorToHex(cfg.waveColor) << "\",\n";
    ofs << "  \"freehandColor\": \"" << ColorToHex(cfg.freehandColor) << "\",\n";
    ofs << "  \"markerFreeColor\": \"" << ColorToHex(cfg.markerFreeColor) << "\",\n";
    ofs << "  \"markerTextColor\": \"" << ColorToHex(cfg.markerTextColor) << "\",\n";
    ofs << "  \"shapeColor\": \"" << ColorToHex(cfg.shapeColor) << "\",\n";
    ofs << "  \"paletteCustomColor\": \"" << ColorToHex(cfg.paletteCustomColor) << "\",\n";
    ofs << "  \"magnifierShape\": \"" << json_string::Escape(WideToUTF8(MagnifierShapeToString(ParseMagnifierShape(cfg.magnifierShape)))) << "\",\n";
    ofs << "  \"magnifierZoom\": " << std::clamp(cfg.magnifierZoom, 1.25, 4.0) << ",\n";
    ofs << "  \"magnifierSizeDip\": " << std::clamp(cfg.magnifierSizeDip, 80, 240) << ",\n";
    ofs << "  \"magnifierPosition\": \"" << json_string::Escape(WideToUTF8(MagnifierPositionToString(ParseMagnifierPosition(cfg.magnifierPosition)))) << "\",\n";
    ofs << "  \"shapeDetail\": \"" << json_string::Escape(WideToUTF8(cfg.shapeDetail)) << "\",\n";
    ofs << "  \"lastLinearShapeDetail\": \"" << ShapeDetailKey(cfg.lastLinearShapeDetail) << "\",\n";
    ofs << "  \"shapeKind\": \"" << json_string::Escape(WideToUTF8(ShapeKindToString(ParseShapeKind(cfg.shapeKind)))) << "\",\n";
    ofs << "  \"shapeDrawMode\": \"" << json_string::Escape(WideToUTF8(ShapeDrawModeToString(ParseShapeDrawMode(cfg.shapeDrawMode)))) << "\",\n";
    ofs << "  \"annotLastMarkerDetail\": \"" << json_string::Escape(WideToUTF8(cfg.annotLastMarkerDetail)) << "\",\n";
    ofs << "  \"annotLastPenDetail\": \"" << json_string::Escape(WideToUTF8(cfg.annotLastPenDetail)) << "\",\n";
    ofs << "  \"annotLastShapePresentation\": \"" << json_string::Escape(WideToUTF8(cfg.annotLastShapePresentation)) << "\",\n";
    ofs << "  \"annotLastShapeGeometry\": \"" << json_string::Escape(WideToUTF8(cfg.annotLastShapeGeometry)) << "\",\n";
    ofs << "  \"annotLastShapeDetail\": \"" << json_string::Escape(WideToUTF8(cfg.annotLastShapeDetail)) << "\",\n";
    ofs << "  \"freehandCorrection\": \"" << json_string::Escape(WideToUTF8(NormalizeFreehandCorrection(cfg.freehandCorrection))) << "\",\n";
    ofs << "  \"freehandCorrectionStyle\": \"" << json_string::Escape(WideToUTF8(NormalizeFreehandCorrectionStyle(cfg.freehandCorrectionStyle))) << "\",\n";
    ofs << "  \"freehandCorrectionFill\": \"" << json_string::Escape(WideToUTF8(NormalizeFreehandCorrectionFill(cfg.freehandCorrectionFill))) << "\"\n";
    // NOTE: shortcuts are no longer persisted in workspace.json.
    ofs << "}\n";
    return ofs.str();
}

namespace {

static bool IsWorkspaceConfigKnownTopLevelField(const std::string& key) {
    static const std::set<std::string> known{
        "classesDir", "cacheDir", "showAnnots", "pdfFlowMode", "pdfBitmapBudgetMiB",
        "pdfSinglePageMode", "showPdfPageOverlay", "showPdfZoomOverlay", "emptyViewGuideMode", "panMouseWheelZoom", "mouseWheelInvertVertical",
        "mouseWheelInvertHorizontal", "touchpadInvertVertical", "touchpadInvertHorizontal", "touchpadScrollStabilization",
        "ownerDrawUi", "useNativeFileDialogs", "developerMode", "studentMode",
        "exportStandardTextAnnots", "quickPdfScalePercent", "quickPdfStandardTextAnnots",
        "quickPdfKeepPageRotation", "quickPdfEmbedEditableData", "quickPdfMatchPdfPaneTextLayout", "quickPdfTextColorMode", "quickPdfTextColorBackground", "quickNoteStripMarkup", "quickNoteIncludeComments",
        "quickNoteMathPlaceholder", "quickNoteMathPlaceholderText", "debugLogPreviewTrace", "debugLogSwitchTiming",
        "debugLogCrash", "debugLogStartupWatchdog", "debugLogOfficeConversion",
        "leftWidth", "rightWidth", "topHeight",
        "windowWidth", "windowHeight", "defaultWindowWidth", "defaultWindowHeight",
        "leftSplit1", "leftSplit2", "defaultLeftWidth", "defaultRightWidth",
        "defaultTopHeight", "defaultLeftSplit1", "defaultLeftSplit2", "leftPaneCollapsed",
        "language", "markFontPx", "headingFontPx", "markColor", "headingColor",
        "headingBold", "headingUnderline", "headingLeftBar", "bottomPanePin", "bottomNoteMode", "notePlacement",
        "colorTone", "toneVariant", "quickAnnotPopupPlacement",
        "lectureSortMode", "lecturePriorities", "sessionSortMode", "sessionNumberingMode", "sessionFileLayout", "sessionAutoOpenMode", "sessionAutoOpenPairLinked", "startupSelectFirstSession", "selectionStyle", "pointerOffsetX", "pointerOffsetY",
        "showMathList", "downKeyLastLineAction", "downKeyLastLineInsertNewline",
        "leftRightLineMoveAction", "autoPairBrackets", "fullWidthParenCaretInside", "fullWidthParenCancelNextLeft",
        "noteFontName", "noteFontPt", "noteRenderFontName", "noteRenderJpFontName",
        "noteRenderFontPt", "noteSystem", "noteRenderEnabled", "noteRawOnly", "noteRenderMath", "clroAsciiOnly", "noteQuoteLazyContinuation", "clroListImplicitContinuation", "clroListBodyAlignment",
        "noteWrapEnabled", "noteVimModeEnabled", "noteVimCaretLineRawTextVisible",
        "noteVimClickEntersInsertMode", "noteOverlayRefreshDelayMs", "noteFullReparseDelayMs",
        "noteMathMarginTopPercent",
        "noteBottomSpaceMode", "noteBottomSpaceFixedDip",
        "noteBottomSpaceFontPercent", "noteBottomSpaceViewportPercent",
        "noteMathSupSubGapSupPercent", "noteInlineMathVerticalAlignment", "noteGridEnabled", "noteGridPitch", "noteBgColor",
        "noteFgColor", "noteBgSource", "noteBgThemeName", "noteShortcutBackColor",
        "noteShortcutTextColor", "noteShortcutTextTagKey", "noteShortcutHeadingArrowInvert",
        "noteCustomTagKey", "noteCustomTagBold", "noteCustomTagItalic", "noteCustomTagUnderline",
        "noteCustomTagStrike", "noteCustomTagBackColor", "noteCustomTagTextColor",
        "noteFontCustomization", "noteFontDigitTarget", "autoSaveSeconds", "autoIntegrateSeconds",
        "autoIntegrateCustomMinutes", "clroNamePattern", "additionalNoteExtensions",
        "newNoteExtension", "pdfOpenViewMode", "restoreLastSession", "exportNormalizeClroSyntax", "textFontName", "textFontPt",
        "textFontUseA4Scale", "textFontActiveSizeSlot", "textFontPtSlotA", "textFontPtSlotB",
        "textFontUseA4ScaleSlotA", "textFontUseA4ScaleSlotB", "textBoxReadableBackground", "textBoxReadableBackgroundInverted", "textBoxAutoWrap", "textBoxVertical",
        "lineToolsShareStyle", "lineWidthPt", "arrowWidthPt", "arrowHead", "waveWidthPt", "lineDashStyle", "freehandWidthPt",
        "markerFreeWidthPt", "markerTextWidthPt", "markerTextUnderline", "eraserWidthPt",
        "newMarkerDisplayMode",
        "newShapeBlendMode", "newShapeBoundary",
        "markerAlpha", "lineAlpha", "arrowAlpha", "waveAlpha", "freehandAlpha", "shapeAlpha",
        "textColor", "lineColor", "arrowColor", "waveColor", "freehandColor", "markerFreeColor",
        "markerTextColor", "shapeColor", "paletteCustomColor", "magnifierShape", "magnifierZoom", "magnifierSizeDip", "magnifierPosition", "shapeDetail", "shapeKind",
        "shapeDrawMode", "annotLastMarkerDetail", "annotLastPenDetail",
        "annotLastShapePresentation", "annotLastShapeGeometry", "annotLastShapeDetail", "lastLinearShapeDetail",
        // Accepted only for one-time migration from the earlier numeric representation.
        "annotLastMarkerMode", "annotLastPenMode", "annotLastShapeMode",
        "freehandCorrection", "freehandCorrectionStyle", "freehandCorrectionFill",
        // Recognized only so an existing workspace can save after the timetable UI is removed.
        "scheduleDayMask", "schedulePeriods"
    };
    if (known.find(key) != known.end()) return true;
    constexpr std::string_view prefix = "noteCustomTag";
    constexpr std::string_view suffix = "Mask";
    if (key.size() > prefix.size() + suffix.size() &&
        key.compare(0, prefix.size(), prefix) == 0 &&
        key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0) {
        const std::string indexText = key.substr(prefix.size(), key.size() - prefix.size() - suffix.size());
        if (!indexText.empty() && std::all_of(indexText.begin(), indexText.end(), [](unsigned char ch) {
                return std::isdigit(ch) != 0;
            })) {
            const int index = std::atoi(indexText.c_str());
            return index >= 1 && index <= kNoteCustomTagPresetCount;
        }
    }
    return false;
}

} // namespace

bool LooksLikeWorkspaceJson(const std::string& rawJson) {
    std::string json = json_fields::TrimJsonInput(rawJson);
    if (json.size() < 2) return false;
    if (json.front() != '{' || json.back() != '}') return false;
    if (!json_fields::IsSyntacticallyValidJsonLite(json)) return false;
    // NOTE: shortcuts are no longer persisted in workspace.json.
    static const std::regex keyRe("\"(classesDir|cacheDir|showAnnots|pdfFlowMode|pdfOpenViewMode|pdfBitmapBudgetMiB|pdfSinglePageMode|showPdfPageOverlay|showPdfZoomOverlay|emptyViewGuideMode|panMouseWheelZoom|mouseWheelInvertVertical|mouseWheelInvertHorizontal|touchpadInvertVertical|touchpadInvertHorizontal|touchpadScrollStabilization|leftWidth|rightWidth|topHeight|leftPaneCollapsed|language|bottomPanePin|bottomNoteMode|notePlacement|colorTone|toneVariant|quickAnnotPopupPlacement|noteFontPt|noteFontName|noteRenderFontPt|noteRenderFontName|noteRenderJpFontName|noteWrapEnabled|noteVimCaretLineRawTextVisible|noteVimClickEntersInsertMode|noteOverlayRefreshDelayMs|noteFullReparseDelayMs|ownerDrawUi|useNativeFileDialogs|developerMode|studentMode|exportStandardTextAnnots|quickPdfScalePercent|quickPdfStandardTextAnnots|quickPdfMatchPdfPaneTextLayout|quickPdfKeepPageRotation|quickPdfEmbedEditableData|quickPdfTextColorMode|quickPdfTextColorBackground|quickNoteStripMarkup|quickNoteIncludeComments|quickNoteMathPlaceholder|quickNoteMathPlaceholderText|additionalNoteExtensions|newNoteExtension|restoreLastSession|exportNormalizeClroSyntax|sessionSortMode|sessionNumberingMode|sessionFileLayout|sessionAutoOpenMode|sessionAutoOpenPairLinked|startupSelectFirstSession|fullWidthParenCaretInside|fullWidthParenCancelNextLeft)\"\\s*:");
    return std::regex_search(json, keyRe);
}

bool WorkspaceJsonHasUnknownTopLevelFields(const std::string& json,
                                                  std::vector<std::string>* outUnknown) {
    if (outUnknown) outUnknown->clear();
    bool found = false;
    for (const auto& key : json_fields::CollectTopLevelJsonObjectKeys(json)) {
        if (IsWorkspaceConfigKnownTopLevelField(key)) {
            if (key == "newShapeBoundary") {
                const auto value = ParseJsonStringField(json,key.c_str());
                ShapeBoundary boundary;
                if (value && ParseShapeBoundary(*value,boundary)) continue;
                found = true;
                if (outUnknown) outUnknown->push_back(key);
                continue;
            }
            if (key == "newShapeBlendMode") {
                const auto value = ParseJsonStringField(json, key.c_str());
                AnnotationBlendMode mode;
                if (value && ParseAnnotationBlendMode(*value, mode)) continue;
                found = true;
                if (outUnknown) outUnknown->push_back(key);
                continue;
            }
            if (key != "newMarkerDisplayMode") continue;
            const auto value = ParseJsonStringField(json, key.c_str());
            MarkerDisplayMode mode;
            if (value && ParseMarkerDisplayMode(*value, mode) &&
                mode != MarkerDisplayMode::Inherit) continue;
        }
        found = true;
        if (outUnknown) outUnknown->push_back(key);
    }
    return found;
}

} // namespace workspace_config_json
