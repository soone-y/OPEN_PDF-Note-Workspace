#pragma once

#include "core/annot_tool_definition.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class AnnotToolShortcutTargetKind { Category, Detail, ShapeGroup };
struct AnnotToolShortcutBinding {
    std::wstring key;
    AnnotToolShortcutTargetKind targetKind = AnnotToolShortcutTargetKind::Detail;
    AnnotToolFamily family = AnnotToolFamily::Select;
    // A ShapeGroup uses Line for linear tools and Shape for rotatable shapes.
    ToolMode mode = ToolMode::Select;
    unsigned int vk = 0;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
};

// Only Win32 virtual-key values are used, independent of any window or key state.
[[nodiscard]] bool ParseAnnotToolShortcutKey(std::string_view text, AnnotToolShortcutBinding& out);
[[nodiscard]] bool ParseAnnotToolShortcutKeyForUser(std::wstring_view text, AnnotToolShortcutBinding& out);
[[nodiscard]] bool IsFixedAnnotToolNavigationShortcut(const AnnotToolShortcutBinding& binding);
[[nodiscard]] bool IsReservedAnnotToolShortcut(const AnnotToolShortcutBinding& binding);
[[nodiscard]] std::vector<AnnotToolShortcutBinding> DefaultAnnotToolShortcuts();
[[nodiscard]] constexpr unsigned int AnnotToolShortcutChordId(const AnnotToolShortcutBinding& binding) {
    return binding.vk | (binding.ctrl ? 0x010000u : 0u) |
           (binding.alt ? 0x020000u : 0u) | (binding.shift ? 0x040000u : 0u);
}

// Reparse stored key text and validate the entire proposed list before saving.
// An engaged empty list is valid and disables all individual bindings.
[[nodiscard]] std::optional<std::vector<AnnotToolShortcutBinding>> NormalizeAnnotToolShortcutBindings(
    const std::vector<AnnotToolShortcutBinding>& bindings);
