#include "core/app_core.h"

#include "core/atomic_write.h"
#include "core/config_json_values.h"
#include "core/fault_injection.h"
#include "core/json_fields.h"
#include "core/json_string.h"
#include "core/localization.h"
#include "core/path_safety.h"
#include "core/preview_trace.h"
#include "core/setup_json_policy.h"
#include "core/text_encoding.h"
#include "core/ui_notify.h"
#include "core/utf8_file_read.h"
#include "core/workspace_layout.h"
#include "diagnostics/normal_operations.h"
#include "lecture_order/priority_policy.h"
#include "workspace/managed_config_write.h"
#include "workspace/setup_workspace_path.h"
#include "workspace/workspace_config_json.h"
#include "workspace/workspace_write_lock.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

using config_json_values::ParseJsonIntField;
using json_fields::FindJsonFieldValueRange;
using json_fields::ParseJsonArrayElements;
using json_fields::ParseJsonStringArrayField;
using json_fields::ParseJsonStringField;
using json_fields::ParseJsonStringToken;
using json_fields::ParseJsonValueLite;
using json_fields::ReplaceOrInsertJsonArrayField;
using json_fields::ReplaceOrInsertJsonStringField;
using json_fields::SkipJsonWhitespace;

static constexpr std::uint64_t kMaxSetupJsonBytes = 256ull * 1024ull;   // DoS guard

namespace {
static std::wstring g_pendingStartupNoticeText;
static SoftNoticeKind g_pendingStartupNoticeKind = SoftNoticeKind::Info;
}

static void QueuePendingStartupNotice(const std::wstring& text, SoftNoticeKind kind) {
    g_pendingStartupNoticeText = text;
    g_pendingStartupNoticeKind = kind;
}

static std::string ReadTextFileUtf8(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return {};
    ifs.seekg(0, std::ios::end);
    std::streamsize size = ifs.tellg();
    ifs.seekg(0, std::ios::beg);
    std::string buf(static_cast<size_t>(size), '\0');
    ifs.read(buf.data(), size);
    if (buf.size() >= 3 && static_cast<unsigned char>(buf[0]) == 0xEF &&
        static_cast<unsigned char>(buf[1]) == 0xBB && static_cast<unsigned char>(buf[2]) == 0xBF) {
        buf.erase(0, 3);
    }
    return text_encoding::DecodeUtf8Strict(buf).has_value() ? buf : std::string{};
}

