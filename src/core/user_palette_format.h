#pragma once

#include <windows.h>

#include <cstddef>
#include <string>

// Format of the user palette file (__settings__/user_palette.json): pure
// conversions only. Reading and writing the file, failure notices and applying
// the colors to the runtime palette stay with app_core.
namespace user_palette_format {

// Seven presets, the application-owned custom color, then the preserved
// Windows color-picker slots. Slots past the table repeat its last entry.
void FillDefaultColors(COLORREF* custom, size_t count);

// Overwrites custom[0..] in file order with each quoted "#RRGGBB" or "RRGGBB"
// token found anywhere in the text, up to count. Slots without a token keep
// their value. Returns the number of colors read.
size_t ParseColors(const std::string& text, COLORREF* custom, size_t count);

// {"colors": ["#RRGGBB", ...]} with the layout the app has always written.
std::string SerializeColors(const COLORREF* custom, size_t count);

} // namespace user_palette_format
