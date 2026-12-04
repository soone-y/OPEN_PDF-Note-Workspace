#include "theme/theme_config_format.h"

#include "core/config_json_values.h"
#include "core/json_fields.h"
#include "core/json_string.h"
#include "core/text_encoding.h"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <regex>
#include <sstream>
#include <utility>

namespace theme {

using config_json_values::ColorToHex;
using config_json_values::ParseJsonColorField;
using json_fields::ParseJsonArrayElements;
using json_fields::ParseJsonStringField;

namespace {

// Same conversion as app_core's WideToUTF8, kept here so the format does not
// depend on app_core.
std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                  nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                        s.data(), len, nullptr, nullptr);
    return s;
}

static std::optional<std::uint64_t> ParseJsonU64Field(const std::string& json, const std::string& key) {
    std::regex re("\"" + key + "\"\\s*:\\s*(\\d+)");
    std::smatch m;
    if (std::regex_search(json, m, re)) {
        try {
            return static_cast<std::uint64_t>(std::stoull(m[1].str()));
        } catch (...) {}
    }
    return std::nullopt;
}

static std::optional<std::int64_t> ParseJsonI64Field(const std::string& json, const std::string& key) {
    std::regex re("\"" + key + "\"\\s*:\\s*(-?\\d+)");
    std::smatch m;
    if (std::regex_search(json, m, re)) {
        try {
            return static_cast<std::int64_t>(std::stoll(m[1].str()));
        } catch (...) {}
    }
    return std::nullopt;
}

void UppercaseHex(std::wstring& hex) {
    for (auto& ch : hex) {
        if (ch >= L'a' && ch <= L'f') ch = static_cast<wchar_t>(ch - L'a' + L'A');
    }
}

} // namespace

bool IsSafeThemeFileId(const std::wstring& id) {
    if (id.empty()) return false;
    if (id.find(L'\\') != std::wstring::npos) return false;
    if (id.find(L'/') != std::wstring::npos) return false;
    if (id.find(L':') != std::wstring::npos) return false;
    if (id.find(L"..") != std::wstring::npos) return false;
    return true;
}

void WriteThemeObject(std::ostream& os, const std::string& indent, const ThemeColors& theme) {
    auto writeString = [&](const char* key, const std::string& value, bool trailing = true) {
        os << indent << "\"" << key << "\": \"" << json_string::Escape(value) << "\"";
        if (trailing) os << ",";
        os << "\n";
    };
    auto writeColor = [&](const char* key, COLORREF value, bool trailing = true) {
        writeString(key, ColorToHex(value), trailing);
    };
    writeString("name", Utf8(theme.name));
    const std::wstring& nameJp = theme.nameJp.empty() ? theme.name : theme.nameJp;
    writeString("name_jp", Utf8(nameJp));
    writeColor("windowBg", theme.windowBg);
    writeColor("windowText", theme.windowText);
    writeColor("panelBg", theme.panelBg);
    writeColor("panelText", theme.panelText);
    writeColor("menuBg", theme.menuBg);
    writeColor("menuText", theme.menuText);
    writeColor("menuSelBg", theme.menuSelBg);
    writeColor("menuSelText", theme.menuSelText);
    writeColor("toolbarBg", theme.toolbarBg);
    writeColor("toolbarText", theme.toolbarText);
    writeColor("buttonBg", theme.buttonBg);
    writeColor("buttonText", theme.buttonText);
    writeColor("buttonBorder", theme.buttonBorder);
    writeColor("buttonHot", theme.buttonHot);
    writeColor("buttonPressed", theme.buttonPressed);
    writeColor("splitterBg", theme.splitterBg);
    writeColor("splitterLine", theme.splitterLine);
    writeColor("pdfBg", theme.pdfBg);
    writeColor("pdfPageBg", theme.pdfPageBg);
    writeColor("noteBg", theme.noteBg);
    writeColor("noteText", theme.noteText);
    writeColor("selectionBg", theme.selectionBg);
    writeColor("selectionText", theme.selectionText);
    writeColor("accent", theme.accent, false);
}

