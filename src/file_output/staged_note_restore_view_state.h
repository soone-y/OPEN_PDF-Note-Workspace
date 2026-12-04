#pragma once

#include <cstdint>

namespace file_output {

struct StagedNoteRestoreViewState {
    uint64_t contentRevision = 0;
    uint64_t selectionStart = 0;
    uint64_t selectionEnd = 0;
    int scrollX = 0;
    int scrollY = 0;
    int firstVisibleLine = 0;

    bool hasSelection() const { return selectionStart != selectionEnd; }
};

} // namespace file_output
