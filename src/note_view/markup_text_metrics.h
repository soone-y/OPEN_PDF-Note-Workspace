#pragma once

#include <windows.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace note_view {

inline constexpr size_t kNoteTabDisplaySpaces = 4;

class MarkupFontProvider {
public:
    MarkupFontProvider() = default;
    MarkupFontProvider(const MarkupFontProvider&) = delete;
    MarkupFontProvider& operator=(const MarkupFontProvider&) = delete;
    ~MarkupFontProvider();

    void Initialize(HDC hdc, HFONT preferred);
    HFONT Acquire(HDC hdc,
                  bool bold,
                  bool italic,
                  int extraPx,
                  TEXTMETRICW* out,
                  bool japanese = false,
                  const std::wstring* fontFaceOverride = nullptr);

    std::wstring BaseFace() const;
    std::wstring JapaneseFace() const;

    HFONT baseFont = nullptr;
    TEXTMETRICW baseMetrics{};
    int baseAscent = 0;
    int spaceWidth = 0;

private:
    struct FontKey {
        bool bold = false;
        bool italic = false;
        bool japanese = false;
        int extraPx = 0;
        std::wstring fontFace;
    };

    struct FontEntry {
        FontKey key{};
        HFONT font = nullptr;
        TEXTMETRICW metrics{};
    };

    LOGFONTW baseLf{};
    LOGFONTW jpLf{};
    bool hasBaseLf = false;
    bool hasJpLf = false;
    std::vector<FontEntry> cache;
};

bool IsJapaneseRenderChar(wchar_t ch);
std::wstring ExpandNoteTabsForDisplay(std::wstring_view text);

int MeasureStyledSegmentTextWidth(HDC hdc,
                                  MarkupFontProvider& fonts,
                                  const std::wstring& text,
                                  bool bold,
                                  bool italic,
                                  int extraPx,
                                  const std::wstring* fontFaceOverride = nullptr,
                                  std::vector<int>* prefix = nullptr);
int FirstGlyphLeftBearingAlignmentPx(HDC hdc,
                                     MarkupFontProvider& fonts,
                                     const std::wstring& text,
                                     bool bold,
                                     bool italic,
                                     int extraPx,
                                     const std::wstring* fontFaceOverride = nullptr);

} // namespace note_view