[[nodiscard]] static std::filesystem::path QuarantineCorruptSetupJson(const std::filesystem::path& exeDir,
                                                                    const std::filesystem::path& setup) {
    // Startup owns this operation: rename only a local setup beside the exe.
    // No copy/delete fallback, directory creation, or replacement of old recovery
    // files. An empty result leaves the source in place for the startup warning.
    try {
        if (!exeDir.is_absolute() || !setup.is_absolute() ||
            IsUncPath(exeDir) || IsUncPath(setup)) return {};
        const auto dir = exeDir.lexically_normal();
        const auto source = setup.lexically_normal();
        if (source.parent_path() != dir || source.filename().empty()) return {};
        for (auto ancestor = dir; !ancestor.empty(); ancestor = ancestor.parent_path()) {
            DWORD attrs = INVALID_FILE_ATTRIBUTES;
            if (!TryGetPathAttributesWin32(ancestor, &attrs) ||
                (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
                (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return {};
            if (ancestor == ancestor.parent_path()) break;
        }
        DWORD attrs = INVALID_FILE_ATTRIBUTES;
        if (!TryGetPathAttributesWin32(source, &attrs) ||
            (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) return {};
        const auto sourceWin32 = ToExtendedWin32PathIfAbsoluteLocal(source);
        const auto name = source.filename().wstring() + L".unreadable";
        for (unsigned int index = 0; index <= 999; ++index) {
            auto dest = dir / (index == 0 ? name : name + L"." + std::to_wstring(index));
            const auto destWin32 = ToExtendedWin32PathIfAbsoluteLocal(dest);
            // The rename itself decides collisions, including concurrent creators.
            // Omitting REPLACE_EXISTING and COPY_ALLOWED preserves both originals.
            if (MoveFileExW(sourceWin32.c_str(), destWin32.c_str(), MOVEFILE_WRITE_THROUGH)) return dest;
            const DWORD error = GetLastError();
            if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) return {};
        }
    } catch (const std::exception&) {
        return {};
    }
    return {};
}

static bool SetupJsonHasUnknownTopLevelFields(const std::string& json,
                                               std::vector<std::string>* outUnknown = nullptr) {
    if (outUnknown) outUnknown->clear();
    bool found = false;
    for (const auto& key : json_fields::CollectTopLevelJsonObjectKeys(json)) {
        if (setup_json_policy::IsKnownTopLevelField(key)) continue;
        found = true;
        if (outUnknown) outUnknown->push_back(key);
    }
    return found;
}

static std::wstring SetupJsonAutoUpdateBlockedReason(
    setup_json_policy::AutoUpdateDecision decision,
    const std::wstring& readErr = L"",
    const std::vector<std::string>& unknownFields = {}) {
    switch (decision) {
    case setup_json_policy::AutoUpdateDecision::Allow:
        return L"";
    case setup_json_policy::AutoUpdateDecision::BlockReadFailure:
        return readErr.empty()
                   ? localization::Text(L"setup.auto_update.read_failed")
                   : localization::Format(L"setup.auto_update.read_failed_detail", {{L"ERROR", readErr}});
    case setup_json_policy::AutoUpdateDecision::BlockInvalidJson:
        return localization::Text(L"setup.auto_update.invalid_json");
    case setup_json_policy::AutoUpdateDecision::BlockMissingWorkspaceRoot:
        return localization::Text(L"setup.auto_update.workspace_root_missing");
    case setup_json_policy::AutoUpdateDecision::BlockUnknownTopLevelField: {
        std::wstring reason = localization::Text(L"setup.auto_update.unknown_fields");
        const size_t limit = std::min<size_t>(unknownFields.size(), 8);
        for (size_t i = 0; i < limit; ++i) {
            reason += L"\n- " + UTF8ToWide(unknownFields[i]);
        }
        if (unknownFields.size() > limit) reason += L"\n- ...";
        return reason;
    }
    }
    return localization::Text(L"setup.auto_update.blocked");
}

static setup_json_policy::AutoUpdateDecision ResolveSetupJsonAutoUpdateDecision(
    bool readOk,
    const std::string& json,
    const std::optional<std::string>& workspaceRoot,
    std::vector<std::string>* outUnknownFields = nullptr) {
    if (outUnknownFields) outUnknownFields->clear();
    if (!readOk) {
        return setup_json_policy::AutoUpdateDecision::BlockReadFailure;
    }
    const bool validJson = json_fields::IsSyntacticallyValidJsonLite(json);
    std::vector<std::string> unknownFields;
    const bool hasUnknown = validJson && SetupJsonHasUnknownTopLevelFields(json, &unknownFields);
    if (outUnknownFields) *outUnknownFields = unknownFields;
    return setup_json_policy::ResolveAutoUpdateDecision(
        readOk, validJson, workspaceRoot.has_value(), hasUnknown);
}

static bool ReadExistingSetupJsonForAutoUpdate(const std::filesystem::path& setup,
                                               std::string* outJson,
                                               std::wstring* outBlockedReason) {
    if (outJson) outJson->clear();
    if (outBlockedReason) outBlockedReason->clear();
    std::wstring readErr;
    std::string json;
    const bool readOk = utf8_file::ReadLimited(setup, kMaxSetupJsonBytes, &json, &readErr);
    const auto workspaceRoot = readOk ? ParseJsonStringField(json, "workspaceRoot")
                                      : std::optional<std::string>{};
    std::vector<std::string> unknownFields;
    const auto decision = ResolveSetupJsonAutoUpdateDecision(
        readOk, json, workspaceRoot, &unknownFields);
    if (!setup_json_policy::AllowsAutoUpdate(decision)) {
        if (outBlockedReason) {
            *outBlockedReason = SetupJsonAutoUpdateBlockedReason(decision, readErr, unknownFields);
        }
        return false;
    }
    if (outJson) *outJson = std::move(json);
    return true;
}

static std::filesystem::path DefaultWorkspaceRootPath(const std::filesystem::path& exeDir) {
    return exeDir / L"workspace";
}

static std::filesystem::path ResolveSetupJsonPath(const std::filesystem::path& exeDir) {
    return exeDir / L"pdf_note_workspace_setup.json";
}

// Keep the former name readable during the one-way migration.  Never remove it:
// an older installed app may still rely on it, and preserving it avoids losing a
// user's last known-good setup if the new file cannot be written.
static std::filesystem::path LegacySetupJsonPath(const std::filesystem::path& exeDir) {
    return exeDir / L"pdf_workspace_setup.json";
}

static std::optional<std::filesystem::path> CurrentExecutableDirectoryForSetup() {
    std::vector<wchar_t> buffer(512, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) return std::nullopt;
        if (length < buffer.size() - 1) {
            return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path();
        }
        if (buffer.size() >= 32768) return std::nullopt;
        buffer.resize(buffer.size() * 2, L'\0');
    }
}

static bool ValidateSetupJsonForWrite(const std::string& json) {
    if (!json_fields::IsSyntacticallyValidJsonLite(json)) return false;
    const auto workspaceRoot = ParseJsonStringField(json, "workspaceRoot");
    std::vector<std::string> unknownFields;
    const auto decision = ResolveSetupJsonAutoUpdateDecision(
        true, json, workspaceRoot, &unknownFields);
    return setup_json_policy::AllowsAutoUpdate(decision);
}

static bool AtomicWriteSetupJsonIfValid(const std::filesystem::path& setup,
                                        const std::string& json,
                                        std::wstring* outErr = nullptr,
                                        const std::filesystem::path& workspaceRoot = {}) {
    if (outErr) outErr->clear();
    if (!ValidateSetupJsonForWrite(json)) {
        if (outErr) *outErr = L"setup.json として安全に保存できない内容です。";
        return false;
    }
    auto observationRoot = workspaceRoot;
    if (observationRoot.empty()) if (const auto configured = ParseJsonStringField(json, "workspaceRoot")) {
        observationRoot = UTF8ToWide(*configured);
        if (observationRoot.is_relative()) observationRoot = setup.parent_path() / observationRoot;
    }
    write_checks::NormalOperation observation(observationRoot, setup);
    std::wstring err;
    if (!atomic_write::AtomicWriteUtf8(setup, json, /*preferredTempDir=*/setup.parent_path(), &err)) {
        if (outErr) *outErr = err;
        return false;
    }
    std::wstring readErr;
    std::string reread;
    if (!utf8_file::ReadLimited(setup, kMaxSetupJsonBytes, &reread, &readErr) || reread != json ||
        !ValidateSetupJsonForWrite(reread)) {
        if (outErr) {
            *outErr = readErr.empty() ? L"setup.json の保存後検証に失敗しました。"
                                      : L"setup.json の保存後検証に失敗しました: " + readErr;
        }
        return false;
    }
    observation.Success();
    return true;
}


static bool WriteSetupJsonFile(const std::filesystem::path& setup,
                              const std::filesystem::path& exeDir,
                              const std::filesystem::path& workspaceRoot) {
    const auto storedRoot = setup_workspace_path::ForStorage(exeDir, workspaceRoot);
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"workspaceRootMode\": \"" << storedRoot.Mode() << "\",\n";
    oss << "  \"workspaceRoot\": \"" << json_string::Escape(WideToUTF8(storedRoot.path.wstring())) << "\",\n";
    oss << "  \"tempExternalLectureDirs\": [],\n";
    oss << DefaultAnnotToolUiSetupJsonFields();
    oss << "}\n";
    std::string json = oss.str();
    SaveOperationGuard guard;
    std::wstring err;
    return AtomicWriteSetupJsonIfValid(setup, json, &err, workspaceRoot);
}

static std::wstring ToExtendedWin32PathIfAbsolute(const std::filesystem::path& p) {
    std::wstring s = p.wstring();
    if (s.empty()) return s;
    if (s.rfind(L"\\\\?\\", 0) == 0) return s;
    if (s.size() >= 2 && s[1] == L':') {
        return L"\\\\?\\" + s;
    }
    if (s.rfind(L"\\\\", 0) == 0) {
        // UNC: \\server\share -> \\?\UNC\server\share
        return L"\\\\?\\UNC\\" + s.substr(2);
    }
    return s;
}

static bool TryWriteTempDeleteOnCloseFileInDir(const std::filesystem::path& dir, std::wstring* outErr) {
    if (outErr) outErr->clear();
    if (dir.empty()) {
        if (outErr) *outErr = L"invalid directory path";
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || ec || !std::filesystem::is_directory(dir, ec) || ec) {
        if (outErr) *outErr = L"directory not found";
        return false;
    }

    DWORD pid = GetCurrentProcessId();
    for (int i = 0; i < 16; ++i) {
        FILETIME ft{};
        GetSystemTimeAsFileTime(&ft);
        uint64_t ts = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | static_cast<uint64_t>(ft.dwLowDateTime);
        std::wstring name = L".__perm_test__" + std::to_wstring(pid) + L"_" + std::to_wstring(ts) +
                            L"_" + std::to_wstring(i) + L".tmp";
        std::filesystem::path testPath = dir / name;
        std::wstring openPath = ToExtendedWin32PathIfAbsolute(testPath);
        HANDLE h = CreateFileW(openPath.c_str(),
                               GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr,
                               CREATE_NEW,
                               FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                               nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            return true;
        }
        DWORD e = GetLastError();
        if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) continue;
        if (outErr) *outErr = atomic_write::Win32ErrorMessage(e);
        return false;
    }
    if (outErr) *outErr = L"failed to create temp file (name collision)";
    return false;
}

static bool VerifySetupJsonStillExistsReadableImpl(const std::filesystem::path& setupPath, std::wstring* outErr) {
    if (outErr) outErr->clear();
    if (setupPath.empty()) {
        if (outErr) *outErr = L"invalid path";
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(setupPath, ec) || ec || !std::filesystem::is_regular_file(setupPath, ec) || ec) {
        if (outErr) *outErr = L"file not found";
        return false;
    }
    std::wstring openPath = ToExtendedWin32PathIfAbsolute(setupPath);
    HANDLE h = CreateFileW(openPath.c_str(),
                           GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr,
                           OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (outErr) *outErr = atomic_write::Win32ErrorMessage(GetLastError());
        return false;
    }
    CloseHandle(h);
    return true;
}

static bool g_hasPendingSetupJsonExistenceCheck = false;
static std::wstring g_pendingSetupJsonExistenceCheckPath;

std::optional<std::wstring> ConsumePendingSetupJsonExistenceCheckPath() {
    if (!g_hasPendingSetupJsonExistenceCheck || g_pendingSetupJsonExistenceCheckPath.empty()) return std::nullopt;
    g_hasPendingSetupJsonExistenceCheck = false;
    std::wstring out = g_pendingSetupJsonExistenceCheckPath;
    g_pendingSetupJsonExistenceCheckPath.clear();
    return out;
}

bool VerifySetupJsonStillExistsReadable(const std::filesystem::path& setupPath, std::wstring* outErr) {
    return VerifySetupJsonStillExistsReadableImpl(setupPath, outErr);
}

static bool EnsureDefaultSetupJson(const std::filesystem::path& exeDir,
                                   const std::filesystem::path& setup,
                                   std::wstring* outError) {
    std::error_code setupEc;
    if (std::filesystem::exists(setup, setupEc) && !setupEc) return true;
    if (setupEc) {
        if (outError) {
            *outError = L"setup.json の存在を確認できませんでした。\n\n" + setup.wstring() +
                        L"\n\n理由:\n" + UTF8ToWide(setupEc.message());
        }
        return false;
    }
    const std::filesystem::path legacy = LegacySetupJsonPath(exeDir);
    std::error_code legacyEc;
    if (std::filesystem::exists(legacy, legacyEc) && !legacyEc) {
        std::string legacyJson;
        std::wstring legacyReason;
        if (!ReadExistingSetupJsonForAutoUpdate(legacy, &legacyJson, &legacyReason) ||
            !AtomicWriteSetupJsonIfValid(setup, legacyJson, &legacyReason)) {
            if (outError) {
                *outError = L"旧 setup.json から新しい設定ファイルへ移行できませんでした。旧ファイルは変更していません。\n\n";
                *outError += L"旧ファイル:\n" + legacy.wstring();
                *outError += L"\n\n新ファイル:\n" + setup.wstring();
                if (!legacyReason.empty()) *outError += L"\n\n理由:\n" + legacyReason;
            }
            return false;
        }
        return true;
    }
    {
        std::wstring perr;
        if (!TryWriteTempDeleteOnCloseFileInDir(exeDir, &perr)) {
            if (outError) {
                *outError = L"setup.json を作成できません（exeファイルのあるフォルダに書き込みできません）。\n";
                *outError += L"この起動では setup.json の自動作成は行いません。\n";
                *outError += L"設定の一部が永続化されない可能性があります。\n\n";
                *outError += L"exeDir:\n" + exeDir.wstring();
                *outError += L"\n\nアクセス権・セキュリティ制御を確認してください。";
                *outError += L"\nまれにウイルス対策アルゴリズムが自動作成されたファイルをブロックすることがあります。";
                if (!perr.empty()) *outError += L"\n\n" + perr;
            }
            return false;
        }
    }
    std::filesystem::path root = DefaultWorkspaceRootPath(exeDir);
    std::error_code ec;
    if (!std::filesystem::exists(root, ec)) {
        std::filesystem::create_directories(root, ec);
    }
    if (ec || !std::filesystem::exists(root, ec)) {
        if (outError) {
            *outError = g_config.studentMode ? L"授業フォルダを作成できませんでした。\n"
                                             : L"上位項目フォルダを作成できませんでした。\n";
            *outError += L"この起動では setup.json の自動作成は行いません。\n";
            *outError += L"設定の一部が永続化されない可能性があります。\n\n";
            *outError += root.wstring();
            *outError += L"\n\nアクセス権・セキュリティ制御を確認してください。";
        }
        return false;
    }
    if (!WriteSetupJsonFile(setup, exeDir, root)) {
        if (outError) {
            *outError = L"setup.json の作成に失敗しました。\n";
            *outError += L"この起動では setup.json の自動作成は行いません。\n";
            *outError += L"設定の一部が永続化されない可能性があります。\n\n";
            *outError += setup.wstring();
            *outError += L"\n\nアクセス権・セキュリティ制御を確認してください。";
        }
        return false;
    }
    // Best-effort: remember for delayed verification on the main window.
    g_hasPendingSetupJsonExistenceCheck = true;
    g_pendingSetupJsonExistenceCheckPath = setup.wstring();
    std::filesystem::path wsjson = root / L"workspace.json";
    if (!std::filesystem::exists(wsjson, ec)) {
        WorkspaceConfig cfg = DefaultWorkspaceConfig();
        cfg.classesDir = root.filename().wstring();
        SaveWorkspaceConfig(root.wstring(), cfg);
    }
    return true;
}

static bool ReplaceOrInsertJsonStringFieldAfter(std::string& json,
                                                const std::string& key,
                                                const std::string& value,
                                                const std::string& anchorKey);
static bool ReplaceOrInsertJsonArrayFieldAfter(std::string& json,
                                               const std::string& key,
                                               const std::string& newArrayJson,
                                               const std::string& anchorKey);

bool ConsumePendingStartupNotice(std::wstring* outText, SoftNoticeKind* outKind) {
    if (g_pendingStartupNoticeText.empty()) return false;
    if (outText) *outText = g_pendingStartupNoticeText;
    if (outKind) *outKind = g_pendingStartupNoticeKind;
    g_pendingStartupNoticeText.clear();
    g_pendingStartupNoticeKind = SoftNoticeKind::Info;
    return true;
}

std::optional<std::wstring> LoadSetupWorkspaceRoot() {
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    if (!exeDir) {
        QueuePendingStartupNotice(L"実行ファイルのパス取得に失敗しました。", SoftNoticeKind::Error);
        return std::nullopt;
    }
    std::filesystem::path setup = ResolveSetupJsonPath(*exeDir);
    const std::filesystem::path defaultRoot = DefaultWorkspaceRootPath(*exeDir);
    std::wstring setupErr;
    if (!EnsureDefaultSetupJson(*exeDir, setup, &setupErr)) {
        if (setupErr.empty()) {
            setupErr = L"setup.json の作成に失敗しました。";
        }
        QueuePendingStartupNotice(setupErr, SoftNoticeKind::Error);
        return std::nullopt;
    }
    write_checks::NormalOperation setupRead(defaultRoot, setup, write_checks::Kind::SetupRead, setup);
    setupRead.Failure(ERROR_INVALID_DATA);
    std::wstring readErr;
    std::string json;
    if (!utf8_file::ReadLimited(setup, kMaxSetupJsonBytes, &json, &readErr)) {
        setupRead.Failure(ERROR_READ_FAULT);
        std::wstring message =
            L"設定JSONファイルの読み込みに失敗しました。\n\npath:\n" + setup.wstring();
        if (!readErr.empty()) {
            message += L"\n\n理由:\n" + readErr;
        }
        message += L"\n\n既定ワークスペースで起動を継続します:\n" + defaultRoot.wstring();
        const std::filesystem::path quarantined = QuarantineCorruptSetupJson(*exeDir, setup);
        if (!quarantined.empty()) {
            message += L"\n\n読めない setup.json を退避しました:\n" + quarantined.wstring();
        } else {
            message += L"\n\n読めない setup.json の退避に失敗しました。元ファイルは上書きしません。";
        }
        QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
        return defaultRoot.wstring();
    }
    const bool setupJsonSyntaxOk = json_fields::IsSyntacticallyValidJsonLite(json);
    if (!setupJsonSyntaxOk) {
        std::wstring message =
            L"設定JSONファイルが壊れているため、自動修復や既定値上書きは行いません。\n\npath:\n" +
            setup.wstring() +
            L"\n\n既定ワークスペースで起動を継続します:\n" + defaultRoot.wstring();
        const std::filesystem::path quarantined = QuarantineCorruptSetupJson(*exeDir, setup);
        if (!quarantined.empty()) {
            message += L"\n\n読めない setup.json を退避しました:\n" + quarantined.wstring();
        } else {
            message += L"\n\n読めない setup.json の退避に失敗しました。元ファイルは上書きしません。";
        }
        QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
        return defaultRoot.wstring();
    }

    std::vector<std::string> setupUnknownFields;
    const bool setupHasUnknownFields = SetupJsonHasUnknownTopLevelFields(json, &setupUnknownFields);
    bool setupAutoUpdateAllowed = !setupHasUnknownFields;
    if (setupHasUnknownFields) {
        std::wstring message = SetupJsonAutoUpdateBlockedReason(
            setup_json_policy::AutoUpdateDecision::BlockUnknownTopLevelField,
            L"",
            setupUnknownFields);
        message += L"\n\n既存 setup.json を既定値で上書きしないための保護です。";
        QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
    }

    if (!json.empty()) {
        LoadAnnotToolUiConfigFromSetupJson(json);
    }
    auto ws = ParseJsonStringField(json, "workspaceRoot");
    if (!ws) {
        std::wstring message =
            L"設定JSONファイルの workspaceRoot を読み取れませんでした。\n"
            L"既存 setup.json は上書きしません。\n\npath:\n" +
            setup.wstring() +
            L"\n\n既定ワークスペースで起動を継続します:\n" + defaultRoot.wstring();
        const std::filesystem::path quarantined = QuarantineCorruptSetupJson(*exeDir, setup);
        if (!quarantined.empty()) {
            message += L"\n\nworkspaceRoot を読めない setup.json を退避しました:\n" + quarantined.wstring();
        } else {
            message += L"\n\nworkspaceRoot を読めない setup.json の退避に失敗しました。元ファイルは上書きしません。";
        }
        QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
        return defaultRoot.wstring();
    }
    std::filesystem::path root = UTF8ToWide(*ws);

    if (root.is_relative()) {
        root = *exeDir / root;
    }
    // ディレクトリが存在しなくても作成しない（ここでcreate_directoriesしない）
    std::error_code ec;
    std::filesystem::path canonical = std::filesystem::weakly_canonical(root, ec);
    if (!ec && !canonical.empty()) {
        root = canonical;
    }

    std::error_code existsEc;
    bool rootExists = std::filesystem::exists(root, existsEc);
    if (existsEc) rootExists = false;
    if (!rootExists) {
        if (auto fallback = setup_workspace_path::FindFallback(*exeDir, root)) {
            std::wstring message = g_config.studentMode
                ? L"指定された授業フォルダが見つからなかったため、候補のワークスペースに切り替えました。\n\n"
                : L"指定された上位項目フォルダが見つからなかったため、候補のワークスペースに切り替えました。\n\n";
            message += L"設定: " + root.wstring() + L"\n";
            message += L"使用: " + fallback->wstring();
            QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
            root = *fallback;
        } else {
            std::wstring message = g_config.studentMode ? L"指定された授業フォルダが見つかりません。\n\n"
                                                        : L"指定された上位項目フォルダが見つかりません。\n\n";
            message += root.wstring();
            QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
        }
    }

    setupRead.SetWorkspaceRoot(root);
    setupRead.Success(); // Parsed setup, not merely a successful fallback startup.

    // setup.jsonのworkspaceRootを相対/絶対で自動更新
    const auto storedRoot = setup_workspace_path::ForStorage(*exeDir, root);
    const auto desiredPath = WideToUTF8(storedRoot.path.wstring());
    const char* desiredMode = storedRoot.Mode();
    std::string newJson = json;
    bool changed = false;
    if (*ws != desiredPath) {
        changed |= ReplaceOrInsertJsonStringField(newJson, "workspaceRoot", desiredPath);
    }
    changed |= ReplaceOrInsertJsonStringFieldAfter(newJson, "workspaceRootMode", desiredMode, "workspaceRoot");
    if (changed && setupAutoUpdateAllowed) {
        SaveOperationGuard guard;
        std::wstring werr;
        if (!newJson.empty()) {
            AtomicWriteSetupJsonIfValid(setup, newJson, &werr);
        }
    }

    // workspace.jsonのclassdirチェック・更新
    std::filesystem::path wsjson = root / L"workspace.json";
    if (std::filesystem::exists(wsjson)) {
        std::wstring workspaceReadErr;
        std::string wsjson_str;
        if (!utf8_file::ReadLimited(wsjson, workspace_config_json::kMaxWorkspaceJsonBytes, &wsjson_str, &workspaceReadErr)) {
            std::wstring message =
                L"ワークスペース設定JSONファイルの読み込みに失敗しました。\n\npath:\n" +
                wsjson.wstring();
            if (!workspaceReadErr.empty()) {
                message += L"\n\n理由:\n" + workspaceReadErr;
            }
            QueuePendingStartupNotice(message, SoftNoticeKind::Warning);
            return root.wstring();
        }
        auto classdir = ParseJsonStringField(wsjson_str, "classesDir");
        std::wstring setupClassdir = root.filename();
        if (classdir && UTF8ToWide(*classdir) != setupClassdir) {
            // workspace.jsonのclassesDirをsetupのディレクトリ名に更新
            std::string newWsjson = wsjson_str;
            if (ReplaceOrInsertJsonStringField(newWsjson, "classesDir", WideToUTF8(setupClassdir)) &&
                json_fields::IsSyntacticallyValidJsonLite(newWsjson)) {
                std::wstring werr;
                if (workspace_config::AtomicWriteUtf8WithWorkspaceDirs(wsjson, newWsjson, root, &werr)) {
                    ShowSoftNotice(g_hMainWnd,
                                      localization::Text(L"setup.workspace.classes_dir_updated"),
                                      SoftNoticeKind::Info);
                }
            }
        }
    }

    return root.wstring();
}

// ワークスペースを開く時にsetup.jsonを書き換える関数
void UpdateSetupJsonWorkspaceRoot(const std::wstring& newRoot) {
    if (newRoot.empty()) return;
    // No-network requirement: never persist UNC/device-prefix workspace roots.
    if (newRoot.rfind(L"\\\\", 0) == 0) return;
    bool isReparse = false;
    if (TryIsReparsePointNoFollow(std::filesystem::path(newRoot), isReparse) && isReparse) return;
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    if (!exeDir) return;
    std::filesystem::path setup = ResolveSetupJsonPath(*exeDir);
    std::error_code setupEc;
    if (!std::filesystem::exists(setup, setupEc) && !setupEc) {
        // This also performs the no-delete legacy migration before updating
        // workspaceRoot below.
        if (!EnsureDefaultSetupJson(*exeDir, setup, nullptr)) return;
    }
    std::string json;
    std::wstring blockedReason;
    if (!ReadExistingSetupJsonForAutoUpdate(setup, &json, &blockedReason)) {
        if (!blockedReason.empty()) {
            blockedReason += L"\n\n既存 setup.json を保護するため、ワークスペースパスの自動更新を中止しました。";
            ShowSoftNotice(g_hMainWnd, blockedReason, SoftNoticeKind::Warning);
        }
        return;
    }
    auto ws = ParseJsonStringField(json, "workspaceRoot");
    const auto storedRoot = setup_workspace_path::ForStorage(*exeDir, std::filesystem::path(newRoot));
    const auto desiredPath = WideToUTF8(storedRoot.path.wstring());
    const char* desiredMode = storedRoot.Mode();
    if (!ws || *ws != desiredPath) {
        std::string newJson = json;
        ReplaceOrInsertJsonStringField(newJson, "workspaceRoot", desiredPath);
        ReplaceOrInsertJsonStringFieldAfter(newJson, "workspaceRootMode", desiredMode, "workspaceRoot");
        if (!newJson.empty()) {
            SaveOperationGuard guard;
            std::wstring werr;
            AtomicWriteSetupJsonIfValid(setup, newJson, &werr);
        }
        return;
    }
    std::string newJson = json;
    if (ReplaceOrInsertJsonStringFieldAfter(newJson, "workspaceRootMode", desiredMode, "workspaceRoot")) {
        if (!newJson.empty()) {
            SaveOperationGuard guard;
            std::wstring werr;
            AtomicWriteSetupJsonIfValid(setup, newJson, &werr);
        }
    }
}

std::vector<std::wstring> LoadSetupTempExternalLectureDirs() {
    std::vector<std::wstring> result;
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    if (!exeDir) return result;
    std::filesystem::path setup = ResolveSetupJsonPath(*exeDir);
    std::error_code setupEc;
    if (!std::filesystem::exists(setup, setupEc) && !setupEc) {
        const std::filesystem::path legacy = LegacySetupJsonPath(*exeDir);
        std::error_code legacyEc;
        if (!std::filesystem::exists(legacy, legacyEc) || legacyEc) return result;
        setup = legacy;
    }
    std::string json = ReadTextFileUtf8(setup);
    if (json.empty()) return result;
    auto entries = ParseJsonStringArrayField(json, "tempExternalLectureDirs");
    result.reserve(entries.size());
    for (const auto& item : entries) {
        if (item.empty()) continue;
        std::filesystem::path p = UTF8ToWide(item);
        if (p.is_relative()) {
            p = *exeDir / p;
        }
        std::wstring w = p.wstring();
        if (w.rfind(L"\\\\", 0) == 0) continue; // block UNC/device paths
        bool isReparse = false;
        if (TryIsReparsePointNoFollow(p, isReparse) && isReparse) continue;
        result.push_back(std::move(w));
    }
    return result;
}

static std::string BuildSetupPathArrayJson(const std::filesystem::path& exeDir,
                                           const std::vector<std::wstring>& dirs) {
    std::ostringstream oss;
    oss << "[";
    bool first = true;
    for (const auto& w : dirs) {
        if (w.empty()) continue;
        if (w.rfind(L"\\\\", 0) == 0) continue; // block UNC/device paths
        std::filesystem::path p = w;
        bool isReparse = false;
        if (TryIsReparsePointNoFollow(p, isReparse) && isReparse) continue;
        std::string s = WideToUTF8(setup_workspace_path::ForStorage(exeDir, p).path.wstring());
        if (!first) oss << ",";
        oss << "\n    "; // One path per line for direct editing in setup JSON.
        first = false;
        oss << "\"" << json_string::Escape(s) << "\"";
    }
    if (!first) oss << "\n  ";
    oss << "]";
    return oss.str();
}

// The registration list and its priorities are one atomic setup-file update.
// Invalid metadata and capacity exhaustion leave both disk and runtime intact.
[[nodiscard]] static std::optional<lecture_priority::Priorities> ReadTempPriorities(
    const std::string& json, const std::filesystem::path& exeDir) {
    lecture_priority::Priorities result;
    size_t start = 0, end = 0;
    if (FindJsonFieldValueRange(json, "tempExternalLecturePriorities", &start, &end)) {
        if (json[start] != '[') return std::nullopt;
        for (const auto& item : ParseJsonArrayElements(json, "tempExternalLecturePriorities")) {
            const auto path = ParseJsonStringField(item, "path");
            const auto priority = ParseJsonIntField(item, "priority");
            if (!path || path->empty() || !priority || *priority < 0 || *priority > lecture_priority::maximum)
                return std::nullopt;
            auto full = std::filesystem::path(UTF8ToWide(*path));
            if (full.is_relative()) full = exeDir / full;
            if (!result.emplace(lecture_priority::PathKey(full.lexically_normal().wstring()), *priority).second)
                return std::nullopt;
        }
    } else {
        // Legacy registrations receive stable defaults in their stored order.
        for (const auto& path : ParseJsonStringArrayField(json, "tempExternalLectureDirs")) {
            auto full = std::filesystem::path(UTF8ToWide(path));
            if (full.is_relative()) full = exeDir / full;
            const auto key = lecture_priority::PathKey(full.lexically_normal().wstring());
            if (result.count(key)) continue;
            const auto next = lecture_priority::Next(g_config.lecturePriorities, result);
            // Keep legacy rows editable even if their count exceeds the new
            // default range; only new registrations require a free value.
            if (!next) continue;
            result.emplace(key, *next);
        }
    }
    return result;
}

std::map<std::wstring, int> LoadSetupTempExternalLecturePriorities() {
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    if (!exeDir) return {};
    auto path = ResolveSetupJsonPath(*exeDir);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) && !ec) path = LegacySetupJsonPath(*exeDir);
    const auto parsed = ReadTempPriorities(ReadTextFileUtf8(path), *exeDir);
    return parsed.value_or(lecture_priority::Priorities{});
}

