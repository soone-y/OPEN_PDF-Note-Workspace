#include "note_view/note_render_line_store.h"

#include "note/note_render_index_request.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace note_view {
namespace {

size_t AdvanceRenderLineBreak(const std::wstring& text, size_t pos) {
    if (pos >= text.size()) return pos;
    if (text[pos] == L'\r' && pos + 1 < text.size() && text[pos + 1] == L'\n') return pos + 2;
    if (text[pos] == L'\r' || text[pos] == L'\n') return pos + 1;
    return pos;
}

std::vector<NoteRenderLineInfo> BuildNoteRenderLineInfos(const std::wstring& text,
                                                                const std::vector<std::wstring>& lines) {
    std::vector<NoteRenderLineInfo> infos;
    infos.reserve(lines.size());
    size_t pos = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const size_t start = pos;
        pos += lines[i].size();
        infos.push_back(NoteRenderLineInfo{start, pos});
        pos = AdvanceRenderLineBreak(text, pos);
    }
    return infos;
}

void BuildRenderLinesForRange(const std::wstring& text,
                                     size_t start,
                                     size_t end,
                                     std::vector<std::wstring>* outLines,
                                     std::vector<NoteRenderLineInfo>* outInfos) {
    if (outLines) outLines->clear();
    if (outInfos) outInfos->clear();
    start = std::min(start, text.size());
    end = std::min(end, text.size());
    size_t pos = start;
    bool endedWithBreak = false;
    for (;;) {
        size_t lineEnd = pos;
        while (lineEnd < end && text[lineEnd] != L'\r' && text[lineEnd] != L'\n') {
            ++lineEnd;
        }
        if (outLines) outLines->push_back(text.substr(pos, lineEnd - pos));
        if (outInfos) outInfos->push_back(NoteRenderLineInfo{pos, lineEnd});
        if (lineEnd >= end) {
            endedWithBreak = false;
            break;
        }
        endedWithBreak = true;
        pos = AdvanceRenderLineBreak(text, lineEnd);
        if (pos > end) pos = end;
        if (pos == end) break;
    }
    if (endedWithBreak) {
        if (outLines) outLines->push_back(L"");
        if (outInfos) outInfos->push_back(NoteRenderLineInfo{end, end});
    }
    if (outLines && outLines->empty()) outLines->push_back(L"");
    if (outInfos && outInfos->empty()) outInfos->push_back(NoteRenderLineInfo{start, start});
}

bool FindCurrentRenderLineRangeForEdit(const std::wstring& text,
                                              const note::TextEdit& edit,
                                              size_t* outStart,
                                              size_t* outEnd) {
    if (!outStart || !outEnd) return false;
    size_t anchor = std::min(edit.start.value + edit.inserted_text.size(), text.size());
    size_t start = std::min(edit.start.value, text.size());
    while (start > 0) {
        wchar_t prev = text[start - 1];
        if (prev == L'\r' || prev == L'\n') break;
        --start;
    }
    size_t end = anchor;
    if (end < start) end = start;
    while (end < text.size() && text[end] != L'\r' && text[end] != L'\n') {
        ++end;
    }
    *outStart = start;
    *outEnd = end;
    return true;
}

} // namespace

void RenderLineStore::Clear() noexcept {
    sequence_ = note::NoteLineSequence{};
    payloads_.clear();
}

bool RenderLineStore::Reset(const std::vector<std::wstring>& lines,
                            const std::vector<NoteRenderLineInfo>& infos,
                            size_t textLength) {
    std::vector<note::NoteLineSequenceLineSpec> specs;
    if (!BuildSpecs(lines, infos, textLength, &specs)) return false;

    note::NoteLineSequence nextSequence;
    if (nextSequence.Reset(specs) != note::NoteLineSequenceMutationResult::Applied) {
        return false;
    }
    std::unordered_map<uint64_t, RenderLinePayload> nextPayloads;
    nextPayloads.reserve(lines.size());
    for (size_t index = 0; index < lines.size(); ++index) {
        const auto location = nextSequence.LineAt(note::LineIndex{index});
        if (!location.has_value() || !location->line.id.valid()) return false;
        if (!nextPayloads.emplace(location->line.id.value,
                                  RenderLinePayload{lines[index], {}}).second) {
            return false;
        }
    }
    sequence_ = std::move(nextSequence);
    payloads_ = std::move(nextPayloads);
    return true;
}

