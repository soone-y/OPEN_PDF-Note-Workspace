#include "core/json_fields.h"
#include "core/json_number_token.h"
#include "core/json_string.h"

#include <cctype>
#include <utility>

namespace json_fields {

bool ParseJsonStringToken(const std::string& json, size_t* pos, std::string* out) {
    return json_string::DecodeToken(json, pos, out);
}

void SkipJsonWhitespace(const std::string& json, size_t* pos) {
    while (pos && *pos < json.size() && std::isspace(static_cast<unsigned char>(json[*pos]))) ++(*pos);
}

static bool ParseJsonLiteralLite(const std::string& json, size_t* pos, const char* literal) {
    if (!pos || !literal) return false;
    const size_t len = std::char_traits<char>::length(literal);
    if (json.size() - *pos < len) return false;
    if (json.compare(*pos, len, literal) != 0) return false;
    *pos += len;
    return true;
}

static bool ParseJsonArrayLite(const std::string& json, size_t* pos, int depth) {
    if (!pos || *pos >= json.size() || json[*pos] != '[') return false;
    ++(*pos);
    SkipJsonWhitespace(json, pos);
    if (*pos < json.size() && json[*pos] == ']') {
        ++(*pos);
        return true;
    }
    while (*pos < json.size()) {
        if (!ParseJsonValueLite(json, pos, depth + 1)) return false;
        SkipJsonWhitespace(json, pos);
        if (*pos >= json.size()) return false;
        if (json[*pos] == ',') {
            ++(*pos);
            SkipJsonWhitespace(json, pos);
            continue;
        }
        if (json[*pos] == ']') {
            ++(*pos);
            return true;
        }
        return false;
    }
    return false;
}

static bool ParseJsonObjectLite(const std::string& json, size_t* pos, int depth) {
    if (!pos || *pos >= json.size() || json[*pos] != '{') return false;
    ++(*pos);
    SkipJsonWhitespace(json, pos);
    if (*pos < json.size() && json[*pos] == '}') {
        ++(*pos);
        return true;
    }
    while (*pos < json.size()) {
        std::string key;
        if (!ParseJsonStringToken(json, pos, &key)) return false;
        SkipJsonWhitespace(json, pos);
        if (*pos >= json.size() || json[*pos] != ':') return false;
        ++(*pos);
        if (!ParseJsonValueLite(json, pos, depth + 1)) return false;
        SkipJsonWhitespace(json, pos);
        if (*pos >= json.size()) return false;
        if (json[*pos] == ',') {
            ++(*pos);
            SkipJsonWhitespace(json, pos);
            continue;
        }
        if (json[*pos] == '}') {
            ++(*pos);
            return true;
        }
        return false;
    }
    return false;
}

bool ParseJsonValueLite(const std::string& json, size_t* pos, int depth) {
    if (!pos || depth > 64) return false;
    SkipJsonWhitespace(json, pos);
    if (*pos >= json.size()) return false;
    const char ch = json[*pos];
    if (ch == '{') return ParseJsonObjectLite(json, pos, depth + 1);
    if (ch == '[') return ParseJsonArrayLite(json, pos, depth + 1);
    if (ch == '"') {
        std::string ignored;
        return ParseJsonStringToken(json, pos, &ignored);
    }
    if (ch == 't') return ParseJsonLiteralLite(json, pos, "true");
    if (ch == 'f') return ParseJsonLiteralLite(json, pos, "false");
    if (ch == 'n') return ParseJsonLiteralLite(json, pos, "null");
    if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
        return json_number_token::Skip(json, pos);
    }
    return false;
}

// Locate only a top-level field, honoring escapes and brackets inside strings.
static bool FindJsonFieldRange(const std::string& json, const std::string& key,
                               size_t& keyStart, size_t& valueStart, size_t& valueEnd) {
    size_t pos = 0;
    SkipJsonWhitespace(json, &pos);
    if (pos >= json.size() || json[pos++] != '{') return false;
    for (;;) {
        SkipJsonWhitespace(json, &pos);
        const size_t fieldStart = pos;
        std::string fieldKey;
        if (!ParseJsonStringToken(json, &pos, &fieldKey)) return false;
        SkipJsonWhitespace(json, &pos);
        if (pos >= json.size() || json[pos++] != ':') return false;
        SkipJsonWhitespace(json, &pos);
        const size_t fieldValueStart = pos;
        if (!ParseJsonValueLite(json, &pos, 0)) return false;
        if (fieldKey == key) {
            keyStart = fieldStart;
            valueStart = fieldValueStart;
            valueEnd = pos;
            return true;
        }
        SkipJsonWhitespace(json, &pos);
        if (pos >= json.size() || json[pos++] != ',') return false;
    }
}

bool FindJsonFieldValueRange(const std::string& json,
                             const std::string& key, size_t* start, size_t* end) {
    if (!start || !end) return false;
    size_t keyStart = 0;
    return FindJsonFieldRange(json, key, keyStart, *start, *end);
}

std::optional<std::string> ParseJsonStringField(const std::string& json, const std::string& key) {
    size_t pos = 0, end = 0;
    if (!FindJsonFieldValueRange(json, key, &pos, &end)) return std::nullopt;
    std::string value;
    if (!ParseJsonStringToken(json, &pos, &value)) return std::nullopt;
    return value;
}

std::vector<std::string> ParseJsonArrayElements(const std::string& json, const std::string& key) {
    std::vector<std::string> items;
    size_t pos = 0, end = 0;
    if (!FindJsonFieldValueRange(json, key, &pos, &end) || json[pos++] != '[') return items;
    SkipJsonWhitespace(json, &pos);
    if (pos < end && json[pos] == ']') return items;
    while (pos < end) {
        const size_t start = pos;
        if (!ParseJsonValueLite(json, &pos, 0)) return {};
        items.push_back(json.substr(start, pos - start));
        SkipJsonWhitespace(json, &pos);
        if (pos >= end) return {};
        if (json[pos] == ']') return items;
        if (json[pos++] != ',') return {};
        SkipJsonWhitespace(json, &pos);
    }
    return {};
}

