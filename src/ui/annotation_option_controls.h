#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

enum class ShapeKind;
enum class ShapeDrawMode;
enum class MagnifierShape;

namespace ui {

struct AnnotationOptionSelection {
    const bool& markerTextUnderline;
    const std::wstring& lineDashStyle;
    const ShapeKind& shapeKind;
    const ShapeDrawMode& shapeDrawMode;
    const MagnifierShape& magnifierShape;
};

void CreateAnnotationOptionControls(HWND toolbar, HWND pdfView, HINSTANCE instance,
                                    const AnnotationOptionSelection& selection,
                                    std::wstring (*formatNumber)(double));

} // namespace ui

// Borrowed handles. The toolbar owns the child windows.
extern const HWND& g_hComboWidth;
extern const HWND& g_hComboMarkerAlpha;
extern const HWND& g_hComboAnnotMethod;
extern const HWND& g_hComboShapeGeometry;
extern const HWND& g_hComboFreehandCorrection;
extern const HWND& g_hComboMarkerTextStyle;
extern const HWND& g_hComboLineDashStyle;
extern const HWND& g_hComboShapeKind;
extern const HWND& g_hComboShapeDrawMode;
extern const HWND& g_hRadioBlendNormal;
extern const HWND& g_hRadioBlendMultiply;
extern const HWND& g_hComboMagnifierShape;
