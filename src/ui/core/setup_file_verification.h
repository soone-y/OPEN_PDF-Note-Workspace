#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

namespace ui::setup_file_verification {

inline constexpr UINT_PTR kTimerId = 0x508;

void Arm(HWND owner, const std::wstring& path);
void OnTimer(HWND owner);
void Stop(HWND owner);

} // namespace ui::setup_file_verification
