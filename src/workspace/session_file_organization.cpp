#include "workspace/session_file_organization.h"

#include "core/path_safety.h"
#include "workspace/navigation_paths.h"

#include <algorithm>

namespace session_files {

std::filesystem::path PdfDirectory(const std::filesystem::path& root, bool rootLayout) {
    return rootLayout ? root : root / L"pdf";
}

std::filesystem::path NoteDirectory(const std::filesystem::path& root, bool rootLayout) {
    return rootLayout ? root : root / L"note";
}

OrganizationResult Organize(const std::filesystem::path& sessionRoot,
                            bool rootLayout, FilePredicate isNote,
                            FilePredicate isPdfOrImage, const FileMove& moveFile) {
    OrganizationResult stats;
    const auto pdfDir = PdfDirectory(sessionRoot, rootLayout);
    const auto noteDir = NoteDirectory(sessionRoot, rootLayout);
    std::error_code ec;
    for (const auto& dir : {pdfDir, noteDir}) {
        bool reparse = false;
        if (!IsPathUnderRoot(dir, sessionRoot) ||
            (TryIsReparsePointNoFollow(dir, reparse) && reparse)) {
            stats.failed++;
            stats.failures.push_back(dir.wstring());
            return stats;
        }
        std::filesystem::create_directories(dir, ec);
        if (ec) { stats.failed++; stats.failures.push_back(dir.wstring()); return stats; }
    }
    const std::vector<std::filesystem::path> sourceDirs = rootLayout
        ? std::vector<std::filesystem::path>{PdfDirectory(sessionRoot, false), NoteDirectory(sessionRoot, false)}
        : std::vector<std::filesystem::path>{sessionRoot};
    std::vector<std::filesystem::path> files;
    for (const auto& dir : sourceDirs) {
        bool reparse = false;
        if (TryIsReparsePointNoFollow(dir, reparse) && reparse) {
            stats.failed++; stats.failures.push_back(dir.wstring()); return stats;
        }
        ec.clear();
        const bool present = std::filesystem::exists(dir, ec);
        if (ec) { stats.failed++; stats.failures.push_back(dir.wstring()); return stats; }
        if (!present) continue;
        std::filesystem::directory_iterator it(dir, ec), last;
        while (!ec && it != last) {
            const auto path = it->path();
            bool fileReparse = false;
            if (TryIsReparsePointNoFollow(path, fileReparse) && fileReparse) {
                stats.failed++; stats.failures.push_back(path.wstring()); return stats;
            }
            if (it->is_regular_file(ec) && !ec) files.push_back(path);
            if (!ec) it.increment(ec);
        }
        if (ec) { stats.failed++; stats.failures.push_back(dir.wstring()); return stats; }
    }
    // Move notes first: rewrite links at the PDFs' original locations before
    // moving each PDF + clrop + history bundle. Never move a paired clrop twice.
    std::stable_sort(files.begin(), files.end(), [isNote](const auto& a, const auto& b) {
        return isNote(a) && !isNote(b);
    });
    for (const auto& src : files) {
        const bool bundle = isPdfOrImage(src);
        const bool note = isNote(src);
        const bool clrop = ToLowerAscii(src.extension().wstring()) == L".clrop";
        if (!bundle && !note && !clrop) continue;
        if (clrop) {
            const bool paired = std::any_of(files.begin(), files.end(), [&](const auto& path) {
                return isPdfOrImage(path) &&
                    CanonicalOrSelf(path.parent_path()) == CanonicalOrSelf(src.parent_path()) &&
                    ToLowerAscii(path.stem().wstring()) == ToLowerAscii(src.stem().wstring());
            });
            if (paired) continue;
        }
        const auto destDir = note ? noteDir : pdfDir;
        if (CanonicalOrSelf(src.parent_path()) == CanonicalOrSelf(destDir)) continue;
        stats.candidates++;
        std::filesystem::path dest;
        if (!moveFile(src, destDir, &dest)) {
            stats.failed++;
            stats.failures.push_back(src.wstring());
            stats.failureReported = true;
            break; // A recovery-required transaction must stop the batch.
        }
        stats.moved++;
        if (dest.filename() != src.filename()) stats.renamedOnConflict++;
        stats.movedPaths.emplace_back(src, dest);
    }
    return stats;
}

} // namespace session_files
