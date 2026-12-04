#include "core/build_info_manifest.h"

#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace build_info_manifest {
namespace {

struct BuildInfoArtifactEntry {
    std::wstring fileName;
    std::wstring sha256;
};

struct BuildInfoManifestData {
    std::wstring version;
    std::wstring buildTimestamp;
    std::vector<BuildInfoArtifactEntry> artifacts;
};

static std::wstring TrimAsciiWhitespaceWide(std::wstring_view text) {
    size_t start = 0;
    while (start < text.size()) {
        wchar_t ch = text[start];
        if (ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n') break;
        ++start;
    }
    size_t end = text.size();
    while (end > start) {
        wchar_t ch = text[end - 1];
        if (ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n') break;
        --end;
    }
    return std::wstring(text.substr(start, end - start));
}

static void ReplaceAllInPlace(std::wstring* text, std::wstring_view needle, std::wstring_view replacement) {
    if (!text || needle.empty()) return;
    size_t pos = 0;
    while ((pos = text->find(needle, pos)) != std::wstring::npos) {
        text->replace(pos, needle.size(), replacement);
        pos += replacement.size();
    }
}

static std::vector<std::wstring> SplitTabFields(std::wstring_view line) {
    std::vector<std::wstring> fields;
    size_t start = 0;
    while (start <= line.size()) {
        size_t tab = line.find(L'\t', start);
        if (tab == std::wstring_view::npos) {
            fields.emplace_back(line.substr(start));
            break;
        }
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

BuildInfoManifestData Parse(const std::wstring& manifestText) {
    BuildInfoManifestData data;
    std::wistringstream stream(manifestText);
    std::wstring line;
    bool formatOk = false;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == L'\r') {
            line.pop_back();
        }
        const std::wstring trimmedLine = TrimAsciiWhitespaceWide(line);
        if (trimmedLine.empty()) continue;

        const std::vector<std::wstring> fields = SplitTabFields(trimmedLine);
        if (fields.empty()) continue;
        if (fields[0] == L"format" && fields.size() >= 2) {
            formatOk = (fields[1] == L"pdf-note-build-info-v1");
            continue;
        }
        if (!formatOk) {
            continue;
        }
        if (fields[0] == L"version" && fields.size() >= 2) {
            data.version = TrimAsciiWhitespaceWide(fields[1]);
            continue;
        }
        if (fields[0] == L"build_timestamp" && fields.size() >= 2) {
            data.buildTimestamp = TrimAsciiWhitespaceWide(fields[1]);
            continue;
        }
        if (fields[0] == L"artifact" && fields.size() >= 3) {
            BuildInfoArtifactEntry entry;
            entry.fileName = TrimAsciiWhitespaceWide(fields[1]);
            entry.sha256 = TrimAsciiWhitespaceWide(fields[2]);
            if (!entry.fileName.empty() && !entry.sha256.empty()) {
                data.artifacts.push_back(std::move(entry));
            }
        }
    }

    if (!formatOk) {
        return BuildInfoManifestData{};
    }
    return data;
}

static std::wstring BuildArtifactDigestText(const BuildInfoManifestData& data, bool englishUi) {
    if (data.artifacts.empty()) {
        return englishUi ? L"  - (build manifest unavailable)" : L"  - (build manifest を読めませんでした)";
    }

    std::wstring text;
    for (size_t i = 0; i < data.artifacts.size(); ++i) {
        const auto& artifact = data.artifacts[i];
        text += L"  - ";
        text += artifact.fileName;
        text += L": ";
        text += artifact.sha256;
        if (i + 1 < data.artifacts.size()) {
            text += L"\n";
        }
    }
    return text;
}

} // namespace

std::wstring BuildAboutText(std::wstring text,
                            const std::wstring& manifestText,
                            bool englishUi) {
    const auto buildInfo = Parse(manifestText);
    ReplaceAllInPlace(&text, L"{REPO_VERSION}",
                      buildInfo.version.empty() ? L"0.0.0" : buildInfo.version);
    ReplaceAllInPlace(&text, L"{BUILD_TIMESTAMP}",
                      buildInfo.buildTimestamp.empty()
                          ? (englishUi ? L"(unavailable)" : L"(未取得)")
                          : buildInfo.buildTimestamp);
    ReplaceAllInPlace(&text, L"{BUILD_ARTIFACTS}",
                      BuildArtifactDigestText(buildInfo, englishUi));
    return text;
}

} // namespace build_info_manifest
