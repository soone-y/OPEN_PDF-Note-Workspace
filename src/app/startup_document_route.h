#pragma once

#include <filesystem>
#include <string>

struct WorkspaceConfig;

namespace startup_document_route {

enum class Status { Empty, Missing, Unsupported, OutsideWorkspace, Ready };

struct Target {
    Status status = Status::Empty;
    std::filesystem::path path;
    std::filesystem::path lecture;
    std::filesystem::path session;
};

[[nodiscard]] Target Resolve(const std::wstring& rawPath, const std::wstring& workspaceRoot,
                             const WorkspaceConfig& config);

} // namespace startup_document_route
