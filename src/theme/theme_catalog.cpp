#include "core/app_core.h"

#include "clrop/hash.h"
#include "core/json_fields.h"
#include "core/localization.h"
#include "core/ui_notify.h"
#include "core/utf8_file_read.h"
#include "core/workspace_layout.h"
#include "theme/built_in_theme.h"
#include "theme/theme_calculation.h"
#include "theme/theme_config_format.h"
#include "theme/theme_config_store.h"
#include "ui/dialogs/pending_write_retry.h"
#include "ui/theme_presentation.h"
#include "workspace/managed_config_write.h"
#include "workspace/workspace_config_json.h"

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

using json_fields::ParseJsonStringField;

ThemeColors g_theme;
std::wstring g_themeName = L"00AA7B";
std::vector<ThemeColors> g_themeCatalog;
static std::vector<ThemeColors> DefaultThemeCatalog() {
    return theme::MakeBuiltInThemeCatalog();
}

// Theme storage policy:
// - Unified config: __pdf_note_workspace__/__theme__/theme.json (current + catalog)
// - Do not manage per-theme directories under __theme__/<name>/theme.json
static constexpr bool kThemeUseThemeFiles = true;
static constexpr bool kThemeRequireFormatTag = true;
static constexpr std::uint64_t kMaxThemeFileBytes = 512ull * 1024ull;   // DoS guard
static constexpr std::uint64_t kMaxThemeConfigBytes = 256ull * 1024ull; // DoS guard
static constexpr std::uint64_t kMaxThemeManualBytes = 256ull * 1024ull; // DoS guard

static std::filesystem::path ThemeRootPath(const std::wstring& root);

static std::wstring g_themeCurrentFile;
static std::vector<VerifiedThemeMeta> g_themeVerified;
static std::wstring g_themeLastDisplayEn;
static std::wstring g_themeLastDisplayJp;

static std::filesystem::path ThemeFilePathFromId(const std::wstring& root, const std::wstring& id) {
    if (!theme::IsSafeThemeFileId(id)) return {};
    auto dir = ThemeRootPath(root);
    if (dir.empty()) return {};
    return dir / id;
}

static std::int64_t ToUnixEpochMs(std::filesystem::file_time_type ft) {
    using namespace std::chrono;
    auto sysNow = system_clock::now();
    auto fileNow = std::filesystem::file_time_type::clock::now();
    auto sysTime = time_point_cast<milliseconds>(sysNow + (ft - fileNow));
    return static_cast<std::int64_t>(sysTime.time_since_epoch().count());
}

static bool TryGetFileMeta(const std::filesystem::path& p, std::uint64_t* outSize, std::int64_t* outMtimeMs) {
    if (outSize) *outSize = 0;
    if (outMtimeMs) *outMtimeMs = 0;
    if (p.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(p, ec) || ec) return false;
    ec.clear();
    auto sz = std::filesystem::file_size(p, ec);
    if (ec) return false;
    ec.clear();
    auto t = std::filesystem::last_write_time(p, ec);
    if (ec) return false;
    if (outSize) *outSize = static_cast<std::uint64_t>(sz);
    if (outMtimeMs) *outMtimeMs = ToUnixEpochMs(t);
    return true;
}

static VerifiedThemeMeta* FindVerifiedMetaByFile(const std::wstring& file) {
    for (auto& v : g_themeVerified) {
        if (v.file == file) return &v;
    }
    return nullptr;
}

static void RemoveVerifiedMetaByFile(const std::wstring& file) {
    g_themeVerified.erase(
        std::remove_if(g_themeVerified.begin(), g_themeVerified.end(),
                       [&](const VerifiedThemeMeta& v) { return v.file == file; }),
        g_themeVerified.end());
}

static std::wstring DefaultThemeFileId() {
    // Default theme = "default" (owner-draw off).
    return L"default";
}

MAYBE_UNUSED static ThemeColors MakeSystemDefaultTone() {
    ThemeColors t;
    t.name = L"default";
    t.nameJp = localization::Text(L"core.app.779a3b9d4381");

    t.windowBg = GetSysColor(COLOR_WINDOW);
    t.windowText = GetSysColor(COLOR_WINDOWTEXT);
    t.panelBg = GetSysColor(COLOR_WINDOW);
    t.panelText = GetSysColor(COLOR_WINDOWTEXT);
    t.menuBg = GetSysColor(COLOR_MENU);
    t.menuText = GetSysColor(COLOR_MENUTEXT);
    t.menuSelBg = GetSysColor(COLOR_HIGHLIGHT);
    t.menuSelText = GetSysColor(COLOR_HIGHLIGHTTEXT);
    t.toolbarBg = GetSysColor(COLOR_BTNFACE);
    t.toolbarText = GetSysColor(COLOR_BTNTEXT);
    t.buttonBg = GetSysColor(COLOR_BTNFACE);
    t.buttonText = GetSysColor(COLOR_BTNTEXT);
    t.buttonBorder = GetSysColor(COLOR_BTNSHADOW);
    t.buttonHot = GetSysColor(COLOR_BTNHIGHLIGHT);
    t.buttonPressed = GetSysColor(COLOR_3DSHADOW);
    t.splitterBg = GetSysColor(COLOR_BTNFACE);
    t.splitterLine = GetSysColor(COLOR_3DSHADOW);
    t.pdfBg = RGB(210, 210, 210);
    t.pdfPageBg = RGB(255, 255, 255);
    t.noteBg = GetSysColor(COLOR_WINDOW);
    t.noteText = GetSysColor(COLOR_WINDOWTEXT);
    t.selectionBg = GetSysColor(COLOR_HIGHLIGHT);
    t.selectionText = GetSysColor(COLOR_HIGHLIGHTTEXT);
    t.accent = GetSysColor(COLOR_HOTLIGHT);
    return t;
}

