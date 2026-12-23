#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTDOCUMENTPRESENTATION_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTDOCUMENTPRESENTATION_H

#include "snow_shot/presentation/screenshotclipboardcontent.h"
#include "snow_shot/presentation/screenshotrecognitionresults.h"
#include "snow_shot/presentation/screenshotselectionparams.h"

#include <QByteArray>
#include <QImage>
#include <QRect>
#include <QString>
#include <QVector>

#include <optional>

struct ScreenshotDocumentDisplay {
    QString stableId;
    QString name;
    QImage image;
    std::optional<QPoint> sourceCanvasOrigin{};
    std::optional<QRect> sourceCanvasRect{};
    bool canvasUsesPoints = false;
    qreal backingScale = 0.0;
    quint32 nativeDisplayId = 0;
    QImage cursorPatch{};
    QRect cursorPixelRect{};
};

struct ScreenshotDocumentPresentation {
    QRect recordedCanvasBounds;
    ScreenshotSelectionParams selection;
    QByteArray canvasHistory;
    QVector<ScreenshotDocumentDisplay> displays;
    bool cursorVisible = false;
    bool cursorAvailable = false;
    QByteArray documentSession;
    ScreenshotClipboardOriginalContent originalContent;
    ScreenshotRecognitionResults recognitionResults;
    QString tool;
};

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTDOCUMENTPRESENTATION_H
