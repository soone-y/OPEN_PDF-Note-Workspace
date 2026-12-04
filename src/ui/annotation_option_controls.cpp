#include "ui/annotation_option_controls.h"

#include "core/app_core.h"
#include "core/command_ids.h"
#include "core/localization.h"
#include "ui/combobox_guard.h"
#include "ui/font_resources.h"
#include "ui/shape_boundary_options.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

struct AnnotationOptionControls {
    HWND comboWidth = nullptr;
    HWND comboMarkerAlpha = nullptr;
    HWND comboAnnotMethod = nullptr;
    HWND comboShapeGeometry = nullptr;
    HWND comboFreehandCorrection = nullptr;
    HWND comboMarkerTextStyle = nullptr;
    HWND comboLineDashStyle = nullptr;
    HWND comboShapeKind = nullptr;
    HWND comboShapeDrawMode = nullptr;
    HWND radioBlendNormal = nullptr;
    HWND radioBlendMultiply = nullptr;
    HWND comboMagnifierShape = nullptr;
};

AnnotationOptionControls controls;

} // namespace

const HWND& g_hComboWidth = controls.comboWidth;
const HWND& g_hComboMarkerAlpha = controls.comboMarkerAlpha;
const HWND& g_hComboAnnotMethod = controls.comboAnnotMethod;
const HWND& g_hComboShapeGeometry = controls.comboShapeGeometry;
const HWND& g_hComboFreehandCorrection = controls.comboFreehandCorrection;
const HWND& g_hComboMarkerTextStyle = controls.comboMarkerTextStyle;
const HWND& g_hComboLineDashStyle = controls.comboLineDashStyle;
const HWND& g_hComboShapeKind = controls.comboShapeKind;
const HWND& g_hComboShapeDrawMode = controls.comboShapeDrawMode;
const HWND& g_hRadioBlendNormal = controls.radioBlendNormal;
const HWND& g_hRadioBlendMultiply = controls.radioBlendMultiply;
const HWND& g_hComboMagnifierShape = controls.comboMagnifierShape;

