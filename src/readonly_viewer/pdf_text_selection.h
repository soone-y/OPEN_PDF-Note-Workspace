#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace readonly_viewer {
struct PdfTextBounds { double left = 0, top = 0, right = 0, bottom = 0; };
struct PdfTextGlyph {
    std::uint32_t unicode = 0;
    PdfTextBounds bounds;
    bool drawable = true;
};

// Pure, UI-thread-owned selection values: no PDFium/Win32 handles or I/O.
// Vector indices identify glyphs, never UTF-8 bytes or UTF-16 code units.
class PdfTextSelection {
public:
    static constexpr std::size_t kMaxGlyphs = 200000;
    [[nodiscard]] bool SetPage(const std::vector<PdfTextGlyph>& pageGlyphs);
    [[nodiscard]] bool HitTest(double x, double y) const noexcept;
    [[nodiscard]] bool Begin(double x, double y) noexcept;
    void Extend(double x, double y) noexcept;
    void Finish() noexcept { active_ = false; }
    void ClearText() noexcept { active_ = false; anchor_ = focus_ = 0; }
    [[nodiscard]] bool Active() const noexcept { return active_; }
    [[nodiscard]] bool HasText() const noexcept { return anchor_ != focus_; }
    [[nodiscard]] std::wstring SelectedText() const;
    [[nodiscard]] std::pair<std::size_t, std::size_t> SelectedRange() const noexcept;
    [[nodiscard]] const std::vector<PdfTextGlyph>& Glyphs() const noexcept { return glyphs_; }
private:
    [[nodiscard]] std::size_t NearestBoundary(double x, double y, bool require_hit) const noexcept;
    PdfTextBounds bounds_;
    std::vector<PdfTextGlyph> glyphs_;
    std::size_t anchor_ = 0, focus_ = 0;
    bool active_ = false;
};
}