std::vector<std::string> ParseJsonStringArrayField(const std::string& json, const std::string& key) {
    std::vector<std::string> items;
    for (const auto& raw : ParseJsonArrayElements(json, key)) {
        size_t pos = 0;
        std::string item;
        if (!ParseJsonStringToken(raw, &pos, &item) || pos != raw.size()) return {};
        items.push_back(std::move(item));
    }
    return items;
}

bool ReplaceOrInsertJsonStringField(std::string& json,
                                          const std::string& key,
                                          const std::string& value) {
    const std::string encodedValue = "\"" + json_string::Escape(value) + "\"";
    size_t start = 0, end = 0;
    if (FindJsonFieldValueRange(json, key, &start, &end)) {
        if (json.compare(start, end - start, encodedValue) == 0) return false;
        json.replace(start, end - start, encodedValue);
        return true;
    }
    size_t brace = json.find_last_of('}');
    if (brace == std::string::npos) return false;
    size_t pos = brace;
    while (pos > 0 && std::isspace(static_cast<unsigned char>(json[pos - 1]))) pos--;
    bool needComma = true;
    if (pos <= 1) needComma = false;
    else {
        char last = json[pos - 1];
        if (last == '{' || last == ',') needComma = false;
    }
    std::string field = "  \"" + key + "\": " + encodedValue;
    std::string insert = std::string(needComma ? ",\n" : "\n") + field + "\n";
    json.insert(brace, insert);
    return true;
}
bool ReplaceOrInsertJsonArrayField(std::string& json,
                                   const std::string& key,
                                   const std::string& newArrayJson) {
    size_t start = 0, end = 0;
    if (FindJsonFieldValueRange(json, key, &start, &end)) {
        if (json.compare(start, end - start, newArrayJson) == 0) return false;
        json.replace(start, end - start, newArrayJson);
        return true;
    }
    size_t brace = json.find_last_of('}');
    if (brace == std::string::npos) return false;
    size_t pos = brace;
    while (pos > 0 && std::isspace(static_cast<unsigned char>(json[pos - 1]))) pos--;
    bool needComma = true;
    if (pos <= 1) needComma = false;
    else {
        char last = json[pos - 1];
        if (last == '{' || last == ',') needComma = false;
    }
    std::string field = "  \"" + key + "\": " + newArrayJson;
    std::string insert = std::string(needComma ? ",\n" : "\n") + field + "\n";
    json.insert(brace, insert);
    return true;
}

bool RemoveJsonStringOrArrayField(std::string& json, const std::string& key) {
    size_t keyStart = 0, valueStart = 0, valueEnd = 0;
    if (!FindJsonFieldRange(json, key, keyStart, valueStart, valueEnd)) return false;
    if (json[valueStart] != '"' && json[valueStart] != '[') return false;

    size_t next = valueEnd;
    SkipJsonWhitespace(json, &next);
    if (next == json.size()) return false;
    if (json[next] == ',') {
        json.erase(keyStart, next + 1 - keyStart);
        return true;
    }
    if (json[next] != '}') return false;

    size_t start = keyStart;
    while (start > 0 && std::isspace(static_cast<unsigned char>(json[start - 1]))) --start;
    if (start > 0 && json[start - 1] == ',') --start;
    json.erase(start, valueEnd - start);
    return true;
}

namespace {

static bool IsAsciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static std::string TrimAsciiWhitespace(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && IsAsciiSpace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && IsAsciiSpace(s[end - 1])) --end;
    return s.substr(start, end - start);
}

static std::string StripUtf8Bom(const std::string& s) {
    if (s.size() >= 3) {
        unsigned char b0 = static_cast<unsigned char>(s[0]);
        unsigned char b1 = static_cast<unsigned char>(s[1]);
        unsigned char b2 = static_cast<unsigned char>(s[2]);
        if (b0 == 0xEF && b1 == 0xBB && b2 == 0xBF) {
            return s.substr(3);
        }
    }
    return s;
}

} // namespace

std::string TrimJsonInput(const std::string& rawJson) {
    return TrimAsciiWhitespace(StripUtf8Bom(rawJson));
}

bool IsSyntacticallyValidJsonLite(const std::string& rawJson) {
    const std::string json = TrimJsonInput(rawJson);
    size_t pos = 0;
    if (!ParseJsonValueLite(json, &pos, 0)) return false;
    SkipJsonWhitespace(json, &pos);
    return pos == json.size();
}

std::set<std::string> CollectTopLevelJsonObjectKeys(const std::string& rawJson) {
    std::set<std::string> keys;
    const std::string json = TrimJsonInput(rawJson);
    int depth = 0;
    for (size_t i = 0; i < json.size();) {
        const char ch = json[i];
        if (ch == '"') {
            const size_t tokenStart = i;
            std::string token;
            if (!ParseJsonStringToken(json, &i, &token)) return {};
            if (depth == 1) {
                size_t j = i;
                while (j < json.size() && std::isspace(static_cast<unsigned char>(json[j]))) ++j;
                if (j < json.size() && json[j] == ':') keys.insert(token);
            }
            if (i == tokenStart) ++i;
            continue;
        }
        if (ch == '{' || ch == '[') {
            ++depth;
        } else if (ch == '}' || ch == ']') {
            if (depth > 0) --depth;
        }
        ++i;
    }
    return keys;
}

} // namespace json_fields
