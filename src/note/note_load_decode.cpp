#include "note/note_load_decode.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string_view>

namespace note_load_decode {

bool IsAppManagedUtf8NotePath(const std::wstring& path) {
    std::wstring extension = std::filesystem::path(path).extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(std::towlower(ch));
    });
    return extension == L".clro";
}

bool Decode(const std::wstring& path, const std::string& bytes,
            text_encoding::DecodedText* out, std::wstring* outError,
            const wchar_t** errorTextId) {
    if (errorTextId) *errorTextId = nullptr;
    if (IsAppManagedUtf8NotePath(path)) {
        const bool hasBom = bytes.size() >= 3 &&
            static_cast<unsigned char>(bytes[0]) == 0xEF &&
            static_cast<unsigned char>(bytes[1]) == 0xBB &&
            static_cast<unsigned char>(bytes[2]) == 0xBF;
        const auto decoded = text_encoding::DecodeUtf8Strict(
            hasBom ? std::string_view(bytes).substr(3) : std::string_view(bytes));
        if (!decoded.has_value()) {
            if (errorTextId) *errorTextId = L"note.encoding.managed_utf8_invalid";
            return false;
        }
        if (out) {
            out->text = *decoded;
            out->encoding = hasBom ? text_encoding::Encoding::Utf8Bom : text_encoding::Encoding::Utf8;
        }
        return true;
    }
    text_encoding::ErrorCode code = text_encoding::ErrorCode::None;
    if (text_encoding::DecodeExternalText(bytes, out, outError, &code)) return true;
    if (errorTextId) *errorTextId = text_encoding::ErrorTextId(code);
    return false;
}

} // namespace note_load_decode