std::vector<VerifiedThemeMeta> ParseVerifiedThemes(const std::string& json) {
    std::vector<VerifiedThemeMeta> out;
    for (const auto& block : ParseJsonArrayElements(json, "verified")) {
        auto file = ParseJsonStringField(block, "file");
        if (!file) continue;
        VerifiedThemeMeta v;
        v.file = text_encoding::DecodeUtf8WithReplacement(*file);
        if (!IsSafeThemeFileId(v.file)) continue;
        if (auto sz = ParseJsonU64Field(block, "size")) v.size = *sz;
        if (auto mt = ParseJsonI64Field(block, "mtime_ms")) v.mtimeMs = *mt;
        if (auto sha = ParseJsonStringField(block, "sha256")) v.sha256 = *sha;
        if (auto disp = ParseJsonStringField(block, "display")) {
            v.displayName = text_encoding::DecodeUtf8WithReplacement(*disp);
        }
        if (auto dispJp = ParseJsonStringField(block, "display_jp")) {
            v.displayNameJp = text_encoding::DecodeUtf8WithReplacement(*dispJp);
        }
        if (auto c = ParseJsonColorField(block, "accent")) v.accent = *c;
        if (auto c = ParseJsonColorField(block, "noteBg")) v.noteBg = *c;
        out.push_back(std::move(v));
    }
    return out;
}

bool ParseThemeBlock(const std::string& json, ThemeColors& out) {
    auto name = ParseJsonStringField(json, "name");
    if (!name) return false;
    out.name = text_encoding::DecodeUtf8WithReplacement(*name);
    if (auto nameJp = ParseJsonStringField(json, "name_jp")) {
        out.nameJp = text_encoding::DecodeUtf8WithReplacement(*nameJp);
    }
    if (out.nameJp.empty()) out.nameJp = out.name;
    if (auto c = ParseJsonColorField(json, "windowBg")) out.windowBg = *c;
    if (auto c = ParseJsonColorField(json, "windowText")) out.windowText = *c;
    if (auto c = ParseJsonColorField(json, "panelBg")) out.panelBg = *c;
    if (auto c = ParseJsonColorField(json, "panelText")) out.panelText = *c;
    if (auto c = ParseJsonColorField(json, "menuBg")) out.menuBg = *c;
    if (auto c = ParseJsonColorField(json, "menuText")) out.menuText = *c;
    if (auto c = ParseJsonColorField(json, "menuSelBg")) out.menuSelBg = *c;
    if (auto c = ParseJsonColorField(json, "menuSelText")) out.menuSelText = *c;
    if (auto c = ParseJsonColorField(json, "toolbarBg")) out.toolbarBg = *c;
    if (auto c = ParseJsonColorField(json, "toolbarText")) out.toolbarText = *c;
    if (auto c = ParseJsonColorField(json, "buttonBg")) out.buttonBg = *c;
    if (auto c = ParseJsonColorField(json, "buttonText")) out.buttonText = *c;
    if (auto c = ParseJsonColorField(json, "buttonBorder")) out.buttonBorder = *c;
    if (auto c = ParseJsonColorField(json, "buttonHot")) out.buttonHot = *c;
    if (auto c = ParseJsonColorField(json, "buttonPressed")) out.buttonPressed = *c;
    if (auto c = ParseJsonColorField(json, "splitterBg")) out.splitterBg = *c;
    if (auto c = ParseJsonColorField(json, "splitterLine")) out.splitterLine = *c;
    if (auto c = ParseJsonColorField(json, "pdfBg")) out.pdfBg = *c;
    if (auto c = ParseJsonColorField(json, "pdfPageBg")) out.pdfPageBg = *c;
    if (auto c = ParseJsonColorField(json, "noteBg")) out.noteBg = *c;
    if (auto c = ParseJsonColorField(json, "noteText")) out.noteText = *c;
    if (auto c = ParseJsonColorField(json, "selectionBg")) out.selectionBg = *c;
    if (auto c = ParseJsonColorField(json, "selectionText")) out.selectionText = *c;
    if (auto c = ParseJsonColorField(json, "accent")) out.accent = *c;
    return true;
}

