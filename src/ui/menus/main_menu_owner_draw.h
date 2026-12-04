#pragma once

#include <windows.h>

#include <string>

void ApplyMenuOwnerDraw(HMENU menu);
// On failure, destroys the incoming menu. The previously attached menu stays in use.
[[nodiscard]] bool AttachMainMenuBar(HWND owner, HMENU menu);
void DestroyMainMenuBar(HMENU menu);
void UpdateMenuItemText(HMENU menu, UINT id, const std::wstring& text);
bool MeasureThemedMenuItem(MEASUREITEMSTRUCT* item);
bool DrawThemedMenuItem(const DRAWITEMSTRUCT* item);
