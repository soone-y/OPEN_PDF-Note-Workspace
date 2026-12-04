#include "workspace/file_selection.h"

#include <algorithm>
#include <cwctype>

namespace workspace {
namespace {

std::wstring NormalizeStemLower(const std::filesystem::path& p) {
    auto stem = p.stem().wstring();
    std::transform(stem.begin(), stem.end(), stem.begin(), ::towlower);
    return stem;
}

bool EndsWith(const std::wstring& s, const std::wstring& suffix) {
    if (suffix.size() > s.size()) return false;
    return std::equal(suffix.rbegin(), suffix.rend(), s.rbegin());
}

std::wstring StripSuffix(std::wstring s, const std::wstring& suffix) {
    if (EndsWith(s, suffix)) s.resize(s.size() - suffix.size());
    return s;
}

int CommonPrefixLen(const std::wstring& a, const std::wstring& b) {
    int n = static_cast<int>(std::min(a.size(), b.size()));
    int i = 0;
    for (; i < n; ++i) {
        if (a[static_cast<size_t>(i)] != b[static_cast<size_t>(i)]) break;
    }
    return i;
}

int MatchScore(const std::wstring& aStem, const std::wstring& bStem) {
    if (aStem.empty() || bStem.empty()) return 0;
    if (aStem == bStem) return 100000 + static_cast<int>(aStem.size());
    // Prefer strong inclusion relationships (common in "xxx_ノート" patterns).
    if (aStem.find(bStem) != std::wstring::npos || bStem.find(aStem) != std::wstring::npos) {
        return 50000 + static_cast<int>(std::min(aStem.size(), bStem.size()));
    }
    return CommonPrefixLen(aStem, bStem);
}

} // namespace

std::optional<std::filesystem::file_time_type> TryLastWriteTime(const std::filesystem::path& p) {
    std::error_code ect;
    auto t = std::filesystem::last_write_time(p, ect);
    if (ect) return std::nullopt;
    return t;
}

std::wstring BestMatchByStem(const std::filesystem::path& anchor,
                             const std::vector<FileEntry>& candidates) {
    auto aStem = NormalizeStemLower(anchor);
    if (aStem.empty() || candidates.empty()) return L"";

    // Heuristics: allow typical suffix variations for notes.
    std::vector<std::wstring> stemVariants;
    stemVariants.reserve(8);
    stemVariants.push_back(aStem);
    stemVariants.push_back(StripSuffix(aStem, L"_ノート"));
    stemVariants.push_back(StripSuffix(aStem, L"ノート"));
    stemVariants.push_back(StripSuffix(aStem, L"_note"));
    stemVariants.push_back(StripSuffix(aStem, L"-note"));
    // Remove duplicates / empties cheaply.
    stemVariants.erase(std::remove_if(stemVariants.begin(), stemVariants.end(),
                                      [](const std::wstring& s) { return s.empty(); }),
                       stemVariants.end());
    std::sort(stemVariants.begin(), stemVariants.end());
    stemVariants.erase(std::unique(stemVariants.begin(), stemVariants.end()), stemVariants.end());

    int best = -1;
    std::optional<std::filesystem::file_time_type> bestTime;
    std::wstring bestPath;
    for (const auto& f : candidates) {
        std::filesystem::path p(f.path);
        auto bStem = NormalizeStemLower(p);
        int score = 0;
        for (const auto& v : stemVariants) {
            score = std::max(score, MatchScore(v, bStem));
        }
        if (score <= 0) continue;

        auto t = TryLastWriteTime(p);
        bool take = false;
        if (best < 0 || score > best) {
            take = true;
        } else if (score == best) {
            // Tie-break by newest mtime if available.
            if (t && (!bestTime || *t > *bestTime)) take = true;
        }
        if (take) {
            best = score;
            bestTime = t;
            bestPath = f.path;
        }
    }
    return bestPath;
}

} // namespace workspace
