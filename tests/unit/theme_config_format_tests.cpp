#include "theme/theme_config_format.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
} // namespace

int main() {
    Check(theme::BuildThemeConfigJson(L"", {}) ==
              "{\n"
              "  \"format\": \"pdf_note_theme_config_v2\",\n"
              "  \"current_file\": \"\",\n"
              "  \"verified\": [\n"
              "  ]\n"
              "}\n",
          "empty configuration layout");

    VerifiedThemeMeta a;
    a.file = L"theme_00AA7B.json";
    a.size = 1234;
    a.mtimeMs = -5;
    a.sha256 = "ab\"c";
    a.displayName = L"Mint \"quoted\"";
    a.displayNameJp = L"ミント\n";
    a.accent = RGB(0x00, 0xAA, 0x7B);
    a.noteBg = RGB(255, 255, 255);
    VerifiedThemeMeta b;
    b.file = L"theme_123456_2.json";
    const std::string json = theme::BuildThemeConfigJson(L"theme_00AA7B.json", {a, b});
    Check(json ==
              "{\n"
              "  \"format\": \"pdf_note_theme_config_v2\",\n"
              "  \"current_file\": \"theme_00AA7B.json\",\n"
              "  \"verified\": [\n"
              "    {\n"
              "      \"file\": \"theme_00AA7B.json\",\n"
              "      \"size\": 1234,\n"
              "      \"mtime_ms\": -5,\n"
              "      \"sha256\": \"ab\\\"c\",\n"
              "      \"display\": \"Mint \\\"quoted\\\"\",\n"
              "      \"display_jp\": \"\xE3\x83\x9F\xE3\x83\xB3\xE3\x83\x88\\n\",\n"
              "      \"accent\": \"#00AA7B\",\n"
              "      \"noteBg\": \"#FFFFFF\"\n"
              "    },\n"
              "    {\n"
              "      \"file\": \"theme_123456_2.json\",\n"
              "      \"size\": 0,\n"
              "      \"mtime_ms\": 0,\n"
              "      \"sha256\": \"\",\n"
              "      \"display\": \"\",\n"
              "      \"display_jp\": \"\",\n"
              "      \"accent\": \"#000000\",\n"
              "      \"noteBg\": \"#FFFFFF\"\n"
              "    }\n"
              "  ]\n"
              "}\n",
          "verified entries: field order, escaping, UTF-8, upper-case colors, comma only between entries");

    unsigned int tone = 0;
    Check(theme::TryParseThemeToneHex(L"09abC0", &tone) && tone == 0x09ABC0,
          "tone IDs accept mixed-case ASCII hex");
    Check(!theme::TryParseThemeToneHex(L"ABCDEF0", &tone) && tone == 0,
          "overlong tone IDs clear the output");
    std::wstring parsedTone;
    Check(theme::TryParseThemeIdHexFromFileId(L"theme_0abcEF_12.json", &parsedTone) &&
              parsedTone == L"0ABCEF", "file IDs allow a decimal suffix and return canonical hex");
    Check(!theme::TryParseThemeIdHexFromFileId(L"theme_0abcEF_.json", &parsedTone) &&
              parsedTone.empty(), "empty suffix clears the parsed tone");
    Check(!theme::TryParseThemeIdHexFromFileId(L"theme_0abcEF_\uFF11.json", nullptr),
          "suffix digits are ASCII");
    Check(theme::ThemeFileNameForToneHex(L"abcD01") == L"theme_ABCD01.json",
          "file name generation normalizes valid input");
    Check(theme::ThemeFileNameForToneHex(L"nothex").empty(),
          "invalid tones cannot nominate a file");
    COLORREF accent = 0;
    Check(theme::TryParseThemeAccentFromFileName(L"theme_00AA7B.json", &accent) &&
              accent == RGB(0, 0xAA, 0x7B), "file accent uses RGB channel order");
    ThemeColors custom;
    custom.name = L"Custom";
    custom.accent = RGB(0xAF, 0x05, 0x6D);
    Check(theme::ThemeToneIdHexForFile(custom) == L"AF056D", "custom themes use their accent");
    custom.name = L"DaRk";
    Check(theme::ThemeToneIdHexForFile(custom) == L"000000", "built-in names retain stable tones");

    std::vector<ThemeColors> catalog;
    for (const auto* name : {L"theme_A00000_10.json", L"other", L"A00000", L"default",
                             L"theme_A00000_2.json", L"theme_A00000.json", L"FFFFFF", L"ABCDEF"}) {
        auto& colors = catalog.emplace_back();
        colors.name = name;
    }
    theme::SortThemeCatalogByHex(catalog);
    std::vector<std::wstring> sorted;
    for (const auto& colors : catalog) sorted.push_back(colors.name);
    Check(sorted == std::vector<std::wstring>{L"default", L"FFFFFF", L"ABCDEF", L"A00000",
              L"theme_A00000.json", L"theme_A00000_2.json", L"theme_A00000_10.json", L"other"},
          "catalog keeps special entries first, then descending hex and numeric suffix order");

    std::printf("%s theme config format: %d checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
