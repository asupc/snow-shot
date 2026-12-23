#include "snow_shot/presentation/screenshotocrtextlayout.h"

#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
int failures = 0;
void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        ++failures;
    }
}

QPolygonF quad(const QRectF& rect) {
    return {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()};
}

QImage paint(ScreenshotOcrTextLayout& layout, const QTransform& transform) {
    QImage image(1000, 220, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setTransform(transform);
    layout.paint(&painter);
    return image;
}

int coloredPixels(const QImage& image, const QColor& color, const QRect& area) {
    int count = 0;
    const QRect bounds = area.intersected(image.rect());
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        for (int x = bounds.left(); x <= bounds.right(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (pixel.alpha() >= 180 && std::abs(pixel.red() - color.red()) <= 3 &&
                std::abs(pixel.green() - color.green()) <= 3 &&
                std::abs(pixel.blue() - color.blue()) <= 3)
                ++count;
        }
    }
    return count;
}

void sourceRowsKeepTheirBoxesAndSelection() {
    ScreenshotOcrLine line;
    line.text = QStringLiteral("Agyp Agyp Agyp Agyp Agyp Agyp Agyp Agyp");
    line.paragraph = true;
    line.quad = quad(QRectF(20, 20, 824, 80));
    line.sourceLineQuads = {quad(QRectF(20, 20, 800, 30)), quad(QRectF(44, 70, 800, 30))};
    ScreenshotOcrTextLayout layout;
    QTransform transform;
    const QFont font = QGuiApplication::font();
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform) &&
                layout.usesSourceRows(),
            "short source rows must retain their original slots with added spacing");
    const auto fragments = layout.rangeFragments({0, static_cast<int>(line.text.size())});
    require(fragments.size() == 2, "selected source text must retain both visual rows");
    const auto baseline = paint(layout, transform);
    for (const auto& sourceQuad : line.sourceLineQuads) {
        const QRect bounds = sourceQuad.boundingRect().toRect();
        const auto hasInk = [&](int left, int right) {
            for (int x = left; x < right; ++x) {
                for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
                    if (qAlpha(baseline.pixel(x, y)) > 32)
                        return true;
                }
            }
            return false;
        };
        require(hasInk(bounds.left(), bounds.left() + 3) &&
                    hasInk(bounds.right() - 2, bounds.right() + 1),
                "each paragraph row must paint near both ends of its original slot");
    }
    layout.setSelection({0, static_cast<int>(line.text.size())});
    layout.setSelection({});
    require(paint(layout, transform) == baseline, "selection must not alter source glyph layout");
}

void verticalSourceTextDoesNotStretchItsSpacing() {
    ScreenshotOcrLine line;
    line.text = QStringLiteral("\u7530\u7530");
    line.direction = ScreenshotOcrTextDirection::Vertical;
    line.quad = quad(QRectF(20, 20, 24, 120));
    ScreenshotOcrTextLayout layout;
    QTransform transform;
    const QFont font = QGuiApplication::font();
    qreal size = 0;
    require(
        configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform, &size),
        "vertical source text must configure");
    const auto original = paint(layout, transform);
    const auto originalSize = size;
    line.quad = quad(QRectF(20, 20, 24, 150));
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform,
                                             &size) &&
                std::abs(size - originalSize) < 0.001 && paint(layout, transform) == original,
            "unused column height must not stretch vertical glyph spacing or change font size");
}

void outputTransformsPreserveSourceLayout() {
    const QFont font = QGuiApplication::font();
    for (const bool vertical : {false, true}) {
        ScreenshotOcrLine line;
        line.direction = vertical ? ScreenshotOcrTextDirection::Vertical
                                  : ScreenshotOcrTextDirection::Horizontal;
        line.quad = quad(vertical ? QRectF(17, 11, 25, 142) : QRectF(17, 11, 143, 26));
        line.text = QStringLiteral("Testing a source row");
        ScreenshotOcrTextLayout layout;
        QTransform reference;
        require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &reference),
                "fit the source-space reference");
        const auto bounds = layout.boundingRect();
        const auto em = layout.fontPixelSize();
        for (const auto& output : {QTransform::fromScale(0.4, 0.4), QTransform::fromScale(2, 2),
                                   QTransform().translate(19, 26).rotate(23).scale(2, 1.5)}) {
            QTransform fitted;
            require(configureScreenshotOcrTextLayout(layout, line, output, font, Qt::black, {},
                                                     &fitted) &&
                        layout.fontPixelSize() == em && layout.boundingRect() == bounds &&
                        fitted == reference * output,
                    "zoom and export transforms must map the same OCR geometry");
        }
    }
}

