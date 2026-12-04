#include "ui/core/setup_file_verification.h"

#include "core/app_core.h"
#include "core/localization.h"
#include "core/ui_notify.h"

namespace ui::setup_file_verification {
namespace {

struct Verification {
    std::wstring path;
    int attempt = 0;
};

Verification verification;
constexpr UINT kInitialDelayMs = 1500;
constexpr UINT kFinalDelayMs = 4500;

} // namespace

void Arm(HWND owner, const std::wstring& path) {
    verification = {path, 0};
    SetTimer(owner, kTimerId, kInitialDelayMs, nullptr);
}

void Stop(HWND owner) {
    KillTimer(owner, kTimerId);
    verification = {};
}

void OnTimer(HWND owner) {
    if (verification.path.empty()) {
        Stop(owner);
        return;
    }

    ++verification.attempt;
    std::wstring error;
    if (!VerifySetupJsonStillExistsReadable(std::filesystem::path(verification.path), &error)) {
        KillTimer(owner, kTimerId);
        // The first failed read ends the cycle and reports its cause.
        const auto message = localization::Format(error == L"file not found"
            ? L"ui.window.setup_json_missing" : L"ui.window.setup_json_unreadable",
            {{L"PATH", verification.path},
             {L"DETAIL", error.empty() ? L"" : L"\n\n" + error}});
        ShowSoftNotice(owner, message);
        verification = {};
        return;
    }

    if (verification.attempt >= 2) {
        Stop(owner);
        return;
    }
    SetTimer(owner, kTimerId, kFinalDelayMs, nullptr);
}

} // namespace ui::setup_file_verification
