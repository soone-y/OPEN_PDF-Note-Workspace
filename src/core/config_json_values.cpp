#include "core/config_json_values.h"

#include "core/json_fields.h"

#include <cstdio>
#include <regex>
#include <sstream>

namespace config_json_values {
using json_fields::ParseJsonStringField;

std::optional<int> ParseJsonIntField(const std::string& json, const std::string& key) {
    std::regex re("\"" + key + "\"\\s*:\\s*(-?\\d+)");
    std::smatch m;
    if (std::regex_search(json, m, re)) {
        try {
            return std::stoi(m[1].str());
        } catch (...) {}
    }
    return std::nullopt;
}

std::optional<int> ParseJsonColor(const std::string& json, const std::string& key) {
    auto s = ParseJsonStringField(json, key);
    if (!s) return std::nullopt;
    std::string val = *s;
    if (!val.empty() && val[0] == '#') val = val.substr(1);
    if (val.size() != 6) return std::nullopt;
    try {
        return std::stoi(val, nullptr, 16);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<double> ParseJsonDoubleField(const std::string& json, const std::string& key) {
    std::regex re("\"" + key + "\"\\s*:\\s*(-?\\d+(?:\\.\\d+)?)");
    std::smatch m;
    if (std::regex_search(json, m, re)) {
        try {
            return std::stod(m[1].str());
        } catch (...) {}
    }
    return std::nullopt;
}

std::optional<bool> ParseJsonBoolField(const std::string& json, const std::string& key) {
    std::regex re("\"" + key + "\"\\s*:\\s*(true|false)");
    std::smatch m;
    if (std::regex_search(json, m, re)) {
        return m[1].str() == "true";
    }
    return std::nullopt;
}

std::optional<COLORREF> ParseJsonColorField(const std::string& json, const std::string& key) {
    auto s = ParseJsonStringField(json, key);
    if (!s) return std::nullopt;
    std::string hex = *s;
    if (hex.size() == 7 && hex[0] == '#') hex = hex.substr(1);
    if (hex.size() != 6) return std::nullopt;
    unsigned int v = 0;
    std::stringstream ss;
    ss << std::hex << hex;
    ss >> v;
    return RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

std::string ColorToHex(COLORREF c) {
    char buf[8]{};
    std::snprintf(buf, sizeof(buf), "%06X", (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c));
    return std::string("#") + buf;
}

} // namespace config_json_values
