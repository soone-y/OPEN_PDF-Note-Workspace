#include "theme/theme_config_store.h"

#include "core/text_encoding.h"
#include "workspace/managed_config_write.h"

namespace theme {

bool WriteThemeConfig(const std::filesystem::path& path,
                      const std::wstring& workspaceRoot,
                      const std::wstring& current,
                      const std::vector<VerifiedThemeMeta>& verified,
                      std::wstring* outError,
                      std::string* outData) {
    if (outError) outError->clear();
    if (path.empty()) {
        if (outError) *outError = L"Theme configuration path is empty.";
        return false;
    }
    std::string data = BuildThemeConfigJson(current, verified);
    if (outData) *outData = data;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        if (outError) *outError = text_encoding::DecodeUtf8WithReplacement(ec.message());
        return false;
    }
    return workspace_config::AtomicWriteUtf8WithWorkspaceDirs(path, data, std::filesystem::path(workspaceRoot), outError);
}

} // namespace theme
