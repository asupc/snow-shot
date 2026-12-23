#include "snow_shot/presentation/screenshotrecognitionimage.h"
#include "snow_shot/presentation/screenshotocrtextlayout.h"
#include "snow_shot/presentation/screenshotocrvisuals.h"
#include "snow_draw_qt/snow_canvas_image.h"
#include "../../test-support/virtualmemory.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

ScreenshotRecognitionImageSnapshot fixture() {
    ScreenshotRecognitionImageSnapshot snapshot;
    snapshot.image = QImage(320, 180, QImage::Format_ARGB32_Premultiplied);
    snapshot.image.fill(QColor(230, 240, 250));
    snapshot.canvasRect = QRectF(640, 360, 320, 180);
    snapshot.font = QGuiApplication::font();
    snapshot.textColor = Qt::black;
    ScreenshotOcrLine line;
    line.text = QStringLiteral("Recognized result");
    line.quad = {{660, 380}, {920, 380}, {920, 420}, {660, 420}};
    snapshot.lines.push_back(line);
    return snapshot;
}

void nativeBlurLuminanceMatchesConvertedPixels() {
    const QPolygonF quad{{0, 0}, {4, 0}, {4, 4}, {0, 4}};
    for (const auto format :
         {QImage::Format_RGB32, QImage::Format_ARGB32, QImage::Format_ARGB32_Premultiplied}) {
        QImage image(4, 4, format);
        for (int i = 0; i < 256; ++i) {
            image.fill(QColor(i, 255 - i, (i * 37) % 256));
            if (image.hasAlphaChannel())
                image.setPixelColor(2, 1, QColor(0, 0, 0, 120));
            const auto native = ScreenshotOcrLuminanceRange::sample(image, image.rect(), quad);
            const auto converted = image.convertToFormat(QImage::Format_RGBA8888);
            require(native == ScreenshotOcrLuminanceRange::sample(converted, image.rect(), quad) &&
                        native.minimum == native.maximum,
                    "native luminance must match QColor and ignore translucent pixels");
        }
    }
}

void blurContrastUsesTheRenderedTintWithoutChangingSourceInk() {
    auto snapshot = fixture();
    snapshot.image = QImage(600, 240, QImage::Format_ARGB32_Premultiplied);
    snapshot.image.fill(QColor(48, 52, 65));
    {
        QPainter painter(&snapshot.image);
        painter.fillRect(300, 0, 300, 240, QColor(174, 148, 127));
        for (int x = 124; x < 476; x += 11)
            painter.fillRect(x, 103, 6, 18, Qt::white);
    }
    snapshot.canvasRect = QRectF(-100, 50, 300, 120);
    snapshot.lines[0].quad = {{-40, 100}, {140, 100}, {140, 112}, {-40, 112}};
    ScreenshotOcrPresentation worker;
    worker.lines = snapshot.lines;
    prepareScreenshotOcrTextColors(worker, snapshot.image, snapshot.canvasRect);
    prepareScreenshotOcrFillColors(worker, snapshot.image, snapshot.canvasRect, false);
    auto live = worker;
    for (const auto tint : {Qt::white, Qt::black}) {
        const auto renderedBackground =
            renderScreenshotOcrBackground(snapshot.image, snapshot.canvasRect, worker, tint);
        require(renderedBackground.applyContrast(worker),
                "a successful render must supply contrast");
        snapshot.filteredImage = renderedBackground.image;
        snapshot.filteredCanvasRect = renderedBackground.canvasRect;
        const auto cropOrigin =
            ((snapshot.filteredCanvasRect.topLeft() - snapshot.canvasRect.topLeft()) * 2).toPoint();
        require(!snapshot.filteredImage.isNull() && cropOrigin != QPoint() &&
                    snapshot.filteredImage.pixelColor(QPoint(200, 112) - cropOrigin) !=
                        snapshot.filteredImage.pixelColor(QPoint(400, 112) - cropOrigin),
                "the cropped background must retain the blur on both sides of the split");
        require(!ScreenshotOcrBackground{}.applyContrast(worker) &&
                    worker.lines.at(0).blurredBackground == renderedBackground.luminance.at(0),
                "failed renders must not clear a previously measured contrast");
        require(live.applyPreparedColors(worker) && !live.applyPreparedColors(worker),
                "only a change to the rendered tint must invalidate the live text");
        snapshot.lines = live.lines;
        require(snapshot.lines.at(0).sourceTextColor == Qt::white &&
                    !snapshot.lines.at(0).backgroundFillColor.isValid(),
                "blur contrast must not overwrite the original ink or enable solid fill");
        auto reference = snapshot;
        reference.lines[0].blurredBackground = {};
        reference.lines[0].sourceTextColor = tint == Qt::white ? Qt::black : Qt::white;
        const auto rendered = renderScreenshotRecognitionImage(snapshot);
        require(!rendered.isNull() && rendered == renderScreenshotRecognitionImage(reference),
                "light blur needs black text and dark blur must restore readable white ink");
        reference.lines[0].sourceTextColor = tint;
        require(rendered != renderScreenshotRecognitionImage(reference),
                "the comparison must include visible text");
    }
}

