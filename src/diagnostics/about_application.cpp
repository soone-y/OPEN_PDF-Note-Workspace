#include "diagnostics/about_application.h"

#include "core/build_info_manifest.h"
#include "core/localization.h"
#include "core/text_encoding.h"
#include "core/utf8_file_read.h"

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <vector>

namespace {
constexpr std::uint64_t kMaxBuildInfoManifestBytes = 64 * 1024;

static std::filesystem::path CurrentExecutablePathForBuildInfo() {
    std::vector<wchar_t> buffer(MAX_PATH, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    while (len > 0 && len >= buffer.size() - 1) {
        buffer.resize(buffer.size() * 2, L'\0');
        len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    }
    if (len == 0) {
        std::error_code ec;
        std::filesystem::path cwd = std::filesystem::current_path(ec);
        if (ec) return std::filesystem::path(L"pdf_note_workspace.exe");
        return cwd / L"pdf_note_workspace.exe";
    }
    return std::filesystem::path(std::wstring(buffer.data(), len));
}

static std::wstring ReadBuildInfoManifestText() {
    const std::filesystem::path exePath = CurrentExecutablePathForBuildInfo();
    std::filesystem::path manifestPath = exePath;
    manifestPath += L".buildinfo.txt";

    std::wstring readErr;
    std::string utf8;
    if (!utf8_file::ReadLimited(manifestPath, kMaxBuildInfoManifestBytes, &utf8, &readErr)) {
        return {};
    }

    return text_encoding::DecodeUtf8WithReplacement(utf8);
}

} // namespace

std::wstring BuildAboutDialogText() {
    const bool englishUi = localization::IsEnglishBuild();
    const auto manifestText = ReadBuildInfoManifestText();
    return build_info_manifest::BuildAboutText(localization::UserInterfaceText().aboutText, manifestText, englishUi);
}
