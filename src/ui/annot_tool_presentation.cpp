#include "ui/annot_tool_presentation.h"

#include "core/app_core.h"
#include "core/localization.h"
#include "resources/app_resource.h"

int AnnotToolFamilyCommand(AnnotToolFamily family) {
    switch (family) {
    case AnnotToolFamily::Select:    return ID_TOOL_MODE_SELECT;
    case AnnotToolFamily::Pan:       return ID_TOOL_MODE_PAN;
    case AnnotToolFamily::Magnifier: return ID_TOOL_MODE_MAGNIFIER;
    case AnnotToolFamily::Text:      return ID_TOOL_MODE_TEXT;
    case AnnotToolFamily::Marker:    return ID_TOOL_MODE_MARKER_TEXT;
    case AnnotToolFamily::Pen:       return ID_TOOL_MODE_FREEHAND;
    case AnnotToolFamily::Shape:     return ID_TOOL_MODE_SHAPE;
    case AnnotToolFamily::Eraser:    return ID_TOOL_MODE_ERASER;
    default:                         return 0;
    }
}

std::wstring AnnotToolFamilyLabel(AnnotToolFamily family) {
    const UiText& ui = GetUiText();
    switch (family) {
    case AnnotToolFamily::Select:    return ui.btnModeSelect;
    case AnnotToolFamily::Pan:       return ui.btnModePan;
    case AnnotToolFamily::Magnifier: return ui.btnModeMagnifier;
    case AnnotToolFamily::Text:      return ui.btnModeText;
    case AnnotToolFamily::Marker:    return ui.btnModeMarker;
    case AnnotToolFamily::Pen:       return localization::Text(L"core.app.7fa1a0161a12");
    case AnnotToolFamily::Shape:     return ui.btnModeShape;
    case AnnotToolFamily::Eraser:    return ui.btnModeEraser;
    default:                         return localization::Text(L"core.app.5d62153345b8");
    }
}

HWND AnnotToolFamilyButtonHwnd(AnnotToolFamily family) {
    switch (family) {
    case AnnotToolFamily::Select:    return g_hBtnModeSelect;
    case AnnotToolFamily::Pan:       return g_hBtnModePan;
    case AnnotToolFamily::Magnifier: return g_hBtnModeMagnifier;
    case AnnotToolFamily::Text:      return g_hBtnModeText;
    case AnnotToolFamily::Marker:    return g_hBtnModeMarker;
    case AnnotToolFamily::Pen:       return g_hBtnModeFreehand;
    case AnnotToolFamily::Shape:     return g_hBtnModeShape;
    case AnnotToolFamily::Eraser:    return g_hBtnModeEraser;
    default:                         return nullptr;
    }
}
