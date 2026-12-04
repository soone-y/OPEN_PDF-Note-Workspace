#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace json_fields {

// Match the configuration readers' historical BOM and ASCII whitespace handling.
[[nodiscard]] std::string TrimJsonInput(const std::string& rawJson);
[[nodiscard]] bool IsSyntacticallyValidJsonLite(const std::string& rawJson);
[[nodiscard]] std::set<std::string> CollectTopLevelJsonObjectKeys(const std::string& rawJson);

bool ParseJsonStringToken(const std::string& json, std::size_t* pos, std::string* out);
void SkipJsonWhitespace(const std::string& json, std::size_t* pos);
bool ParseJsonValueLite(const std::string& json, std::size_t* pos, int depth);

[[nodiscard]] bool FindJsonFieldValueRange(const std::string& json, const std::string& key,
                                           std::size_t* start, std::size_t* end);
std::optional<std::string> ParseJsonStringField(const std::string& json, const std::string& key);
std::vector<std::string> ParseJsonArrayElements(const std::string& json, const std::string& key);
std::vector<std::string> ParseJsonStringArrayField(const std::string& json, const std::string& key);
bool ReplaceOrInsertJsonStringField(std::string& json, const std::string& key,
                                    const std::string& value);
bool ReplaceOrInsertJsonArrayField(std::string& json, const std::string& key,
                                   const std::string& newArrayJson);
bool RemoveJsonStringOrArrayField(std::string& json, const std::string& key);

} // namespace json_fields
