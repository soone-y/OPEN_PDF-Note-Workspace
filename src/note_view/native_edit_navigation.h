#pragma once

#include <windows.h>

#include <cstddef>

namespace note_view {

bool IsRichEditControl(HWND hWnd);
bool GetCharPos(HWND hWnd, size_t index, POINT* out);
bool ResolveCtrlInsertNavKey(HWND hWnd, WPARAM key, WPARAM* outNavKey, wchar_t* outSuppressedChar);
bool ForwardImeNavigationKey(HWND hWnd, WPARAM navKey);
bool IsImeComposingOnEditWindow(HWND hWnd);
bool MoveEditCaretForInsertNav(HWND hWnd, WPARAM navKey);

} // namespace note_view
