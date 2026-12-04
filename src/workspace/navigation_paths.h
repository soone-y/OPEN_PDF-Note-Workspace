#pragma once

#include <filesystem>
#include <string>

[[nodiscard]] std::filesystem::path CanonicalOrSelf(const std::filesystem::path& p);
[[nodiscard]] std::wstring ToLowerAscii(std::wstring s);
[[nodiscard]] bool IsPathUnderRoot(const std::filesystem::path& path, const std::filesystem::path& root);
