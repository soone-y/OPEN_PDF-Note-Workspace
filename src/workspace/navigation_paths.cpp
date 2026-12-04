#include "workspace/navigation_paths.h"

#include <algorithm>
#include <cwctype>

std::filesystem::path CanonicalOrSelf(const std::filesystem::path& p) {
    std::error_code ec;
    auto c = std::filesystem::weakly_canonical(p, ec);
    return ec ? p : c;
}

std::wstring ToLowerAscii(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    return s;
}

bool IsPathUnderRoot(const std::filesystem::path& path, const std::filesystem::path& root) {
    if (path.empty() || root.empty()) return false;
    std::error_code ecP, ecR;
    auto p = std::filesystem::weakly_canonical(path, ecP);
    auto r = std::filesystem::weakly_canonical(root, ecR);
    if (ecP) p = CanonicalOrSelf(path);
    if (ecR) r = CanonicalOrSelf(root);
    if (p.empty() || r.empty()) return false;
    auto pIt = p.begin();
    for (auto rIt = r.begin(); rIt != r.end(); ++rIt, ++pIt) {
        if (pIt == p.end()) return false;
        if (ToLowerAscii(rIt->wstring()) != ToLowerAscii(pIt->wstring())) return false;
    }
    return true;
}
