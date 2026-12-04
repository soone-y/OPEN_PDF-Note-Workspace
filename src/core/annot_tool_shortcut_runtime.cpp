#include "core/annot_tool_shortcut_runtime.h"

#include <utility>

namespace annot_tool_shortcut_runtime {
namespace {

std::vector<AnnotToolShortcutBinding>& Storage() {
    static std::vector<AnnotToolShortcutBinding> bindings;
    return bindings;
}

} // namespace

const std::vector<AnnotToolShortcutBinding>& Current() {
    return Storage();
}

void Publish(std::vector<AnnotToolShortcutBinding> bindings) noexcept {
    // Move assignment keeps the list object, so references from Current() stay valid.
    Storage() = std::move(bindings);
}

const AnnotToolShortcutBinding* Find(const std::vector<AnnotToolShortcutBinding>& bindings,
                                     unsigned int vk, bool ctrl, bool alt, bool shift) {
    for (const auto& binding : bindings) {
        if (binding.vk != vk) continue;
        if (binding.ctrl != ctrl || binding.alt != alt || binding.shift != shift) continue;
        return &binding;
    }
    return nullptr;
}

} // namespace annot_tool_shortcut_runtime