void sourceColorsPaintWithoutChangingSelectionOrShaping() {
    ScreenshotOcrLine line;
    line.text = QStringLiteral("Colored readable text");
    line.quad = quad(QRectF(20, 20, 700, 30));
    line.backgroundFillColor = Qt::white;
    line.sourceTextColor = QColor(20, 40, 190);
    ScreenshotOcrTextLayout layout;
    QTransform transform;
    const QFont font = QGuiApplication::font();
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform),
            "colored source text must configure");
    auto image = paint(layout, transform);
    require(coloredPixels(image, line.sourceTextColor, image.rect()) > 30,
            "estimated ink must override the black/white contrast fallback");
    const auto bounds = layout.boundingRect();
    line.sourceTextColor = QColor(190, 30, 25);
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform),
            "a color-only update must configure");
    image = paint(layout, transform);
    require(coloredPixels(image, line.sourceTextColor, image.rect()) > 30 &&
                layout.boundingRect() == bounds,
            "cached shaping must accept a new color without moving glyphs");
    layout.setSelection({0, static_cast<int>(line.text.size())});
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setTransform(transform);
        layout.paint(&painter, Qt::yellow, Qt::green);
    }
    require(coloredPixels(image, Qt::green, image.rect()) > 30 &&
                coloredPixels(image, line.sourceTextColor, image.rect()) == 0,
            "selection foreground must still override source ink");
    layout.setSelection({});
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setTransform(transform);
        layout.paint(&painter, Qt::yellow, Qt::green,
                     ScreenshotOcrTextLayout::PaintMode::SelectionOnly);
    }
    require(coloredPixels(image, line.sourceTextColor, image.rect()) == 0,
            "selection-only overlays must never reveal estimated text");
    line.sourceTextColor = QColor();
    line.backgroundFillColor = Qt::black;
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform),
            "uncertain source text must configure");
    image = paint(layout, transform);
    require(coloredPixels(image, Qt::white, image.rect()) > 30,
            "uncertain text must retain the existing dark-background fallback");
}

void lowContrastInkFallsBackAgainstTheRenderedFill() {
    ScreenshotOcrLine line;
    line.text = QStringLiteral("Readable caption");
    line.quad = quad(QRectF(20, 20, 360, 40));
    line.sourceTextColor = Qt::white;
    line.backgroundFillColor = QColor(253, 253, 253);
    ScreenshotOcrTextLayout layout;
    QTransform transform;
    const auto paints = [&](const QColor& expected) {
        if (!configureScreenshotOcrTextLayout(layout, line, {}, QGuiApplication::font(), Qt::red,
                                              {}, &transform))
            return false;
        const auto image = paint(layout, transform);
        return coloredPixels(image, expected, image.rect()) > 30;
    };
    require(paints(Qt::black), "near-white fills must not hide white text");
    line.sourceTextColor = QColor(27, 32, 40);
    line.backgroundFillColor = line.sourceTextColor;
    require(paints(Qt::white), "dark ink matching the fill must render white");
    line.backgroundFillColor = QColor(238, 240, 245);
    require(paints(line.sourceTextColor), "a fill change must restore readable source ink");
    line.backgroundFillColor = Qt::white;
    line.sourceTextColor = QColor(148, 148, 148);
    require(paints(line.sourceTextColor), "ink just above 3:1 must retain its source color");
    line.sourceTextColor = QColor(149, 149, 149);
    require(paints(Qt::black), "ink just below 3:1 must fall back to black on white");
    line.backgroundFillColor = QColor();
    require(paints(line.sourceTextColor), "an unknown background must preserve source ink");
    line.blurredBackground = {0.25, 0.8};
    line.sourceTextColor = Qt::blue;
    require(paints(Qt::black), "contrast must be sufficient even on the darker side of the blur");
    line.blurredBackground = {0.4, 0.8};
    require(paints(Qt::blue), "a readable colored caption must keep its original ink on blur");
    line.sourceTextColor = QColor();
    require(paints(Qt::black), "a low-contrast theme color must also adapt to a light blur");
}

