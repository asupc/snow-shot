// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/globalshortcuttypes.h"
#include <array>

namespace snow_shot::presentation {
enum class GlobalActionFamily { Screenshot, PinToScreen, ScreenRecording };
enum class InitialActionPermission { None, ScreenRecording, Accessibility };

struct GlobalActionTraits {
    GlobalShortcutAction action;
    const char* configurationKey;
    std::optional<GlobalActionFamily> family;
    InitialActionPermission permission;
};

// Stable action metadata. Origins and execution stay with application
// routing; final recording options are checked by the recording owner at start.
inline constexpr auto globalActionTraitsCatalog = [] {
    using A = GlobalShortcutAction;
    using F = GlobalActionFamily;
    using P = InitialActionPermission;
    return std::array{
        GlobalActionTraits{A::Screenshot, "global_shortcuts/screenshot", F::Screenshot,
                           P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotPinToScreen, "global_shortcuts/screenshot_fixed",
                           F::PinToScreen, P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotOcr, "global_shortcuts/screenshot_ocr", F::Screenshot,
                           P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotCopy, "global_shortcuts/screenshot_copy", F::Screenshot,
                           P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotFullScreen, "global_shortcuts/screenshot_full_screen",
                           F::Screenshot, P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotFocusedWindow, "global_shortcuts/screenshot_focused_window",
                           F::Screenshot, P::ScreenRecording},
        GlobalActionTraits{A::ScreenRecord, "global_shortcuts/screen_record", F::ScreenRecording,
                           P::None},
        GlobalActionTraits{A::ScreenRecordCopy, "global_shortcuts/screen_record_copy",
                           F::ScreenRecording, P::None},
        GlobalActionTraits{A::OpenScreenRecordingFolder,
                           "global_shortcuts/open_screen_recording_folder",
                           {},
                           P::None},
        GlobalActionTraits{A::OpenSettings, "global_shortcuts/open_settings", {}, P::None},
        GlobalActionTraits{A::PinClipboardContent, "global_shortcuts/pin_clipboard_content",
                           F::PinToScreen, P::None},
        GlobalActionTraits{A::PinSelectedFiles, "global_shortcuts/pin_selected_files",
                           F::PinToScreen, P::None},
        GlobalActionTraits{A::RestoreLastClosedWindows,
                           "global_shortcuts/restore_last_closed_windows", F::PinToScreen, P::None},
        GlobalActionTraits{
            A::ToggleGlobalShortcuts, "global_shortcuts/toggle_global_hotkeys", {}, P::None},
        GlobalActionTraits{A::ToggleDisableOnFocusedFullscreenWindow,
                           "global_shortcuts/toggle_disable_on_focused_fullscreen_window",
                           {},
                           P::None},
        GlobalActionTraits{A::OpenPinToScreenManagement,
                           "global_shortcuts/open_pin_to_screen_management",
                           {},
                           P::None},
        GlobalActionTraits{A::GlobalCanvas, "global_shortcuts/global_canvas", {}, P::None},
        GlobalActionTraits{
            A::SwitchWindowGroup, "global_shortcuts/switch_window_group", {}, P::None},
        GlobalActionTraits{A::ScreenshotSave, "global_shortcuts/screenshot_save", F::Screenshot,
                           P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotQuickSave, "global_shortcuts/screenshot_quick_save",
                           F::Screenshot, P::ScreenRecording},
        GlobalActionTraits{A::HideShowAllWindows, "global_shortcuts/hide_show_all_windows",
                           F::PinToScreen, P::None},
        GlobalActionTraits{A::ScreenshotOcrCopy, "global_shortcuts/screenshot_ocr_copy",
                           F::Screenshot, P::ScreenRecording},
        GlobalActionTraits{A::ToggleWindowUnderCursorAlwaysOnTop,
                           "global_shortcuts/toggle_window_under_cursor_always_on_top",
                           {},
                           P::None},
        GlobalActionTraits{A::ScreenshotScrolling, "global_shortcuts/screenshot_scrolling",
                           F::Screenshot, P::ScreenRecording},
        GlobalActionTraits{A::ScreenshotPinWindowToScreen,
                           "global_shortcuts/screenshot_pin_window_to_screen", F::PinToScreen,
                           P::ScreenRecording}};
}();

static_assert(globalActionTraitsCatalog.size() ==
              static_cast<std::size_t>(GlobalShortcutAction::ScreenshotPinWindowToScreen) + 1);
static_assert([] {
    for (std::size_t index = 0; index < globalActionTraitsCatalog.size(); ++index)
        if (static_cast<std::size_t>(globalActionTraitsCatalog[index].action) != index)
            return false;
    return true;
}());

[[nodiscard]] constexpr const GlobalActionTraits* globalActionTraits(GlobalShortcutAction action) {
    const auto index = static_cast<std::size_t>(action);
    return index < globalActionTraitsCatalog.size() ? &globalActionTraitsCatalog[index] : nullptr;
}

[[nodiscard]] inline QString globalShortcutConfigurationKey(GlobalShortcutAction action) {
    const auto* traits = globalActionTraits(action);
    return traits ? QString::fromLatin1(traits->configurationKey) : QString();
}

[[nodiscard]] constexpr bool globalActionSupportedInBuild(GlobalShortcutAction action) {
    using Action = GlobalShortcutAction;
#ifndef Q_OS_WIN
    if (action == Action::ToggleWindowUnderCursorAlwaysOnTop)
        return false;
#endif
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    if (action == Action::ScreenshotPinWindowToScreen)
        return false;
#endif
    return globalActionTraits(action) != nullptr;
}

} // namespace snow_shot::presentation
