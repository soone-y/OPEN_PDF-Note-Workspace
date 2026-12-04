#include "core/annot_tool_shortcuts.h"

#include <windows.h>

#include <cctype>
#include <set>
#include <utility>

namespace {

[[nodiscard]] bool ParseShortcutKeyToken(const std::string& token, UINT& outVk) {
    outVk = 0;
    if (token.size() == 1) {
        unsigned char c = static_cast<unsigned char>(token[0]);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            outVk = static_cast<UINT>(c);
            return true;
        }
    }
    if (token.size() >= 2 && token[0] == 'F') {
        bool digits = true;
        for (size_t i = 1; i < token.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(token[i]))) {
                digits = false;
                break;
            }
        }
        if (digits) {
            int n = 0;
            for (size_t i = 1; i < token.size(); ++i) {
                n = n * 10 + (token[i] - '0');
                if (n > 24) return false;
            }
            if (n >= 1 && n <= 24) {
                outVk = static_cast<UINT>(VK_F1 + (n - 1));
                return true;
            }
        }
    }
    if (token == "SPACE") { outVk = VK_SPACE; return true; }
    if (token == "MINUS" || token == "-") { outVk = VK_OEM_MINUS; return true; }
    if (token == "EQUAL" || token == "=") { outVk = VK_OEM_PLUS; return true; }
    if (token == "COMMA" || token == ",") { outVk = VK_OEM_COMMA; return true; }
    if (token == "PERIOD" || token == ".") { outVk = VK_OEM_PERIOD; return true; }
    if (token == "SLASH" || token == "/") { outVk = VK_OEM_2; return true; }
    if (token == "BACKSLASH" || token == "\\") { outVk = VK_OEM_5; return true; }
    if (token == "SEMICOLON" || token == ";") { outVk = VK_OEM_1; return true; }
    if (token == "QUOTE" || token == "'") { outVk = VK_OEM_7; return true; }
    if (token == "BACKQUOTE" || token == "`") { outVk = VK_OEM_3; return true; }
    if (token == "LBRACKET" || token == "BRACKETLEFT" || token == "[") { outVk = VK_OEM_4; return true; }
    if (token == "RBRACKET" || token == "BRACKETRIGHT" || token == "]") { outVk = VK_OEM_6; return true; }
    if (token == "UP" || token == "ARROWUP") { outVk = VK_UP; return true; }
    if (token == "DOWN" || token == "ARROWDOWN") { outVk = VK_DOWN; return true; }
    if (token == "LEFT" || token == "ARROWLEFT") { outVk = VK_LEFT; return true; }
    if (token == "RIGHT" || token == "ARROWRIGHT") { outVk = VK_RIGHT; return true; }
    if ((token.size() == 7 && token.rfind("NUMPAD", 0) == 0) ||
        (token.size() == 6 && token.rfind("NPAD", 0) == 0)) {
        const char digit = token.back();
        if (digit >= '0' && digit <= '9') {
            outVk = static_cast<UINT>(VK_NUMPAD0 + (digit - '0'));
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool ShortcutKeyAllowsNoModifier(UINT vk) {
    return vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9;
}

template<typename Char>
[[nodiscard]] bool ParseShortcutKey(std::basic_string_view<Char> raw, AnnotToolShortcutBinding& out) {
    out = {};
    std::string compact;
    compact.reserve(raw.size());
    // Reject non-ASCII before matching legacy aliases by token length.
    for (Char ch : raw) {
        const auto code = static_cast<unsigned int>(ch);
        if (code > 0x7f) return false;
        if (code == ' ' || (code >= '\t' && code <= '\r')) continue;
        compact.push_back(static_cast<char>(std::toupper(static_cast<int>(code))));
    }
    if (compact.empty()) return false;

    std::string keyToken;
    size_t start = 0;
    while (start <= compact.size()) {
        size_t end = compact.find('+', start);
        std::string token = compact.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (token.empty()) return false;
        if (token == "CTRL" || token == "CONTROL") {
            out.ctrl = true;
        } else if (token == "ALT" || token == "MENU") {
            out.alt = true;
        } else if (token == "SHIFT") {
            out.shift = true;
        } else {
            if (!keyToken.empty()) return false;
            keyToken = token;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (keyToken.empty()) return false;
    if (!ParseShortcutKeyToken(keyToken, out.vk) || out.vk == 0) return false;
    if (!out.ctrl && !out.alt && !ShortcutKeyAllowsNoModifier(out.vk)) return false;
    out.key.assign(raw.begin(), raw.end());
    return true;
}

}  // namespace

bool ParseAnnotToolShortcutKey(std::string_view text, AnnotToolShortcutBinding& out) {
    return ParseShortcutKey(text, out);
}

bool ParseAnnotToolShortcutKeyForUser(std::wstring_view text, AnnotToolShortcutBinding& out) {
    return ParseShortcutKey(text, out);
}

bool IsFixedAnnotToolNavigationShortcut(const AnnotToolShortcutBinding& binding) {
    if (!binding.ctrl || !binding.alt || binding.shift) return false;
    return binding.vk == VK_LEFT || binding.vk == VK_RIGHT ||
           binding.vk == VK_UP || binding.vk == VK_DOWN;
}

bool IsReservedAnnotToolShortcut(const AnnotToolShortcutBinding& binding) {
    if (IsFixedAnnotToolNavigationShortcut(binding)) return true;
    if (binding.ctrl && !binding.alt) {
        switch (binding.vk) {
        case 'S': case 'F': case 'Z': case 'Y': case 'R':
        case 'H': case 'J': case 'K': case 'L':
        case 'A': case 'C': case 'X': case 'V':
        case VK_UP: case VK_DOWN: case VK_OEM_PLUS: case VK_OEM_MINUS:
            return true;
        }
    }
    return binding.alt && !binding.ctrl &&
           (binding.vk == VK_F4 || binding.vk == 'S');
}

std::vector<AnnotToolShortcutBinding> DefaultAnnotToolShortcuts() {
    struct DefaultBinding {
        const char* key;
        AnnotToolShortcutTargetKind kind;
        AnnotToolFamily family;
        ToolMode mode;
    };
    static const DefaultBinding defaults[] = {
        { "Ctrl+1", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Select, ToolMode::Select },
        { "Ctrl+2", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Pan, ToolMode::Pan },
        { "Ctrl+3", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Magnifier, ToolMode::Magnifier },
        { "Ctrl+4", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Text, ToolMode::TextBox },
        { "Ctrl+5", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerText },
        { "Ctrl+6", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerFree },
        { "Ctrl+7", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Pen, ToolMode::Freehand },
        { "Ctrl+8", AnnotToolShortcutTargetKind::ShapeGroup, AnnotToolFamily::Shape, ToolMode::Line },
        { "Ctrl+9", AnnotToolShortcutTargetKind::ShapeGroup, AnnotToolFamily::Shape, ToolMode::Shape },
        { "Ctrl+0", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Eraser, ToolMode::Eraser },
        { "Ctrl+Alt+1", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Select, ToolMode::Select },
        { "Ctrl+Alt+2", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Pan, ToolMode::Pan },
        { "Ctrl+Alt+3", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Magnifier, ToolMode::Magnifier },
        { "Ctrl+Alt+4", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Text, ToolMode::TextBox },
        { "Ctrl+Alt+5", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Marker, ToolMode::MarkerText },
        { "Ctrl+Alt+6", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Pen, ToolMode::Freehand },
        { "Ctrl+Alt+7", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Shape, ToolMode::Shape },
        { "Ctrl+Alt+8", AnnotToolShortcutTargetKind::Category, AnnotToolFamily::Eraser, ToolMode::Eraser },
        { "Ctrl+Alt+9", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerText },
        { "Ctrl+Alt+0", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Pen, ToolMode::Freehand },
        { "Numpad1", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Select, ToolMode::Select },
        { "Numpad2", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Pan, ToolMode::Pan },
        { "Numpad3", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Magnifier, ToolMode::Magnifier },
        { "Numpad4", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Text, ToolMode::TextBox },
        { "Numpad5", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerText },
        { "Numpad6", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerFree },
        { "Numpad7", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Pen, ToolMode::Freehand },
        { "Numpad8", AnnotToolShortcutTargetKind::ShapeGroup, AnnotToolFamily::Shape, ToolMode::Line },
        { "Numpad9", AnnotToolShortcutTargetKind::ShapeGroup, AnnotToolFamily::Shape, ToolMode::Shape },
        { "Numpad0", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Eraser, ToolMode::Eraser },
        { "Ctrl+Alt+U", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerTextUnderline },
        { "Ctrl+Alt+C", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Marker, ToolMode::MarkerTextColor },
        { "Ctrl+Alt+A", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Shape, ToolMode::Arrow },
        { "Ctrl+Alt+W", AnnotToolShortcutTargetKind::Detail, AnnotToolFamily::Shape, ToolMode::Wave },
    };

    std::vector<AnnotToolShortcutBinding> out;
    for (const auto& d : defaults) {
        AnnotToolShortcutBinding binding;
        if (!ParseAnnotToolShortcutKey(d.key, binding)) continue;
        binding.targetKind = d.kind;
        binding.family = d.family;
        binding.mode = d.mode;
        out.push_back(std::move(binding));
    }
    return out;
}

std::optional<std::vector<AnnotToolShortcutBinding>> NormalizeAnnotToolShortcutBindings(
    const std::vector<AnnotToolShortcutBinding>& bindings) {
    std::set<UINT> seen;
    std::vector<AnnotToolShortcutBinding> normalized;
    normalized.reserve(bindings.size());
    for (const auto& source : bindings) {
        AnnotToolShortcutBinding binding = source;
        AnnotToolShortcutBinding parsed;
        if (!ParseAnnotToolShortcutKeyForUser(binding.key, parsed)) return std::nullopt;
        binding.vk = parsed.vk;
        binding.ctrl = parsed.ctrl;
        binding.alt = parsed.alt;
        binding.shift = parsed.shift;
        if (IsReservedAnnotToolShortcut(binding)) return std::nullopt;
        if (binding.targetKind == AnnotToolShortcutTargetKind::Category) {
            const char* key = AnnotToolFamilyKey(binding.family);
            if (!key || !*key) return std::nullopt;
        } else if (binding.targetKind == AnnotToolShortcutTargetKind::Detail) {
            const char* key = AnnotToolModeKey(binding.mode);
            if (!key || !*key || static_cast<int>(binding.mode) < 0 ||
                static_cast<int>(binding.mode) >= kToolModeCount) return std::nullopt;
            binding.family = AnnotToolFamilyForMode(binding.mode);
        } else if (binding.targetKind == AnnotToolShortcutTargetKind::ShapeGroup) {
            if (binding.mode != ToolMode::Line && binding.mode != ToolMode::Shape) return std::nullopt;
            binding.family = AnnotToolFamily::Shape;
        } else return std::nullopt;
        if (!seen.insert(AnnotToolShortcutChordId(binding)).second) return std::nullopt;
        normalized.push_back(std::move(binding));
    }
    return normalized;
}