std::string BuildThemeConfigJson(const std::wstring& currentFile,
                                 const std::vector<VerifiedThemeMeta>& verified) {
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"format\": \"pdf_note_theme_config_v2\",\n";
    oss << "  \"current_file\": \"" << json_string::Escape(Utf8(currentFile)) << "\",\n";
    oss << "  \"verified\": [\n";
    for (size_t i = 0; i < verified.size(); ++i) {
        const auto& v = verified[i];
        oss << "    {\n";
        oss << "      \"file\": \"" << json_string::Escape(Utf8(v.file)) << "\",\n";
        oss << "      \"size\": " << static_cast<unsigned long long>(v.size) << ",\n";
        oss << "      \"mtime_ms\": " << static_cast<long long>(v.mtimeMs) << ",\n";
        oss << "      \"sha256\": \"" << json_string::Escape(v.sha256) << "\",\n";
        oss << "      \"display\": \"" << json_string::Escape(Utf8(v.displayName)) << "\",\n";
        oss << "      \"display_jp\": \"" << json_string::Escape(Utf8(v.displayNameJp)) << "\",\n";
        oss << "      \"accent\": \"" << ColorToHex(v.accent) << "\",\n";
        oss << "      \"noteBg\": \"" << ColorToHex(v.noteBg) << "\"\n";
        oss << "    }" << (i + 1 < verified.size() ? "," : "") << "\n";
    }
    oss << "  ]\n";
    oss << "}\n";
    return oss.str();
}

bool TryParseThemeToneHex(const std::wstring& s, unsigned int* out) {
    if (out) *out = 0;
    if (s.size() != 6) return false;
    unsigned int v = 0;
    for (wchar_t ch : s) {
        v <<= 4;
        if (ch >= L'0' && ch <= L'9') v |= static_cast<unsigned int>(ch - L'0');
        else if (ch >= L'a' && ch <= L'f') v |= static_cast<unsigned int>(10 + (ch - L'a'));
        else if (ch >= L'A' && ch <= L'F') v |= static_cast<unsigned int>(10 + (ch - L'A'));
        else return false;
    }
    if (out) *out = v;
    return true;
}

bool TryParseThemeIdHexFromFileId(const std::wstring& fileId, std::wstring* outHex6) {
    if (outHex6) outHex6->clear();
    if (fileId.empty()) return false;
    // Accept: theme_XXXXXX.json or theme_XXXXXX_2.json (XXXXXX = 6 hex digits)
    const std::wstring prefix = L"theme_";
    const std::wstring suffix = L".json";
    if (fileId.size() < prefix.size() + 6 + suffix.size()) return false;
    if (fileId.rfind(prefix, 0) != 0) return false;
    if (fileId.size() < suffix.size() || fileId.substr(fileId.size() - suffix.size()) != suffix) return false;
    std::wstring mid = fileId.substr(prefix.size(), fileId.size() - prefix.size() - suffix.size());
    if (mid.size() < 6) return false;
    std::wstring hex = mid.substr(0, 6);
    unsigned int v = 0;
    if (!TryParseThemeToneHex(hex, &v)) return false;
    // If there's a suffix, require it to be _<digits>
    if (mid.size() > 6) {
        if (mid[6] != L'_') return false;
        if (mid.size() == 7) return false;
        for (size_t i = 7; i < mid.size(); ++i) {
            if (mid[i] < L'0' || mid[i] > L'9') return false;
        }
    }
    if (outHex6) {
        UppercaseHex(hex);
        *outHex6 = hex;
    }
    return true;
}

