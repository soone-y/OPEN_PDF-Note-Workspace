#pragma once

#include <windows.h>

#include <optional>
#include <string>

namespace config_json_values {

std::optional<int> ParseJsonIntField(const std::string& json, const std::string& key);
std::optional<int> ParseJsonColor(const std::string& json, const std::string& key);
std::optional<double> ParseJsonDoubleField(const std::string& json, const std::string& key);
std::optional<bool> ParseJsonBoolField(const std::string& json, const std::string& key);
std::optional<COLORREF> ParseJsonColorField(const std::string& json, const std::string& key);
std::string ColorToHex(COLORREF color);

} // namespace config_json_values
