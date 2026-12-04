#include "note_view/note_find_session.h"

#include <algorithm>
#include <cwctype>
#include <utility>

namespace note_find {
namespace {

static std::wstring ToLowerCopy(std::wstring s) {
    for (wchar_t& ch : s) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return s;
}

std::optional<std::size_t> FindNoteSearchMatch(const std::wstring& textLower, const std::wstring& patLower,
                                              std::size_t originRaw, bool forward, bool includeOrigin) {
    if (patLower.empty() || textLower.empty()) return std::nullopt;

    const std::size_t n = textLower.size();
    originRaw = std::min(originRaw, n);

    if (forward) {
        const std::size_t searchStart = includeOrigin ? originRaw : std::min(n, originRaw + 1);
        std::size_t pos = textLower.find(patLower, searchStart);
        if (pos != std::wstring::npos) {
            return pos;
        }
        pos = textLower.find(patLower, 0); // wrap
        if (pos != std::wstring::npos && pos < searchStart) {
            return pos;
        }
        return std::nullopt;
    }

    const std::size_t last = n - 1;
    bool hasFirstRange = true;
    std::size_t firstFrom = 0;
    if (includeOrigin) {
        firstFrom = std::min(originRaw, last);
    } else if (originRaw == 0) {
        hasFirstRange = false;
    } else {
        firstFrom = std::min(originRaw - 1, last);
    }

    if (hasFirstRange) {
        std::size_t pos = textLower.rfind(patLower, firstFrom);
        if (pos != std::wstring::npos) {
            return pos;
        }
    }

    std::size_t pos = textLower.rfind(patLower, last); // wrap
    if (pos != std::wstring::npos && (!hasFirstRange || pos > firstFrom)) {
        return pos;
    }
    return std::nullopt;
}

} // namespace

std::optional<Hit> Session::ClearHit() {
    return std::exchange(hit_, std::nullopt);
}

std::optional<std::size_t> Session::Find(const std::wstring& text,
                                         const std::wstring& pattern,
                                         std::size_t caret,
                                         bool forward,
                                         bool includeOrigin) const {
    const std::size_t origin = (!includeOrigin && hit_) ? hit_->start : caret;
    return FindNoteSearchMatch(ToLowerCopy(text), ToLowerCopy(pattern), origin, forward, includeOrigin);
}

void Session::SetSearchWindowHit(std::size_t start, std::size_t end) {
    hit_ = Hit{start, end, true};
}

void Session::RecordFind(std::size_t start, std::wstring pattern, std::optional<bool> newDirection) {
    hit_ = Hit{start, start + pattern.size(), false};
    lastPattern_ = std::move(pattern);
    if (newDirection) lastForward_ = *newDirection;
}

} // namespace note_find
