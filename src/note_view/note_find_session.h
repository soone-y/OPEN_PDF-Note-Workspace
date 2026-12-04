#pragma once

#include <cstddef>
#include <optional>
#include <string>

namespace note_find {

struct Hit {
    std::size_t start = 0;
    std::size_t end = 0;
    bool fromSearchWindow = false;
};

class Session {
public:
    [[nodiscard]] const std::wstring& LastPattern() const { return lastPattern_; }
    [[nodiscard]] bool LastDirectionIsForward() const { return lastForward_; }
    [[nodiscard]] const std::optional<Hit>& CurrentHit() const { return hit_; }
    [[nodiscard]] std::optional<Hit> ClearHit();

    [[nodiscard]] std::optional<std::size_t> Find(const std::wstring& text,
                                                   const std::wstring& pattern,
                                                   std::size_t caret,
                                                   bool forward,
                                                   bool includeOrigin) const;
    void SetSearchWindowHit(std::size_t start, std::size_t end);
    void RecordFind(std::size_t start, std::wstring pattern, std::optional<bool> newDirection);

private:
    std::optional<Hit> hit_;
    std::wstring lastPattern_;
    bool lastForward_ = true;
};

} // namespace note_find
