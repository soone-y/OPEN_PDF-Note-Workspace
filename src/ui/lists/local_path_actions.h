#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <filesystem>
#include <string>

[[nodiscard]] std::filesystem::path DialogContextInitialFolder();
bool SetMainClipboardUnicodeText(HWND owner, const std::wstring& text);
bool CopyPathToClipboard(HWND owner, const std::wstring& path);
[[nodiscard]] bool CopyItemNameToClipboard(HWND owner, const std::filesystem::path& path);
