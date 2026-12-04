#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace workspace_config {

bool AtomicWriteUtf8WithWorkspaceDirs(const std::filesystem::path& destination,
                                      std::string_view utf8,
                                      const std::filesystem::path& workspaceRoot,
                                      std::wstring* error);

} // namespace workspace_config
