#pragma once

#include "core/theme_types.h"

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

// Verified metadata the theme loader caches for each theme file, so an
// unchanged file can be trusted without parsing it again.
struct VerifiedThemeMeta {
    std::wstring file;           // theme_XXXXXX(.json / _N.json)
    std::uint64_t size = 0;      // bytes
    std::int64_t mtimeMs = 0;    // unix epoch ms
    std::string sha256;          // lowercase hex (optional but recommended)
    std::wstring displayName;    // cached label (en)
    std::wstring displayNameJp;  // cached label (ja)
    COLORREF accent = RGB(0, 0, 0);
    COLORREF noteBg = RGB(255, 255, 255);
};

namespace theme {

[[nodiscard]] bool IsSafeThemeFileId(const std::wstring& id);
void WriteThemeObject(std::ostream& out, const std::string& indent, const ThemeColors& colors);
[[nodiscard]] bool ParseThemeBlock(const std::string& json, ThemeColors& out);
[[nodiscard]] std::vector<VerifiedThemeMeta> ParseVerifiedThemes(const std::string& json);

// The theme configuration file (pdf_note_theme_config_v2): the current theme
// file id and the verified metadata, in the layout the app has always written.
// Choosing the path and opening the file are the caller's responsibility.
[[nodiscard]] std::string BuildThemeConfigJson(const std::wstring& currentFile,
                                               const std::vector<VerifiedThemeMeta>& verified);

[[nodiscard]] bool TryParseThemeToneHex(const std::wstring& text, unsigned int* out);
[[nodiscard]] bool TryParseThemeIdHexFromFileId(const std::wstring& fileId, std::wstring* outHex6);
[[nodiscard]] bool TryParseThemeAccentFromFileName(const std::wstring& fileName, COLORREF* outAccent);
[[nodiscard]] std::wstring ThemeFileNameForToneHex(const std::wstring& tone);
[[nodiscard]] std::wstring ThemeToneIdHexForFile(const ThemeColors& colors);
void SortThemeCatalogByHex(std::vector<ThemeColors>& catalog);

} // namespace theme
