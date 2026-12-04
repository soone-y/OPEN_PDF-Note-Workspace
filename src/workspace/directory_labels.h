#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct SessionEntry;

[[nodiscard]] std::wstring SessionKeyFromPath(const std::wstring& sessionPath);
[[nodiscard]] bool IsDirectFilesSessionPath(const std::wstring& sessionPath,
                                          const std::wstring& lecturePath);

// The display functions read the current UI-thread lecture and pin lists.
[[nodiscard]] std::wstring DirectFilesSessionLabel();
[[nodiscard]] std::wstring LectureDisplayLabelForPath(const std::wstring& lecturePath,
                                                      const std::vector<std::wstring>& allPaths);
[[nodiscard]] std::vector<std::wstring> LectureDisplayLabelsForPaths(const std::vector<std::wstring>& paths);
[[nodiscard]] std::wstring SessionDisplayLabelForEntry(const SessionEntry& session,
                                                       const std::vector<SessionEntry>& sessions,
                                                       const std::wstring& lecturePath);
[[nodiscard]] std::vector<std::wstring> SessionDisplayLabelsForEntries(const std::vector<SessionEntry>& sessions,
                                                                      const std::wstring& lecturePath);

[[nodiscard]] int FindLectureIndexByPath(const std::wstring& lecturePath);
[[nodiscard]] int FindSessionIndexByPath(const std::wstring& sessionPath);
[[nodiscard]] bool IsDirectSessionFilePath(const std::filesystem::path& file,
                                          const std::filesystem::path& session);
[[nodiscard]] std::wstring NormalizePathKeyForList(const std::wstring& path);
