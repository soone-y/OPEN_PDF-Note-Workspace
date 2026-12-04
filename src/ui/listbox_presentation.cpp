#include "ui/listbox_presentation.h"

#include "ui/font_resources.h"

#include <algorithm>

void ui::UpdateListBoxHorizontalExtent(HWND hList) {
    if (!hList) return;
    int count = static_cast<int>(SendMessageW(hList, LB_GETCOUNT, 0, 0));
    if (count <= 0) {
        RECT rc{};
        GetClientRect(hList, &rc);
        int clientW = std::max(0, static_cast<int>(rc.right - rc.left));
        SendMessageW(hList, LB_SETHORIZONTALEXTENT, clientW, 0);
        InvalidateRect(hList, nullptr, TRUE);
        return;
    }

    HDC hdc = GetDC(hList);
    if (!hdc) return;
    HFONT oldFont = nullptr;
    if (g_hUIFont) oldFont = static_cast<HFONT>(SelectObject(hdc, g_hUIFont));

    int maxPx = 0;
    constexpr size_t kBuf = 512;
    std::wstring text;
    text.reserve(kBuf);
    for (int i = 0; i < count; ++i) {
        int len = static_cast<int>(SendMessageW(hList, LB_GETTEXTLEN, i, 0));
        if (len <= 0) continue;
        text.resize(static_cast<size_t>(len) + 1);
        int got = static_cast<int>(SendMessageW(hList, LB_GETTEXT, i, reinterpret_cast<LPARAM>(text.data())));
        if (got <= 0) continue;
        SIZE sz{};
        if (GetTextExtentPoint32W(hdc, text.c_str(), got, &sz)) {
            maxPx = std::max(maxPx, static_cast<int>(sz.cx));
        }
    }
    if (oldFont) SelectObject(hdc, oldFont);
    ReleaseDC(hList, hdc);

    RECT rc{};
    GetClientRect(hList, &rc);
    int clientW = std::max(0, static_cast<int>(rc.right - rc.left));
    // Leave room after the last character beside the scrollbar.
    int extent = std::max(clientW, maxPx + 24);
    SendMessageW(hList, LB_SETHORIZONTALEXTENT, extent, 0);
    InvalidateRect(hList, nullptr, TRUE);
}
