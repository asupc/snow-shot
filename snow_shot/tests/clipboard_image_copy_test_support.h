// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "test_async_support.h"
#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include <QApplication>
#include <QMimeData>

namespace clipboard_test {
inline QImage prepareClipboardImage(ScreenshotRecognitionSessionController& session) {
    const auto publication =
        ScreenshotClipboardService::reservePublication(QApplication::clipboard());
    QImage image;
    test_async::require(session.prepareClipboardCopy(
                            ScreenshotRecognitionCopy::Result, nullptr, publication,
                            [&](auto mime, const QString& error) {
                                test_async::require(error.isEmpty() && mime && mime->hasImage() &&
                                                        !mime->hasText(),
                                                    "clipboard copy prepares only an image");
                                image = qvariant_cast<QImage>(mime->imageData());
                            }),
                        "accept clipboard image copy");
    test_async::waitUntil([&] { return !image.isNull(); }, "finish clipboard image copy");
    return image;
}
} // namespace clipboard_test
