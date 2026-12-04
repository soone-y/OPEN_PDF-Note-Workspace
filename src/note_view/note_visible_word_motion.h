#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace note_view {

struct NoteVisibleUnit {
    wchar_t ch = 0;
    std::size_t beforeRaw = 0;
    std::size_t afterRaw = 0;
    bool separator = false;
};

enum class VisibleWordMotion { Forward, Backward, End };

[[nodiscard]] bool IsVisibleWordSeparator(wchar_t ch);

[[nodiscard]] std::optional<std::size_t> ResolveVisibleWordMotion(
    const std::vector<NoteVisibleUnit>& units, std::size_t caretRaw,
    std::size_t finalRaw, VisibleWordMotion motion);

} // namespace note_view
