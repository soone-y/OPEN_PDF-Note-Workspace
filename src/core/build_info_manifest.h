#pragma once

#include <string>

namespace build_info_manifest {

[[nodiscard]] std::wstring BuildAboutText(std::wstring text,
                                          const std::wstring& manifestText,
                                          bool englishUi);

} // namespace build_info_manifest
