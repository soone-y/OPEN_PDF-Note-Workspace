#pragma once

#include <string>

struct ThemeColors;

namespace readonly_viewer {

[[nodiscard]] std::wstring BuildInlineThemeSpec(const ThemeColors& theme);

} // namespace readonly_viewer
