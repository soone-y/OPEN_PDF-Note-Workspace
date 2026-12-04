#pragma once

#include <filesystem>
#include <string>

[[nodiscard]] std::filesystem::path SessionLastOpenFilePath();
void ClearSessionLastOpenMap();
void LoadSessionLastOpenMap();
void RememberCurrentSessionFiles();
[[nodiscard]] std::wstring PreferredNoteForSession(const std::wstring& sessionPath);
[[nodiscard]] std::wstring PreferredPdfForSession(const std::wstring& sessionPath);
