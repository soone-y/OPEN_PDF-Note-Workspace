#pragma once

#include <windows.h>

#include <filesystem>
#include <string>

void CloseAllReadOnlyViewerWindows(HWND owner);
bool LaunchReadOnlyViewerEmpty(HWND owner);
bool LaunchReadOnlyViewerForFolder(HWND owner, const std::wstring& folderPath);
bool LaunchReadOnlyViewerForFile(HWND owner, const std::wstring& filePath);
bool LaunchReadOnlyViewerForPdfAt(HWND owner,
                                  const std::wstring& pdfPath,
                                  int pageIndex,
                                  double yPt,
                                  bool hasY);
bool LaunchReadOnlyViewerForPair(HWND owner,
                                 const std::filesystem::path& pdf,
                                 const std::filesystem::path& clrop);
