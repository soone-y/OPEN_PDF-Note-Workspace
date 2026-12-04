#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace utf8_file {

bool IsSymlink(const std::filesystem::path& path);

// Reads a regular file, removes an optional UTF-8 BOM and validates the result.
[[nodiscard]] bool ReadLimited(const std::filesystem::path& path,
                               std::uint64_t maxBytes,
                               std::string* out,
                               std::wstring* outError);

} // namespace utf8_file