static bool UpdateVerifiedMetaLightweight(const std::wstring& workspaceRoot,
                                         const std::wstring& themeFileId,
                                         const ThemeColors& appliedTheme) {
    if (workspaceRoot.empty()) return false;
    if (!theme::IsSafeThemeFileId(themeFileId)) return false;
    auto path = ThemeFilePathFromId(workspaceRoot, themeFileId);
    std::uint64_t sz = 0;
    std::int64_t mt = 0;
    if (!TryGetFileMeta(path, &sz, &mt)) return false;

    VerifiedThemeMeta v;
    v.file = themeFileId;
    v.size = sz;
    v.mtimeMs = mt;
    v.displayName = g_themeLastDisplayEn.empty() ? themeFileId : g_themeLastDisplayEn;
    v.displayNameJp = g_themeLastDisplayJp;
    v.accent = appliedTheme.accent;
    v.noteBg = appliedTheme.noteBg;

    if (auto* existing = FindVerifiedMetaByFile(themeFileId)) {
        // Preserve sha256 if it was already computed.
        v.sha256 = existing->sha256;
        const bool same =
            (existing->size == v.size) &&
            (existing->mtimeMs == v.mtimeMs) &&
            (existing->displayName == v.displayName) &&
            (existing->displayNameJp == v.displayNameJp) &&
            (existing->accent == v.accent) &&
            (existing->noteBg == v.noteBg);
        if (same) return false;
        *existing = std::move(v);
        return true;
    }
    g_themeVerified.push_back(std::move(v));
    return true;
}

static std::filesystem::path ThemeConfigPath(const std::wstring& root) {
    if (root.empty()) return {};
    // Theme catalog / selection config lives under __theme__.
    return std::filesystem::path(root) / L"__pdf_note_workspace__" / L"__theme__" / L"theme.json";
}

static std::filesystem::path ThemeRootPath(const std::wstring& root) {
    if (root.empty()) return {};
    return std::filesystem::path(root) / L"__pdf_note_workspace__" / L"__theme__";
}

static std::filesystem::path ThemeManualPath(const std::wstring& root) {
    if (root.empty()) return {};
    return ThemeRootPath(root) / L"theme_manual.txt";
}

