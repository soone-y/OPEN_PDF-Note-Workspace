#include "workspace/directory_switch.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

static void Require(bool condition, const char* detail) {
    if (condition) return;
    std::cerr << detail << '\n';
    std::exit(1);
}

int main() {
    using workspace::DirectorySwitchResult;
    const DirectorySwitchResult expected[] = {
        DirectorySwitchResult::NoteSaveStopped, DirectorySwitchResult::UnsafeTarget,
        DirectorySwitchResult::UnavailableTarget, DirectorySwitchResult::StagedChangesStopped,
        DirectorySwitchResult::Ready,
    };
    for (int stop = 0; stop < 5; ++stop) {
        std::string calls;
        const auto step = [&](int phase, char label) {
            calls += label;
            return phase != stop;
        };
        const auto result = workspace::PrepareDirectorySwitch({
            [&] { return step(0, 'S'); },
            [&] { return step(1, 'T'); },
            [&] { return step(2, 'W'); },
            [&] { return step(3, 'R'); },
        });
        Require(result == expected[stop] && calls == std::string("STWR").substr(0, stop + 1),
                "directory switch reordered or continued a failed preparation");
    }

    bool reachedStage = false;
    try {
        (void)workspace::PrepareDirectorySwitch({
            [] { return true; },
            []() -> bool { throw std::runtime_error("selection fault"); },
            [] { return true; },
            [&] { reachedStage = true; return true; },
        });
        Require(false, "directory switch consumed the caller's exception");
    } catch (const std::runtime_error&) {
        Require(!reachedStage, "staging ran after an exception");
    }

    std::error_code pathError;
    const auto fixtureRoot = std::filesystem::current_path(pathError);
    Require(!pathError, "cannot locate the directory switch fixture");
    const auto lecture = fixtureRoot / L"lecture";
    const auto inside = lecture / L"session";
    const auto sibling = lecture.parent_path() / L"lecture-other" / L"session";
    Require(workspace::SafeSessionDestination(lecture.wstring(), lecture.wstring()).has_value(),
            "direct files mode rejected its lecture directory");
    Require(workspace::SafeSessionDestination(lecture.wstring(), inside.wstring()).has_value(),
            "session below the lecture rejected");
    Require(!workspace::SafeSessionDestination(lecture.wstring(), sibling.wstring()),
            "sibling directory confused with lecture");
    Require(!workspace::SafeSessionDestination(lecture.wstring(), L"relative"),
            "relative session path admitted");
    std::cout << "PASS directory switch: 11 checks\n";
}
