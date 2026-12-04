#include "note/note_cmdline.h"

#include <algorithm>
#include <cwctype>

namespace note_cmdline {

std::wstring ClampBuffer(std::wstring text) {
    if (text.size() > kMaxBufferLength) text.resize(kMaxBufferLength);
    return text;
}

void History::Record(const std::wstring& entry) {
    if (entry.empty()) return;
    if (!entries_.empty() && entries_.front() == entry) return;
    entries_.push_front(entry);
    if (entries_.size() > kMaxHistoryEntries) entries_.pop_back();
}

std::optional<History::Step> History::Older() {
    if (entries_.empty()) return std::nullopt;
    if (index_ + 1 >= static_cast<int>(entries_.size())) return std::nullopt;
    ++index_;
    return Step{entries_[static_cast<size_t>(index_)], true};
}

std::optional<History::Step> History::Newer() {
    if (entries_.empty()) return std::nullopt;
    if (index_ < 0) return std::nullopt;
    --index_;
    if (index_ == -1) return Step{std::wstring{}, false};
    return Step{entries_[static_cast<size_t>(index_)], true};
}

ExCommand ParseExCommand(const std::wstring& cmd) {
    ExCommand out;
    if (cmd == L"w") { out.kind = ExCommandKind::Write; return out; }
    if (cmd == L"wq") { out.kind = ExCommandKind::WriteQuit; return out; }
    if (cmd == L"q") { out.kind = ExCommandKind::Quit; return out; }
    if (cmd == L"q!") { out.kind = ExCommandKind::QuitForce; return out; }
    if (!cmd.empty() && std::all_of(cmd.begin(), cmd.end(), ::iswdigit)) {
        out.kind = ExCommandKind::LineNumber;
        out.line_digits = cmd;
        return out;
    }
    if (cmd.size() >= 4 && (cmd.substr(0, 3) == L"%s/" || cmd.substr(0, 2) == L"s/")) {
        out.kind = ExCommandKind::Substitute;
        const bool isGlobal = (cmd.substr(0, 3) == L"%s/");
        const size_t startIdx = isGlobal ? 3 : 2;
        const wchar_t delim = cmd[startIdx - 1];
        const size_t first = cmd.find(delim, startIdx);
        if (first == std::wstring::npos) return out;
        const size_t second = cmd.find(delim, first + 1);
        out.well_formed = true;
        out.search = cmd.substr(startIdx, first - startIdx);
        out.replace = (second != std::wstring::npos) ? cmd.substr(first + 1, second - first - 1)
                                                     : cmd.substr(first + 1);
        out.replace_all = (second != std::wstring::npos && second + 1 < cmd.size() && cmd[second + 1] == L'g');
        return out;
    }
    return out;
}

bool ApplySubstitution(std::wstring* text, const std::wstring& search,
                       const std::wstring& replace, bool replaceAll) {
    if (!text || search.empty()) return false;
    bool changed = false;
    size_t pos = 0;
    while ((pos = text->find(search, pos)) != std::wstring::npos) {
        text->replace(pos, search.length(), replace);
        pos += replace.length();
        changed = true;
        if (!replaceAll) break;
    }
    return changed;
}

std::uint32_t FlashDeadline(std::uint32_t nowTick, int durationMs) noexcept {
    return nowTick + static_cast<std::uint32_t>(std::max(100, durationMs));
}

bool FlashVisible(const std::wstring& message, std::uint32_t deadlineTick, std::uint32_t nowTick) noexcept {
    return !message.empty() && deadlineTick != 0 && static_cast<int>(deadlineTick - nowTick) > 0;
}

} // namespace note_cmdline
