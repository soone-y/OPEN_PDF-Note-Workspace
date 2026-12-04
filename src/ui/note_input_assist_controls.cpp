#include "ui/note_input_assist_controls.h"

#include "core/command_ids.h"
#include "core/localization.h"
#include "ui/font_resources.h"

#include <algorithm>

namespace {

struct NoteInputAssistControls {
    HWND chkShortcutHeading1 = nullptr;
    HWND chkShortcutHeading2 = nullptr;
    HWND shortcutHeadingLevelLabel = nullptr;
    HWND btnShortcutHeadingLevelUp = nullptr;
    HWND chkShortcutBack = nullptr;
    HWND chkShortcutChar = nullptr;
    HWND chkShortcutBold = nullptr;
    HWND chkShortcutItalic = nullptr;
    HWND chkShortcutStrike = nullptr;
    HWND chkShortcutUnderline = nullptr;
    HWND chkShortcutLinkDecor = nullptr;
    HWND btnShortcutBackPreview = nullptr;
    HWND btnShortcutCharPreview = nullptr;
    HWND btnShortcutBackPalette = nullptr;
    HWND btnShortcutCharPalette = nullptr;
    HWND shortcutIndentLabel = nullptr;
    HWND shortcutIndentEdit = nullptr;
    HWND shortcutMarginLabel = nullptr;
    HWND shortcutMarginEdit = nullptr;
    HWND shortcutFontSizeLabel = nullptr;
    HWND shortcutFontSizeEdit = nullptr;
    HWND shortcutTagEdit = nullptr;
    HWND btnShortcutInput = nullptr;
    HWND btnShortcutPdfLink = nullptr;
    HWND btnNoteWritingGuide = nullptr;
    HWND btnNoteAssistBullet = nullptr;
    HWND btnNoteAssistQuote = nullptr;
    HWND btnNoteAssistPageRef = nullptr;
};

NoteInputAssistControls controls;

} // namespace

const HWND& g_hChkShortcutHeading1 = controls.chkShortcutHeading1;
const HWND& g_hChkShortcutHeading2 = controls.chkShortcutHeading2;
const HWND& g_hShortcutHeadingLevelLabel = controls.shortcutHeadingLevelLabel;
const HWND& g_hBtnShortcutHeadingLevelUp = controls.btnShortcutHeadingLevelUp;
const HWND& g_hChkShortcutBack = controls.chkShortcutBack;
const HWND& g_hChkShortcutChar = controls.chkShortcutChar;
const HWND& g_hChkShortcutBold = controls.chkShortcutBold;
const HWND& g_hChkShortcutItalic = controls.chkShortcutItalic;
const HWND& g_hChkShortcutStrike = controls.chkShortcutStrike;
const HWND& g_hChkShortcutUnderline = controls.chkShortcutUnderline;
const HWND& g_hChkShortcutLinkDecor = controls.chkShortcutLinkDecor;
const HWND& g_hBtnShortcutBackPreview = controls.btnShortcutBackPreview;
const HWND& g_hBtnShortcutCharPreview = controls.btnShortcutCharPreview;
const HWND& g_hBtnShortcutBackPalette = controls.btnShortcutBackPalette;
const HWND& g_hBtnShortcutCharPalette = controls.btnShortcutCharPalette;
const HWND& g_hShortcutIndentLabel = controls.shortcutIndentLabel;
const HWND& g_hShortcutIndentEdit = controls.shortcutIndentEdit;
const HWND& g_hShortcutMarginLabel = controls.shortcutMarginLabel;
const HWND& g_hShortcutMarginEdit = controls.shortcutMarginEdit;
const HWND& g_hShortcutFontSizeLabel = controls.shortcutFontSizeLabel;
const HWND& g_hShortcutFontSizeEdit = controls.shortcutFontSizeEdit;
const HWND& g_hShortcutTagEdit = controls.shortcutTagEdit;
const HWND& g_hBtnShortcutInput = controls.btnShortcutInput;
const HWND& g_hBtnShortcutPdfLink = controls.btnShortcutPdfLink;
const HWND& g_hBtnNoteWritingGuide = controls.btnNoteWritingGuide;
const HWND& g_hBtnNoteAssistBullet = controls.btnNoteAssistBullet;
const HWND& g_hBtnNoteAssistQuote = controls.btnNoteAssistQuote;
const HWND& g_hBtnNoteAssistPageRef = controls.btnNoteAssistPageRef;