static bool EnsureThemeManualFile(const std::wstring& root) {
    if (root.empty()) return false;
    auto themeRoot = ThemeRootPath(root);
    if (themeRoot.empty()) return false;
    if (utf8_file::IsSymlink(themeRoot)) return false;

    std::error_code ec;
    std::filesystem::create_directories(themeRoot, ec);
    if (ec) return false;

    auto manual = ThemeManualPath(root);
    if (manual.empty()) return false;

    ec.clear();
    if (std::filesystem::exists(manual, ec) && !ec) {
        if (utf8_file::IsSymlink(manual)) return false;
        ec.clear();
        if (std::filesystem::is_regular_file(manual, ec) && !ec) return true;
        return false;
    }

    // Create only if missing. Do not overwrite user edits.
    std::ostringstream oss;
    oss << "PDF注釈ソフト: テーマの説明 (theme_manual.txt)\n";
    oss << "\n";
    oss << "配置\n";
    oss << "  - テーマフォルダ: __pdf_note_workspace__/__theme__/\n";
    oss << "  - テーマファイル: theme_XXXXXX.json (XXXXXX = 基調色の16進6桁)\n";
    oss << "  - カタログ/選択: theme.json\n";
    oss << "\n";
    oss << "テーマの基本思想\n";
    oss << "  - 基調色(00AA7B/FFBD85/1D50DDなど)または色覚特性向けテーマを選び、必要に応じてカラー傾向を上乗せします。\n";
    oss << "  - カラー傾向は workspace.json の toneVariant で指定します:\n";
    oss << "      pure / guard / emphasis / white / black\n";
    oss << "  - 色覚特性向けテーマ(cvd_red_green / cvd_blue_yellow / cvd_monochrome)では、カラー傾向を指定しません。\n";
    oss << "  - toneVariant は見た目の変換であり、テーマファイル(json)自体は書き換えません。\n";
    oss << "\n";
    oss << "theme.json (キャッシュ)\n";
    oss << "  - current_file: 現在のテーマファイルID (例: theme_00AA7B.json)\n";
    oss << "  - verified[]: 参照済みテーマの軽量キャッシュ(表示名/アクセント等)\n";
    oss << "  - 起動時は負荷を抑えるため verified を優先し、適用時に内容を検証します。\n";
    oss << "\n";
    oss << "theme_XXXXXX.json (フォーマット)\n";
    oss << "  - format: \"pdf_note_theme_v1\"\n";
    oss << "  - tone_id: \"XXXXXX\" (ファイル名のXXXXXXと一致する必要があります)\n";
    oss << "  - name / name_jp\n";
    oss << "  - colors:\n";
    oss << "      windowBg, windowText, panelBg, panelText,\n";
    oss << "      menuBg, menuText, menuSelBg, menuSelText,\n";
    oss << "      toolbarBg, toolbarText,\n";
    oss << "      buttonBg, buttonText, buttonBorder, buttonHot, buttonPressed,\n";
    oss << "      splitterBg, splitterLine,\n";
    oss << "      pdfBg, pdfPageBg,\n";
    oss << "      noteBg, noteText,\n";
    oss << "      selectionBg, selectionText,\n";
    oss << "      accent\n";
    oss << "\n";
    oss << "新テーマを手編集で作る手順\n";
    oss << "  1) __pdf_note_workspace__/__theme__/ に theme_XXXXXX.json を作成します。\n";
    oss << "  2) tone_id / accent / ファイル名のXXXXXXを同じ値に揃えます。\n";
    oss << "  3) 必要な色だけ変更して保存し、設定画面からテーマを選択します。\n";
    oss << "  4) うまく読み込めない場合はファイル名形式と16進色コードを確認します。\n";
    oss << "\n";
    oss << "補足コメントの運用\n";
    oss << "  - JSON本体にはコメントを書けません（無効なJSONになります）。\n";
    oss << "  - 補足はこの theme_manual.txt に追記するか、別の .txt / .md に残してください。\n";
    oss << "\n";
    oss << "以下に最小テンプレート例\n";
    oss << "ファイル名: theme_XXXXXX.json\n";
    oss << "{\n";
    oss << "  \"format\": \"pdf_note_theme_v1\",\n";
    oss << "  \"tone_id\": \"00AA7B\",\n";
    oss << "  \"name\": \"00AA7B\",\n";
    oss << "  \"name_jp\": \"00AA7B\",\n";
    oss << "  \"windowBg\": \"#ECFCF6\",\n";
    oss << "  \"windowText\": \"#0E2B1F\",\n";
    oss << "  \"panelBg\": \"#F3FEFA\",\n";
    oss << "  \"panelText\": \"#0E2B1F\",\n";
    oss << "  \"menuBg\": \"#E7FBF4\",\n";
    oss << "  \"menuText\": \"#0E2B1F\",\n";
    oss << "  \"menuSelBg\": \"#BDEEDD\",\n";
    oss << "  \"menuSelText\": \"#083022\",\n";
    oss << "  \"toolbarBg\": \"#ECFCF6\",\n";
    oss << "  \"toolbarText\": \"#0E2B1F\",\n";
    oss << "  \"buttonBg\": \"#F6FFFC\",\n";
    oss << "  \"buttonText\": \"#0E2B1F\",\n";
    oss << "  \"buttonBorder\": \"#8EDCC4\",\n";
    oss << "  \"buttonHot\": \"#D4F7EB\",\n";
    oss << "  \"buttonPressed\": \"#BDEEDD\",\n";
    oss << "  \"splitterBg\": \"#A1E6CF\",\n";
    oss << "  \"splitterLine\": \"#6ADAB9\",\n";
    oss << "  \"pdfBg\": \"#E6F7F0\",\n";
    oss << "  \"pdfPageBg\": \"#FFFFFF\",\n";
    oss << "  \"noteBg\": \"#F1FFFA\",\n";
    oss << "  \"noteText\": \"#0E2B1F\",\n";
    oss << "  \"selectionBg\": \"#BDEEDD\",\n";
    oss << "  \"selectionText\": \"#083022\",\n";
    oss << "  \"accent\": \"#00AA7B\"\n";
    oss << "}\n";
    oss << "\n";
    oss << "安全上の注意\n";
    oss << "  - テーマは外部ファイル読み込みなので、サイズ上限/シンボリックリンク拒否などの安全策があります。\n";
    oss << "  - theme_*.json 以外のファイルはテーマとして扱いません。\n";

    std::string data = oss.str();
    if (data.size() > kMaxThemeManualBytes) return false;
    std::wstring err;
    return workspace_config::AtomicWriteUtf8WithWorkspaceDirs(manual, data, std::filesystem::path(root), &err);
}

static std::filesystem::path ThemeFilePathByIdHex(const std::wstring& root, const std::wstring& hex6) {
    auto themeRoot = ThemeRootPath(root);
    if (themeRoot.empty()) return {};
    const std::wstring fileName = theme::ThemeFileNameForToneHex(hex6);
    if (fileName.empty()) return {};
    return themeRoot / fileName;
}

