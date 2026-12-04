#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

void ToggleLinkMode(HWND owner);
void PreparePendingLinkForPdfSwitch(HWND owner);
void RememberPendingLinkPdfPath(const std::wstring& pdfPath);
void FinalizePendingLinkModeIfReady(HWND owner);
void CancelPendingLinkMode(HWND owner);
