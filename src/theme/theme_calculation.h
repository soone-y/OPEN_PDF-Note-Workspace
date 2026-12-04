#pragma once

#include "core/theme_types.h"

namespace theme {

[[nodiscard]] COLORREF LerpColor(COLORREF a, COLORREF b, double t);
[[nodiscard]] std::wstring NormalizeToneVariant(const std::wstring& value);
[[nodiscard]] ThemeColors ApplyToneVariant(const ThemeColors& base, const std::wstring& toneVariantRaw);

} // namespace theme