bool RenderLineStore::ResetForText(const std::wstring& text, const std::vector<std::wstring>& lines) {
    const auto infos = BuildNoteRenderLineInfos(text, lines);
    return Reset(lines, infos, text.size());
}

bool RenderLineStore::TryApplyEdit(const std::wstring& text,
                                   const note::NoteRenderIndexApplyRequest& request,
                                   size_t* outFirstLine,
                                   size_t* outLastLine) {
    if (!outFirstLine || !outLastLine) return false;
    if (empty()) return false;
    if (note::ValidateNoteRenderIndexApplyRequest(request) !=
        note::NoteRenderIndexApplyRequestValidation::Valid ||
        request.after_text_length != text.size()) {
        return false;
    }

    const note::TextEdit& edit = request.edit;
    const size_t oldSize = request.before_text_length;
    const size_t oldStart = std::min(edit.start.value, oldSize);
    const size_t oldEnd = std::min(edit.start.value + edit.deleted_len, oldSize);
    const std::optional<size_t> oldFirst = FindLineByOffset(oldStart);
    const std::optional<size_t> oldLast = FindLineByOffset(oldEnd);
    if (!oldFirst.has_value() || !oldLast.has_value()) {
        return false;
    }
    size_t oldFirstLine = *oldFirst;
    size_t oldLastLine = *oldLast;
    if (oldLastLine < oldFirstLine) oldLastLine = oldFirstLine;

    size_t newRangeStart = 0;
    size_t newRangeEnd = 0;
    if (!FindCurrentRenderLineRangeForEdit(text, edit, &newRangeStart, &newRangeEnd)) {
        return false;
    }

    std::vector<std::wstring> replacementLines;
    std::vector<NoteRenderLineInfo> replacementInfos;
    BuildRenderLinesForRange(text, newRangeStart, newRangeEnd,
                             &replacementLines, &replacementInfos);
    if (replacementLines.size() != replacementInfos.size() || replacementLines.empty()) {
        return false;
    }

    const size_t eraseFirst = oldFirstLine;
    const size_t eraseLastExclusive = oldLastLine + 1;
    if (!Replace(eraseFirst, eraseLastExclusive,
                             replacementLines, replacementInfos, text)) {
        return false;
    }

    *outFirstLine = eraseFirst;
    *outLastLine = eraseFirst + replacementInfos.size() - 1;
    return true;
}

bool RenderLineStore::Replace(size_t first,
                              size_t lastExclusive,
                              const std::vector<std::wstring>& lines,
                              const std::vector<NoteRenderLineInfo>& infos,
                              const std::wstring& text) {
    std::vector<note::NoteLineSequenceLineSpec> specs;
    if (infos.empty()) return false;
    const size_t replacementNextStart = AdvanceRenderLineBreak(text, infos.back().end);
    if (!BuildSpecs(lines, infos, replacementNextStart, &specs)) return false;
    if (first > lastExclusive || lastExclusive > size()) return false;

    note::NoteLineSequenceReplaceResult result = sequence_.Replace(
        note::LineIndex{first}, note::LineIndex{lastExclusive}, specs);
    if (!result.applied() || result.inserted_line_ids.size() != lines.size() ||
        sequence_.text_length() != text.size()) {
        // The source text is canonical. A failed derived-store mutation
        // must never be used as a partially updated render snapshot.
        Clear();
        return false;
    }
    try {
        payloads_.reserve(payloads_.size() + result.inserted_line_ids.size());
        for (note::NoteLineId id : result.removed_line_ids) {
            payloads_.erase(id.value);
        }
        for (size_t index = 0; index < lines.size(); ++index) {
            if (!payloads_.emplace(result.inserted_line_ids[index].value,
                                   RenderLinePayload{lines[index], {}}).second) {
                Clear();
                return false;
            }
        }
    } catch (...) {
        Clear();
        return false;
    }
    return true;
}