void wordColorsCanArriveAfterSourceRowFitting() {
    ScreenshotOcrLine line;
    line.text = QStringLiteral("Colored text Colored text Colored text Colored text");
    line.paragraph = true;
    line.quad = quad(QRectF(20, 20, 800, 80));
    line.sourceLineQuads = {quad(QRectF(20, 70, 800, 30)), quad(QRectF(20, 20, 300, 30)),
                            quad(QRectF(330, 20, 490, 30))};
    ScreenshotOcrTextLayout layout;
    QTransform transform;
    require(configureScreenshotOcrTextLayout(layout, line, {}, QGuiApplication::font(), Qt::black,
                                             {}, &transform) &&
                layout.usesSourceRows(),
            "word grouping must not require ink estimates");
    line.sourceLineTextColors = {Qt::blue, Qt::red, QColor()};
    require(layout.updateColors(line, Qt::black) &&
                coloredPixels(paint(layout, transform), Qt::red, QRect(0, 0, 1000, 60)) > 30,
            "the smaller word must supply the row ink while the larger is unknown");
    line.sourceLineTextColors[2] = Qt::green;
    require(layout.updateColors(line, Qt::black) &&
                coloredPixels(paint(layout, transform), Qt::green, QRect(0, 0, 1000, 60)) > 30,
            "the larger word must take precedence when its ink becomes known");
    line.sourceLineTextColors[1] = Qt::blue;
    require(!layout.updateColors(line, Qt::black),
            "an unused word color must not invalidate glyphs");
}

void sourceRowsKeepTheirColorsAfterSorting() {
    ScreenshotOcrLine line;
    line.text = QStringLiteral("Colored text Colored text Colored text Colored text");
    line.paragraph = true;
    line.quad = quad(QRectF(20, 20, 800, 80));
    line.sourceLineQuads = {quad(QRectF(20, 70, 800, 30)), quad(QRectF(20, 20, 800, 30))};
    line.sourceTextColor = Qt::blue;
    line.sourceLineTextColors = {Qt::red, Qt::blue};
    ScreenshotOcrTextLayout layout;
    QTransform transform;
    const QFont font = QGuiApplication::font();
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform) &&
                layout.usesSourceRows(),
            "colored source rows must configure");
    auto image = paint(layout, transform);
    require(coloredPixels(image, Qt::blue, QRect(0, 0, 1000, 60)) > 30 &&
                coloredPixels(image, Qt::red, QRect(0, 60, 1000, 120)) > 30,
            "normalizing row order must preserve color/geometry associations");
    line.sourceLineTextColors = {Qt::green, Qt::red};
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform),
            "source-row colors must update through the shaping cache");
    image = paint(layout, transform);
    require(coloredPixels(image, Qt::red, QRect(0, 0, 1000, 60)) > 30 &&
                coloredPixels(image, Qt::green, QRect(0, 60, 1000, 120)) > 30,
            "cached source rows must paint updated colors");
    const auto bounds = layout.boundingRect();
    line.blurredBackground = {0.01, 0.05};
    require(layout.updateColors(line, Qt::black) && !layout.updateColors(line, Qt::black) &&
                layout.boundingRect() == bounds,
            "a source-row contrast change must update paint once without reshaping");
    const auto recolored = paint(layout, transform);
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform),
            "source rows over blur must configure");
    image = paint(layout, transform);
    require(image == recolored, "a color-only update must match full row configuration");
    require(coloredPixels(image, Qt::white, QRect(0, 0, 1000, 60)) > 30 &&
                coloredPixels(image, Qt::green, QRect(0, 60, 1000, 120)) > 30,
            "dark blur must only replace the low-contrast source row");
    line.backgroundFillColor = Qt::white;
    require(configureScreenshotOcrTextLayout(layout, line, {}, font, Qt::black, {}, &transform),
            "source rows with a shared fill must configure");
    image = paint(layout, transform);
    require(coloredPixels(image, Qt::red, QRect(0, 0, 1000, 60)) > 30 &&
                coloredPixels(image, Qt::black, QRect(0, 60, 1000, 120)) > 30,
            "only the low-contrast row must switch to black on a light fill");
}
} // namespace

int main(int argc, char** argv) {
    QGuiApplication application(argc, argv);
    sourceRowsKeepTheirBoxesAndSelection();
    verticalSourceTextDoesNotStretchItsSpacing();
    outputTransformsPreserveSourceLayout();
    sourceColorsPaintWithoutChangingSelectionOrShaping();
    lowContrastInkFallsBackAgainstTheRenderedFill();
    wordColorsCanArriveAfterSourceRowFitting();
    sourceRowsKeepTheirColorsAfterSorting();
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
