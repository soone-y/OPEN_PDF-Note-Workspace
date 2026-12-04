#include "core/utf8_file_read.h"

#include "core/text_encoding.h"

#include <fstream>
#include <utility>

namespace utf8_file {

bool IsSymlink(const std::filesystem::path& p) {
    if (p.empty()) return false;
    std::error_code ec;
    auto st = std::filesystem::symlink_status(p, ec);
    if (ec) return false;
    return std::filesystem::is_symlink(st);
}

bool ReadLimited(const std::filesystem::path& p,
                 std::uint64_t maxBytes,
                 std::string* out,
                 std::wstring* outErr) {
    if (out) out->clear();
    if (outErr) outErr->clear();
    if (p.empty()) {
        if (outErr) *outErr = L"invalid path";
        return false;
    }
    if (IsSymlink(p)) {
        if (outErr) *outErr = L"symlink is not allowed";
        return false;
    }
    std::error_code ec;
    auto st = std::filesystem::status(p, ec);
    if (ec || !std::filesystem::is_regular_file(st)) {
        if (outErr) *outErr = L"not a regular file";
        return false;
    }
    ec.clear();
    auto sz = std::filesystem::file_size(p, ec);
    if (ec) {
        if (outErr) *outErr = L"failed to stat file size";
        return false;
    }
    if (static_cast<std::uint64_t>(sz) > maxBytes) {
        if (outErr) *outErr = L"file is too large";
        return false;
    }

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        if (outErr) *outErr = L"failed to open file";
        return false;
    }
    std::string buf(static_cast<size_t>(sz), '\0');
    if (sz > 0) {
        ifs.read(buf.data(), static_cast<std::streamsize>(sz));
        if (!ifs) {
            if (outErr) *outErr = L"failed to read file";
            return false;
        }
    }
    // Strip UTF-8 BOM if present.
    if (buf.size() >= 3 &&
        static_cast<unsigned char>(buf[0]) == 0xEF &&
        static_cast<unsigned char>(buf[1]) == 0xBB &&
        static_cast<unsigned char>(buf[2]) == 0xBF) {
        buf.erase(0, 3);
    }
    if (!text_encoding::DecodeUtf8Strict(buf).has_value()) {
        if (outErr) *outErr = L"invalid UTF-8";
        return false;
    }
    if (out) *out = std::move(buf);
    return true;
}

} // namespace utf8_file
