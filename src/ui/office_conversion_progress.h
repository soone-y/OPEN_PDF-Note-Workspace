#pragma once

#include <windows.h>
#include <cstddef>
#include <filesystem>
#include <string>

// The UI thread owns the modeless progress window and calls these functions.
void BeginOfficeConversionProgress(HWND owner, std::size_t total, const std::filesystem::path& source);
void UpdateOfficeConversionProgress(HWND owner, std::size_t current, std::size_t total,
                                    const std::filesystem::path& source);
void PulseOfficeConversionProgress(HWND owner);
void EndOfficeConversionProgress(HWND owner);

bool IsOfficeConversionProgressActive();
HWND GetOfficeConversionProgressWindow();
std::wstring BuildOfficeConversionProgressStatusText();

bool IsOfficeConversionCancelRequested();
void RequestOfficeConversionCancel(bool closeOwnerAfterEnd = false);
