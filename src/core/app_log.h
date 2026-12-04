// file: core/app_log.h
#pragma once

#include <filesystem>
#include <string>

struct WorkspaceConfig;

enum class AppLogKind {
    PreviewTrace,
    SwitchTiming,
    Crash,
    StartupWatchdog,
    OfficeConversion
};

void SetAppLogWorkspaceRoot(const std::wstring& root);
void ApplyRuntimeLogConfigFromWorkspace(const std::wstring& root, const WorkspaceConfig& cfg);
bool IsAppLogEnabled(AppLogKind kind);
std::filesystem::path AppLogPath(AppLogKind kind);
void AppendAppLogLine(AppLogKind kind, const std::wstring& line);
void AppendAppLogLineUtf8(AppLogKind kind, const std::string& line);
void AppendCrashLogLine(const char* area, const char* detail = nullptr);
void AppendCrashLogWide(const std::wstring& title, const std::wstring& detail = L"");
