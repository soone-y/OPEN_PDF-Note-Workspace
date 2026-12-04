#pragma once

#include "core/annot_tool_definition.h"

#include <windows.h>

#include <string>

[[nodiscard]] HWND AnnotToolFamilyButtonHwnd(AnnotToolFamily family);
[[nodiscard]] int AnnotToolFamilyCommand(AnnotToolFamily family);
[[nodiscard]] std::wstring AnnotToolFamilyLabel(AnnotToolFamily family);
