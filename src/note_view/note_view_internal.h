#pragma once

#include "core/app_core.h"
#include "math/math_render.h"

#include <memory>
#include <string>
#include <vector>

#include "note_view/note_math_preview.h"
#include "note_view/native_edit_navigation.h"

int ScaleY(HWND hWnd, int pxAt96Dpi);
COLORREF AdjustColorBrightness(COLORREF base, int delta);
COLORREF BlendColor(COLORREF a, COLORREF b, double t);

bool BuildBottomMathPreviewDisplay(const std::wstring& rawText, MathDisplay* outDisplay, MathKind* outKind);