void rendersNativeCoordinatesAndPreservesSource() {
    auto snapshot = fixture();
    snapshot.image.setDevicePixelRatio(2.0);
    const QImage source = snapshot.image;
    const QImage rendered = renderScreenshotRecognitionImage(snapshot);
    require(rendered.size() == source.size() && rendered.devicePixelRatio() == 1.0,
            "export retains physical image resolution regardless of display DPR");
    require(snapshot.image == source, "worker render must not mutate source image");
    require(rendered.pixelColor(0, 0) == source.pixelColor(0, 0),
            "non-text image pixels are preserved");
    int textPixels = 0;
    for (int y = 0; y < rendered.height(); ++y) {
        for (int x = 0; x < rendered.width(); ++x) {
            if (rendered.pixelColor(x, y) != source.pixelColor(x, y)) {
                require(QRect(20, 20, 260, 40).contains(x, y), "text stays in its output quad");
                ++textPixels;
            }
        }
    }
    require(textPixels > 100, "recognized text is rasterized");
    snapshot.lines.clear();
    require(renderScreenshotRecognitionImage(snapshot).pixelColor(70, 30) ==
                source.pixelColor(70, 30),
            "pending and empty recognition preserve the currently displayed source");
}

void displayedBackgroundUsesCanvasCoordinates() {
    auto snapshot = fixture();
    snapshot.lines.clear();
    snapshot.filteredImage = QImage(40, 20, QImage::Format_ARGB32_Premultiplied);
    snapshot.filteredImage.fill(Qt::green);
    snapshot.filteredCanvasRect = QRectF(680, 380, 40, 20);
    QImage image = renderScreenshotRecognitionImage(snapshot);
    require(image.pixelColor(45, 25) == QColor(Qt::green) &&
                image.pixelColor(39, 25) == snapshot.image.pixelColor(39, 25),
            "displayed filtered patch uses canvas coordinates without covering other image pixels");
}

void viewportCropAndOpacityPreserveSourceCoordinates() {
    for (const qreal scale : {0.5, 1.25, 2.0}) {
        auto snapshot = fixture();
        snapshot.image = snapshot.image.scaled(qRound(320 * scale), qRound(180 * scale));
        snapshot.filteredImage = QImage(40, 20, QImage::Format_ARGB32_Premultiplied);
        snapshot.filteredImage.fill(Qt::green);
        snapshot.filteredCanvasRect = QRectF(680, 440, 40, 20);
        const auto full = renderScreenshotRecognitionImage(snapshot);
        snapshot.visibleCanvasRect = QRectF(660, 380, 200, 120);
        const auto crop = full.copy(qRound(20 * scale), qRound(20 * scale), qRound(200 * scale),
                                    qRound(120 * scale));
        require(!crop.isNull() && renderScreenshotRecognitionImage(snapshot) == crop,
                "a pin crop keeps filtered pixels and text in source coordinates");
        snapshot.outputOpacity = 0.5;
        const auto translucent = renderScreenshotRecognitionImage(snapshot);
        const auto patch = translucent.pixelColor(qRound(32 * scale), qRound(68 * scale));
        require(translucent.size() == crop.size() && patch == QColor(0, 255, 0, 128) &&
                    translucent.pixelColor(0, 0).alpha() == 128,
                "apply pin opacity once to both the image and the recognition overlay");
        require(renderScreenshotRecognitionImage(snapshot, [] { return true; }).isNull(),
                "cancelled viewport rendering publishes no image");
    }
}

void layoutModesAndTransformsRenderOnWorkers() {
    for (bool vertical : {false, true}) {
        for (bool paragraph : {false, true}) {
            auto snapshot = fixture();
            snapshot.lines[0].direction = vertical ? ScreenshotOcrTextDirection::Vertical
                                                   : ScreenshotOcrTextDirection::Horizontal;
            snapshot.lines[0].paragraph = paragraph;
            snapshot.lines[0].text =
                QString::fromUtf8("繁體文字 Á العربية 👩‍💻");
            snapshot.lines[0].quad = {{675, 375}, {820, 390}, {805, 525}, {660, 510}};
            const QImage expected = renderScreenshotRecognitionImage(snapshot);
            auto result = std::async(std::launch::async, [snapshot]() {
                return renderScreenshotRecognitionImage(snapshot);
            });
            require(
                !expected.isNull() && result.get() == expected,
                "Unicode, vertical and paragraph layout are deterministic on independent workers");
            require(expected != snapshot.image, "transformed Unicode text produces visible pixels");
        }
    }
}

