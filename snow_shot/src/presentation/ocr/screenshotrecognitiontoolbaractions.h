// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include "snow_shot/presentation/screenshottoolpalette.h"

// Hosts add their own visibility and copy actions. Resolve the palette at publication
// time because the host can replace or release its toolbar.
[[nodiscard]] inline ScreenshotRecognitionSessionActions
makeScreenshotRecognitionToolbarActions(auto toolbarPalette) {
    ScreenshotRecognitionSessionActions actions;
    actions.setRecognitionTextState = [toolbarPalette](const ScreenshotRecognitionTextState& text) {
        if (auto* palette = toolbarPalette())
            palette->setRecognitionTextState(text);
    };
    actions.setRecognitionProgress =
        [toolbarPalette](const ScreenshotRecognitionProgress& progress) {
            if (auto* palette = toolbarPalette())
                palette->setRecognitionProgress(progress);
        };
    return actions;
}
