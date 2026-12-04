#pragma once

#include <string>
#include <vector>

namespace file_output { struct StagedDiffEntry; }

namespace managed_abnormal_exit {

struct StagePreservation {
    bool hadDirtyState;
    bool succeeded;
};

struct Report {
    bool english;
    StagePreservation note;
    StagePreservation annotations;
    bool hasStagedDiffs;
    const std::wstring& workspace;
    const std::wstring& notePath;
    const std::wstring& pdfPath;
    const std::wstring& triggerTitle;
    const std::wstring& triggerMessage;
    const std::vector<file_output::StagedDiffEntry>& stageEntries;
};

[[nodiscard]] std::wstring BuildReport(const Report& report);

} // namespace managed_abnormal_exit