void sourceRowsSurviveImageExportOnWorkers() {
    auto snapshot = fixture();
    snapshot.image = QImage(360, 160, QImage::Format_ARGB32_Premultiplied);
    snapshot.image.fill(Qt::white);
    snapshot.canvasRect = QRectF(-180, -80, 360, 160);
    auto& line = snapshot.lines[0];
    line.text = QString(31, QChar(0x7530));
    line.paragraph = true;
    line.quad = QPolygonF(QRectF(-150, -50, 300, 96));
    line.quad.removeLast();
    for (const QRectF& row :
         {QRectF(-150, -50, 300, 24), QRectF(-150, -14, 300, 24), QRectF(-150, 22, 180, 24)}) {
        QPolygonF quad(row);
        quad.removeLast();
        line.sourceLineQuads.push_back(quad);
    }
    const QImage expected = renderScreenshotRecognitionImage(snapshot);
    auto worker = std::async(std::launch::async,
                             [snapshot]() { return renderScreenshotRecognitionImage(snapshot); });
    require(worker.get() == expected, "source row export is deterministic on a worker thread");
    const auto inkBounds = [&](const QRect& region) {
        QRect bounds;
        for (int y = region.top(); y <= region.bottom(); ++y) {
            for (int x = region.left(); x <= region.right(); ++x) {
                if (expected.pixelColor(x, y).red() < 80)
                    bounds = bounds.united(QRect(x, y, 1, 1));
            }
        }
        return bounds;
    };
    for (const QRect& row :
         {QRect(30, 30, 300, 24), QRect(30, 66, 300, 24), QRect(30, 102, 180, 24)}) {
        const QRect ink = inkBounds(row);
        require(ink.width() >= row.width() * 0.9 && ink.height() >= row.height() * 0.65,
                "image export preserves the full source rows and shorter final row");
    }
    require(inkBounds(QRect(30, 56, 300, 8)).isEmpty() &&
                inkBounds(QRect(30, 92, 300, 8)).isEmpty() &&
                inkBounds(QRect(212, 102, 118, 24)).isEmpty(),
            "image export preserves source line gaps and the shorter final row boundary");
    line.sourceLineQuads.clear();
    const QImage fallback = renderScreenshotRecognitionImage(snapshot);
    line.sourceLineQuads = {line.quad, line.quad};
    require(renderScreenshotRecognitionImage(snapshot) == fallback,
            "image export falls back to paragraph layout for overlapping source rows");
}

void largeWorkerOutputRetainsManagedOwnership() {
    auto snapshot = fixture();
    snapshot.image = snowCanvasAllocateImage(QSize(1025, 513), QImage::Format_ARGB32_Premultiplied);
    require(!snapshot.image.isNull(), "large recognition fixture must allocate");
    snapshot.image.fill(Qt::white);
    snapshot.image.setDevicePixelRatio(2.0);
    const auto* original = snapshot.image.constBits();
    auto worker = std::async(std::launch::async,
                             [snapshot] { return renderScreenshotRecognitionImage(snapshot); });
    QImage rendered = worker.get();
    require(!rendered.isNull() && rendered.constBits() != original &&
                snapshot.image.constBits() == original && snapshot.image.devicePixelRatio() == 2.0,
            "recognition must detach into owned output without altering its capture lease");
    const auto* middle = rendered.constBits() + rendered.sizeInBytes() / 2;
    require(snow::test_support::virtualMemoryMapped(middle),
            "recognition output must own live mapped storage");
    rendered = {};
    require(!snow::test_support::virtualMemoryMapped(middle),
            "completed worker output must release its final pixel pages");
}

void cancellationAndInvalidInputNeverPublishPartialImages() {
    auto snapshot = fixture();
    int polls = 0;
    require(renderScreenshotRecognitionImage(snapshot, [&]() { return ++polls >= 2; }).isNull(),
            "mid-render cancellation discards partial output");
    snapshot.canvasRect = {};
    require(renderScreenshotRecognitionImage(snapshot).isNull(),
            "invalid geometry fails rendering");
    snapshot = fixture();
    snapshot.lines[0].quad[0].setX(std::numeric_limits<qreal>::quiet_NaN());
    require(renderScreenshotRecognitionImage(snapshot) == snapshot.image,
            "malformed text geometry cannot corrupt the exported image");
}
} // namespace

int main(int argc, char** argv) {
    QGuiApplication application(argc, argv);
#if defined(Q_OS_WIN)
    if (QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/segoeui.ttf")) < 0 ||
        QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyh.ttc")) < 0)
        return 3;
    QGuiApplication::setFont(QFont(QStringLiteral("Segoe UI")));
#endif

    try {
        nativeBlurLuminanceMatchesConvertedPixels();
        blurContrastUsesTheRenderedTintWithoutChangingSourceInk();
        rendersNativeCoordinatesAndPreservesSource();
        displayedBackgroundUsesCanvasCoordinates();
        viewportCropAndOpacityPreserveSourceCoordinates();
        layoutModesAndTransformsRenderOnWorkers();
        sourceRowsSurviveImageExportOnWorkers();
        largeWorkerOutputRetainsManagedOwnership();
        cancellationAndInvalidInputNeverPublishPartialImages();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
