#pragma once

#include <filesystem>
#include <string>

// File paths intentionally kept in the file lists while switching directories.
// They are process-local temporary paths and never modify the source files.
bool PinTemporaryFilePath(const std::wstring& path, bool isNote);
bool UnpinTemporaryFilePath(const std::wstring& path, bool isNote);
bool IsPinnedTemporaryFilePath(const std::wstring& path, bool isNote);
bool KeepCurrentNoteOpenAcrossDirectoryChange();
void AppendPinnedTemporaryFilesToCurrentLists();

[[nodiscard]] bool HasPinnedTemporaryFiles();
[[nodiscard]] bool HasPinnedTemporaryFileKey(const std::wstring& key);
bool ErasePinnedTemporaryFileKey(const std::wstring& key, bool isNote);

// Session pins belong to the current workspace and retain their original lecture.
// Selecting a foreign pin navigates through the normal lecture/session switch.
[[nodiscard]] bool PinSessionPath(const std::wstring& path);
[[nodiscard]] bool UnpinSessionPath(const std::wstring& path);
[[nodiscard]] std::wstring PinnedSessionLecturePath(const std::wstring& path);
void AppendPinnedSessionsToCurrentList();
// Metadata only; call after a successful directory rename, or with an empty
// destination after removal. No source file is written by this operation.
void UpdatePinsAfterDirectoryChange(const std::filesystem::path& source,
                                    const std::filesystem::path& destination);
