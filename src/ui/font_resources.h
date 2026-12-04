#pragma once

#include "core/ui_automation_build.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

extern const HFONT& g_hUIFont;
extern const HFONT& g_hNoteFont;
extern const HFONT& g_hNoteRenderFont;

void SetUIFont(HWND hWnd);
[[nodiscard]] HFONT CreateUIFont();
[[nodiscard]] HFONT CreateFontFromFaceName(const std::wstring& faceName, double pt);
[[nodiscard]] std::wstring GetDefaultFontFaceName();

namespace ui_fonts {

enum class SharedFont { Interface, NoteSource, NoteRender };

// Ownership of the replacement is transferred. A null handle releases the previous font.
void ReplaceSharedFont(SharedFont kind, HFONT replacement);

#if PDF_NOTE_ENABLE_UI_AUTOMATION
// The isolated UI probe retains ownership of both handles and restores the original.
void BorrowInterfaceFontForAutomation(HFONT font);
#endif

} // namespace ui_fonts