bool PersistSetupTempExternalLectureDirs(const std::vector<std::wstring>& dirs,
                                         std::wstring* outError,
                                         const std::map<std::wstring, int>* priorities) {
    if (outError) outError->clear();
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    if (!exeDir) {
        if (outError) *outError = L"実行ファイルのあるフォルダを取得できませんでした。";
        return false;
    }
    std::filesystem::path setup = ResolveSetupJsonPath(*exeDir);
    std::string json;
    std::error_code existsEc;
    const bool setupExists = std::filesystem::exists(setup, existsEc) && !existsEc;
    if (setupExists) {
        std::wstring blockedReason;
        if (!ReadExistingSetupJsonForAutoUpdate(setup, &json, &blockedReason)) {
            if (!blockedReason.empty()) {
                blockedReason += L"\n\n既存 setup.json を保護するため、一時パスの外部フォルダ一覧の保存を中止しました。";
                ShowSoftNotice(g_hMainWnd, blockedReason, SoftNoticeKind::Warning);
            }
            if (outError) *outError = blockedReason.empty()
                ? L"既存の設定ファイルを安全に更新できませんでした。" : blockedReason;
            return false;
        }
    } else {
        std::wstring migrationError;
        if (!EnsureDefaultSetupJson(*exeDir, setup, &migrationError)) {
            if (outError) *outError = migrationError;
            return false;
        }
        json = ReadTextFileUtf8(setup);
        if (json.empty()) {
            if (outError) *outError = L"作成後の設定ファイルを読み込めませんでした。";
            return false;
        }
    }

    auto storedPriorities = ReadTempPriorities(json, *exeDir);
    if (!storedPriorities) {
        if (outError) *outError = localization::Text(L"lecture_order.invalid_stored_priorities");
        return false;
    }
    lecture_priority::Priorities retained;
    const auto& sourcePriorities = priorities ? *priorities : *storedPriorities;
    const auto keyForPath = [&](const std::wstring& value) {
        auto full = std::filesystem::path(value);
        if (full.is_relative()) full = *exeDir / full;
        return lecture_priority::PathKey(full.lexically_normal().wstring());
    };
    std::set<std::wstring> before;
    for (const auto& path : ParseJsonStringArrayField(json, "tempExternalLectureDirs")) {
        auto full = std::filesystem::path(UTF8ToWide(path));
        if (full.is_relative()) full = *exeDir / full;
        before.insert(lecture_priority::PathKey(full.lexically_normal().wstring()));
    }
    // Retain all assigned values before allocating, including paths later in
    // the input. Existing registrations and explicit manual ties are preserved.
    for (const auto& path : dirs) {
        const auto key = keyForPath(path);
        if (!before.count(key)) continue; // A re-added path receives a fresh default.
        if (const auto it = sourcePriorities.find(key); it != sourcePriorities.end()) {
            if (it->second < 0 || it->second > lecture_priority::maximum) {
                if (outError) *outError = localization::Text(L"lecture_order.invalid_priority");
                return false;
            }
            retained[key] = it->second;
        }
    }
    for (const auto& path : dirs) {
        const auto key = keyForPath(path);
        if (before.count(key) || retained.count(key)) continue;
        const auto next = lecture_priority::Next(g_config.lecturePriorities, retained);
        if (!next) {
            if (outError) *outError = localization::Text(L"lecture_order.no_free_priority");
            return false;
        }
        retained[key] = *next;
    }
    std::ostringstream priorityJson;
    priorityJson << "[";
    bool firstPriority = true;
    std::set<std::wstring> written;
    for (const auto& path : dirs) {
        const auto key = keyForPath(path);
        if (!written.insert(key).second) continue;
        const auto it = retained.find(key);
        if (it == retained.end()) continue;
        if (!firstPriority) priorityJson << ",";
        firstPriority = false;
        priorityJson << "\n    {\"path\":\"" << json_string::Escape(
            WideToUTF8(setup_workspace_path::ForStorage(*exeDir, path).path.wstring()))
            << "\",\"priority\":" << it->second << "}";
    }
    if (!firstPriority) priorityJson << "\n  ";
    priorityJson << "]";
    const bool prioritiesChanged = ReplaceOrInsertJsonArrayFieldAfter(json,
        "tempExternalLecturePriorities", priorityJson.str(), "tempExternalLectureDirs");
    std::string arrayJson = BuildSetupPathArrayJson(*exeDir, dirs);
    bool changed = ReplaceOrInsertJsonArrayFieldAfter(
        json, "tempExternalLectureDirs", arrayJson, "workspaceRoot");
    if (!changed && !prioritiesChanged) return true;
    SaveOperationGuard guard;
    std::wstring werr;
    const bool saved = AtomicWriteSetupJsonIfValid(setup, json, &werr);
    if (!saved && outError) {
        *outError = werr.empty() ? L"設定ファイルを安全に保存できませんでした。" : werr;
    }
    return saved;
}

