#include "core/user_palette_format.h"

#include <cstdio>
#include <string>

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
    using namespace user_palette_format;

    COLORREF colors[26]{};
    FillDefaultColors(colors, 26);
    Check(colors[0] == RGB(255, 140, 0) && colors[6] == RGB(128, 128, 128), "presets keep their defaults");
    Check(colors[7] == RGB(0, 0, 0) && colors[9] == RGB(0, 0, 0), "custom and legacy picker slots start black");
    Check(colors[10] == RGB(255, 255, 255) && colors[23] == RGB(255, 255, 255), "picker slots start white");
    Check(colors[24] == colors[23] && colors[25] == colors[23], "slots past the table repeat its last entry");
    FillDefaultColors(nullptr, 3);

    const COLORREF sample[3] = {RGB(0x12, 0x34, 0x56), RGB(255, 0, 171), RGB(0, 0, 0)};
    const std::string text = SerializeColors(sample, 3);
    Check(text == "{\n  \"colors\": [\"#123456\", \"#FF00AB\", \"#000000\"]\n}\n", "serialized layout and upper-case hex");
    Check(SerializeColors(sample, 0) == "{\n  \"colors\": []\n}\n", "empty list layout");

    COLORREF parsed[4];
    FillDefaultColors(parsed, 4);
    Check(ParseColors(text, parsed, 4) == 3, "round trip reads every saved color");
    Check(parsed[0] == sample[0] && parsed[1] == sample[1] && parsed[2] == sample[2], "round trip keeps the colors");
    Check(parsed[3] == RGB(0, 160, 255), "slots without a token keep their value");

    COLORREF loose[3];
    FillDefaultColors(loose, 3);
    Check(ParseColors("[\"ff8800\", \"#GG0000\", \"nothex\", \"#00ff00\", \"#0000ff\"]", loose, 3) == 3,
          "tokens with and without # are read; invalid tokens are skipped");
    Check(loose[0] == RGB(255, 136, 0) && loose[1] == RGB(0, 255, 0) && loose[2] == RGB(0, 0, 255),
          "valid tokens fill slots in file order");

    COLORREF limited[2];
    FillDefaultColors(limited, 2);
    Check(ParseColors("\"#111111\" \"#222222\" \"#333333\"", limited, 2) == 2 && limited[1] == RGB(0x22, 0x22, 0x22),
          "reading stops at the slot count");
    COLORREF none[2];
    FillDefaultColors(none, 2);
    Check(ParseColors("{}", none, 2) == 0 && none[0] == RGB(255, 140, 0), "no token leaves defaults and reports zero");
    Check(ParseColors("\"#123456\"", nullptr, 2) == 0 && ParseColors("\"#123456\"", none, 0) == 0,
          "null or empty output reads nothing");

    std::printf("%s user palette format: %d checks\n", g_failures ? "FAIL" : "PASS", g_checks);
    return g_failures ? 1 : 0;
}
