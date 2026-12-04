#include "note_view/native_edit_navigation.h"

#include <imm.h>
#include <richedit.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>

namespace note_view {

bool IsRichEditControl(HWND hWnd) {
    if (!hWnd) return false;
    wchar_t cls[32]{};
    if (!GetClassNameW(hWnd, cls, static_cast<int>(sizeof(cls) / sizeof(cls[0])))) return false;
    // Accept both "RICHEDIT50W" (MSFTEDIT) and "RichEdit20W" (Riched20) regardless of casing.
    return _wcsnicmp(cls, L"RICHEDIT", 8) == 0;
}

bool GetCharPos(HWND hWnd, size_t index, POINT* out) {
    if (!out || !hWnd) return false;
    if (IsRichEditControl(hWnd)) {
        POINTL pt{};
        LRESULT res = SendMessageW(hWnd, EM_POSFROMCHAR,
                                   reinterpret_cast<WPARAM>(&pt),
                                   static_cast<LPARAM>(index));
        if (res == -1) return false;
        out->x = static_cast<int>(pt.x);
        out->y = static_cast<int>(pt.y);
        return true;
    }
    LRESULT pos = SendMessageW(hWnd, EM_POSFROMCHAR, static_cast<WPARAM>(index), 0);
    if (pos == -1) return false;
    out->x = GET_X_LPARAM(pos);
    out->y = GET_Y_LPARAM(pos);
    return true;
}


bool ResolveCtrlInsertNavKey(HWND hWnd, WPARAM wParam,
                             WPARAM* outNavKey, wchar_t* outSuppressedChar) {
    if (!hWnd || !outNavKey) return false;
    if ((GetKeyState(VK_CONTROL) & 0x8000) == 0) return false;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) return false;

    UINT vk = static_cast<UINT>(wParam);
    if (vk == VK_PROCESSKEY) {
        UINT imeVk = static_cast<UINT>(ImmGetVirtualKey(hWnd));
        if (imeVk != 0) {
            vk = imeVk;
        }
    }

    switch (vk) {
    case 'H':
        *outNavKey = VK_LEFT;
        if (outSuppressedChar) *outSuppressedChar = L'\b';
        return true;
    case 'J':
        *outNavKey = VK_DOWN;
        if (outSuppressedChar) *outSuppressedChar = L'\n';
        return true;
    case 'K':
        *outNavKey = VK_UP;
        if (outSuppressedChar) *outSuppressedChar = 0x0B;
        return true;
    case 'L':
        *outNavKey = VK_RIGHT;
        if (outSuppressedChar) *outSuppressedChar = 0x0C;
        return true;
    default:
        return false;
    }
}

bool ForwardImeNavigationKey(HWND hWnd, WPARAM navKey) {
    if (!hWnd) return false;
    HWND imeWnd = ImmGetDefaultIMEWnd(hWnd);
    if (!imeWnd || !IsWindow(imeWnd)) return false;
    SendMessageW(imeWnd, WM_IME_KEYDOWN, navKey, 0);
    SendMessageW(imeWnd, WM_IME_KEYUP, navKey, 0);
    return true;
}

bool IsImeComposingOnEditWindow(HWND hWnd) {
    if (!hWnd || !IsWindow(hWnd)) return false;
    HIMC himc = ImmGetContext(hWnd);
    if (!himc) return false;
    const LONG compBytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, nullptr, 0);
    ImmReleaseContext(hWnd, himc);
    return compBytes > 0;
}

static void SetEditCaretPosNoSelect(HWND hWnd, size_t caret) {
    if (!hWnd) return;
    int len = GetWindowTextLengthW(hWnd);
    if (len < 0) len = 0;
    const size_t safeCaret = std::min<size_t>(caret, static_cast<size_t>(len));
    SendMessageW(hWnd, EM_SETSEL,
                 static_cast<WPARAM>(safeCaret),
                 static_cast<LPARAM>(safeCaret));
    SendMessageW(hWnd, EM_SCROLLCARET, 0, 0);
}

bool MoveEditCaretForInsertNav(HWND hWnd, WPARAM navKey) {
    if (!hWnd) return false;

    DWORD selStart = 0;
    DWORD selEnd = 0;
    SendMessageW(hWnd, EM_GETSEL,
                 reinterpret_cast<WPARAM>(&selStart),
                 reinterpret_cast<LPARAM>(&selEnd));

    if (navKey == VK_LEFT) {
        size_t caret = (selStart == selEnd)
                           ? static_cast<size_t>(selStart)
                           : static_cast<size_t>(std::min(selStart, selEnd));
        if (caret > 0) {
            --caret;
        }
        SetEditCaretPosNoSelect(hWnd, caret);
        return true;
    }

    if (navKey == VK_RIGHT) {
        int len = GetWindowTextLengthW(hWnd);
        if (len < 0) len = 0;
        size_t caret = (selStart == selEnd)
                           ? static_cast<size_t>(selStart)
                           : static_cast<size_t>(std::max(selStart, selEnd));
        if (caret < static_cast<size_t>(len)) {
            ++caret;
        }
        SetEditCaretPosNoSelect(hWnd, caret);
        return true;
    }

    size_t caret = static_cast<size_t>((navKey == VK_DOWN)
                                           ? std::max(selStart, selEnd)
                                           : std::min(selStart, selEnd));
    int lineCount = static_cast<int>(SendMessageW(hWnd, EM_GETLINECOUNT, 0, 0));
    if (lineCount <= 0) lineCount = 1;

    int currentLine = static_cast<int>(SendMessageW(hWnd, EM_LINEFROMCHAR,
                                                    static_cast<WPARAM>(caret), 0));
    if (currentLine < 0) currentLine = 0;
    const int delta = (navKey == VK_DOWN) ? 1 : -1;
    const int targetLine = std::clamp(currentLine + delta, 0, lineCount - 1);
    if (targetLine == currentLine) {
        SetEditCaretPosNoSelect(hWnd, caret);
        return true;
    }

    POINT caretPos{};
    if (!GetCharPos(hWnd, caret, &caretPos)) {
        SetEditCaretPosNoSelect(hWnd, caret);
        return true;
    }

    LRESULT targetLineStartRes = SendMessageW(hWnd, EM_LINEINDEX,
                                              static_cast<WPARAM>(targetLine), 0);
    if (targetLineStartRes < 0) {
        SetEditCaretPosNoSelect(hWnd, caret);
        return true;
    }

    POINT targetLinePos{};
    if (!GetCharPos(hWnd, static_cast<size_t>(targetLineStartRes), &targetLinePos)) {
        SetEditCaretPosNoSelect(hWnd, static_cast<size_t>(targetLineStartRes));
        return true;
    }

    size_t nextCaret = static_cast<size_t>(targetLineStartRes);
    if (IsRichEditControl(hWnd)) {
        POINTL probe{
            static_cast<LONG>(caretPos.x),
            static_cast<LONG>(targetLinePos.y + 1)
        };
        LRESULT res = SendMessageW(hWnd, EM_CHARFROMPOS, 0, reinterpret_cast<LPARAM>(&probe));
        if (res >= 0) {
            nextCaret = static_cast<size_t>(res);
        }
    } else {
        DWORD res = static_cast<DWORD>(SendMessageW(hWnd, EM_CHARFROMPOS, 0,
                                                    MAKELPARAM(caretPos.x, targetLinePos.y + 1)));
        nextCaret = static_cast<size_t>(LOWORD(res));
    }

    SetEditCaretPosNoSelect(hWnd, nextCaret);
    return true;
}

} // namespace note_view
