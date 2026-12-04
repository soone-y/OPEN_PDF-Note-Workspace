#pragma once

#include <string>
#include <vector>

struct TempExternalLecture {
    std::wstring path; // canonical path
};

namespace temp_external_lectures {

// UI-thread registry. Workers take ordered snapshots instead of retaining a reference.
[[nodiscard]] const std::vector<TempExternalLecture>& Current();
void Publish(std::vector<TempExternalLecture> entries);

void LoadFromSetup();
[[nodiscard]] bool PersistToSetup(std::wstring* outError);
[[nodiscard]] bool Remove(const std::wstring& lecturePath);
[[nodiscard]] bool Contains(const std::wstring& lecturePath);

} // namespace temp_external_lectures
