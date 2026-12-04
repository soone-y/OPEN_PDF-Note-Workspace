#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>

namespace ui {

// The main window owns the child HWND lifetimes. This module publishes each
// handle as it is created so synchronous Win32 messages see the current state.
void CreateNoteInputAssistControls(HWND owner, HINSTANCE instance, int headingLevel,
                                   SUBCLASSPROC bodySubclass);

} // namespace ui

// Read-only access for existing layout, dispatch, and automation callers.
extern const HWND& g_hChkShortcutHeading1;
extern const HWND& g_hChkShortcutHeading2;
extern const HWND& g_hShortcutHeadingLevelLabel;
extern const HWND& g_hBtnShortcutHeadingLevelUp;
extern const HWND& g_hChkShortcutBack;
extern const HWND& g_hChkShortcutChar;
extern const HWND& g_hChkShortcutBold;
extern const HWND& g_hChkShortcutItalic;
extern const HWND& g_hChkShortcutStrike;
extern const HWND& g_hChkShortcutUnderline;
extern const HWND& g_hChkShortcutLinkDecor;
extern const HWND& g_hBtnShortcutBackPreview;
extern const HWND& g_hBtnShortcutCharPreview;
extern const HWND& g_hBtnShortcutBackPalette;
extern const HWND& g_hBtnShortcutCharPalette;
extern const HWND& g_hShortcutIndentLabel;
extern const HWND& g_hShortcutIndentEdit;
extern const HWND& g_hShortcutMarginLabel;
extern const HWND& g_hShortcutMarginEdit;
extern const HWND& g_hShortcutFontSizeLabel;
extern const HWND& g_hShortcutFontSizeEdit;
extern const HWND& g_hShortcutTagEdit;
extern const HWND& g_hBtnShortcutInput;
extern const HWND& g_hBtnShortcutPdfLink;
extern const HWND& g_hBtnNoteWritingGuide;
extern const HWND& g_hBtnNoteAssistBullet;
extern const HWND& g_hBtnNoteAssistQuote;
extern const HWND& g_hBtnNoteAssistPageRef;