void ui::CreateAnnotationOptionControls(HWND toolbar, HWND pdfView, HINSTANCE instance,
                                       const AnnotationOptionSelection& selection,
                                       std::wstring (*formatNumber)(double)) {
    // Single "width" option; values are tool-specific, but the UI control is shared.
    controls.comboWidth = CreateWindowExW(0, L"COMBOBOX", L"",
                                   WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                   0, 0, 130, 200, toolbar,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_WIDTH)),
                                   instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboWidth, pdfView);
    if (controls.comboWidth) {
        auto add = [&](const wchar_t* label, int pt10) {
            double pt = static_cast<double>(pt10) / 10.0;
            std::wstring s = std::wstring(label) + L" (" + formatNumber(pt) + L"pt)";
            int idx = static_cast<int>(SendMessageW(controls.comboWidth, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str())));
            if (idx >= 0) SendMessageW(controls.comboWidth, CB_SETITEMDATA, idx, static_cast<LPARAM>(pt10));
        };
        // Default set (line/freehand). Marker-free will swap options when selected.
        add(localization::Text(L"ui.layout.pen_width_thin").c_str(), 15);
        add(localization::Text(L"ui.layout.pen_width_medium").c_str(), 25);
        add(localization::Text(L"ui.layout.pen_width_thick").c_str(), 40);
        SendMessageW(controls.comboWidth, CB_SETCURSEL, 1, 0);
    }

    controls.comboMarkerAlpha = CreateWindowExW(0, L"COMBOBOX", L"",
                                          WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                          0, 0, 120, 200, toolbar,
                                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_MARKER_ALPHA)),
                                          instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboMarkerAlpha, pdfView);
    if (controls.comboMarkerAlpha) {
        auto add = [&](const wchar_t* label, double alpha) {
            int permille = static_cast<int>(std::llround(alpha * 1000.0));
            int pct = static_cast<int>(std::llround(alpha * 100.0));
            std::wstring s = std::wstring(label) + L" (" + std::to_wstring(pct) + L"%)";
            int idx = static_cast<int>(SendMessageW(controls.comboMarkerAlpha, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str())));
            if (idx >= 0) SendMessageW(controls.comboMarkerAlpha, CB_SETITEMDATA, idx, static_cast<LPARAM>(permille));
        };
        const std::array<std::wstring, 4> labels = {
            localization::Text(L"ui.layout.opacity_light"), localization::Text(L"ui.layout.opacity_normal"),
            localization::Text(L"ui.layout.opacity_dark"), localization::Text(L"ui.layout.opacity_maximum")
        };
        const int count = ToolAlphaOptionCountForMode(ToolMode::MarkerText);
        for (int i = 0; i < count; ++i) {
            add(labels[std::min(i, 3)].c_str(), ToolAlphaOptionValueForMode(ToolMode::MarkerText, i));
        }
        SendMessageW(controls.comboMarkerAlpha, CB_SETCURSEL, 1, 0);
    }

    controls.comboAnnotMethod = CreateWindowExW(0, L"COMBOBOX", L"",
                                          WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                          0, 0, 140, 220, toolbar,
                                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_ANNOT_METHOD)),
                                          instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboAnnotMethod, pdfView);

    controls.comboShapeGeometry = CreateWindowExW(0, L"COMBOBOX", L"",
                                             WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                             0, 0, 140, 220, toolbar,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_SHAPE_GEOMETRY)),
                                             instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboShapeGeometry, pdfView);

    controls.comboFreehandCorrection = CreateWindowExW(0, L"COMBOBOX", L"",
                                                 WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                                 0, 0, 140, 180, toolbar,
                                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_FREEHAND_CORRECTION)),
                                                 instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboFreehandCorrection, pdfView);

    controls.comboMarkerTextStyle = CreateWindowExW(0, L"COMBOBOX", L"",
                                              WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                              0, 0, 140, 160, toolbar,
                                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_MARKER_TEXT_STYLE)),
                                              instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboMarkerTextStyle, pdfView);
    if (controls.comboMarkerTextStyle) {
        auto add = [&](const wchar_t* label, int value) {
            int idx = static_cast<int>(SendMessageW(controls.comboMarkerTextStyle, CB_ADDSTRING, 0,
                                                    reinterpret_cast<LPARAM>(label)));
            if (idx >= 0) {
                SendMessageW(controls.comboMarkerTextStyle, CB_SETITEMDATA, idx, static_cast<LPARAM>(value));
            }
        };
        add(localization::Text(L"ui.layout.016c62381789").c_str(), 0);
        add(localization::Text(L"ui.layout.e01dcc32ec8c").c_str(), 1);
        SendMessageW(controls.comboMarkerTextStyle, CB_SETCURSEL, selection.markerTextUnderline ? 1 : 0, 0);
    }

    controls.comboLineDashStyle = CreateWindowExW(0, L"COMBOBOX", L"",
                                            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                            0, 0, 120, 160, toolbar,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_LINE_DASH_STYLE)),
                                            instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboLineDashStyle, pdfView);
    ui::PopulateLineStyleOptions(controls.comboLineDashStyle,false);
    (void)ui::SyncLineStyleOption(controls.comboLineDashStyle,
        selection.lineDashStyle==L"dash" ? ShapeLineStyle::Dashed : ShapeLineStyle::Solid,false);

    controls.comboShapeKind = CreateWindowExW(0, L"COMBOBOX", L"",
                                        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                        0, 0, 140, 220, toolbar,
                                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_SHAPE_KIND)),
                                        instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboShapeKind, pdfView);
    if (controls.comboShapeKind) {
        auto add = [&](const wchar_t* label, ShapeKind kind) {
            int idx = static_cast<int>(SendMessageW(controls.comboShapeKind, CB_ADDSTRING, 0,
                                                    reinterpret_cast<LPARAM>(label)));
            if (idx >= 0) {
                SendMessageW(controls.comboShapeKind, CB_SETITEMDATA, idx, static_cast<LPARAM>(kind));
            }
        };
        add(localization::Text(L"ui.layout.60bceaee61a7").c_str(), ShapeKind::Circle);
        add(localization::Text(L"ui.layout.3526a0625382").c_str(), ShapeKind::Ellipse);
        add(localization::Text(L"shape.arc.label").c_str(), ShapeKind::Arc);
        add(localization::Text(L"shape.star.label").c_str(), ShapeKind::Star);
        add(localization::Text(L"ui.layout.06b65b92aa7f").c_str(), ShapeKind::Square);
        add(localization::Text(L"ui.layout.9117e6d6ff5f").c_str(), ShapeKind::Rectangle);
        add(localization::Text(L"ui.layout.55914cda2140").c_str(), ShapeKind::Diamond);
        add(localization::Text(L"ui.layout.b6ccd52bc893").c_str(), ShapeKind::Triangle);
        add(localization::Text(L"ui.layout.99317e85b5db").c_str(), ShapeKind::EquilateralTriangle);
        int want = static_cast<int>(selection.shapeKind);
        int count = static_cast<int>(SendMessageW(controls.comboShapeKind, CB_GETCOUNT, 0, 0));
        for (int i = 0; i < count; ++i) {
            int data = static_cast<int>(SendMessageW(controls.comboShapeKind, CB_GETITEMDATA, i, 0));
            if (data == want) {
                SendMessageW(controls.comboShapeKind, CB_SETCURSEL, i, 0);
                break;
            }
        }
    }

    controls.comboShapeDrawMode = CreateWindowExW(0, L"COMBOBOX", L"",
                                            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                            0, 0, 140, 160, toolbar,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_SHAPE_DRAW_MODE)),
                                            instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboShapeDrawMode, pdfView);
    if (controls.comboShapeDrawMode) {
        auto add = [&](const wchar_t* label, ShapeDrawMode mode) {
            int idx = static_cast<int>(SendMessageW(controls.comboShapeDrawMode, CB_ADDSTRING, 0,
                                                    reinterpret_cast<LPARAM>(label)));
            if (idx >= 0) {
                SendMessageW(controls.comboShapeDrawMode, CB_SETITEMDATA, idx, static_cast<LPARAM>(mode));
            }
        };
        add(localization::Text(L"ui.layout.9d960f334669").c_str(), ShapeDrawMode::Fill);
        add(localization::Text(L"ui.layout.645bb2dffd79").c_str(), ShapeDrawMode::Outline);
        add(localization::Text(L"shape.star.line").c_str(), ShapeDrawMode::Line);
        int want = static_cast<int>(selection.shapeDrawMode);
        int count = static_cast<int>(SendMessageW(controls.comboShapeDrawMode, CB_GETCOUNT, 0, 0));
        for (int i = 0; i < count; ++i) {
            int data = static_cast<int>(SendMessageW(controls.comboShapeDrawMode, CB_GETITEMDATA, i, 0));
            if (data == want) {
                SendMessageW(controls.comboShapeDrawMode, CB_SETCURSEL, i, 0);
                break;
            }
        }
    }

    controls.radioBlendNormal = CreateWindowExW(0, L"BUTTON", localization::Text(L"annotation.blend.normal").c_str(),
        WS_CHILD | WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 0,0,100,24,toolbar,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_BLEND_NORMAL)),instance,nullptr);
    controls.radioBlendMultiply = CreateWindowExW(0, L"BUTTON", localization::Text(L"annotation.blend.multiply").c_str(),
        WS_CHILD | WS_TABSTOP | BS_AUTORADIOBUTTON, 0,0,80,24,toolbar,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_BLEND_MULTIPLY)),instance,nullptr);
    SetUIFont(controls.radioBlendNormal);SetUIFont(controls.radioBlendMultiply);

    controls.comboMagnifierShape = CreateWindowExW(0, L"COMBOBOX", L"",
                                             WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                             0, 0, 120, 200, toolbar,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TOOL_MAGNIFIER_SHAPE)),
                                             instance, nullptr);
    ui::GuardComboAgainstAccidentalChange(controls.comboMagnifierShape, pdfView);
    if (controls.comboMagnifierShape) {
        const std::wstring circle = localization::Text(L"ui.layout.60bceaee61a7");
        int idx = static_cast<int>(SendMessageW(controls.comboMagnifierShape, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(circle.c_str())));
        if (idx >= 0) {
            SendMessageW(controls.comboMagnifierShape, CB_SETITEMDATA, idx, static_cast<LPARAM>(MagnifierShape::Circle));
        }
        const std::wstring square = localization::Text(L"ui.layout.06b65b92aa7f");
        idx = static_cast<int>(SendMessageW(controls.comboMagnifierShape, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(square.c_str())));
        if (idx >= 0) {
            SendMessageW(controls.comboMagnifierShape, CB_SETITEMDATA, idx, static_cast<LPARAM>(MagnifierShape::Square));
        }
        const std::wstring horizontal = localization::Text(L"settings.annot.magnifier_shape.horizontal");
        idx = static_cast<int>(SendMessageW(controls.comboMagnifierShape, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(horizontal.c_str())));
        if (idx >= 0) {
            SendMessageW(controls.comboMagnifierShape, CB_SETITEMDATA, idx, static_cast<LPARAM>(MagnifierShape::Horizontal));
        }
        int want = static_cast<int>(selection.magnifierShape);
        int count = static_cast<int>(SendMessageW(controls.comboMagnifierShape, CB_GETCOUNT, 0, 0));
        for (int i = 0; i < count; ++i) {
            int data = static_cast<int>(SendMessageW(controls.comboMagnifierShape, CB_GETITEMDATA, i, 0));
            if (data == want) {
                SendMessageW(controls.comboMagnifierShape, CB_SETCURSEL, i, 0);
                break;
            }
        }
    }
}
