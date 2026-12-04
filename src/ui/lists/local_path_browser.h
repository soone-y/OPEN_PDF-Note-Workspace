#pragma once

#include "core/ui_prompts.h"

namespace local_path_browser {

// The dialog owns its controls and pending selection. The app supplies the
// current paths, window presentation, and preference persistence.
struct Host {
    HINSTANCE instance;
    bool prefersNativeDialogs;
    std::filesystem::path (*resolveInitialFolder)(const std::filesystem::path&);
    std::filesystem::path (*knownFolder)(const GUID&);
    HWND (*nativeDialogOwner)(HWND);
    void (*positionPopup)(HWND, HWND);
    bool (*skipImeMessage)(const MSG&);
    HBRUSH (*windowBackground)();
    void (*applyDialogTheme)(HWND);
    LRESULT (*controlColor)(HWND, HDC);
    bool (*drawButton)(const DRAWITEMSTRUCT*);
    void (*enableNativeDialogs)();
    bool (*copyPath)(HWND, const std::wstring&);
};

[[nodiscard]] SavePathPromptSelection PromptSavePath(
    const Host& host, HWND owner, const std::wstring& title,
    const std::filesystem::path& directory, const std::wstring& defaultName,
    const std::wstring& defaultExtension);

[[nodiscard]] std::vector<std::wstring> PromptExistingPaths(
    const Host& host, HWND owner, const std::filesystem::path& initial,
    const std::wstring& title, bool requireDirectory, bool allowMultiple,
    const std::filesystem::path& highlightPath, const std::wstring& confirmLabel,
    bool importFileTools = false);

} // namespace local_path_browser
