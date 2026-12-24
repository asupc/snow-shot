#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTSELECTIONEXPORTWORKFLOWPORTS_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTSELECTIONEXPORTWORKFLOWPORTS_H

#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotgeometry.h"
#include "snow_shot/presentation/screenshotresultcompositor.h"
#include "snow_shot/presentation/screenshotselectionparams.h"

#include <QImage>
#include <QRect>

#include <functional>

class QObject;

struct ScreenshotSelectionClipboardResult {
    QImage image;
    ScreenshotClipboardPayload payload;

    [[nodiscard]] bool isValid() const {
        return !image.isNull() && !image.size().isEmpty() && payload.isValid();
    }
};

class ScreenshotSelectionImageComposerPort {
  public:
    using ImageCallback = std::function<void(QImage)>;
    using ClipboardCallback = std::function<void(ScreenshotSelectionClipboardResult)>;

    virtual ~ScreenshotSelectionImageComposerPort() = default;

    [[nodiscard]] virtual bool
    requestSelectionResult(const QRect& selection, const ScreenshotResultStyle& style,
                           QObject* receiver, ImageCallback callback,
                           ScreenshotLayoutCompaction compaction = {}) = 0;
    [[nodiscard]] virtual bool
    requestSelectionClipboard(const QRect& selection, const ScreenshotResultStyle& style,
                              QObject* receiver, ClipboardCallback callback,
                              ScreenshotLayoutCompaction compaction = {}) = 0;
};

class ScreenshotSelectionExportDestinationPort {
  public:
    using ClipboardCompletion = std::function<void(bool)>;

    virtual ~ScreenshotSelectionExportDestinationPort() = default;

    [[nodiscard]] virtual bool publishClipboard(QObject* receiver,
                                                ScreenshotClipboardPayload payload,
                                                ClipboardCompletion completion) = 0;
    [[nodiscard]] virtual bool publishClipboard(QObject* receiver,
                                                ScreenshotClipboardPayload payload,
                                                ClipboardCompletion completion,
                                                quint64 publicationId) {
        Q_UNUSED(publicationId);
        return publishClipboard(receiver, std::move(payload), std::move(completion));
    }
};

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTSELECTIONEXPORTWORKFLOWPORTS_H
