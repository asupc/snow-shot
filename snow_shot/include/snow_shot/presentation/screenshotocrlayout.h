#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTOCRLAYOUT_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTOCRLAYOUT_H

#include "snow_shot/presentation/screenshotocrpresentation.h"

namespace snow_shot::presentation {
// Membership comes exclusively from the paragraph operation. Spatial ordering is independent.
[[nodiscard]] std::optional<QVector<ScreenshotOcrLine>>
mergeOcrParagraphs(const QVector<ScreenshotOcrLine>& lines, const QVector<QVector<int>>& groups,
                   QVector<QVector<int>>* sourceIndices = nullptr);
} // namespace snow_shot::presentation

#endif