namespace {

bool TryParseThemeOrderKey(const std::wstring& themeIdOrFileId,
                                  unsigned int* outHex,
                                  int* outKind,
                                  int* outSuffix) {
    if (outHex) *outHex = 0;
    if (outKind) *outKind = 2;   // 0: embedded hex, 1: file theme_XXXXXX(_N).json, 2: other
    if (outSuffix) *outSuffix = 0;
    if (themeIdOrFileId.empty()) return false;

    // Embedded: "XXXXXX"
    if (themeIdOrFileId.size() == 6) {
        unsigned int v = 0;
        if (TryParseThemeToneHex(themeIdOrFileId, &v)) {
            if (outHex) *outHex = v;
            if (outKind) *outKind = 0;
            if (outSuffix) *outSuffix = 0;
            return true;
        }
    }

    // File: "theme_XXXXXX.json" or "theme_XXXXXX_2.json"
    std::wstring hex6;
    if (!TryParseThemeIdHexFromFileId(themeIdOrFileId, &hex6) || hex6.empty()) return false;
    unsigned int v = 0;
    if (!TryParseThemeToneHex(hex6, &v)) return false;

    int suffixNum = 0;
    {
        const std::wstring prefix = L"theme_";
        const std::wstring suffix = L".json";
        std::wstring mid = themeIdOrFileId.substr(prefix.size(),
                                                  themeIdOrFileId.size() - prefix.size() - suffix.size());
        if (mid.size() > 6 && mid[6] == L'_') {
            // Parse digits after '_' (validated by TryParseThemeIdHexFromFileId).
            long long acc = 0;
            for (size_t i = 7; i < mid.size(); ++i) {
                acc = acc * 10 + (mid[i] - L'0');
                if (acc > 1000000) break;
            }
            suffixNum = static_cast<int>(std::clamp<long long>(acc, 0, 1000000));
        }
    }

    if (outHex) *outHex = v;
    if (outKind) *outKind = 1;
    if (outSuffix) *outSuffix = suffixNum;
    return true;
}

} // namespace

void SortThemeCatalogByHex(std::vector<ThemeColors>& catalog) {
    std::stable_sort(catalog.begin(), catalog.end(), [](const ThemeColors& a, const ThemeColors& b) {
        const auto groupOf = [](const ThemeColors& t) -> int {
            if (t.name == L"default") return 0;  // always first (owner-draw off)
            if (t.name == L"FFFFFF") return 1;   // always second (highest hex)
            unsigned int h = 0;
            int kind = 2;
            int suffix = 0;
            if (TryParseThemeOrderKey(t.name, &h, &kind, &suffix)) return 2; // hex-sort group
            return 3; // other
        };
        int ga = groupOf(a);
        int gb = groupOf(b);
        if (ga != gb) return ga < gb;

        if (ga == 2) {
            unsigned int ah = 0, bh = 0;
            int ak = 2, bk = 2;
            int as = 0, bs = 0;
            (void)TryParseThemeOrderKey(a.name, &ah, &ak, &as);
            (void)TryParseThemeOrderKey(b.name, &bh, &bk, &bs);
            if (ah != bh) return ah > bh;       // descending hex
            if (ak != bk) return ak < bk;       // embedded before file
            if (as != bs) return as < bs;       // _2 after base
        }
        return a.name < b.name;
    });
}

bool TryParseThemeAccentFromFileName(const std::wstring& fileName, COLORREF* outAccent) {
    if (outAccent) *outAccent = RGB(0, 0, 0);
    std::wstring hex;
    if (!TryParseThemeIdHexFromFileId(fileName, &hex)) return false;
    unsigned int v = 0;
    if (!TryParseThemeToneHex(hex, &v)) return false;
    if (outAccent) *outAccent = RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    return true;
}

namespace {

std::wstring ToLowerAsciiW(std::wstring s) {
    for (auto& ch : s) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return s;
}

} // namespace

std::wstring ThemeToneIdHexForFile(const ThemeColors& theme) {
    // Built-ins: prefer stable IDs.
    if (TryParseThemeToneHex(theme.name, nullptr)) {
        std::wstring hex = theme.name;
        UppercaseHex(hex);
        return hex;
    }
    const std::wstring nameLower = ToLowerAsciiW(theme.name);
    if (nameLower == L"white" || theme.nameJp == L"ホワイト") return L"FFFFFF";
    if (nameLower == L"dark" || theme.nameJp == L"ダーク") return L"000000";

    // Custom: use accent color as the tone id.
    const std::string hex = ColorToHex(theme.accent).substr(1);
    return std::wstring(hex.begin(), hex.end());
}

std::wstring ThemeFileNameForToneHex(const std::wstring& tone) {
    if (!TryParseThemeToneHex(tone, nullptr)) return {};
    std::wstring hex = tone;
    UppercaseHex(hex);
    return L"theme_" + hex + L".json";
}

} // namespace theme
