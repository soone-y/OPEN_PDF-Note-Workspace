#include "workspace/annot_tool_shortcut_store.h"

#include "core/app_core.h"
#include "core/config_json_values.h"
#include "core/json_fields.h"
#include "core/json_string.h"
#include "core/utf8_file_read.h"
#include "core/workspace_layout.h"
#include "workspace/managed_config_write.h"

#include <set>
#include <sstream>
#include <utility>

namespace annot_tool_shortcut_store {
namespace {

using json_fields::FindJsonFieldValueRange;
using json_fields::ParseJsonArrayElements;
using json_fields::ParseJsonStringField;

static constexpr std::uint64_t kMaxUserToolShortcutBytes = 64ull * 1024ull; // DoS guard

std::filesystem::path UserToolShortcutsFilePath(const std::filesystem::path& root) {
    if (root.empty()) return {};
    return workspace_layout::Settings(root) / L"tool_shortcuts.json";
}

std::string BuildUserToolShortcutsJson(const std::vector<AnnotToolShortcutBinding>& bindings, int version = 2) {
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"version\": " << version << ",\n";
    oss << "  \"shortcuts\": [\n";
    bool first = true;
    for (const auto& binding : bindings) {
        const bool isCategory = binding.targetKind == AnnotToolShortcutTargetKind::Category;
        const char* field = isCategory ? "category" :
            binding.targetKind == AnnotToolShortcutTargetKind::ShapeGroup ? "shape_group" : "tool";
        const char* target = isCategory
            ? AnnotToolFamilyKey(binding.family)
            : AnnotToolModeKey(binding.mode);
        if (!target || !*target || binding.key.empty()) continue;
        if (!first) oss << ",\n";
        first = false;
        oss << "    { \"key\": \"" << json_string::Escape(WideToUTF8(binding.key)) << "\", \""
            << field << "\": \"" << target << "\" }";
    }
    oss << "\n";
    oss << "  ]\n";
    oss << "}\n";
    return oss.str();
}

void SaveDefaultUserToolShortcutsIfMissing(const std::filesystem::path& root,
                                           const std::filesystem::path& path,
                                           const std::vector<AnnotToolShortcutBinding>& defaults) {
    if (path.empty()) return;
    std::error_code ec;
    if (std::filesystem::exists(path, ec) || ec) return;
    std::wstring err;
    workspace_config::AtomicWriteUtf8WithWorkspaceDirs(path, BuildUserToolShortcutsJson(defaults), root, &err);
}

bool LoadUserToolShortcuts(const std::filesystem::path& path,
                           const std::vector<AnnotToolShortcutBinding>& defaults,
                           std::vector<AnnotToolShortcutBinding>& out) {
    out.clear();
    if (path.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) return false;

    std::string json;
    std::wstring readErr;
    if (!utf8_file::ReadLimited(path, kMaxUserToolShortcutBytes, &json, &readErr) || json.empty()) {
        return false;
    }

    if (config_json_values::ParseJsonIntField(json, "version") == 1) {
        // Only update the exact former generated defaults, and leave the file intact.
        auto previousDefaults = defaults;
        for (auto& binding : previousDefaults) {
            if (binding.targetKind == AnnotToolShortcutTargetKind::ShapeGroup) {
                binding.targetKind = AnnotToolShortcutTargetKind::Detail;
            }
        }
        if (json == BuildUserToolShortcutsJson(previousDefaults, 1)) {
            out = defaults;
            return true;
        }
    }

    size_t arrayStart = 0, arrayEnd = 0;
    if (!json_fields::IsSyntacticallyValidJsonLite(json) ||
        !FindJsonFieldValueRange(json, "shortcuts", &arrayStart, &arrayEnd) || json[arrayStart] != '[') return false;
    const auto entries = ParseJsonArrayElements(json, "shortcuts");
    std::set<UINT> chordSeen;
    for (const auto& body : entries) {
        const auto key = ParseJsonStringField(body, "key");
        const auto tool = ParseJsonStringField(body, "tool");
        const auto category = ParseJsonStringField(body, "category");
        const auto shapeGroup = ParseJsonStringField(body, "shape_group");
        // A binding must name exactly one target.
        const int targetCount = tool.has_value() + category.has_value() + shapeGroup.has_value();
        if (!key || targetCount != 1) continue;
        AnnotToolShortcutBinding binding;
        if (!ParseAnnotToolShortcutKey(*key, binding)) continue;
        if (IsFixedAnnotToolNavigationShortcut(binding)) continue;
        if (tool) {
            ToolMode mode{};
            if (!AnnotToolModeFromKey(*tool, mode)) continue;
            binding.targetKind = AnnotToolShortcutTargetKind::Detail;
            binding.mode = mode;
            binding.family = AnnotToolFamilyForMode(mode);
        } else if (category) {
            AnnotToolFamily family{};
            if (!AnnotToolFamilyFromKey(*category, family)) continue;
            binding.targetKind = AnnotToolShortcutTargetKind::Category;
            binding.family = family;
            binding.mode = ToolMode::Select;
        } else {
            ToolMode mode{};
            if (!AnnotToolModeFromKey(*shapeGroup, mode) ||
                (mode != ToolMode::Line && mode != ToolMode::Shape)) continue;
            binding.targetKind = AnnotToolShortcutTargetKind::ShapeGroup;
            binding.family = AnnotToolFamily::Shape;
            binding.mode = mode;
        }
        if (!chordSeen.insert(AnnotToolShortcutChordId(binding)).second) continue;
        out.push_back(std::move(binding));
    }
    // An explicitly empty list disables individual bindings; do not resurrect defaults.
    return entries.empty() || !out.empty();
}

} // namespace

std::vector<AnnotToolShortcutBinding> LoadOrDefault(const std::filesystem::path& root) {
    const auto path = UserToolShortcutsFilePath(root);
    std::vector<AnnotToolShortcutBinding> defaults = DefaultAnnotToolShortcuts();
    SaveDefaultUserToolShortcutsIfMissing(root, path, defaults);
    std::vector<AnnotToolShortcutBinding> loaded;
    if (LoadUserToolShortcuts(path, defaults, loaded)) return loaded;
    return defaults;
}

std::optional<std::vector<AnnotToolShortcutBinding>> Save(
    const std::filesystem::path& root, const std::vector<AnnotToolShortcutBinding>& bindings) {
    auto normalized = NormalizeAnnotToolShortcutBindings(bindings);
    if (!normalized) return std::nullopt;
    const auto path = UserToolShortcutsFilePath(root);
    if (path.empty()) return std::nullopt;
    const std::string json = BuildUserToolShortcutsJson(*normalized);
    if (json.size() > kMaxUserToolShortcutBytes) return std::nullopt;
    std::wstring err;
    if (!workspace_config::AtomicWriteUtf8WithWorkspaceDirs(path, json, root, &err)) return std::nullopt;
    return normalized;
}

} // namespace annot_tool_shortcut_store
