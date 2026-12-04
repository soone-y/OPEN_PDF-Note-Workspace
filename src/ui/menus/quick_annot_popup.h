#pragma once

#include <windows.h>

// These entry points run on the host window's UI thread.
void RecordRecentMouseMove(HWND host, const POINT* clientPt);
bool HandleQuickAnnotRightButtonDown(HWND host, const POINT* clientPt, bool allowWithoutCtrl = false);
bool HandleQuickAnnotContextMenu(HWND host, const POINT* screenPt, bool allowWithoutCtrl);
