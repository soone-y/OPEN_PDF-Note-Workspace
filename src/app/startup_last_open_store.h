#pragma once

#include "app/startup_last_open.h"
#include "core/ui_automation_build.h"

#include <filesystem>

class ScopedStartupLastOpenRestore {
public:
    ScopedStartupLastOpenRestore();
    ScopedStartupLastOpenRestore(const ScopedStartupLastOpenRestore&) = delete;
    ScopedStartupLastOpenRestore& operator=(const ScopedStartupLastOpenRestore&) = delete;
    ~ScopedStartupLastOpenRestore();
};

[[nodiscard]] bool IsRestoringStartupLastOpen();
void ClearStartupLastOpenCache();
#if PDF_NOTE_ENABLE_UI_AUTOMATION
[[nodiscard]] bool HasStartupLastOpenSavedRecord();
#endif
[[nodiscard]] std::filesystem::path StartupLastOpenTargetFilePath();
bool LoadStartupLastOpenTarget(startup_last_open::Target* out);
[[nodiscard]] bool SaveStartupLastOpenTarget();
