#pragma once

#include "core/text_encoding.h"

#include <string>

// Chooses how the bytes of a note being loaded are decoded, from its path.
// Pure: reading the bytes (stage or disk), applying the text to the current
// document and showing failures stay with the note view.
namespace note_load_decode {

// .clro notes are written by the app and must be strict UTF-8 (BOM allowed).
[[nodiscard]] bool IsAppManagedUtf8NotePath(const std::wstring& path);

// Decodes bytes read for path. Managed notes accept only strict UTF-8; other
// text goes through text_encoding::DecodeExternalText (UTF-16 with BOM, UTF-8,
// CP932). On failure *errorTextId names the localized message to show.
// outError: untouched for managed notes; for external text it receives what
// DecodeExternalText writes (cleared on success), and the caller replaces it
// with the localized message on failure.
[[nodiscard]] bool Decode(const std::wstring& path, const std::string& bytes,
                          text_encoding::DecodedText* out, std::wstring* outError,
                          const wchar_t** errorTextId);

} // namespace note_load_decode
