// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/presentation/screenshotpinnedrecognition.h"
#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotocrtexttransform.h"
#include "snow_shot/app/edition.h"
#include <QDataStream>
#include <QIODevice>

namespace {
QTransform imagePixelsToCanvasTransform(const QTransform& imageTransform,
                                        const QSize& transformedPixels, const QRectF& contentRect) {
    QTransform pixelsToCanvas;
    pixelsToCanvas.translate(contentRect.left(), contentRect.top());
    pixelsToCanvas.scale(
        transformedPixels.width() > 0 ? contentRect.width() / transformedPixels.width() : 1,
        transformedPixels.height() > 0 ? contentRect.height() / transformedPixels.height() : 1);
    return imageTransform * pixelsToCanvas;
}
} // namespace

std::shared_ptr<ScreenshotOcrPresentation> transformScreenshotPinnedOcrPresentation(
    const ScreenshotOcrPresentation& source, const QRectF& sourceRect, const QSize& sourcePixels,
    const QTransform& imageTransform, const QSize& transformedPixels, const QRectF& contentRect) {
    auto result = std::make_shared<ScreenshotOcrPresentation>();
    result->selection = contentRect.toAlignedRect();
    result->solidBackgroundFill = source.solidBackgroundFill;
    result->lines = source.lines;
    const qreal sourceScaleX =
        sourceRect.width() > 0 ? sourcePixels.width() / sourceRect.width() : 1;
    const qreal sourceScaleY =
        sourceRect.height() > 0 ? sourcePixels.height() / sourceRect.height() : 1;
    const QTransform pixelsToCanvas =
        imagePixelsToCanvasTransform(imageTransform, transformedPixels, contentRect);
    const auto mapPoint = [&](const QPointF& point) {
        const QPointF pixel((point.x() - sourceRect.left()) * sourceScaleX,
                            (point.y() - sourceRect.top()) * sourceScaleY);
        return pixelsToCanvas.map(pixel);
    };
    for (auto& line : result->lines) {
        for (auto& point : line.quad)
            point = mapPoint(point);
        for (auto& quad : line.sourceLineQuads)
            for (auto& point : quad)
                point = mapPoint(point);
    }
    result->prepareForRendering();
    return result;
}

namespace {
bool readPinnedRecognitionPayload(QDataStream& stream, bool legacyTableFlag,
                                  ScreenshotRecognitionResults& results) {
    stream.setVersion(QDataStream::Qt_6_11);
    quint8 hasText = 0, hasTable = 0, hasQr = 0;
    stream >> results.key >> hasText;
    if (legacyTableFlag)
        stream >> hasTable;
    stream >> hasQr;
    if (stream.status() != QDataStream::Ok)
        return false;
    if (hasText) {
        auto presentation = std::make_shared<ScreenshotOcrPresentation>();
        qint64 lineCount = 0;
        QString textError;
        stream >> textError >> presentation->selection >> lineCount;
        if (stream.status() != QDataStream::Ok || lineCount < 0 || lineCount > 10000)
            return false;
        for (int index = 0; index < lineCount; ++index) {
            ScreenshotOcrLine line;
            quint8 direction = 0;
            stream >> line.text >> line.confidence >> line.quad >> direction;
            if (stream.status() != QDataStream::Ok)
                return false;
            line.direction = direction != 0 ? ScreenshotOcrTextDirection::Vertical
                                            : ScreenshotOcrTextDirection::Horizontal;
            presentation->lines.push_back(std::move(line));
        }
        presentation->prepareForRendering();
        ScreenshotOcrRecognitionResult text;
        text.presentation = std::move(presentation);
        text.error = std::move(textError);
        results.text = std::move(text);
    }
    if (hasTable) {
        QString html, error, code;
        qint32 httpStatus = 0;
        stream >> html >> error >> code >> httpStatus;
        if (stream.status() != QDataStream::Ok)
            return false;
    }
    if (hasQr) {
        QStringList contents;
        QString error;
        stream >> contents >> error;
        if (stream.status() != QDataStream::Ok)
            return false;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        ScreenshotQrRecognitionResult qr;
        qr.contents = std::move(contents);
        qr.error = std::move(error);
        results.qr = std::move(qr);
#endif
    }
    return stream.status() == QDataStream::Ok && stream.atEnd();
}
} // namespace

ScreenshotRecognitionResults decodeScreenshotPinnedRecognition(const QByteArray& bytes) {
    ScreenshotRecognitionResults results;
    if (bytes.isEmpty())
        return results;
    QDataStream stream(bytes);
    if (readPinnedRecognitionPayload(stream, false, results))
        return results;
    results = {};
    QDataStream legacyStream(bytes);
    if (readPinnedRecognitionPayload(legacyStream, true, results))
        return results;
    return {};
}

ScreenshotRecognitionResults
transformScreenshotPinnedRecognition(ScreenshotRecognitionResults results, const QRectF& sourceRect,
                                     const QSize& sourcePixels, const QTransform& imageTransform,
                                     const QSize& transformedPixels, const QRectF& contentRect) {
    if (results.text && results.text->presentation)
        results.text->presentation = transformScreenshotPinnedOcrPresentation(
            *results.text->presentation, sourceRect, sourcePixels, imageTransform,
            transformedPixels, contentRect);
    return results;
}
