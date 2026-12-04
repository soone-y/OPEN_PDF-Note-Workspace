#pragma once

#include "theme/theme_config_format.h"

#include <filesystem>
#include <string>
#include <vector>

namespace theme {

[[nodiscard]] bool WriteThemeConfig(const std::filesystem::path& path,
                                    const std::wstring& workspaceRoot,
                                    const std::wstring& currentFile,
                                    const std::vector<VerifiedThemeMeta>& verified,
                                    std::wstring* outError = nullptr,
                                    std::string* outData = nullptr);

} // namespace theme
