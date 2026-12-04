#pragma once

#include "core/annot_tool_shortcuts.h"

#include <filesystem>
#include <optional>
#include <vector>

namespace annot_tool_shortcut_store {

[[nodiscard]] std::vector<AnnotToolShortcutBinding> LoadOrDefault(const std::filesystem::path& root);

// Returns the normalized bindings only after the write succeeds.
[[nodiscard]] std::optional<std::vector<AnnotToolShortcutBinding>> Save(
    const std::filesystem::path& root, const std::vector<AnnotToolShortcutBinding>& bindings);

} // namespace annot_tool_shortcut_store