void ui::CreateNoteInputAssistControls(HWND hWnd, HINSTANCE instance, int headingLevel,
                                      SUBCLASSPROC bodySubclass) {
    controls.chkShortcutHeading1 = CreateWindowExW(0, L"BUTTON",
                                             localization::Text(L"ui.layout.d75e3e23e49d").c_str(),
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                             0, 0, 80, 24, hWnd,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_HEADING1)),
                                             instance, nullptr);
    controls.chkShortcutHeading2 = CreateWindowExW(0, L"BUTTON", L"▼",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             0, 0, 28, 24, hWnd,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_HEADING2)),
                                             instance, nullptr);
    controls.shortcutHeadingLevelLabel = CreateWindowExW(0, L"STATIC",
                                                   std::to_wstring(std::clamp(headingLevel, 1, 6)).c_str(),
                                                   WS_CHILD | WS_VISIBLE | SS_CENTER,
                                                   0, 0, 28, 24, hWnd, nullptr, instance, nullptr);
    controls.btnShortcutHeadingLevelUp = CreateWindowExW(0, L"BUTTON", L"▲",
                                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                                   0, 0, 28, 24, hWnd,
                                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_HEADING_LEVEL_UP)),
                                                   instance, nullptr);
    controls.chkShortcutBack = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.background").c_str(),
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                         0, 0, 120, 24, hWnd, nullptr, instance, nullptr);
    controls.chkShortcutChar = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.text_color").c_str(),
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                         0, 0, 120, 24, hWnd, nullptr, instance, nullptr);
    controls.chkShortcutBold = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.bold").c_str(),
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                         0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    controls.chkShortcutItalic = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.italic").c_str(),
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                           0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    controls.chkShortcutStrike = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.strike").c_str(),
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                           0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    controls.chkShortcutUnderline = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.underline").c_str(),
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                              0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    {
        const std::wstring label = localization::Text(L"ui.layout.de2c999771ea").c_str();
        controls.chkShortcutLinkDecor = CreateWindowExW(0, L"BUTTON", label.c_str(),
                                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                                  0, 0, 80, 24, hWnd, nullptr, instance, nullptr);
        if (controls.chkShortcutLinkDecor) {
            SendMessageW(controls.chkShortcutLinkDecor, BM_SETCHECK, BST_CHECKED, 0);
        }
    }
    controls.btnShortcutBackPreview = CreateWindowExW(0, L"BUTTON", L"",
                                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                                 0, 0, 20, 20, hWnd,
                                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_BACK_PREVIEW)),
                                                 instance, nullptr);
    controls.btnShortcutCharPreview = CreateWindowExW(0, L"BUTTON", L"",
                                                 WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                                 0, 0, 20, 20, hWnd,
                                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_CHAR_PREVIEW)),
                                                 instance, nullptr);
    controls.btnShortcutBackPalette = CreateWindowExW(0, L"BUTTON", L"...",
                                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                                 0, 0, 32, 24, hWnd,
                                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_BACK_PICKER)),
                                                 instance, nullptr);
    controls.btnShortcutCharPalette = CreateWindowExW(0, L"BUTTON", L"...",
                                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                                 0, 0, 32, 24, hWnd,
                                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_CHAR_PICKER)),
                                                 instance, nullptr);
    controls.shortcutIndentLabel = CreateWindowExW(0, L"STATIC", localization::Text(L"ui.layout.d7555ac93b73").c_str(),
                                             WS_CHILD | WS_VISIBLE | SS_LEFT,
                                             0, 0, 30, 24, hWnd, nullptr, instance, nullptr);
    controls.shortcutIndentEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_CENTER,
                                              0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    if (controls.shortcutIndentEdit) {
        const std::wstring cue = localization::Text(L"ui.layout.f34c91a92daf").c_str();
        SendMessageW(controls.shortcutIndentEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
    }
    controls.shortcutMarginLabel = CreateWindowExW(0, L"STATIC", localization::Text(L"ui.layout.3b77684645ca").c_str(),
                                             WS_CHILD | WS_VISIBLE | SS_LEFT,
                                             0, 0, 30, 24, hWnd, nullptr, instance, nullptr);
    controls.shortcutMarginEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_CENTER,
                                            0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    if (controls.shortcutMarginEdit) {
        const std::wstring cue = localization::Text(L"ui.layout.57399b8fbb3a").c_str();
        SendMessageW(controls.shortcutMarginEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
    }
    controls.shortcutFontSizeLabel = CreateWindowExW(0, L"STATIC", localization::Text(L"ui.layout.010acbca7c8a").c_str(),
                                               WS_CHILD | WS_VISIBLE | SS_LEFT,
                                               0, 0, 30, 24, hWnd, nullptr, instance, nullptr);
    controls.shortcutFontSizeEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_CENTER,
                                              0, 0, 60, 24, hWnd, nullptr, instance, nullptr);
    if (controls.shortcutFontSizeEdit) {
        const std::wstring cue = localization::Text(L"ui.layout.08e3a2cd01fd").c_str();
        SendMessageW(controls.shortcutFontSizeEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
    }
    controls.shortcutTagEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                           0, 0, 120, 24, hWnd, nullptr, instance, nullptr);
    if (controls.shortcutTagEdit) {
        SetWindowSubclass(controls.shortcutTagEdit, bodySubclass, 1, 0);
        const std::wstring cue = localization::Text(L"ui.layout.ebc7e0973ac6").c_str();
        SendMessageW(controls.shortcutTagEdit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue.c_str()));
    }
    controls.btnShortcutInput = CreateWindowExW(0, L"BUTTON", localization::Text(L"ui.layout.shortcut_input").c_str(),
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                           0, 0, 90, 26, hWnd,
                                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_INPUT)),
                                           instance, nullptr);
    controls.btnShortcutPdfLink = CreateWindowExW(0, L"BUTTON", localization::Text(L"ui.layout.shortcut_pdf_link").c_str(),
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, 90, 26, hWnd,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_SHORTCUT_PDF_LINK)),
                                            instance, nullptr);
    controls.btnNoteWritingGuide = CreateWindowExW(0, L"BUTTON", localization::Text(L"note.input_assist.guide").c_str(),
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, 130, 26, hWnd,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_ASSIST_GUIDE)),
                                            instance, nullptr);
    SetUIFont(controls.btnNoteWritingGuide);
    controls.btnNoteAssistBullet = CreateWindowExW(0, L"BUTTON", localization::Text(L"ui.layout.fb696da9fda6").c_str(),
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                             0, 0, 70, 26, hWnd,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_ASSIST_BULLET)),
                                             instance, nullptr);
    controls.btnNoteAssistQuote = CreateWindowExW(0, L"BUTTON", localization::Text(L"ui.layout.f9d1ad286381").c_str(),
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, 70, 26, hWnd,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_ASSIST_QUOTE)),
                                            instance, nullptr);
    controls.btnNoteAssistPageRef = CreateWindowExW(0, L"BUTTON", localization::Text(L"ui.layout.93919450645b").c_str(),
                                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                              0, 0, 70, 26, hWnd,
                                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_NOTE_ASSIST_PAGE_REF)),
                                              instance, nullptr);
    SetUIFont(controls.btnNoteAssistBullet);
    SetUIFont(controls.btnNoteAssistQuote);
    SetUIFont(controls.btnNoteAssistPageRef);
}
