#include "core/user_palette_format.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <regex>
#include <sstream>

namespace user_palette_format {
namespace {

bool ParseHexColorToken(const std::string& value, COLORREF& out) {
    std::string hex = value;
    if (hex.size() == 7 && hex[0] == '#') hex = hex.substr(1);
    if (hex.size() != 6) return false;
    unsigned int v = 0;
    std::stringstream ss;
    ss << std::hex << hex;
    ss >> v;
    out = RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    return true;
}

std::string ColorToHex(COLORREF c) {
    char buf[8]{};
    std::snprintf(buf, sizeof(buf), "%06X", (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c));
    return std::string("#") + buf;
}

} // namespace

void FillDefaultColors(COLORREF* custom, size_t count) {
    if (!custom || count == 0) return;
    constexpr COLORREF defaults[] = {
        RGB(255, 140,   0), // [0] Orange (Preset 1)
        RGB(255, 255,   0), // [1] Yellow (Preset 2)
        RGB(255,   0,   0), // [2] Red    (Preset 3)
        RGB(  0, 160, 255), // [3] Blue   (Preset 4)
        RGB(  0, 200,   0), // [4] Green  (Preset 5)
        RGB(200,  80, 200), // [5] Magenta(Preset 6)
        RGB(128, 128, 128), // [6] Gray   (Preset 7)
        RGB(  0,   0,   0), // [7] Application-owned custom color (black default)
        RGB(  0,   0,   0), // [8] Legacy Picker Custom #1 (preserved)
        RGB(  0,   0,   0), // [9] Legacy Picker Custom #2 (preserved)
        RGB(255, 255, 255), // [10] Picker Custom #3 (white)
        RGB(255, 255, 255), // [11] Picker Custom #4 (white)
        RGB(255, 255, 255), // [12] Picker Custom #5 (white)
        RGB(255, 255, 255), // [13] Picker Custom #6 (white)
        RGB(255, 255, 255), // [14] Picker Custom #7 (white)
        RGB(255, 255, 255), // [15] Picker Custom #8 (white)
        RGB(255, 255, 255), // [16] Picker Custom #9 (white)
        RGB(255, 255, 255), // [17] Picker Custom #10 (white)
        RGB(255, 255, 255), // [18] Picker Custom #11 (white)
        RGB(255, 255, 255), // [19] Picker Custom #12 (white)
        RGB(255, 255, 255), // [20] Picker Custom #13 (white)
        RGB(255, 255, 255), // [21] Picker Custom #14 (white)
        RGB(255, 255, 255), // [22] Picker Custom #15 (white)
        RGB(255, 255, 255), // [23] Picker Custom #16 (white)
    };
    for (size_t i = 0; i < count; ++i) {
        custom[i] = defaults[std::min(i, std::size(defaults) - 1)];
    }
}

size_t ParseColors(const std::string& text, COLORREF* custom, size_t count) {
    if (!custom || count == 0) return 0;
    std::regex re("\"(#?[0-9A-Fa-f]{6})\"");
    size_t idx = 0;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), re);
         it != std::sregex_iterator() && idx < count; ++it) {
        COLORREF c{};
        if (ParseHexColorToken((*it)[1].str(), c)) {
            custom[idx++] = c;
        }
    }
    return idx;
}

std::string SerializeColors(const COLORREF* custom, size_t count) {
    std::ostringstream oss;
    oss << "{\n  \"colors\": [";
    for (size_t i = 0; i < count; ++i) {
        if (i) oss << ", ";
        oss << "\"" << ColorToHex(custom[i]) << "\"";
    }
    oss << "]\n}\n";
    return oss.str();
}

} // namespace user_palette_format
