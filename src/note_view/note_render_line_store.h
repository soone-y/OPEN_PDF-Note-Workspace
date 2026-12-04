#pragma once

#include "note/note_line_sequence.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace note { struct NoteRenderIndexApplyRequest; }

namespace note_view {

enum class ColorMode { None, Explicit, HiContrast };
enum class HorizontalAnchor { None, Left, Center, Right };

struct ColorSpec {
    ColorMode mode = ColorMode::None;
    COLORREF color = RGB(0, 0, 0);
};

struct StyleState {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    ColorSpec text;
    ColorSpec back;
    int indent = 0;
    HorizontalAnchor anchor = HorizontalAnchor::None;
    int anchorOffsetChars = 0;
    int headingLevel = 0;
    std::wstring linkId; // when non-empty, this run is clickable and resolves to a PDF LinkMarker by id
    bool linkAccent = false;
    bool linkUnderline = false;
    bool hasFontSize = false;
    int fontSizePx = 0;
    bool hasFontFace = false;
    std::wstring fontFace;
    bool hasLineHeight = false;
    int lineHeightPermille = 0;
};

struct SegmentMeasureCache {
    bool valid = false;
    int baseFontHeight = 0;
    bool renderActive = false;
    int spaceWidth = 0;
    int baseAveCharWidth = 0;
    int baseMaxCharWidth = 0;
    int baseOverhang = 0;
    std::wstring baseFace;
    std::wstring jpFace;
    int width = 0;
    bool measureAsMath = false;
    bool prefixValid = false;
    std::vector<int> prefixWidths;
};

struct Segment {
    std::wstring text;
    std::wstring mathText;
    StyleState style;
    size_t rawStart = 0;
    size_t rawLen = 0;
    bool isMath = false;
    bool isMarkupMath = false;
    bool mathDisplay = false;
    bool isMarkdownLink = false;
    bool isInlineCode = false;
    int tableColumn = -1;
    note::TableCellAlign tableCellAlign = note::TableCellAlign::Default;
    mutable SegmentMeasureCache measureCache;
};

enum class TableRenderLineRole {
    None,
    Header,
    Body,
    Divider,
};

struct TableRenderLineInfo {
    TableRenderLineRole role = TableRenderLineRole::None;
    // The table owner is the first source line of the table.  Its stable ID
    // survives unrelated insertions above the table, unlike a raw offset.
    uint64_t ownerLineId = 0;
    size_t columnCount = 0;

    [[nodiscard]] bool active() const noexcept {
        return role != TableRenderLineRole::None && ownerLineId != 0 && columnCount > 0;
    }
};

struct LineCache {
    std::wstring rawLine;
    std::vector<Segment> segments;
    int headingLevel = 0;
    int headingPrefixLevel = 0;
    bool hasFontSize = false;
    int fontSizePx = 0;
    bool hasLineHeight = false;
    int lineHeightPermille = 1000;
    bool isCodeBlockLine = false;
    bool isHorizontalRuleLine = false;
    TableRenderLineInfo table;
    bool isCodeFenceLine = false;
    bool isCodeFenceOpening = false;
    bool isCodeFenceClosing = false;
    wchar_t codeFenceMarker = 0;
    std::wstring codeFenceLanguage;
    bool isCustomContainerLine = false;
    bool isCustomContainerFenceLine = false;
    bool isCustomContainerOpening = false;
    bool isCustomContainerClosing = false;
    int customContainerFenceCount = 0;
    std::wstring customContainerKind;
};

struct NoteRenderLineInfo {
    size_t start = 0;
    size_t end = 0;
};

// The line sequence is the authoritative ordering and source-coordinate
// index for one published render snapshot. Payloads are keyed by stable line
// IDs, so a splice only creates/removes rows in its local range; rows after
// it retain their cache object and derive their shifted coordinates lazily
// from the sequence aggregate.
class RenderLineStore {
public:
    struct SnapshotEntry {
        size_t index = 0;
        NoteRenderLineInfo info{};
        const std::wstring* raw_line = nullptr;
        LineCache* cache = nullptr;
    };

    [[nodiscard]] size_t size() const noexcept { return sequence_.line_count(); }
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    [[nodiscard]] size_t text_length() const noexcept { return sequence_.text_length(); }

    void Clear() noexcept;

    [[nodiscard]] bool ResetForText(const std::wstring& text, const std::vector<std::wstring>& lines);
    [[nodiscard]] bool TryApplyEdit(const std::wstring& text,
                                    const note::NoteRenderIndexApplyRequest& request,
                                    size_t* outFirstLine, size_t* outLastLine);

    [[nodiscard]] const LineCache& operator[](size_t index) const noexcept;

    [[nodiscard]] LineCache& operator[](size_t index) noexcept;

    [[nodiscard]] const std::wstring& RawLineAt(size_t index) const noexcept;

    [[nodiscard]] std::optional<NoteRenderLineInfo> LineInfoAt(size_t index) const noexcept;

    [[nodiscard]] std::optional<size_t> FindLineByOffset(size_t offset) const noexcept;

    [[nodiscard]] uint64_t LineIdForOffset(size_t offset) const noexcept;

    // A full pass must not turn O(n) parsing/layout into O(n log n) by
    // resolving every row index through the treap.  The returned pointer view
    // stays valid until this UI-thread-owned store is mutated.
    [[nodiscard]] std::optional<std::vector<SnapshotEntry>> SnapshotEntries();

private:
    struct RenderLinePayload {
        std::wstring rawLine;
        LineCache cache;
    };

    [[nodiscard]] bool Reset(const std::vector<std::wstring>& lines,
                             const std::vector<NoteRenderLineInfo>& infos,
                             size_t textLength);

    [[nodiscard]] bool Replace(size_t first,
                               size_t lastExclusive,
                               const std::vector<std::wstring>& lines,
                               const std::vector<NoteRenderLineInfo>& infos,
                               const std::wstring& text);

    [[nodiscard]] static bool BuildSpecs(const std::vector<std::wstring>& lines,
                                         const std::vector<NoteRenderLineInfo>& infos,
                                         size_t finalNextStart,
                                         std::vector<note::NoteLineSequenceLineSpec>* out);

    [[nodiscard]] const RenderLinePayload* PayloadAt(size_t index) const noexcept;

    [[nodiscard]] RenderLinePayload* PayloadAt(size_t index) noexcept;

    note::NoteLineSequence sequence_;
    std::unordered_map<uint64_t, RenderLinePayload> payloads_;
};

} // namespace note_view
