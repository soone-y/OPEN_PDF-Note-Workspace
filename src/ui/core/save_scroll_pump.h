#pragma once

#include <windows.h>

// Dispatch only the allowed UI messages while a save transaction is active.
void PumpSaveScrollMessages(HWND owner);
