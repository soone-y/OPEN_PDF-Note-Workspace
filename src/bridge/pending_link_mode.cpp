#include "bridge/pending_link_mode.h"

#include "clrop/bridge.h"
#include "core/app_core.h"
#include "core/localization.h"
#include "core/path_safety.h"
#include "core/ui_notify.h"
#include "file_output/file_output.h"
#include "pdf_view/pdf_view.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

LinkPending g_linkPending;

static std::wstring ToBase36(ULONGLONG value) {
    static constexpr wchar_t kDigits[] = L"0123456789abcdefghijklmnopqrstuvwxyz";
    if (value == 0) return L"0";
    std::wstring out;
    while (value > 0) {
        unsigned int rem = static_cast<unsigned int>(value % 36ULL);
        out.push_back(kDigits[rem]);
        value /= 36ULL;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

static bool TextContainsLinkId(const std::wstring& text, const std::wstring& linkId) {
    if (text.empty() || linkId.empty()) return false;
    if (text.find(L"link:" + linkId) != std::wstring::npos) return true;
    if (text.find(L"LINK:" + linkId) != std::wstring::npos) return true;
    if (text.find(L"l=" + linkId) != std::wstring::npos) return true;
    if (text.find(L"link=" + linkId) != std::wstring::npos) return true;
    return false;
}

static bool FileContainsAsciiToken(const std::filesystem::path& path, const std::string& token) {
    if (path.empty() || token.empty()) return false;
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::string buf((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (buf.empty()) return false;
    return buf.find(token) != std::string::npos;
}

static bool CurrentNoteBufferContainsLinkId(const std::wstring& linkId) {
    if (!g_hNoteEdit || linkId.empty()) return false;
    int len = GetWindowTextLengthW(g_hNoteEdit);
    if (len <= 0) return false;
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    int copied = GetWindowTextW(g_hNoteEdit, text.data(), len + 1);
    if (copied <= 0) return false;
    text.resize(static_cast<size_t>(copied));
    return TextContainsLinkId(text, linkId);
}

static bool LinkIdExistsOnDisk(const std::wstring& linkId) {
    if (linkId.empty()) return false;
    std::string utf8 = WideToUTF8(linkId);
    if (utf8.empty()) return false;

    const std::string noteToken1 = "link:" + utf8;
    const std::string noteToken2 = "LINK:" + utf8;
    const std::string noteToken3 = "l=" + utf8;
    const std::string noteToken4 = "link=" + utf8;
    const std::string clropToken = "\"link_id\":\"" + utf8 + "\"";

    for (const auto& f : g_noteFiles) {
        std::filesystem::path p(f.path);
        if (p.empty()) continue;
        if (FileContainsAsciiToken(p, noteToken1) ||
            FileContainsAsciiToken(p, noteToken2) ||
            FileContainsAsciiToken(p, noteToken3) ||
            FileContainsAsciiToken(p, noteToken4)) {
            return true;
        }
    }

    for (const auto& f : g_pdfFiles) {
        std::filesystem::path clropPath(f.path);
        if (clropPath.empty()) continue;
        clropPath.replace_extension(L".clrop");
        std::error_code ec;
        if (!std::filesystem::exists(clropPath, ec) || ec) continue;
        if (FileContainsAsciiToken(clropPath, clropToken)) {
            return true;
        }
    }
    return false;
}

static bool LinkIdAlreadyUsed(const std::wstring& linkId) {
    if (linkId.empty()) return true;
    if (g_linkPending.active && g_linkPending.id == linkId) return true;
    for (const auto& ann : g_annots) {
        if (ann.type != Annotation::Type::LinkMarker) continue;
        if (ann.linkId == linkId) return true;
    }
    if (CurrentNoteBufferContainsLinkId(linkId)) return true;
    if (LinkIdExistsOnDisk(linkId)) return true;
    return false;
}

static std::wstring GenerateLinkId() {
    static ULONGLONG s_lastIssuedEpochSecond = 0;
    auto now = std::chrono::system_clock::now().time_since_epoch();
    auto sec = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    ULONGLONG candidateSec = (sec > 0) ? static_cast<ULONGLONG>(sec) : 0ULL;
    if (candidateSec <= s_lastIssuedEpochSecond) {
        candidateSec = s_lastIssuedEpochSecond + 1ULL;
    }

    for (;;) {
        std::wstring candidate = ToBase36(candidateSec);
        if (!LinkIdAlreadyUsed(candidate)) {
            s_lastIssuedEpochSecond = candidateSec;
            return candidate;
        }
        ++candidateSec;
    }
}

static int PendingLinkPointCount() {
    return g_linkPending.notePoints + g_linkPending.pdfPoints;
}

void RememberPendingLinkPdfPath(const std::wstring& pdfPath) {
    if (pdfPath.empty()) return;
    if (std::find(g_linkPending.pendingPdfPaths.begin(),
                  g_linkPending.pendingPdfPaths.end(),
                  pdfPath) == g_linkPending.pendingPdfPaths.end()) {
        g_linkPending.pendingPdfPaths.push_back(pdfPath);
    }
}

static bool DiscardPendingLinkMarkersFromPdfPath(HWND owner,
                                                 const std::wstring& pdfPath,
                                                 const std::wstring& linkId) {
    if (pdfPath.empty() || linkId.empty()) return false;
    if (NormalizePathKey(std::filesystem::path(pdfPath)) ==
        NormalizePathKey(std::filesystem::path(CurrentLogicalPdfPath()))) {
        return DiscardPendingPdfLinkMarkers(linkId);
    }

    std::wstring err;
    std::vector<Annotation> annots;
    std::filesystem::path savePath = file_output::FindLatestStagedClropPathForPdf(pdfPath);
    bool loaded = false;
    if (!savePath.empty()) {
        loaded = file_output::LoadResolvedStagedAnnotations(pdfPath, savePath, &annots, &err);
    }
    if (!loaded) {
        savePath = clrop_bridge::ClropPathForPdf(pdfPath);
        if (savePath.empty()) return false;
        std::error_code ec;
        if (!std::filesystem::exists(savePath, ec) || ec) return false;
        bool mismatch = false;
        loaded = clrop_bridge::LoadAnnotations(savePath.wstring(), pdfPath, annots, mismatch, nullptr, err);
    }
    if (!loaded) {
        if (owner) {
            ShowSoftNotice(owner,
                           localization::Text(L"main.ui.5f020e75bbef").c_str(),
                           SoftNoticeKind::Warning);
        }
        return false;
    }

    const auto oldSize = annots.size();
    annots.erase(std::remove_if(annots.begin(), annots.end(), [&](const Annotation& ann) {
                     return ann.type == Annotation::Type::LinkMarker && ann.linkId == linkId;
                 }),
                 annots.end());
    if (annots.size() == oldSize) return false;

    if (!clrop_bridge::SaveAnnotations(savePath.wstring(), pdfPath, annots, err)) {
        if (owner) {
            ShowSoftNotice(owner,
                           localization::Text(L"main.ui.9b94b4d8de16").c_str(),
                           SoftNoticeKind::Warning);
        }
        return false;
    }
    return true;
}

static bool UpdatePendingLinkMarkerNotePathInPdfPath(HWND owner,
                                                     const std::wstring& pdfPath,
                                                     const std::wstring& linkId,
                                                     const std::wstring& notePath) {
    if (pdfPath.empty() || linkId.empty() || notePath.empty()) return false;
    if (NormalizePathKey(std::filesystem::path(pdfPath)) ==
        NormalizePathKey(std::filesystem::path(CurrentLogicalPdfPath()))) {
        return FinalizePendingPdfLinkMarkers(owner, linkId, notePath);
    }

    std::wstring err;
    std::vector<Annotation> annots;
    std::filesystem::path savePath = file_output::FindLatestStagedClropPathForPdf(pdfPath);
    bool loaded = false;
    if (!savePath.empty()) {
        loaded = file_output::LoadResolvedStagedAnnotations(pdfPath, savePath, &annots, &err);
    }
    if (!loaded) {
        savePath = clrop_bridge::ClropPathForPdf(pdfPath);
        if (savePath.empty()) return false;
        std::error_code ec;
        if (!std::filesystem::exists(savePath, ec) || ec) return false;
        bool mismatch = false;
        loaded = clrop_bridge::LoadAnnotations(savePath.wstring(), pdfPath, annots, mismatch, nullptr, err);
    }
    if (!loaded) {
        if (owner) {
            ShowSoftNotice(owner,
                           localization::Text(L"main.ui.ad3dfa40cd3b").c_str(),
                           SoftNoticeKind::Warning);
        }
        return false;
    }

    bool changed = false;
    for (auto& ann : annots) {
        if (ann.type != Annotation::Type::LinkMarker) continue;
        if (ann.linkId != linkId) continue;
        if (ann.linkNotePath == notePath) continue;
        ann.linkNotePath = notePath;
        changed = true;
    }
    if (!changed) return false;
    if (!clrop_bridge::SaveAnnotations(savePath.wstring(), pdfPath, annots, err)) {
        if (owner) {
            ShowSoftNotice(owner,
                           localization::Text(L"main.ui.f196127adb29").c_str(),
                           SoftNoticeKind::Warning);
        }
        return false;
    }
    return true;
}

void FinalizePendingLinkModeIfReady(HWND owner) {
    if (!g_linkPending.active) return;
    if (g_linkPending.id.empty()) return;
    if (PendingLinkPointCount() < 2) return;
    if (g_linkPending.pdfPoints > 0) {
        // A PDF endpoint is already an ordinary dirty annotation.  Keep its
        // path in the cross-view transaction even when it does not need the
        // note-path update (the PDF-to-PDF case).
        RememberPendingLinkPdfPath(CurrentLogicalPdfPath());
        (void)FinalizePendingPdfLinkMarkers(owner, g_linkPending.id,
                                             g_linkPending.notePath);
        if (!g_linkPending.notePath.empty()) {
            for (const auto& pdfPath : g_linkPending.pendingPdfPaths) {
                UpdatePendingLinkMarkerNotePathInPdfPath(owner, pdfPath, g_linkPending.id, g_linkPending.notePath);
            }
        }
    }
    g_linkPending = {};
    UpdateLinkModeButtonState(false);
}

void CancelPendingLinkMode(HWND owner) {
    if (!g_linkPending.active) return;
    const bool complete = (PendingLinkPointCount() >= 2);
    std::wstring pendingId = g_linkPending.id;
    std::vector<std::wstring> pendingPdfPaths = g_linkPending.pendingPdfPaths;
    g_linkPending = {};
    UpdateLinkModeButtonState(false);
    if (!complete && !pendingId.empty()) {
        DiscardPendingPdfLinkMarkers(pendingId);
        for (const auto& pdfPath : pendingPdfPaths) {
            DiscardPendingLinkMarkersFromPdfPath(owner, pdfPath, pendingId);
        }
        if (owner) UpdateWindowTitle(owner);
    }
}

void PreparePendingLinkForPdfSwitch(HWND owner) {
    if (!g_linkPending.active || g_linkPending.id.empty()) return;
    if (g_linkPending.pdfPoints <= 0 && !g_linkPending.havePdf) return;

    // The switch has already checkpointed current dirty annotations.  Record
    // this endpoint regardless of whether finalization changes note_path;
    // PDF-to-PDF links intentionally have no note_path to update.
    RememberPendingLinkPdfPath(CurrentLogicalPdfPath());
    (void)FinalizePendingPdfLinkMarkers(owner, g_linkPending.id, g_linkPending.notePath);
    g_linkPending.pdfAnnotIndex = -1;

    if (owner) UpdateWindowTitle(owner);
    UpdateLinkModeButtonState(true);
}

void ToggleLinkMode(HWND owner) {
    if (g_linkPending.active) {
        CancelPendingLinkMode(owner);
        return;
    }
    g_linkPending = {};
    g_linkPending.active = true;
    g_linkPending.id = GenerateLinkId();
    UpdateLinkModeButtonState(true);
}
