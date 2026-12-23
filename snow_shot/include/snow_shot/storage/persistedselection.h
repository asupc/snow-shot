#ifndef SNOW_SHOT_STORAGE_PERSISTEDSELECTION_H
#define SNOW_SHOT_STORAGE_PERSISTEDSELECTION_H

#include "snow_shot/image/screenshotlayoutcompaction.h"
#include "snow_shot/image/screenshotregiongeometry.h"
#include "snow_shot/image/screenshotselectionbordertype.h"

#include <QColor>
#include <QPoint>
#include <QRect>

#include <optional>

namespace snow_shot::storage {

struct PersistedSelection {
    QRect rectangle;
    int cornerRadius = 0;
    int shadowWidth = 0;
    QColor shadowColor;
    bool lockAspectRatio = false;
    bool lockDragAspectRatio = false;
    std::optional<ScreenshotRegionGeometry> region;
    ScreenshotLayoutCompaction layoutCompaction = {};
    int backgroundOpacityPercent = 0;
    ScreenshotSelectionBorderType borderType = ScreenshotSelectionBorderType::Shadow;
    int borderWidth = 0;
    QColor borderColor = QColor(Qt::white);
    int backgroundBlurPercent = 0;
    QPoint shadowOffset = {};
    QPoint borderOffset = {};

    [[nodiscard]] QPoint effectOffset() const {
        return borderType == ScreenshotSelectionBorderType::Border ? borderOffset : shadowOffset;
    }

    [[nodiscard]] int effectWidth() const {
        return borderType == ScreenshotSelectionBorderType::Border ? borderWidth : shadowWidth;
    }
    [[nodiscard]] QColor effectColor() const {
        return borderType == ScreenshotSelectionBorderType::Border ? borderColor : shadowColor;
    }

    bool operator==(const PersistedSelection&) const = default;
};

} // namespace snow_shot::storage

#endif // SNOW_SHOT_STORAGE_PERSISTEDSELECTION_H