static std::filesystem::path AllocUniqueThemeFilePathByIdHex(const std::wstring& root, const std::wstring& hex6) {
    auto base = ThemeFilePathByIdHex(root, hex6);
    if (base.empty()) return {};
    std::error_code ec;
    if (!std::filesystem::exists(base, ec) || ec) return base;
    ec.clear();
    std::filesystem::path dir = base.parent_path();
    std::wstring stem = base.stem().wstring(); // theme_XXXXXX
    std::filesystem::path ext = base.extension();
    for (int i = 2; i <= 9999; ++i) {
        std::filesystem::path cand = dir / (stem + L"_" + std::to_wstring(i) + ext.wstring());
        if (!std::filesystem::exists(cand, ec) || ec) return cand;
        ec.clear();
    }
    return base;
}

static bool WriteThemeFile(const std::wstring& root, const ThemeColors& theme, std::wstring* outFileId) {
    if (outFileId) outFileId->clear();
    if (!kThemeUseThemeFiles) return false;
    if (root.empty()) return false;
    auto themeRoot = ThemeRootPath(root);
    if (themeRoot.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(themeRoot, ec);
    if (ec) return false;

    const std::wstring toneId = theme::ThemeToneIdHexForFile(theme);
    std::filesystem::path path = AllocUniqueThemeFilePathByIdHex(root, toneId);
    if (path.empty()) return false;

    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"format\": \"pdf_note_theme_v1\",\n";
    oss << "  \"tone_id\": \"" << WideToUTF8(toneId) << "\",\n";
    theme::WriteThemeObject(oss, "  ", theme);
    oss << "}\n";
    std::string data = oss.str();
    std::wstring err;
    if (!workspace_config::AtomicWriteUtf8WithWorkspaceDirs(path, data, std::filesystem::path(root), &err)) return false;
    if (outFileId) *outFileId = path.filename().wstring();
    return true;
}

static bool ReadThemeFile(const std::filesystem::path& path,
                          const std::vector<ThemeColors>& fallbackCatalog,
                          ThemeColors& out,
                          std::wstring* outReason) {
    if (outReason) outReason->clear();
    std::wstring fileToneId;
    if (!theme::TryParseThemeIdHexFromFileId(path.filename().wstring(), &fileToneId)) {
        if (outReason) *outReason = localization::Text(L"theme.file_name_invalid");
        return false;
    }
    std::wstring readErr;
    std::string json;
    if (!utf8_file::ReadLimited(path, kMaxThemeFileBytes, &json, &readErr)) {
        if (outReason) *outReason = localization::Format(L"theme.file_read_failed", {{L"ERROR", readErr}});
        return false;
    }

    // Verify it's our theme file.
    auto fmt = ParseJsonStringField(json, "format");
    if (!fmt) {
        if (kThemeRequireFormatTag) {
            if (outReason) *outReason = localization::Text(L"theme.format_missing");
            return false;
        }
    } else if (*fmt != "pdf_note_theme_v1") {
        if (outReason) *outReason = localization::Text(L"theme.format_invalid");
        return false;
    }

    auto tone = ParseJsonStringField(json, "tone_id");
    if (!tone) {
        if (outReason) *outReason = localization::Text(L"theme.tone_id_missing");
        return false;
    }
    std::wstring toneW = UTF8ToWide(*tone);
    if (!toneW.empty() && toneW[0] == L'#') toneW.erase(0, 1);
    if (!theme::TryParseThemeToneHex(toneW, nullptr)) {
        if (outReason) *outReason = localization::Text(L"theme.tone_id_invalid");
        return false;
    }
    for (auto& ch : toneW) {
        if (ch >= L'a' && ch <= L'f') ch = static_cast<wchar_t>(ch - L'a' + L'A');
    }
    if (toneW != fileToneId) {
        if (outReason) *outReason = localization::Text(L"theme.tone_id_filename_mismatch");
        return false;
    }

    ThemeColors t = fallbackCatalog.empty() ? ThemeColors{} : fallbackCatalog.front();
    if (!theme::ParseThemeBlock(json, t)) {
        if (outReason) *outReason = localization::Text(L"theme.json_parse_failed");
        return false;
    }

    if (t.name.empty()) {
        if (outReason) *outReason = localization::Text(L"theme.name_empty");
        return false;
    }
    if (t.name.size() > 200 || t.nameJp.size() > 200) {
        if (outReason) *outReason = localization::Text(L"theme.name_too_long");
        return false;
    }
    out = std::move(t);
    return true;
}

static std::vector<std::wstring> ListThemeFileIds(const std::wstring& root) {
    std::vector<std::wstring> out;
    auto themeRoot = ThemeRootPath(root);
    if (themeRoot.empty()) return out;
    std::error_code ec;
    if (!std::filesystem::exists(themeRoot, ec) || ec) return out;
    for (auto it = std::filesystem::directory_iterator(themeRoot, ec);
         !ec && it != std::filesystem::directory_iterator(); ++it) {
        const auto& entry = *it;
        if (entry.is_symlink(ec)) { ec.clear(); continue; }
        if (!entry.is_regular_file(ec) || ec) { ec.clear(); continue; }
        const auto p = entry.path();
        if (!theme::TryParseThemeAccentFromFileName(p.filename().wstring(), nullptr)) continue;
        std::wstring id = p.filename().wstring();
        if (!theme::IsSafeThemeFileId(id)) continue;
        out.push_back(std::move(id));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

static void UpdateNoteBgColorFromConfig() {
    g_config.noteBgSource = workspace_config_json::NormalizeNoteBgSource(g_config.noteBgSource);
    if (g_config.noteBgSource == L"theme_current") {
        g_noteBgColor = g_theme.noteBg;
        return;
    }
    if (g_config.noteBgSource == L"theme_named") {
        if (!g_config.noteBgThemeName.empty()) {
            if (const ThemeColors* t = theme::FindThemeById(g_themeCatalog, g_config.noteBgThemeName)) {
                g_noteBgColor = t->noteBg;
                return;
            }
        }
        g_noteBgColor = g_theme.noteBg;
        return;
    }
    g_noteBgColor = g_config.noteBgColor;
}

bool LoadThemeConfig(const std::wstring& root) {
    g_themeCatalog = DefaultThemeCatalog();
    // Restore a non-file "default" tone entry (used to disable owner-draw UI).
    {
        const ThemeColors sysDefault = MakeSystemDefaultTone();
        bool hasDefault = false;
        for (const auto& t : g_themeCatalog) {
            if (t.name == sysDefault.name) { hasDefault = true; break; }
        }
        if (!hasDefault) {
            g_themeCatalog.insert(g_themeCatalog.begin(), sysDefault);
        }
    }
    // Ensure "default" exists and sort by the requested display order.
    {
        const ThemeColors sysDefault = MakeSystemDefaultTone();
        bool hasDefault = false;
        for (const auto& t : g_themeCatalog) {
            if (t.name == sysDefault.name) { hasDefault = true; break; }
        }
        if (!hasDefault) {
            g_themeCatalog.insert(g_themeCatalog.begin(), sysDefault);
        }
    }
    theme::SortThemeCatalogByHex(g_themeCatalog);
    g_themeName = g_themeCatalog.empty() ? L"" : g_themeCatalog.front().name;
    g_themeCurrentFile.clear();
    g_themeVerified.clear();
    if (root.empty()) {
        g_theme = g_themeCatalog.front();
        UpdateNoteBgColorFromConfig();
        ui::RebuildThemeBrushes();
        return false;
    }

    EnsureThemeManualFile(root);

    std::filesystem::path desired = ThemeConfigPath(root);
    std::filesystem::path path = desired;
    std::string json;
    {
        std::wstring readErr;
        (void)utf8_file::ReadLimited(path, kMaxThemeConfigBytes, &json, &readErr);
    }
    if (!json.empty()) {
        if (auto current = ParseJsonStringField(json, "current_file")) {
            g_themeCurrentFile = UTF8ToWide(*current);
        }
        g_themeVerified = theme::ParseVerifiedThemes(json);
    }

    // Validate verified metadata cheaply (existence + size/mtime). Do not parse theme contents here.
    {
        std::vector<VerifiedThemeMeta> kept;
        kept.reserve(g_themeVerified.size());
        for (const auto& v : g_themeVerified) {
            if (v.file.empty()) continue;
            auto p = ThemeFilePathFromId(root, v.file);
            std::uint64_t sz = 0;
            std::int64_t mt = 0;
            if (!TryGetFileMeta(p, &sz, &mt)) continue;
            if (v.size != 0 && v.mtimeMs != 0) {
                if (v.size != sz || v.mtimeMs != mt) continue;
            }
            VerifiedThemeMeta vv = v;
            vv.size = sz;
            vv.mtimeMs = mt;
            kept.push_back(std::move(vv));
        }
        g_themeVerified = std::move(kept);
    }

    // Ensure theme directory exists.
    {
        auto themeRoot = ThemeRootPath(root);
        std::error_code ec2;
        std::filesystem::create_directories(themeRoot, ec2);
    }

    // Enumerate theme files. Built-in themes are embedded; do not auto-generate theme_*.json.
    std::vector<std::wstring> themeFiles = ListThemeFileIds(root);

    // Build catalog entries for theme files without parsing theme contents (use cached meta if verified).
    // Built-in themes always stay in the catalog (embedded).
    if (!themeFiles.empty()) {
        ThemeColors base = DefaultThemeCatalog().empty() ? ThemeColors{} : DefaultThemeCatalog().front();
        std::vector<ThemeColors> out = g_themeCatalog;
        out.reserve(out.size() + themeFiles.size());
        for (const auto& id : themeFiles) {
            if (theme::FindThemeById(out, id)) continue;
            ThemeColors t = base;
            t.name = id;     // id = file name (theme_XXXXXX.json...)
            t.nameJp.clear();
            std::wstring hex6;
            if (theme::TryParseThemeIdHexFromFileId(id, &hex6) && !hex6.empty()) {
                t.nameJp = hex6; // placeholder until verified cache fills
                unsigned int v = 0;
                if (theme::TryParseThemeToneHex(hex6, &v)) {
                    t.accent = RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
                }
            }
            if (auto* v = FindVerifiedMetaByFile(id)) {
                // Use cached display names/colors for menus; the real theme is parsed on demand.
                if (!v->displayNameJp.empty()) t.nameJp = v->displayNameJp;
                else if (!v->displayName.empty()) t.nameJp = v->displayName;
                t.noteBg = v->noteBg;
                t.accent = v->accent;
            }
            out.push_back(std::move(t));
        }
        g_themeCatalog = std::move(out);
    }
    theme::SortThemeCatalogByHex(g_themeCatalog);

    // Decide current theme id.
    if (g_themeCurrentFile.empty() || !theme::FindThemeById(g_themeCatalog, g_themeCurrentFile)) {
        const std::wstring defId = DefaultThemeFileId();
        if (!defId.empty() && theme::FindThemeById(g_themeCatalog, defId)) {
            g_themeCurrentFile = defId;
        } else if (!g_themeCatalog.empty()) {
            g_themeCurrentFile = g_themeCatalog.front().name;
        }
    }

    g_themeName = g_themeCurrentFile;
    g_themeLastDisplayEn.clear();
    g_themeLastDisplayJp.clear();
    bool applied = ApplyThemeByName(g_themeName, nullptr, /*persist=*/false);
    if (!applied) {
        // Prefer default theme on startup failure.
        const std::wstring defId = DefaultThemeFileId();
        if (!defId.empty() && theme::FindThemeById(g_themeCatalog, defId)) {
            g_themeLastDisplayEn.clear();
            g_themeLastDisplayJp.clear();
            applied = ApplyThemeByName(defId, nullptr, /*persist=*/false);
            if (applied) {
                g_themeCurrentFile = defId;
                g_themeName = defId;
            }
        }

        // Otherwise fall back to the first theme that can be loaded.
        if (!applied) {
            for (const auto& t : g_themeCatalog) {
                g_themeLastDisplayEn.clear();
                g_themeLastDisplayJp.clear();
                if (ApplyThemeByName(t.name, nullptr, /*persist=*/false)) {
                    g_themeCurrentFile = t.name;
                    g_themeName = t.name;
                    applied = true;
                    break;
                }
            }
        }
    }

    bool needWrite = (path != desired) || json.empty() || !applied;
    if (applied) {
        // Treat startup apply as a "reference": update verified cache lightly (no sha256).
        if (UpdateVerifiedMetaLightweight(root, g_themeCurrentFile, g_theme)) {
            needWrite = true;
        }
    } else {
        // If even the fallback failed, keep current_file empty to avoid looping on a bad id.
        g_themeCurrentFile.clear();
        g_themeName.clear();
        needWrite = true;
    }

    if (needWrite) {
        (void)theme::WriteThemeConfig(desired, root, g_themeCurrentFile, g_themeVerified);
    }
    return true;
}

struct ThemeRetryFingerprint {
    bool exists = false;
    std::string sha256;
};

static std::optional<ThemeRetryFingerprint> CaptureThemeRetryFingerprint(
    const std::filesystem::path& path) {
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) return std::nullopt;
    if (!exists) return ThemeRetryFingerprint{};
    if (!std::filesystem::is_regular_file(path, ec) || ec) return std::nullopt;
    const auto id = clrop::ComputePdfId(path.wstring());
    if (id.sha256.empty()) return std::nullopt;
    return ThemeRetryFingerprint{true, id.sha256};
}

static void RememberFailedThemeApply(const std::wstring& name,
                                     const std::filesystem::path& configPath,
                                     const std::filesystem::path& themePath,
                                     const std::string& configData,
                                     const std::vector<VerifiedThemeMeta>& verified,
                                     const std::wstring& previousName,
                                     const std::wstring& error,
                                     HWND owner) {
    const auto configBefore = CaptureThemeRetryFingerprint(configPath);
    const auto themeBefore = themePath.empty()
        ? std::optional<ThemeRetryFingerprint>(ThemeRetryFingerprint{})
        : CaptureThemeRetryFingerprint(themePath);
    const std::wstring workspace = g_workspaceRoot;
    pending_write_retry::Attempt attempt;
    attempt.key = L"theme:" + workspace + L":" + name;
    attempt.operation = localization::Text(L"write_retry.theme");
    attempt.targetPath = configPath.wstring();
    attempt.content = UTF8ToWide(configData);
    attempt.error = error;
    attempt.retry = [name, configPath, themePath, configData, verified,
                     previousName, workspace, configBefore, themeBefore](std::wstring& retryError) {
        const auto configNow = CaptureThemeRetryFingerprint(configPath);
        const auto themeNow = themePath.empty()
            ? std::optional<ThemeRetryFingerprint>(ThemeRetryFingerprint{})
            : CaptureThemeRetryFingerprint(themePath);
        if (g_workspaceRoot != workspace || g_themeName != previousName ||
            !configBefore || !configNow || !themeBefore || !themeNow ||
            configBefore->exists != configNow->exists ||
            configBefore->sha256 != configNow->sha256 ||
            themeBefore->exists != themeNow->exists ||
            themeBefore->sha256 != themeNow->sha256) {
            retryError = localization::Text(L"write_retry.target_changed");
            return pending_write_retry::Result::Conflict;
        }
        if (!workspace_config::AtomicWriteUtf8WithWorkspaceDirs(configPath, configData,
                                               std::filesystem::path(workspace), &retryError)) {
            return pending_write_retry::Result::Failed;
        }
        g_themeVerified = verified;
        if (!ApplyThemeByName(name, g_hMainWnd, false)) {
            retryError = localization::Text(L"write_retry.theme_apply_failed");
            return pending_write_retry::Result::Failed;
        }
        return pending_write_retry::Result::Saved;
    };
    pending_write_retry::Remember(owner, std::move(attempt));
}

static bool ApplyThemeByNameImpl(const std::wstring& name, HWND owner, bool persist, bool applyUi) {
    // File-based theme: name is a file id like theme_00AA7B.json
    if (!g_workspaceRoot.empty()) {
        auto path = ThemeFilePathFromId(g_workspaceRoot, name);
        if (!path.empty() && theme::TryParseThemeAccentFromFileName(path.filename().wstring(), nullptr)) {
            ThemeColors parsed = DefaultThemeCatalog().empty() ? ThemeColors{} : DefaultThemeCatalog().front();
            std::wstring reason;
            if (!ReadThemeFile(path, DefaultThemeCatalog(), parsed, &reason)) {
                static std::wstring s_warnWs;
                static std::set<std::wstring> s_warnedFiles;
                if (s_warnWs != g_workspaceRoot) {
                    s_warnWs = g_workspaceRoot;
                    s_warnedFiles.clear();
                }
                if (!s_warnedFiles.count(name)) {
                    s_warnedFiles.insert(name);
                    std::wstring msg = localization::Text(L"core.app.e6bfff5e1ba3");
                    msg += path.wstring();
                    if (!reason.empty()) msg += L"\n\n" + reason;
                    ShowConfigurationMessage(nullptr, localization::Text(L"core.app.da55a5e33423"),
                                             msg, SoftNoticeKind::Warning);
                }

                RemoveVerifiedMetaByFile(name);
                if (!g_workspaceRoot.empty()) {
                    (void)theme::WriteThemeConfig(ThemeConfigPath(g_workspaceRoot), g_workspaceRoot,
                                           g_themeCurrentFile.empty() ? g_themeName : g_themeCurrentFile,
                                           g_themeVerified);
                }
                return false;
            }

            const ThemeColors baseTheme = parsed;
            ThemeColors appliedTheme = theme::ApplyToneVariant(baseTheme, g_config.toneVariant);

            const std::wstring displayEn = baseTheme.name;
            const std::wstring displayJp = baseTheme.nameJp;
            // Keep stable id as ThemeColors.name (file id), and keep a display label in nameJp.
            appliedTheme.name = name;
            appliedTheme.nameJp = displayJp.empty() ? displayEn : displayJp;
            // Update verified meta only when the user explicitly applies/persists (or when we need to evict bad entries).
            if (persist) {
                VerifiedThemeMeta v;
                v.file = name;
                v.displayName = displayEn;
                v.displayNameJp = displayJp;
                v.accent = baseTheme.accent;
                v.noteBg = baseTheme.noteBg;
                std::uint64_t sz = 0;
                std::int64_t mt = 0;
                if (TryGetFileMeta(path, &sz, &mt)) {
                    v.size = sz;
                    v.mtimeMs = mt;
                }
                const VerifiedThemeMeta* existing = FindVerifiedMetaByFile(name);
                bool needSha = true;
                if (existing && !existing->sha256.empty() && v.size > 0 && v.mtimeMs > 0) {
                    if (existing->size == v.size && existing->mtimeMs == v.mtimeMs) {
                        v.sha256 = existing->sha256;
                        needSha = false;
                    }
                }
                if (needSha) {
                    // Compute sha256 (small files; called only when needed).
                    clrop::PdfId id = clrop::ComputePdfId(path.wstring());
                    if (!id.sha256.empty()) v.sha256 = id.sha256;
                }

                auto candidateVerified = g_themeVerified;
                auto existingCandidate = std::find_if(candidateVerified.begin(), candidateVerified.end(),
                    [&](const VerifiedThemeMeta& item) { return item.file == name; });
                if (existingCandidate != candidateVerified.end()) {
                    *existingCandidate = v;
                } else {
                    candidateVerified.push_back(std::move(v));
                }
                const auto configPath = ThemeConfigPath(g_workspaceRoot);
                std::wstring saveError;
                std::string saveData;
                if (!theme::WriteThemeConfig(configPath, g_workspaceRoot, name, candidateVerified,
                                      &saveError, &saveData)) {
                    RememberFailedThemeApply(name, configPath, path, saveData,
                                             candidateVerified, g_themeName, saveError, owner);
                    return false;
                }
                g_themeVerified = std::move(candidateVerified);
            }
            g_themeLastDisplayEn = displayEn;
            g_themeLastDisplayJp = displayJp;
            g_theme = appliedTheme;
            g_themeName = name;
            g_themeCurrentFile = name;
            g_config.ownerDrawUi = (g_themeName != L"default");
            UpdateNoteBgColorFromConfig();
            ui::RebuildThemeBrushes();
            if (applyUi) ApplyThemeToUI(owner);
            return true;
        }
    }

    // Fallback: in-memory catalog (non-file themes).
    const ThemeColors* picked = theme::FindThemeById(g_themeCatalog, name);
    if (!picked) {
        if (g_themeCatalog.empty()) return false;
        picked = &g_themeCatalog.front();
    }
    {
        const ThemeColors baseTheme = *picked;
        ThemeColors appliedTheme = baseTheme;
        const bool isColorVisionTheme = baseTheme.name == L"cvd_red_green" ||
                                        baseTheme.name == L"cvd_blue_yellow" ||
                                        baseTheme.name == L"cvd_monochrome";
        if (baseTheme.name != L"default" && !isColorVisionTheme) {
            appliedTheme = theme::ApplyToneVariant(baseTheme, g_config.toneVariant);
        }
        if (persist && !g_workspaceRoot.empty()) {
            const auto configPath = ThemeConfigPath(g_workspaceRoot);
            std::wstring saveError;
            std::string saveData;
            if (!theme::WriteThemeConfig(configPath, g_workspaceRoot, name, g_themeVerified,
                                  &saveError, &saveData)) {
                RememberFailedThemeApply(name, configPath, {}, saveData,
                                         g_themeVerified, g_themeName, saveError, owner);
                return false;
            }
        }
        g_theme = appliedTheme;
    }
    g_themeName = name;
    g_config.ownerDrawUi = (g_themeName != L"default");
    g_themeCurrentFile = name;
    UpdateNoteBgColorFromConfig();
    ui::RebuildThemeBrushes();
    if (applyUi) {
        ApplyThemeToUI(owner);
    }
    return true;
}

bool ApplyThemeByName(const std::wstring& name, HWND owner, bool persist) {
    return ApplyThemeByNameImpl(name, owner, persist, true);
}

bool ApplyThemeByNameForSettingsBatch(const std::wstring& name, HWND owner, bool persist) {
    return ApplyThemeByNameImpl(name, owner, persist, false);
}

static std::wstring SanitizeThemeId(const std::wstring& raw) {
    std::wstring s = TrimWhitespace(raw);
    std::wstring out;
    out.reserve(s.size());
    bool lastWasUnderscore = false;
    for (wchar_t ch : s) {
        wchar_t c = ch;
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        bool ok = (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_';
        if (!ok) {
            if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') {
                if (!out.empty() && !lastWasUnderscore) {
                    out.push_back(L'_');
                    lastWasUnderscore = true;
                }
            }
            continue;
        }
        out.push_back(c);
        lastWasUnderscore = (c == L'_');
        if (out.size() >= 48) break;
    }
    while (!out.empty() && out.back() == L'_') out.pop_back();
    if (out.empty()) out = L"theme";
    return out;
}

bool CreateThemeFromCurrent(HWND owner,
                            const std::wstring& displayName,
                            std::wstring* outThemeId,
                            std::wstring* err) {
    if (outThemeId) outThemeId->clear();
    if (err) err->clear();

    if (g_workspaceRoot.empty()) {
        if (err) *err = localization::Text(L"core.app.55c168692754");
        return false;
    }
    std::wstring label = TrimWhitespace(displayName);
    if (label.empty()) {
        if (err) *err = localization::Text(L"core.app.1f9532faff88");
        return false;
    }

    std::wstring baseId = SanitizeThemeId(label);
    std::wstring cand = baseId;
    if (cand.size() > 44) cand.resize(44);

    int idx = 2;
    while (theme::FindThemeById(g_themeCatalog, cand)) {
        cand = baseId;
        if (cand.size() > 40) cand.resize(40);
        cand += L"_" + std::to_wstring(idx++);
        if (idx > 9999) {
            if (err) *err = localization::Text(L"core.app.1827139f4f17");
            return false;
        }
    }

    ThemeColors t = g_theme;
    t.name = cand;
    t.nameJp = label;

    std::wstring fileId;
    if (kThemeUseThemeFiles && !g_workspaceRoot.empty()) {
        if (!WriteThemeFile(g_workspaceRoot, t, &fileId) || fileId.empty()) {
            if (err) *err = localization::Text(L"core.app.900e2c9b810f");
            return false;
        }
    } else {
        if (err) *err = localization::Text(L"core.app.74797603cd0e");
        return false;
    }

    // Add a placeholder catalog entry (display name comes from the file content; id is the file name).
    {
        ThemeColors entry = DefaultThemeCatalog().empty() ? ThemeColors{} : DefaultThemeCatalog().front();
        entry.name = fileId;
        entry.nameJp = label;
        entry.accent = t.accent;
        entry.noteBg = t.noteBg;
        size_t idxExisting = static_cast<size_t>(-1);
        for (size_t i = 0; i < g_themeCatalog.size(); ++i) {
            if (g_themeCatalog[i].name == fileId) { idxExisting = i; break; }
        }
        if (idxExisting != static_cast<size_t>(-1)) g_themeCatalog[idxExisting] = entry;
        else g_themeCatalog.push_back(std::move(entry));
    }

    if (!ApplyThemeByName(fileId, owner, /*persist=*/true)) {
        if (err) *err = localization::Text(L"core.app.c1d4688a7531");
        return false;
    }
    if (outThemeId) *outThemeId = fileId;
    return true;
}
