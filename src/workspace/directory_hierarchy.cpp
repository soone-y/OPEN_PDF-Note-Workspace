#include "workspace/directory_hierarchy.h"

#include "core/app_core.h"
#include "core/identity_path_scope.h"
#include "core/localization.h"
#include "core/path_safety.h"
#include "core/workspace_layout.h"

#include <algorithm>
#include <cwctype>

static constexpr size_t kDirectoryHierarchyMaxLines = 600;
static constexpr int kDirectoryHierarchyMaxDepth = 6;

static bool StartsWithInsensitive(const std::wstring& text, const std::wstring& prefix) {
    if (text.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (towlower(text[i]) != towlower(prefix[i])) return false;
    }
    return true;
}

bool IsPotentialNetworkPath(const std::filesystem::path& path) {
    std::wstring s = path.native();
    if (StartsWithInsensitive(s, L"\\\\?\\UNC\\")) return true;
    if (StartsWithInsensitive(s, L"\\\\") && !StartsWithInsensitive(s, L"\\\\?\\")) return true;
    return false;
}

bool IsClropFilePath(const std::filesystem::path& path) {
    std::wstring extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), ::towlower);
    return extension == L".clro" || extension == L".clrop";
}


std::wstring DirectoryHierarchyDisplayName(const std::filesystem::path& path) {
    std::wstring name = path.filename().wstring();
    if (!name.empty()) return name;
    name = path.wstring();
    return name.empty() ? L"." : name;
}

static std::wstring DirectoryHierarchyTreePrefix(const std::vector<bool>& ancestorLast, bool isLast) {
    std::wstring prefix;
    for (bool last : ancestorLast) {
        prefix += last ? L"   " : L"│  ";
    }
    prefix += isLast ? L"└─ " : L"├─ ";
    return prefix;
}

static void AddDirectoryHierarchyInfo(std::vector<DirectoryHierarchyItem>& items,
                                      const std::vector<bool>& ancestorLast,
                                      const std::wstring& text) {
    items.push_back({DirectoryHierarchyTreePrefix(ancestorLast, true) + text,
                     {},
                     DirectoryHierarchyItemKind::Info});
}

static void AddDirectoryHierarchyTruncatedLine(std::vector<DirectoryHierarchyItem>& items,
                                               const std::vector<bool>& ancestorLast) {
    if (!items.empty() && items.back().text.find(L"...") != std::wstring::npos) return;
    AddDirectoryHierarchyInfo(
        items, ancestorLast, localization::Text(L"main.ui.162cdb94e6ed").c_str());
}

[[nodiscard]] static bool AppendDirectoryHierarchyChildren(const std::filesystem::path& dir,
                                             int depth,
                                             std::vector<bool>& ancestorLast,
                                             std::vector<DirectoryHierarchyItem>& items,
                                             bool preview,
                                             size_t limit = kDirectoryHierarchyMaxLines) {
    if (preview && items.size() >= limit) return true;
    if (preview && depth > kDirectoryHierarchyMaxDepth) {
        AddDirectoryHierarchyTruncatedLine(items, ancestorLast);
        return true;
    }

    struct ScanEntry {
        std::filesystem::path path;
        std::wstring name;
        DirectoryHierarchyItemKind kind = DirectoryHierarchyItemKind::Info;
    };

    std::vector<ScanEntry> children;
    std::error_code ec;
    std::filesystem::directory_iterator it(dir, ec);
    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        const auto path = it->path();
        bool isReparse = false;
        if (!TryIsReparsePointNoFollow(path, isReparse) || isReparse) continue;
        std::error_code stEc;
        if (it->is_directory(stEc) && !stEc) {
            if (_wcsicmp(path.filename().c_str(), workspace_layout::kRootName) != 0) {
                children.push_back({path, DirectoryHierarchyDisplayName(path), DirectoryHierarchyItemKind::Folder});
            }
            continue;
        }
        stEc.clear();
        if (!it->is_regular_file(stEc) || stEc) continue;
        if (IsPdfFile(path)) {
            children.push_back({path, DirectoryHierarchyDisplayName(path), DirectoryHierarchyItemKind::Pdf});
        } else if (IsImageFile(path)) {
            children.push_back({path, DirectoryHierarchyDisplayName(path), DirectoryHierarchyItemKind::Image});
        } else if (IsClropFilePath(path)) {
            children.push_back({path, DirectoryHierarchyDisplayName(path), DirectoryHierarchyItemKind::Clrop});
        } else if (IsNoteFile(path)) {
            children.push_back({path, DirectoryHierarchyDisplayName(path), DirectoryHierarchyItemKind::Note});
        }
    }
    if (ec) return false;

    std::sort(children.begin(), children.end(),
              [](const ScanEntry& a, const ScanEntry& b) {
                  const bool aFolder = a.kind == DirectoryHierarchyItemKind::Folder;
                  const bool bFolder = b.kind == DirectoryHierarchyItemKind::Folder;
                  if (aFolder != bFolder) return aFolder;
                  if (a.name != b.name) return a.name < b.name;
                  return static_cast<int>(a.kind) < static_cast<int>(b.kind);
              });

    // Reserve rows for siblings before spending the remaining preview budget
    // on descendants. Opening a folder shows its complete immediate contents.
    const size_t remaining = preview ? limit - items.size() : children.size();
    const bool truncated = children.size() > remaining;
    const size_t visible = truncated ? remaining - 1 : children.size();
    for (size_t i = 0; i < visible; ++i) {
        const auto& child = children[i];
        const bool isLast = !truncated && (i + 1 == visible);
        const wchar_t* prefix = L"[?] ";
        switch (child.kind) {
        case DirectoryHierarchyItemKind::Folder: prefix = L"[D] "; break;
        case DirectoryHierarchyItemKind::Pdf: prefix = L"[P] "; break;
        case DirectoryHierarchyItemKind::Image: prefix = L"[I] "; break;
        case DirectoryHierarchyItemKind::Note: prefix = L"[N] "; break;
        case DirectoryHierarchyItemKind::Clrop: prefix = L"[C] "; break;
        case DirectoryHierarchyItemKind::Info:
        case DirectoryHierarchyItemKind::ParentFolder: break;
        }
        items.push_back({DirectoryHierarchyTreePrefix(ancestorLast, isLast) + prefix + child.name,
                         child.path.wstring(),
                         child.kind});
        if (preview && child.kind == DirectoryHierarchyItemKind::Folder) {
            const size_t childLimit = limit - (visible - i - 1) - (truncated ? 1 : 0);
            if (items.size() >= childLimit) continue;
            ancestorLast.push_back(isLast);
            if (!AppendDirectoryHierarchyChildren(child.path, depth + 1, ancestorLast, items, true, childLimit)) {
                AddDirectoryHierarchyInfo(items, ancestorLast,
                    localization::Text(L"ui.directory_list.folder_read_failed"));
            }
            ancestorLast.pop_back();
        }
    }
    if (truncated) AddDirectoryHierarchyTruncatedLine(items, ancestorLast);
    return true;
}