static bool InsertJsonFieldAfterAnchor(std::string& json,
                                       const std::string& anchorKey,
                                       const std::string& fieldText) {
    size_t anchorStart = 0, anchorEnd = 0;
    if (!FindJsonFieldValueRange(json, anchorKey, &anchorStart, &anchorEnd)) return false;
    size_t pos = anchorEnd;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
        pos++;
    }
    bool hasComma = (pos < json.size() && json[pos] == ',');
    if (hasComma) {
        size_t insertPos = pos + 1;
        std::string insert = "\n" + fieldText + ",";
        json.insert(insertPos, insert);
        return true;
    }
    std::string insert = ",\n" + fieldText;
    json.insert(anchorEnd, insert);
    return true;
}

static bool ReplaceOrInsertJsonArrayFieldAfter(std::string& json,
                                               const std::string& key,
                                               const std::string& newArrayJson,
                                               const std::string& anchorKey) {
    size_t start = 0, end = 0;
    if (FindJsonFieldValueRange(json, key, &start, &end))
        return ReplaceOrInsertJsonArrayField(json, key, newArrayJson);
    std::string field = "  \"" + key + "\": " + newArrayJson;
    if (InsertJsonFieldAfterAnchor(json, anchorKey, field)) return true;
    return ReplaceOrInsertJsonArrayField(json, key, newArrayJson);
}

