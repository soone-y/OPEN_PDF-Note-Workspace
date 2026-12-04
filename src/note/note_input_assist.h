#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace note {

// Pure syntax generation. The UI owns selection, IME, history and insertion;
// this boundary never reads globals or changes the document.
struct InputAssistFormat {
    int heading_level = 0;
    bool bold = false;
    bool italic = false;
    bool strike = false;
    std::vector<std::wstring> attributes;

    [[nodiscard]] bool has_formatting() const noexcept {
        return heading_level > 0 || bold || italic || strike || !attributes.empty();
    }
};

struct InputAssistFormattingInput {
    int heading_level = 0;
    bool bold = false;
    bool italic = false;
    bool strike = false;
    bool underline = false;
    bool decorated_link = false;
    std::optional<uint32_t> background_rgb;
    std::optional<uint32_t> text_rgb;
    std::wstring text_color_key;
    std::wstring link_id;
    std::wstring indent;
    std::wstring margin;
    std::wstring font_size;
};

[[nodiscard]] InputAssistFormat BuildInputAssistFormat(InputAssistFormattingInput input);
[[nodiscard]] std::wstring BuildInputAssistSnippet(
    std::wstring_view body, const InputAssistFormat& format);

// Block snippets must remain separate from the surrounding paragraph.
[[nodiscard]] std::wstring FrameInputAssistBlock(
    std::wstring text, wchar_t before, wchar_t after);

} // namespace note
