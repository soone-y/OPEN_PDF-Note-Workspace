#pragma once

#include "core/ui_notify.h"

namespace ui {

struct SoftNoticeAppearance {
    HFONT font;
    COLORREF accent;
    COLORREF background;
    COLORREF border;
    COLORREF text;
};

// Sample the current theme and borrow its font on the UI thread for this
// measurement or paint. The notification window does not retain the font.
[[nodiscard]] SoftNoticeAppearance CurrentSoftNoticeAppearance();

} // namespace ui