const LineCache& RenderLineStore::operator[](size_t index) const noexcept {
    const RenderLinePayload* payload = PayloadAt(index);
    assert(payload != nullptr);
    return payload->cache;
}

LineCache& RenderLineStore::operator[](size_t index) noexcept {
    RenderLinePayload* payload = PayloadAt(index);
    assert(payload != nullptr);
    return payload->cache;
}

const std::wstring& RenderLineStore::RawLineAt(size_t index) const noexcept {
    const RenderLinePayload* payload = PayloadAt(index);
    assert(payload != nullptr);
    return payload->rawLine;
}

std::optional<NoteRenderLineInfo> RenderLineStore::LineInfoAt(size_t index) const noexcept {
    const auto location = sequence_.LineAt(note::LineIndex{index});
    if (!location.has_value()) return std::nullopt;
    return NoteRenderLineInfo{location->start.value, location->content_end.value};
}

std::optional<size_t> RenderLineStore::FindLineByOffset(size_t offset) const noexcept {
    const auto location = sequence_.FindByOffset(note::Utf16CodeUnitOffset{offset});
    if (!location.has_value()) return std::nullopt;
    return location->line_index.value;
}

uint64_t RenderLineStore::LineIdForOffset(size_t offset) const noexcept {
    const auto location = sequence_.FindByOffset(note::Utf16CodeUnitOffset{offset});
    return location.has_value() ? location->line.id.value : 0;
}

std::optional<std::vector<RenderLineStore::SnapshotEntry>> RenderLineStore::SnapshotEntries() {
    const std::vector<note::NoteLineSequenceLocation> locations =
        sequence_.SnapshotLocations();
    if (locations.size() != payloads_.size()) return std::nullopt;

    std::vector<SnapshotEntry> entries;
    entries.reserve(locations.size());
    for (const note::NoteLineSequenceLocation& location : locations) {
        const auto found = payloads_.find(location.line.id.value);
        if (found == payloads_.end()) return std::nullopt;
        entries.push_back(SnapshotEntry{
            location.line_index.value,
            NoteRenderLineInfo{location.start.value, location.content_end.value},
            &found->second.rawLine,
            &found->second.cache,
        });
    }
    return entries;
}

bool RenderLineStore::BuildSpecs(const std::vector<std::wstring>& lines,
                                 const std::vector<NoteRenderLineInfo>& infos,
                                 size_t finalNextStart,
                                 std::vector<note::NoteLineSequenceLineSpec>* out) {
    if (!out || lines.empty() || lines.size() != infos.size()) return false;
    out->clear();
    out->reserve(lines.size());
    for (size_t index = 0; index < lines.size(); ++index) {
        const NoteRenderLineInfo info = infos[index];
        if (info.end < info.start || info.end - info.start != lines[index].size() ||
            info.end > finalNextStart) {
            return false;
        }
        const size_t nextStart = (index + 1 < infos.size())
            ? infos[index + 1].start
            : finalNextStart;
        if (nextStart < info.end || nextStart > finalNextStart) return false;
        out->push_back(note::NoteLineSequenceLineSpec{
            lines[index].size(), nextStart - info.end});
    }
    return true;
}

const RenderLineStore::RenderLinePayload* RenderLineStore::PayloadAt(size_t index) const noexcept {
    const auto location = sequence_.LineAt(note::LineIndex{index});
    if (!location.has_value()) return nullptr;
    const auto found = payloads_.find(location->line.id.value);
    return found == payloads_.end() ? nullptr : &found->second;
}

RenderLineStore::RenderLinePayload* RenderLineStore::PayloadAt(size_t index) noexcept {
    const auto location = sequence_.LineAt(note::LineIndex{index});
    if (!location.has_value()) return nullptr;
    const auto found = payloads_.find(location->line.id.value);
    return found == payloads_.end() ? nullptr : &found->second;
}

} // namespace note_view