std::vector<DirectoryHierarchyItem> BuildDirectoryHierarchyItems(const std::filesystem::path& root) {
    std::vector<DirectoryHierarchyItem> items;
    items.reserve(128);
    items.push_back({L"[D] " + DirectoryHierarchyDisplayName(root),
                     root.wstring(),
                     DirectoryHierarchyItemKind::Folder});

    if (IsPotentialNetworkPath(root)) {
        std::vector<bool> ancestors;
        AddDirectoryHierarchyInfo(items, ancestors, localization::Text(L"main.ui.cc503d9b3300").c_str());
        return items;
    }

    bool isReparse = false;
    const auto local = identity_path_scope::LocalPath(root.wstring());
    if (!local || !identity_path_scope::NoReparseAncestors(*local) ||
        !TryIsReparsePointNoFollow(root, isReparse) || isReparse) {
        std::vector<bool> ancestors;
        AddDirectoryHierarchyInfo(items, ancestors, localization::Text(L"main.ui.c3c1cd6bdc51").c_str());
        return items;
    }

    const size_t before = items.size();
    std::vector<bool> ancestors;
    if (!AppendDirectoryHierarchyChildren(root, 1, ancestors, items, true)) {
        AddDirectoryHierarchyInfo(items, ancestors, localization::Text(L"ui.directory_list.folder_read_failed"));
    }
    if (items.size() == before) {
        AddDirectoryHierarchyInfo(items, ancestors, localization::Text(L"main.ui.508876dcd97e").c_str());
    }
    return items;
}

std::optional<std::vector<DirectoryHierarchyItem>> ReadDirectoryHierarchyFolder(
    const std::filesystem::path& rootPath, const std::filesystem::path& directory) {
    const auto root = identity_path_scope::LocalPath(rootPath.wstring());
    const auto target = identity_path_scope::LocalPath(directory.wstring());
    std::vector<DirectoryHierarchyItem> items;
    std::vector<bool> ancestors;
    if (!root || !target || (*target != *root && !identity_path_scope::Below(*target, *root)) ||
        !identity_path_scope::NoReparseAncestors(*target) ||
        !AppendDirectoryHierarchyChildren(directory, 1, ancestors, items, false)) {
        return std::nullopt;
    }
    if (items.empty()) {
        AddDirectoryHierarchyInfo(items, ancestors, localization::Text(L"main.ui.508876dcd97e"));
    }
    if (*target != *root) {
        items.insert(items.begin(), {localization::Text(L"ui.directory_list.parent_folder"),
                                    directory.parent_path().wstring(), DirectoryHierarchyItemKind::ParentFolder});
    }
    return items;
}
