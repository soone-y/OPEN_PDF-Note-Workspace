#pragma once

// Layout, text-box and selection constants of the PDF view, shared by its
// translation units. The text-box DPI block keeps annotation glyph quality
// independent of the page bitmap cache; see the P3-6 note below.

#include "ui/annotation_text_raster.h"

#include <windows.h>

static constexpr int kPdfSidePadding = 16; // 左右に少し余白を設けて横方向の見切れを防ぐ
static constexpr int kFitWidthSlackPx = 2; // avoid 1-2px overflow causing horizontal scrollbar
static constexpr int kFitHeightSlackPx = 2;
static constexpr int kTextPadPx = 4;       // テキストボックスの内側余白
static constexpr int kTextWrapEpsilonPx = 1; // wrap tolerance for rounding/overhang
static constexpr int kTextBoxGlyphOverhangPadPx = 2; // P1-1: keep right-edge glyph overhang from being clipped after commit/save
// P3-6: annotation TextBox glyphs are rendered in their own high-DPI raster cache,
// separate from the PDF page bitmap cache, so low-resolution page rendering does not
// permanently degrade annotation text quality.
// INCREASED to 576.0 to prevent text annotations from looking "shrunk and forcibly enlarged" on high DPI displays.
static constexpr double kTextBoxStableRasterDpi = annotation_text::kRasterDpi; // shared with the read-only viewer
static constexpr double kTextBoxLayoutDpi = kTextBoxStableRasterDpi;
[[nodiscard]] inline int TextBoxFontHeightPx(double fontPt) {
    return annotation_text::FontHeight(fontPt);
}
static constexpr int kTextClickLeftOffsetPx = 2; // 新規文字注釈をクリック位置へ近づける（P3-14: 従来より4px右寄せ）
static constexpr int kTextInputDownBiasPx = 1; // Screen-space bias shared by insertion, reediting and hover.
[[nodiscard]] inline POINT TextBoxCaretHitPoint(POINT point) {
    point.y += kTextInputDownBiasPx;
    return point;
}
static constexpr double kDefaultTextWidthPt = 60.0;
static constexpr double kDefaultTextHeightPt = 24.0;
static constexpr int kTextBoxDragThresholdPx = 6;
// Render at a slightly higher scale when zoomed out to keep text crisp.
static constexpr double kPdfRenderMaxUpscale = 2.0;
// PDF text selection highlight should be darker and theme-independent (Windows style).
static constexpr COLORREF kPdfSelectionColor = RGB(70, 130, 220);
enum class SelectionStyleMode { Windows, Theme };
