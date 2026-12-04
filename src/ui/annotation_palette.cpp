#include "core/app_core.h"

#include "core/localization.h"
#include "core/ui_notify.h"
#include "core/user_palette_format.h"
#include "core/workspace_layout.h"
#include "core/utf8_file_read.h"
#include "settings/settings.h"
#include "workspace/managed_config_write.h"

#include <filesystem>
#include <iterator>

std::vector<COLORREF> g_palette = {
    RGB(255, 140,   0), // orange (default annotation color)
    RGB(255, 255,   0), // marker yellow (doc sample)
    RGB(255,   0,   0), // red
    RGB(  0, 160, 255), // blue
    RGB(  0, 200,   0), // green
    RGB(200,  80, 200), // magenta-ish for variation
    RGB(128, 128, 128), // gray (7th fixed preset)
};
COLORREF g_paletteCustomColor = RGB(0, 0, 0); // slot 8: application-owned custom color
COLORREF g_activeColor = g_palette.front();

static constexpr std::uint64_t kMaxUserPaletteBytes = 64ull * 1024ull;    // DoS guard

static std::filesystem::path UserPaletteFilePath() {
    if (g_workspaceRoot.empty()) return {};
    return workspace_layout::Settings(std::filesystem::path(g_workspaceRoot)) / L"user_palette.json";
}

// Build the runtime palette from the seven presets plus one application-owned
// custom color. Legacy Windows picker slots remain in JSON only so they can be
// preserved without appearing as a second, confusing palette setting.
static void BuildAndApplyRuntimePalette(const COLORREF* presets, size_t presetCount) {
    std::vector<COLORREF> result;
    result.reserve(presetCount + 1);

    // Add presets without duplicates.
    for (size_t i = 0; i < presetCount; ++i) {
        bool dup = false;
        for (const COLORREF& c : result) { if (c == presets[i]) { dup = true; break; } }
        if (!dup) result.push_back(presets[i]);
    }

    bool customInPresets = false;
    for (const COLORREF& c : result) { if (c == g_paletteCustomColor) { customInPresets = true; break; } }
    if (!customInPresets) result.push_back(g_paletteCustomColor);

    g_palette = result;

    // Preserve the active color if it is still present; otherwise keep it as-is
    // (the color may still be used even if not displayed as a button).
}

static bool LoadUserPaletteColors(COLORREF* custom, size_t count) {
    if (!custom || count == 0) return false;
    user_palette_format::FillDefaultColors(custom, count);

    std::vector<std::filesystem::path> candidates;
    candidates.push_back(UserPaletteFilePath());

    std::string buf;
    std::wstring readErr;
    bool loaded = false;
    for (const auto& path : candidates) {
        if (path.empty()) continue;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec) continue;
        if (utf8_file::ReadLimited(path, kMaxUserPaletteBytes, &buf, &readErr) && !buf.empty()) {
            loaded = true;
            break;
        }
    }
    if (!loaded) return false;

    return user_palette_format::ParseColors(buf, custom, count) > 0;
}

static bool SaveUserPaletteColors(const COLORREF* custom, size_t count) {
    if (!custom || count == 0) return false;
    const std::string data = user_palette_format::SerializeColors(custom, count);
    std::wstring err;

    const auto path = UserPaletteFilePath();
    if (path.empty()) return false;
    if (!workspace_config::AtomicWriteUtf8WithWorkspaceDirs(path, data, std::filesystem::path(g_workspaceRoot), &err)) {
        ShowSoftNotice(g_hMainWnd, localization::Format(L"core.workspace_settings.save_failed",
                              {{L"PATH", path.filename().wstring()}}), SoftNoticeKind::Warning);
        return false;
    }
    return true;
}

void SetPaletteCustomColor(COLORREF color) {
    g_paletteCustomColor = color;
}

bool PickColorDialog(HWND owner, COLORREF initial, COLORREF* outColor) {
    if (!outColor) return false;
    // Color creation is centralized in Settings > Color palette. Independent
    // note/theme colors do not overwrite the annotation palette.
    return SelectColorInPaletteSettings(owner, initial, outColor);
}

void SyncUserPaletteToRuntime() {
    COLORREF custom[kToolPaletteCommandSlotCapacity]{};
    const bool loaded = LoadUserPaletteColors(custom, std::size(custom));
    // A workspace written before the palette file existed still supplies the
    // custom color through its config. Once a palette exists, it is canonical.
    if (loaded) g_paletteCustomColor = custom[static_cast<size_t>(kLastOkColorSlotIndex)];
    BuildAndApplyRuntimePalette(custom, static_cast<size_t>(kPresetPaletteSlotCount));
}

void LoadUserPaletteColorsForSettings(COLORREF* custom, size_t count) {
    LoadUserPaletteColors(custom, count);
}

bool SaveUserPaletteColorsForSettings(const COLORREF* custom, size_t count) {
    if (!SaveUserPaletteColors(custom, count)) return false;

    if (count > static_cast<size_t>(kLastOkColorSlotIndex)) {
        g_paletteCustomColor = custom[kLastOkColorSlotIndex];
    }
    BuildAndApplyRuntimePalette(custom, static_cast<size_t>(kPresetPaletteSlotCount));
    return TryPersistConfig();
}

static int RuntimePaletteIndexForColor(COLORREF color) {
    for (size_t i = 0; i < g_palette.size(); ++i) {
        if (g_palette[i] == color) return static_cast<int>(i);
    }
    return -1;
}

bool ApplyActivePaletteColorStep(HWND hwnd, int direction, bool focusPdfView) {
    if (!ToolbarHasColorOptions(g_toolMode) || g_palette.empty()) return false;
    direction = (direction < 0) ? -1 : 1;

    const COLORREF current = ToolColorForMode(g_toolMode);
    int idx = RuntimePaletteIndexForColor(current);
    if (idx < 0) {
        idx = (direction > 0) ? -1 : 0;
    }
    const int count = static_cast<int>(g_palette.size());
    const int next = (idx + direction + count) % count;
    g_activeColor = g_palette[static_cast<size_t>(next)];
    StoreToolColorForMode(g_toolMode, g_activeColor);
    PersistConfig();
    if (g_hPdfToolbar) {
        RedrawWindow(g_hPdfToolbar, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    if (hwnd) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    if (focusPdfView && g_hPdfView) {
        SetFocus(g_hPdfView);
    }
    return true;
}