static bool ReplaceOrInsertJsonStringFieldAfter(std::string& json,
                                                const std::string& key,
                                                const std::string& value,
                                                const std::string& anchorKey) {
    size_t start = 0, end = 0;
    if (FindJsonFieldValueRange(json, key, &start, &end))
        return ReplaceOrInsertJsonStringField(json, key, value);
    std::string field = "  \"" + key + "\": \"" + json_string::Escape(value) + "\"";
    if (InsertJsonFieldAfterAnchor(json, anchorKey, field)) return true;
    return ReplaceOrInsertJsonStringField(json, key, value);
}

bool PersistAnnotToolUiConfigToSetupJson(const AnnotToolUiConfigCandidate& preparedConfig) {
    const auto exeDir = CurrentExecutableDirectoryForSetup();
    if (!exeDir) return false;
    std::filesystem::path setup = ResolveSetupJsonPath(*exeDir);

    std::string json;
    std::error_code existsEc;
    const bool setupExists = std::filesystem::exists(setup, existsEc) && !existsEc;
    if (setupExists) {
        std::wstring blockedReason;
        if (!ReadExistingSetupJsonForAutoUpdate(setup, &json, &blockedReason)) {
            if (!blockedReason.empty()) {
                blockedReason += L"\n\n既存 setup.json を保護するため、注釈ツールUI設定の保存を中止しました。";
                ShowSoftNotice(g_hMainWnd, blockedReason, SoftNoticeKind::Warning);
            }
            return false;
        }
    } else {
        std::filesystem::path root = g_workspaceRoot.empty()
            ? DefaultWorkspaceRootPath(*exeDir)
            : std::filesystem::path(g_workspaceRoot);
        if (!EnsureDefaultSetupJson(*exeDir, setup, nullptr)) return false;
        json = ReadTextFileUtf8(setup);
        if (json.empty()) return false;
    }

    bool changed = UpdateAnnotToolUiSetupJson(json, preparedConfig.order, preparedConfig.states);
    std::filesystem::path root = g_workspaceRoot.empty()
        ? DefaultWorkspaceRootPath(*exeDir)
        : std::filesystem::path(g_workspaceRoot);
    changed |= ReplaceOrInsertJsonStringFieldAfter(
        json, "workspaceRootMode", setup_workspace_path::ForStorage(*exeDir, root).Mode(), "workspaceRoot");
    if (!changed) return true;

    SaveOperationGuard guard;
    std::wstring werr;
    return AtomicWriteSetupJsonIfValid(setup, json, &werr);
}
