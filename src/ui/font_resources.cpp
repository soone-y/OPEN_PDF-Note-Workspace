#include "ui/font_resources.h"

#include "core/font_list.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace {
std::array<HFONT, 3> g_sharedFonts{};
}

const HFONT& g_hUIFont = g_sharedFonts[static_cast<std::size_t>(ui_fonts::SharedFont::Interface)];
const HFONT& g_hNoteFont = g_sharedFonts[static_cast<std::size_t>(ui_fonts::SharedFont::NoteSource)];
const HFONT& g_hNoteRenderFont = g_sharedFonts[static_cast<std::size_t>(ui_fonts::SharedFont::NoteRender)];

void ui_fonts::ReplaceSharedFont(SharedFont kind, HFONT replacement) {
    auto& current = g_sharedFonts[static_cast<std::size_t>(kind)];
    if (current == replacement) return;
    const HFONT old = current;
    current = replacement;
    if (old) DeleteObject(old);
}

#if PDF_NOTE_ENABLE_UI_AUTOMATION
void ui_fonts::BorrowInterfaceFontForAutomation(HFONT font) {
    g_sharedFonts[static_cast<std::size_t>(SharedFont::Interface)] = font;
}
#endif

void SetUIFont(HWND hWnd) {
    if (g_hUIFont) {
        SendMessageW(hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_hUIFont), TRUE);
    }
}

namespace {
int CALLBACK EnumFontFoundProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lParam) {
    auto* found = reinterpret_cast<bool*>(lParam);
    *found = true;
    return 0;
}

bool IsFontInstalled(const wchar_t* faceName) {
    if (!faceName || !*faceName) return false;
    HDC hdc = GetDC(nullptr);
    if (!hdc) return false;
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, faceName, _TRUNCATE);
    bool found = false;
    EnumFontFamiliesExW(hdc, &lf, EnumFontFoundProc, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, hdc);
    return found;
}

std::wstring PickDefaultFontFaceName() {
    static std::wstring cached;
    if (!cached.empty()) return cached;
    for (const auto& entry : kDefaultFontList) {
        if (IsFontInstalled(entry.faceName)) {
            cached = entry.faceName;
            return cached;
        }
    }
    cached = L"Segoe UI";
    return cached;
}
} // namespace

std::wstring GetDefaultFontFaceName() {
    return PickDefaultFontFaceName();
}

HFONT CreateUIFont() {
    LOGFONTW lf{};
    HDC screen = GetDC(nullptr);
    lf.lfHeight = -MulDiv(10, GetDeviceCaps(screen, LOGPIXELSY), 72);
    ReleaseDC(nullptr, screen);
    lf.lfWeight = FW_NORMAL;
    const auto face = GetDefaultFontFaceName();
    wcscpy_s(lf.lfFaceName, face.c_str());
    return CreateFontIndirectW(&lf);
}

HFONT CreateFontFromFaceName(const std::wstring& faceName, double pt) {
    LOGFONTW lf{};
    lf.lfWeight = FW_NORMAL;
    // LOGFONTW has a fixed face buffer. An overlong name can come from setup JSON.
    const auto face = (faceName.empty() || faceName.size() >= LF_FACESIZE)
        ? GetDefaultFontFaceName() : faceName;
    wcscpy_s(lf.lfFaceName, face.c_str());
    HDC screen = GetDC(nullptr);
    lf.lfHeight = -MulDiv(static_cast<int>(std::lround(pt)), GetDeviceCaps(screen, LOGPIXELSY), 72);
    ReleaseDC(nullptr, screen);
    return CreateFontIndirectW(&lf);
}
