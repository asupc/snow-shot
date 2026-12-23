// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

// Each publication replaces one complete part of the current recognition presentation.
// An idle session has no work or results, regardless of which providers are available.
struct ScreenshotRecognitionProgress {
    bool ocr = false;
    bool qr = false;

    [[nodiscard]] bool operator==(const ScreenshotRecognitionProgress&) const = default;
};

struct ScreenshotRecognitionTextState {
    enum class Mode { Preview, Editing };
    bool available = false;
    Mode mode = Mode::Preview;
    bool canUndo = false;
    bool canRedo = false;
    bool canReset = false;
    bool canChangeModel = false;
    QString formatting;
    QString punctuation;

    [[nodiscard]] bool editing() const {
        return mode == Mode::Editing;
    }
    [[nodiscard]] bool operator==(const ScreenshotRecognitionTextState&) const = default;
};

