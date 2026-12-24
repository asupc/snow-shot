#include "snow_draw_qt/snow_canvas_image.h"
#include "snow_shot/presentation/screenshotcanvasrenderer.h"
#include "snow_shot/presentation/screenshotimagerendering.h"

#include "snow_shot/presentation/screenshotguidelinerendering.h"
#include "snow_shot/presentation/screenshotselectionbackground.h"
#include "snow_shot/presentation/screenshotselectiongeometry.h"
#include "snow_shot/presentation/screenshotselectionshadowrenderer.h"

#include "snow_draw_qt/snow_canvas_widget.h"
#include "theme/theme_manager.h"
#include "widgets/checkerboard.h"

#include <QApplication>
#include <QBrush>
#include <QColor>
#include <QColorSpace>
#include <QEvent>
#if defined(SNOW_SHOT_BENCH_INTERNALS)
#include <QElapsedTimer>
#endif
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPaintEngine>
#include <QPainterStateGuard>
#include <QPen>
#include <QPointF>
#include <QRect>
#include <QRegion>
#include <QSizeF>
#include <QTransform>
#include <QVector>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <list>
#include <memory>
#include <utility>
#include <vector>

namespace {
constexpr double kSelectionBorderWidth = 2.0;
constexpr double kSelectionHandleRadius = 4.0;
constexpr double kSelectionHandleStrokeWidth = 1.5;
constexpr double kShowEndHandlesMinSize = 32.0;
constexpr double kShowMidHandlesMinSize = 64.0;
constexpr int kSelectionBorderUpdatePadding = 3;
constexpr int kSelectionHandleUpdatePadding = 6;
constexpr int kGuideLineUpdatePadding = 1;

#if defined(SNOW_SHOT_BENCH_INTERNALS)
thread_local QRegion g_selectionDamageRegion;
thread_local std::size_t g_selectionDamagePathFallbacks = 0;
thread_local std::size_t g_selectionBackgroundTileBuilds = 0;
thread_local std::size_t g_selectionPreviewMaskBuilds = 0;
thread_local std::size_t g_selectionGeometryBuilds = 0;
thread_local QRegion g_guideLineDamageRegion;
thread_local std::size_t g_guideLineUpdateRequests = 0;

std::size_t regionPixelCount(const QRegion& region) {
    std::size_t pixels = 0;
    for (const QRect& rectangle : region) {
        pixels += static_cast<std::size_t>(rectangle.width()) *
                  static_cast<std::size_t>(rectangle.height());
    }
    return pixels;
}
#endif

bool rectFCovers(const QRectF& outer, const QRect& inner) {
    if (!inner.isValid() || inner.isEmpty() || !outer.isValid() || outer.isEmpty()) {
        return false;
    }
    const QRectF innerBounds(inner);
    return outer.left() <= innerBounds.left() && outer.top() <= innerBounds.top() &&
           outer.right() >= innerBounds.right() && outer.bottom() >= innerBounds.bottom();
}

void fillRectangularFrame(QPainter& painter, const QRectF& outer, const QRectF& inner,
                          const QColor& color) {
    if (inner.isEmpty()) {
        painter.fillRect(outer, color);
        return;
    }
    if (painter.deviceTransform().type() > QTransform::TxScale) {
        // Rasterize rotated or sheared joins once, even for translucent colors.
        QPainterPath frame;
        frame.addRect(outer);
        frame.addRect(inner);
        painter.fillPath(frame, color);
        return;
    }
    const std::array strips{
        QRectF(outer.left(), outer.top(), outer.width(), inner.top() - outer.top()),
        QRectF(outer.left(), inner.bottom(), outer.width(), outer.bottom() - inner.bottom()),
        QRectF(outer.left(), inner.top(), inner.left() - outer.left(), inner.height()),
        QRectF(inner.right(), inner.top(), outer.right() - inner.right(), inner.height())};
    for (const QRectF& strip : strips) {
        if (!strip.isEmpty())
            painter.fillRect(strip, color);
    }
}

bool pixelAligned(const QRectF& pixels) {
    const std::array edges{pixels.left(), pixels.top(), pixels.right(), pixels.bottom()};
    return std::all_of(edges.begin(), edges.end(), [](qreal edge) {
        return std::isfinite(edge) && std::abs(edge) < std::numeric_limits<int>::max() &&
               std::abs(edge - std::round(edge)) <= 1e-8;
    });
}

bool paintPixelAlignedRectangularMask(QPainter& painter, const QRectF& viewport,
                                      const QRectF& selection, const QColor& color) {
    const QTransform device = painter.deviceTransform();
    if (device.type() > QTransform::TxScale || device.m11() <= 0 || device.m22() <= 0 ||
        !viewport.contains(selection))
        return false;
    if (!pixelAligned(device.mapRect(viewport)) || !pixelAligned(device.mapRect(selection)))
        return false;

    // Adjacent antialiased strips would blend twice at fractional joins. Only
    // integral device edges use this path; fractional coverage uses the original
    // odd-even rasterizer below, retaining its exact edge samples.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    fillRectangularFrame(painter, viewport, selection, color);
    painter.restore();
    return true;
}

QRect interiorPixelRect(const QRectF& rect) {
    // Rounding outwards can incorrectly claim a pixel across a fractional seam
    // or display gap. Only complete logical pixels contribute to the union.
    const int left = qCeil(rect.left());
    const int top = qCeil(rect.top());
    return QRect(left, top, qFloor(rect.right()) - left, qFloor(rect.bottom()) - top);
}

bool hasSelectionBounds(const ScreenshotSelectionVisualState& state) {
    return state.present && state.bounds.isValid() && !state.bounds.isEmpty();
}

QRectF selectionPreviewBounds(const ScreenshotSelectionVisualState& state,
                              const QTransform& canvasToViewTransform) {
    return canvasToViewTransform.mapRect(state.previewBounds());
}

QRectF mappedSelectionBounds(const ScreenshotSelectionVisualState& state,
                             const QTransform& canvasToViewTransform) {
    return hasSelectionBounds(state) ? canvasToViewTransform.mapRect(state.bounds.normalized())
                                     : QRectF();
}

qreal viewScale(const QTransform& canvasToViewTransform) {
    return std::max<qreal>(
        1.0e-6, std::min(std::hypot(canvasToViewTransform.m11(), canvasToViewTransform.m12()),
                         std::hypot(canvasToViewTransform.m21(), canvasToViewTransform.m22())));
}

SnowCanvasRegionFilterParameters selectionBackgroundBlurParameters(int percent, qreal scale) {
    return percent > 0 ? snowCanvasGaussianBlurParameters(percent / 100.0, scale)
                       : SnowCanvasRegionFilterParameters{};
}

QRegion selectionStateHandleRegion(const ScreenshotSelectionVisualState& state,
                                   const QRect& viewportRect,
                                   const QTransform& canvasToViewTransform) {
    if (!state.present || state.toolbarHovered || !state.handlesVisible) {
        return {};
    }
    const QRectF selectionBounds = mappedSelectionBounds(state, canvasToViewTransform);
    if (!selectionBounds.isValid() || selectionBounds.isEmpty()) {
        return {};
    }
    const double minSide = std::min(selectionBounds.width(), selectionBounds.height());
    std::array<QPointF, 8> handles{};
    std::size_t handleCount = 0;
    if (state.cornerRadius <= 0 && minSide > kShowEndHandlesMinSize) {
        handles[handleCount++] = selectionBounds.topLeft();
        handles[handleCount++] = selectionBounds.topRight();
        handles[handleCount++] = selectionBounds.bottomRight();
        handles[handleCount++] = selectionBounds.bottomLeft();
    }
    if (minSide > kShowMidHandlesMinSize) {
        handles[handleCount++] = QPointF(selectionBounds.center().x(), selectionBounds.top());
        handles[handleCount++] = QPointF(selectionBounds.right(), selectionBounds.center().y());
        handles[handleCount++] = QPointF(selectionBounds.center().x(), selectionBounds.bottom());
        handles[handleCount++] = QPointF(selectionBounds.left(), selectionBounds.center().y());
    }
    QRegion damage;
    for (std::size_t index = 0; index < handleCount; ++index) {
        damage += QRectF(handles[index].x() - kSelectionHandleUpdatePadding,
                         handles[index].y() - kSelectionHandleUpdatePadding,
                         kSelectionHandleUpdatePadding * 2, kSelectionHandleUpdatePadding * 2)
                      .toAlignedRect()
                      .intersected(viewportRect);
    }
    return damage;
}

QRegion selectionEffectEditorRegion(const ScreenshotSelectionVisualState& state,
                                    const QRect& viewportRect, const QTransform& canvasToView) {
    if (!state.present || !state.effectEditorsVisible || state.toolbarHovered)
        return {};
    const auto layout = screenshotSelectionEffectLayout(state.bounds, state.cornerRadius,
                                                        canvasToView, viewportRect);
    if (!layout.available)
        return {};
    const qreal shadowPadding = 9.0 * kScreenshotSelectionShadowControlScale;
    QRegion damage(QRectF(layout.shadowAnchor, layout.shadow)
                       .normalized()
                       .adjusted(-shadowPadding, -shadowPadding, shadowPadding, shadowPadding)
                       .toAlignedRect());
    const auto handle = screenshotSelectionRadiusHandle(state.activeEffectHandle)
                            ? state.activeEffectHandle
                            : state.hoveredEffectHandle;
    if (screenshotSelectionRadiusHandle(handle))
        damage += QRectF(layout.position(handle) - QPointF(8, 8), QSizeF(16, 16)).toAlignedRect();
    return damage.intersected(viewportRect);
}

QRegion selectionStateDecorationRegion(const ScreenshotSelectionVisualState& state,
                                       const QRect& viewportRect,
                                       const QTransform& canvasToViewTransform) {
    const QRectF selectionBounds = mappedSelectionBounds(state, canvasToViewTransform);
    if (!selectionBounds.isValid() || selectionBounds.isEmpty()) {
        return {};
    }
    const QRectF decorated = state.showsEffectsPreview()
                                 ? selectionPreviewBounds(state, canvasToViewTransform)
                                 : selectionBounds;
    constexpr qreal padding = kSelectionBorderUpdatePadding;
    QRegion decoration(decorated.adjusted(-padding, -padding, padding, padding)
                           .toAlignedRect()
                           .intersected(viewportRect));
    const QRect stableInterior =
        selectionBounds
            .adjusted(kSelectionBorderUpdatePadding, kSelectionBorderUpdatePadding,
                      -kSelectionBorderUpdatePadding, -kSelectionBorderUpdatePadding)
            .toAlignedRect();
    if (!stableInterior.isEmpty()) {
        decoration -= QRegion(stableInterior.intersected(viewportRect));
    }

    decoration += selectionStateHandleRegion(state, viewportRect, canvasToViewTransform);
    decoration += selectionEffectEditorRegion(state, viewportRect, canvasToViewTransform);
    return decoration;
}

QRegion selectionStateMaskRegion(const ScreenshotSelectionVisualState& state,
                                 const QRect& viewportRect,
                                 const QTransform& canvasToViewTransform) {
    if (!hasSelectionBounds(state)) {
        return {};
    }
    const QRectF mapped = canvasToViewTransform.mapRect(state.bounds.normalized());
    return QRegion(mapped.adjusted(-1.0, -1.0, 1.0, 1.0).toAlignedRect().intersected(viewportRect));
}

QRegion selectionStateRoundedCornerRegion(const ScreenshotSelectionVisualState& state,
                                          const QRect& viewportRect,
                                          const QTransform& canvasToViewTransform) {
    if (!hasSelectionBounds(state) || state.cornerRadius <= 0) {
        return {};
    }

    const QRectF mapped = mappedSelectionBounds(state, canvasToViewTransform);
    if (!mapped.isValid() || mapped.isEmpty()) {
        return {};
    }

    const qreal canvasRadius = std::min<qreal>(
        state.cornerRadius, std::min(state.bounds.width(), state.bounds.height()) / 2.0);
    const qreal horizontalScale =
        std::hypot(canvasToViewTransform.m11(), canvasToViewTransform.m12());
    const qreal verticalScale =
        std::hypot(canvasToViewTransform.m21(), canvasToViewTransform.m22());
    const qreal radiusX = std::min(mapped.width() / 2.0, canvasRadius * horizontalScale);
    const qreal radiusY = std::min(mapped.height() / 2.0, canvasRadius * verticalScale);
    constexpr qreal padding = 2.0;
    QRegion corners;
    corners += QRectF(mapped.left() - padding, mapped.top() - padding, radiusX + padding * 2.0,
                      radiusY + padding * 2.0)
                   .toAlignedRect();
    corners += QRectF(mapped.right() - radiusX - padding, mapped.top() - padding,
                      radiusX + padding * 2.0, radiusY + padding * 2.0)
                   .toAlignedRect();
    corners += QRectF(mapped.left() - padding, mapped.bottom() - radiusY - padding,
                      radiusX + padding * 2.0, radiusY + padding * 2.0)
                   .toAlignedRect();
    corners += QRectF(mapped.right() - radiusX - padding, mapped.bottom() - radiusY - padding,
                      radiusX + padding * 2.0, radiusY + padding * 2.0)
                   .toAlignedRect();
    return corners.intersected(viewportRect);
}

QColor normalizedGuideLineColor(const QColor& color) {
    return color.isValid() && color.alpha() > 0 ? color : QColor(0, 0, 0, 0);
}

QPoint guideLinePixelPosition(const QPointF& position) {
    return QPoint(qFloor(position.x()), qFloor(position.y()));
}

QRegion guideLineVerticalRegion(const QRect& viewportRect, int x) {
    if (viewportRect.isEmpty()) {
        return {};
    }

    return QRegion(QRect(x - kGuideLineUpdatePadding, viewportRect.top(),
                         kGuideLineUpdatePadding * 2 + 1, viewportRect.height()))
        .intersected(viewportRect);
}

QRegion guideLineHorizontalRegion(const QRect& viewportRect, int y) {
    if (viewportRect.isEmpty()) {
        return {};
    }

    return QRegion(QRect(viewportRect.left(), y - kGuideLineUpdatePadding, viewportRect.width(),
                         kGuideLineUpdatePadding * 2 + 1))
        .intersected(viewportRect);
}

QRegion guideLineCrosshairRegion(const QRect& viewportRect, const QPoint& center) {
    return guideLineVerticalRegion(viewportRect, center.x()) +
           guideLineHorizontalRegion(viewportRect, center.y());
}

QPoint monitorCenterGuideLinePosition(const QRect& viewportRect) {
    const QPointF center = QRectF(viewportRect).center();
    return guideLinePixelPosition(center);
}

std::optional<QPoint> selectionCenterGuideLinePosition(const ScreenshotSelectionVisualState& state,
                                                       const QTransform& canvasToViewTransform) {
    if (const auto center = state.guideCenter())
        return guideLinePixelPosition(canvasToViewTransform.map(*center));
    return std::nullopt;
}

QRegion planCrosshairDamage(const QRect& viewportRect, const std::optional<QPoint>& previous,
                            const std::optional<QPoint>& next, bool colorChanged = false) {
    QRegion dirtyRegion;
    const bool visibilityChanged = previous.has_value() != next.has_value();
    if (colorChanged || visibilityChanged || (previous && next && previous->x() != next->x())) {
        if (previous) {
            dirtyRegion += guideLineVerticalRegion(viewportRect, previous->x());
        }
        if (next) {
            dirtyRegion += guideLineVerticalRegion(viewportRect, next->x());
        }
    }
    if (colorChanged || visibilityChanged || (previous && next && previous->y() != next->y())) {
        if (previous) {
            dirtyRegion += guideLineHorizontalRegion(viewportRect, previous->y());
        }
        if (next) {
            dirtyRegion += guideLineHorizontalRegion(viewportRect, next->y());
        }
    }
    return dirtyRegion;
}

QRegion planSelectionGridGuideDamage(const QRect& viewport, const QRectF& previous,
                                     const QRectF& next, bool colorChanged) {
    QRegion dirty;
    const bool wasVisible = !previous.isEmpty();
    const bool isVisible = !next.isEmpty();
    const auto addEdgeDamage = [&](qreal oldEdge, qreal newEdge, auto strip) {
        if (!colorChanged && wasVisible == isVisible && oldEdge == newEdge) {
            return;
        }
        if (wasVisible) {
            dirty += strip(viewport, qFloor(oldEdge));
        }
        if (isVisible) {
            dirty += strip(viewport, qFloor(newEdge));
        }
    };
    addEdgeDamage(previous.left(), next.left(), guideLineVerticalRegion);
    addEdgeDamage(previous.right(), next.right(), guideLineVerticalRegion);
    addEdgeDamage(previous.top(), next.top(), guideLineHorizontalRegion);
    addEdgeDamage(previous.bottom(), next.bottom(), guideLineHorizontalRegion);
    return dirty;
}

QRegion planGuideLineDamage(const QRect& viewportRect, const QPoint& previousCursorPosition,
                            const QColor& previousCursorColor,
                            const QColor& previousMonitorCenterColor,
                            const QPoint& nextCursorPosition, const QColor& nextCursorColor,
                            const QColor& nextMonitorCenterColor) {
    QRegion dirtyRegion = planCrosshairDamage(
        viewportRect,
        previousCursorColor.alpha() > 0 ? std::optional(previousCursorPosition) : std::nullopt,
        nextCursorColor.alpha() > 0 ? std::optional(nextCursorPosition) : std::nullopt,
        previousCursorColor != nextCursorColor);
    if (previousMonitorCenterColor != nextMonitorCenterColor &&
        (previousMonitorCenterColor.alpha() > 0 || nextMonitorCenterColor.alpha() > 0)) {
        dirtyRegion +=
            guideLineCrosshairRegion(viewportRect, monitorCenterGuideLinePosition(viewportRect));
    }
    return dirtyRegion;
}

QRegion mappedRegionPixels(const ScreenshotRegionGeometry& geometry,
                           const QTransform& canvasToViewTransform, const QRect& viewportRect) {
    QRegion pixels;
    for (const QRect& rectangle : geometry.rectangles()) {
        pixels += canvasToViewTransform.mapRect(QRectF(rectangle))
                      .toAlignedRect()
                      .intersected(viewportRect);
    }
    return pixels;
}

QRegion shapedPreviewBackgroundPixels(const ScreenshotSelectionVisualState& state,
                                      const QRegion& selectedPixels,
                                      const QTransform& canvasToViewTransform,
                                      const QRect& viewportRect) {
    if (!state.region || !state.showsEffectsPreview())
        return {};
    const QRect preview = selectionPreviewBounds(state, canvasToViewTransform)
                              .toAlignedRect()
                              .intersected(viewportRect);
    return QRegion(preview).subtracted(selectedPixels);
}

QRegion regionEdgeDamage(const QRegion& region, int padding, const QRect& viewportRect,
                         int cornerRadius = 0, QMargins effect = {}) {
    QRegion edges;
    for (const QRect& rectangle : region) {
        QRegion band(rectangle.adjusted(-padding, -padding, padding, padding).marginsAdded(effect));
        const QRect interior = rectangle.adjusted(padding, padding, -padding, -padding);
        if (!interior.isEmpty()) {
            band -= QRegion(interior);
        }
        if (cornerRadius > padding) {
            const int extent = cornerRadius + padding;
            const int side = 2 * extent;
            for (const QPoint& corner : {rectangle.topLeft(), rectangle.topRight(),
                                         rectangle.bottomLeft(), rectangle.bottomRight()}) {
                // Concave corners can round into holes as well as into the
                // selected region, so cover both sides of each vertex.
                const int x = corner.x() + (corner.x() == rectangle.right() ? 1 : 0) - extent;
                const int y = corner.y() + (corner.y() == rectangle.bottom() ? 1 : 0) - extent;
                band += QRect(x, y, side, side).marginsAdded(effect);
            }
        }
        edges += band;
    }
    return edges.intersected(viewportRect);
}

bool exposesEffectMargin(const QRegion& exposed, const QRectF& outer, const QRectF& content) {
    // Include partially covered edges at fractional display scales.
    const auto inner = interiorPixelRect(content.adjusted(2, 2, -2, -2));
    for (const auto& rect : exposed) {
        const QRect visible = rect.intersected(outer.toAlignedRect());
        if (!visible.isEmpty() && (inner.isEmpty() || !inner.contains(visible)))
            return true;
    }
    return false;
}

QRegion marqueeEdgeDamage(const QRectF& marquee, const QTransform& canvasToViewTransform,
                          const QRect& viewportRect) {
    if (marquee.isEmpty()) {
        return {};
    }
    return regionEdgeDamage(QRegion(canvasToViewTransform.mapRect(marquee).toAlignedRect()), 3,
                            viewportRect);
}

QRegion boundedSelectionDamage(const QRegion& damage, const QRect& viewport) {
    if (damage.rectCount() <= 128)
        return damage.intersected(viewport);
    // Hundreds of small contour bands make source blits and raster clips more
    // expensive than moderate overdraw. Coalesce them on a fixed repaint grid.
    constexpr int tileSide = 64;
    QRegion tiles;
    for (const auto& rect : damage) {
        const int left = qFloor(qreal(rect.left()) / tileSide) * tileSide;
        const int top = qFloor(qreal(rect.top()) / tileSide) * tileSide;
        const int right = qCeil(qreal(rect.right() + 1) / tileSide) * tileSide;
        const int bottom = qCeil(qreal(rect.bottom() + 1) / tileSide) * tileSide;
        tiles += QRect(left, top, right - left, bottom - top);
    }
    return tiles.intersected(viewport);
}

QPainterPath exposedSelectionContours(const QPainterPath& path, const QRegion& exposure) {
    const QRectF area = QRectF(exposure.boundingRect()).adjusted(-2, -2, 2, 2);
    if (path.elementCount() < 64 ||
        (exposure.rectCount() == 1 && area.contains(path.controlPointRect())))
        return path;
    // Qt strokes all subpaths before clipping. Reject distant contours first,
    // retaining the exact lines/cubics and every potentially intersecting hole.
    QPainterPath visible;
    visible.setFillRule(path.fillRule());
    for (int first = 0; first < path.elementCount();) {
        const auto start = path.elementAt(first);
        qreal left = start.x, right = start.x, top = start.y, bottom = start.y;
        int end = first + 1;
        while (end < path.elementCount() && !path.elementAt(end).isMoveTo()) {
            const auto point = path.elementAt(end++);
            left = std::min(left, point.x);
            right = std::max(right, point.x);
            top = std::min(top, point.y);
            bottom = std::max(bottom, point.y);
        }
        if (right >= area.left() && left <= area.right() && bottom >= area.top() &&
            top <= area.bottom() &&
            exposure.intersects(QRectF(QPointF(left, top), QPointF(right, bottom))
                                    .adjusted(-2, -2, 2, 2)
                                    .toAlignedRect())) {
            visible.moveTo(start.x, start.y);
            for (int i = first + 1; i < end; ++i) {
                const auto point = path.elementAt(i);
                if (point.isLineTo()) {
                    visible.lineTo(point.x, point.y);
                } else if (point.isCurveTo()) {
                    const auto control = path.elementAt(++i);
                    const auto target = path.elementAt(++i);
                    visible.cubicTo(point.x, point.y, control.x, control.y, target.x, target.y);
                }
            }
        }
        first = end;
    }
    return visible;
}

} // namespace

QRegion planScreenshotGuideLineDamage(const QRect& viewportRect,
                                      const QPoint& previousCursorPosition,
                                      const QColor& previousCursorColor,
                                      const QColor& previousMonitorCenterColor,
                                      const QPoint& nextCursorPosition,
                                      const QColor& nextCursorColor,
                                      const QColor& nextMonitorCenterColor) {
    return planGuideLineDamage(viewportRect, previousCursorPosition, previousCursorColor,
                               previousMonitorCenterColor, nextCursorPosition, nextCursorColor,
                               nextMonitorCenterColor);
}

QRegion planScreenshotSelectionDamage(const ScreenshotSelectionVisualState& previous,
                                      const ScreenshotSelectionVisualState& next,
                                      const QRect& viewportRect,
                                      const QTransform& canvasToViewTransform, bool maskVisible) {
    if (previous == next || viewportRect.isEmpty()) {
        return {};
    }
    if (previous.effectOffset != next.effectOffset && !previous.showsEffectsPreview() &&
        !next.showsEffectsPreview()) {
        auto unchanged = previous;
        unchanged.effectOffset = next.effectOffset;
        if (unchanged == next)
            return {};
    }
    if (!previous.snapGuides.isEmpty() || !next.snapGuides.isEmpty()) {
        auto before = previous;
        auto after = next;
        before.snapGuides.clear();
        after.snapGuides.clear();
        QRegion damage = planScreenshotSelectionDamage(before, after, viewportRect,
                                                       canvasToViewTransform, maskVisible);
        if (previous.snapGuides != next.snapGuides) {
            damage += snowCanvasSnapGuideDamage(previous.snapGuides, canvasToViewTransform);
            damage += snowCanvasSnapGuideDamage(next.snapGuides, canvasToViewTransform);
        }
        return damage.intersected(viewportRect);
    }
    if (previous.backgroundOpacityPercent != next.backgroundOpacityPercent ||
        previous.backgroundBlurPercent != next.backgroundBlurPercent) {
        QRegion damage;
        for (const auto* state : {&previous, &next}) {
            if (state->backgroundOpacityPercent <= 0 || !state->showsEffectsPreview())
                continue;
            QRegion background(selectionPreviewBounds(*state, canvasToViewTransform)
                                   .toAlignedRect()
                                   .adjusted(-3, -3, 3, 3));
            // Background effects preserve the selected interior, including
            // translucent capture pixels. Keep a conservative band for rounded
            // corners, fractional pixel coverage and concave region edges.
            if (canvasToViewTransform.type() <= QTransform::TxScale) {
                const qreal scale = std::max(std::abs(canvasToViewTransform.m11()),
                                             std::abs(canvasToViewTransform.m22()));
                const int padding = qCeil(state->cornerRadius * scale) + 3;
                if (!state->region) {
                    background -=
                        interiorPixelRect(canvasToViewTransform.mapRect(state->bounds)
                                              .adjusted(padding, padding, -padding, -padding));
                } else if (!state->region->custom() && state->region->rectCount() <= 512) {
                    for (const QRect& rectangle : state->region->rectangles())
                        background -=
                            interiorPixelRect(canvasToViewTransform.mapRect(QRectF(rectangle))
                                                  .adjusted(padding, padding, -padding, -padding));
                }
            }
            damage += background;
        }
        // Presets can change background effects and geometry together. Preserve the damage
        // for every other state change, including handles outside these bounds.
        auto previousWithNextBackground = previous;
        previousWithNextBackground.backgroundOpacityPercent = next.backgroundOpacityPercent;
        previousWithNextBackground.backgroundBlurPercent = next.backgroundBlurPercent;
        damage += planScreenshotSelectionDamage(previousWithNextBackground, next, viewportRect,
                                                canvasToViewTransform, maskVisible);
        return damage.intersected(viewportRect);
    }
    if (previous.stationaryRegions && next.stationaryRegions && previous.highlightedRegion &&
        next.highlightedRegion && !previous.toolbarHovered && !next.toolbarHovered &&
        !previous.effectPreviewVisible && !next.effectPreviewVisible &&
        canvasToViewTransform.isInvertible()) {
        auto unchanged = previous;
        unchanged.bounds = next.bounds;
        unchanged.region = next.region;
        unchanged.confirmedRegion = next.confirmedRegion;
        unchanged.highlightedRegion = next.highlightedRegion;
        if (unchanged == next) {
            // Only the moving shape can alter the mask or hide/reveal another contour.
            // Repaint its two neighborhoods without touching distant stationary regions.
            const qreal scale =
                std::max(std::hypot(canvasToViewTransform.m11(), canvasToViewTransform.m12()),
                         std::hypot(canvasToViewTransform.m21(), canvasToViewTransform.m22()));
            // Nearby edges can constrain a rounded corner within twice its radius;
            // include the corner's own extent as well as the antialiased border.
            const int padding = qCeil(scale * next.cornerRadius * 3) + 3;
            QRegion damage;
            for (const auto& region : {*previous.highlightedRegion, *next.highlightedRegion})
                damage += canvasToViewTransform.mapRect(QRectF(region.boundingRect()))
                              .toAlignedRect()
                              .adjusted(-padding, -padding, padding, padding);
            return boundedSelectionDamage(damage.intersected(viewportRect), viewportRect);
        }
    }
    if (previous.highlightedRegion || next.highlightedRegion) {
        auto before = previous;
        auto after = next;
        before.highlightedRegion.reset();
        after.highlightedRegion.reset();
        QRegion damage = planScreenshotSelectionDamage(before, after, viewportRect,
                                                       canvasToViewTransform, maskVisible);
        if (previous.highlightedRegion != next.highlightedRegion ||
            previous.toolbarHovered != next.toolbarHovered ||
            previous.borderVisible != next.borderVisible) {
            for (const auto& region : {previous.highlightedRegion, next.highlightedRegion}) {
                if (region)
                    damage += canvasToViewTransform.mapRect(QRectF(region->boundingRect()))
                                  .toAlignedRect()
                                  .adjusted(-3, -3, 3, 3);
            }
        }
        return boundedSelectionDamage(damage.intersected(viewportRect), viewportRect);
    }
    if (previous.region || next.region) {
        if (!canvasToViewTransform.isInvertible()) {
            return QRegion(viewportRect);
        }
        const bool rasterRegions = previous.present && next.present && previous.region &&
                                   next.region && !previous.region->custom() &&
                                   !next.region->custom() && previous.region->rectCount() <= 512 &&
                                   next.region->rectCount() <= 512 &&
                                   canvasToViewTransform.type() <= QTransform::TxScale;
        if (rasterRegions) {
            const qreal scale = std::max(std::abs(canvasToViewTransform.m11()),
                                         std::abs(canvasToViewTransform.m22()));
            // Rounded contours differ from their integer region only in a band
            // around its edges. Include that band without repainting the gaps.
            const auto margins = [&](const ScreenshotSelectionVisualState& state) -> QMargins {
                if (!state.showsEffectsPreview())
                    return {};
                const auto insets =
                    screenshotSelectionEffectInsets(state.effectWidth, state.effectOffset);
                QMargins result(qCeil(insets.left() * scale), qCeil(insets.top() * scale),
                                qCeil(insets.right() * scale), qCeil(insets.bottom() * scale));
                if (canvasToViewTransform.m11() < 0)
                    result = {result.right(), result.top(), result.left(), result.bottom()};
                if (canvasToViewTransform.m22() < 0)
                    result = {result.left(), result.bottom(), result.right(), result.top()};
                return result;
            };
            const auto oldMargins = margins(previous);
            const auto newMargins = margins(next);
            // A contour outside this display can cast a visible effect into it.
            const auto reach = oldMargins | newMargins;
            const QRect sample = viewportRect.adjusted(-reach.right() - 3, -reach.bottom() - 3,
                                                       reach.left() + 3, reach.top() + 3);
            const QRegion previousPixels =
                mappedRegionPixels(*previous.region, canvasToViewTransform, sample);
            const QRegion nextPixels =
                mappedRegionPixels(*next.region, canvasToViewTransform, sample);
            const int radius = qCeil(scale * std::max(previous.cornerRadius, next.cornerRadius));
            QRegion dirtyRegion = previousPixels.xored(nextPixels);
            dirtyRegion += regionEdgeDamage(previousPixels, 3, viewportRect, radius, oldMargins);
            dirtyRegion += regionEdgeDamage(nextPixels, 3, viewportRect, radius, newMargins);
            // Both preview triggers replace the mask in holes, gaps and shadow
            // padding. Those pixels can be far from every selected contour.
            dirtyRegion += shapedPreviewBackgroundPixels(previous, previousPixels,
                                                         canvasToViewTransform, viewportRect)
                               .xored(shapedPreviewBackgroundPixels(
                                   next, nextPixels, canvasToViewTransform, viewportRect));
            // Integer coverage can overlap while the fractional preview clip
            // changes edge coverage, especially when shadow padding expands.
            for (const auto* state : {&previous, &next}) {
                if (state->showsEffectsPreview())
                    dirtyRegion += regionEdgeDamage(
                        QRegion(
                            selectionPreviewBounds(*state, canvasToViewTransform).toAlignedRect()),
                        3, viewportRect);
            }
            if (previous.confirmedRegion != next.confirmedRegion ||
                previous.borderVisible != next.borderVisible ||
                previous.cornerRadius != next.cornerRadius) {
                dirtyRegion +=
                    regionEdgeDamage(mappedRegionPixels(previous.confirmedRegion,
                                                        canvasToViewTransform, viewportRect),
                                     3, viewportRect, radius);
                dirtyRegion += regionEdgeDamage(
                    mappedRegionPixels(next.confirmedRegion, canvasToViewTransform, viewportRect),
                    3, viewportRect, radius);
            }
            dirtyRegion += marqueeEdgeDamage(previous.marquee, canvasToViewTransform, viewportRect);
            dirtyRegion += marqueeEdgeDamage(next.marquee, canvasToViewTransform, viewportRect);
            if (previous.draftPath != next.draftPath ||
                previous.draftVertices != next.draftVertices ||
                previous.subtracting != next.subtracting ||
                previous.dangerColor != next.dangerColor) {
                const QRectF draftBounds =
                    previous.draftPath.boundingRect().united(next.draftPath.boundingRect());
                if (!draftBounds.isEmpty()) {
                    dirtyRegion += QRegion(canvasToViewTransform.mapRect(draftBounds)
                                               .toAlignedRect()
                                               .adjusted(-5, -5, 5, 5));
                }
                for (const QPointF& vertex : previous.draftVertices + next.draftVertices) {
                    const QPointF view = canvasToViewTransform.map(vertex);
                    dirtyRegion += QRectF(view - QPointF(5, 5), QSizeF(10, 10)).toAlignedRect();
                }
            }
            dirtyRegion +=
                selectionStateHandleRegion(previous, viewportRect, canvasToViewTransform);
            dirtyRegion += selectionStateHandleRegion(next, viewportRect, canvasToViewTransform);
            return boundedSelectionDamage(dirtyRegion, viewportRect);
        }
        const QRectF affected = previous.bounds.united(next.bounds)
                                    .united(previous.marquee)
                                    .united(next.marquee)
                                    .united(previous.draftPath.boundingRect())
                                    .united(next.draftPath.boundingRect())
                                    .united(QRectF(previous.confirmedRegion.boundingRect()))
                                    .united(QRectF(next.confirmedRegion.boundingRect()));
        QRectF affectedView = canvasToViewTransform.mapRect(affected);
        for (const auto* state : {&previous, &next}) {
            if (state->showsEffectsPreview())
                affectedView =
                    affectedView.united(selectionPreviewBounds(*state, canvasToViewTransform));
        }
        QRegion dirtyRegion =
            QRegion(affectedView.toAlignedRect().adjusted(-3, -3, 3, 3)).intersected(viewportRect);
        dirtyRegion += selectionStateHandleRegion(previous, viewportRect, canvasToViewTransform);
        dirtyRegion += selectionStateHandleRegion(next, viewportRect, canvasToViewTransform);
        return dirtyRegion;
    }
    if (!canvasToViewTransform.isInvertible()) {
        return QRegion(viewportRect);
    }
    auto decorationOnly = previous;
    decorationOnly.effectEditorsVisible = next.effectEditorsVisible;
    decorationOnly.hoveredEffectHandle = next.hoveredEffectHandle;
    decorationOnly.activeEffectHandle = next.activeEffectHandle;
    if (decorationOnly == next) {
        return selectionEffectEditorRegion(previous, viewportRect, canvasToViewTransform) |
               selectionEffectEditorRegion(next, viewportRect, canvasToViewTransform);
    }
    QRegion dirtyRegion =
        selectionStateDecorationRegion(previous, viewportRect, canvasToViewTransform);
    dirtyRegion += selectionStateDecorationRegion(next, viewportRect, canvasToViewTransform);
    // Shadow changes also repaint the transparent rounded corner squares.
    const bool hoveredShadowChanged =
        (previous.toolbarHovered || next.toolbarHovered || previous.effectPreviewVisible ||
         next.effectPreviewVisible) &&
        (previous.borderType != next.borderType || previous.effectWidth != next.effectWidth ||
         previous.effectColor != next.effectColor || previous.effectOffset != next.effectOffset);
    if (previous.bounds != next.bounds || previous.cornerRadius != next.cornerRadius ||
        previous.toolbarHovered != next.toolbarHovered ||
        previous.effectPreviewVisible != next.effectPreviewVisible || hoveredShadowChanged) {
        dirtyRegion +=
            selectionStateRoundedCornerRegion(previous, viewportRect, canvasToViewTransform);
        dirtyRegion += selectionStateRoundedCornerRegion(next, viewportRect, canvasToViewTransform);
    }
    if (maskVisible) {
        dirtyRegion +=
            selectionStateMaskRegion(previous, viewportRect, canvasToViewTransform)
                .xored(selectionStateMaskRegion(next, viewportRect, canvasToViewTransform));
    }
    if (previous.draftPath != next.draftPath || previous.draftVertices != next.draftVertices ||
        previous.subtracting != next.subtracting || previous.dangerColor != next.dangerColor) {
        const QRectF draftBounds =
            previous.draftPath.boundingRect().united(next.draftPath.boundingRect());
        if (!draftBounds.isEmpty()) {
            dirtyRegion += QRegion(
                canvasToViewTransform.mapRect(draftBounds).toAlignedRect().adjusted(-5, -5, 5, 5));
        }
    }
    return dirtyRegion.intersected(viewportRect);
}

namespace {
QRectF sourcePixelsForImageLayer(const ScreenshotImageLayer& layer) {
    if (!layer.isValid()) {
        return {};
    }
    const qreal scaleX = layer.image.width() / layer.imageCanvasRect.width();
    const qreal scaleY = layer.image.height() / layer.imageCanvasRect.height();
    return QRectF((layer.destinationCanvasRect.left() - layer.imageCanvasRect.left()) * scaleX,
                  (layer.destinationCanvasRect.top() - layer.imageCanvasRect.top()) * scaleY,
                  layer.destinationCanvasRect.width() * scaleX,
                  layer.destinationCanvasRect.height() * scaleY);
}

bool finiteRect(const QRectF& rect) {
    return std::isfinite(rect.left()) && std::isfinite(rect.top()) && std::isfinite(rect.width()) &&
           std::isfinite(rect.height());
}

void paintImageLayer(QPainter& painter, const ScreenshotImageLayer& layer,
                     const QTransform& canvasToTarget, const QRegion* exposedRegion = nullptr) {
    const QRectF sourcePixels = sourcePixelsForImageLayer(layer);
    if (sourcePixels.isEmpty()) {
        return;
    }
    const QRectF targetRect = canvasToTarget.mapRect(layer.destinationCanvasRect);
    if (exposedRegion != nullptr) {
        paintExposedScreenshotImage(painter, targetRect, layer.image, sourcePixels, *exposedRegion);
    } else {
        painter.drawImage(targetRect, layer.image, sourcePixels);
    }
}
} // namespace

bool ScreenshotCanvasRenderer::PathRasterCache::draw(QPainter& painter, const QPainterPath& path,
                                                     const QColor& color, bool exterior,
                                                     const QRect& viewport) {
    // QWidget::render can redirect painting to a differently scaled device.
    // Its actual device transform, including pixel phase, owns raster alignment.
    const auto device = painter.deviceTransform();
    if (device.type() > QTransform::TxScale || device.m11() <= 0 ||
        !qFuzzyCompare(device.m11(), device.m22()))
        return false;
    const qreal scale = device.m11();
    const QRect pixels = device.mapRect(path.boundingRect().adjusted(-2, -2, 2, 2)).toAlignedRect();
    constexpr qsizetype byteLimit = 64 * 1024 * 1024;
    const qint64 imageBytes = qint64(pixels.width()) * pixels.height() * 4;
    if (pixels.isEmpty() || imageBytes > byteLimit)
        return false;
    const QPointF origin = device.inverted().map(QPointF(pixels.topLeft()));
    const auto matchesView = [&](const Entry& entry) {
        return !entry.image.isNull() && entry.viewPath == path && entry.origin == origin &&
               entry.scale == scale && entry.color == color && entry.image.size() == pixels.size();
    };
    if (!matchesView(entries[0])) {
        // A stationary selection shares its cached view path. Normalize only
        // after geometry or device alignment changes, retaining translated reuse.
        const QPainterPath localPath = path.translated(-origin);
        const auto matches = [&](const Entry& entry) {
            return !entry.image.isNull() && entry.path == localPath && entry.scale == scale &&
                   entry.color == color && entry.image.size() == pixels.size();
        };
        if (!matches(entries[0])) {
            if (matches(entries[1])) {
                std::swap(entries[0], entries[1]);
            } else {
                if (imageBytes + entries[0].image.sizeInBytes() <= byteLimit)
                    entries[1] = std::move(entries[0]);
                else
                    entries[1] = {};
                entries[0] = {};
                auto& entry = entries[0];
                entry.path = localPath;
                entry.color = color;
                entry.scale = scale;
                entry.image =
                    snowCanvasAllocateImage(pixels.size(), QImage::Format_ARGB32_Premultiplied);
                if (entry.image.isNull())
                    return false;
                entry.image.setDevicePixelRatio(scale);
                entry.image.fill(Qt::transparent);
                QPainter raster(&entry.image);
                raster.setRenderHint(QPainter::Antialiasing);
                if (exterior) {
                    ScreenshotResultCompositor::fillOutsideSelection(
                        raster, QRectF(QPointF(), QSizeF(pixels.size()) / scale), localPath, color);
                } else {
                    raster.setPen(QPen(color, kSelectionBorderWidth));
                    raster.setBrush(Qt::NoBrush);
                    raster.drawPath(localPath);
                }
            }
        }
        entries[0].viewPath = path;
        entries[0].origin = origin;
    }
    if (exterior) {
        // The cached image covers only the shape bounds. Fill the rest of the
        // viewport on exact physical-pixel boundaries, without overlapping it.
        const QRectF bounds(origin, QSizeF(pixels.size()) / scale);
        const QRectF view(viewport);
        painter.fillRect(QRectF(view.left(), view.top(), view.width(),
                                std::max(qreal(0), bounds.top() - view.top())),
                         color);
        painter.fillRect(QRectF(view.left(), std::max(view.top(), bounds.bottom()), view.width(),
                                std::max(qreal(0), view.bottom() - bounds.bottom())),
                         color);
        const qreal top = std::max(view.top(), bounds.top());
        const qreal height = std::max(qreal(0), std::min(view.bottom(), bounds.bottom()) - top);
        painter.fillRect(
            QRectF(view.left(), top, std::max(qreal(0), bounds.left() - view.left()), height),
            color);
        painter.fillRect(QRectF(std::max(view.left(), bounds.right()), top,
                                std::max(qreal(0), view.right() - bounds.right()), height),
                         color);
    }
    painter.drawImage(origin, entries[0].image);
    return true;
}

ScreenshotCanvasRenderer::ScreenshotCanvasRenderer(SnowCanvasWidget& canvas)
    : m_canvas(canvas), m_canvasGuard(&canvas) {
    m_themeConnection = QObject::connect(&adqt::theme::ThemeManager::instance(),
                                         &adqt::theme::ThemeManager::themeChanged, &canvas,
                                         [&canvas]() { canvas.update(); });
}

ScreenshotCanvasRenderer::~ScreenshotCanvasRenderer() {
    if (m_canvasGuard && m_canvasGuard->customRenderer() == this)
        m_canvasGuard->setCustomRenderer(nullptr);
    QObject::disconnect(m_themeConnection);
}

void ScreenshotCanvasRenderer::setRenderMode(RenderMode mode) {
    if (m_renderMode == mode) {
        return;
    }
    releaseEffectCaches();
    m_renderMode = mode;
    if (mode == RenderMode::ScrollingCapture) {
        m_scrollingViewport = m_selectionState.bounds;
    } else {
        m_scrollingViewport = {};
        m_scrollingResultPreviewImage = {};
        m_scrollingResultPreviewCanvasRect = {};
        m_scrollingCropGuides = {};
    }
    refreshBaseImageSources();
    invalidateCachedContent();
    m_canvas.update();
}

void ScreenshotCanvasRenderer::setImage(QImage image, const QRectF& canvasRect) {
    setImageSource(ScreenshotImageSource::fromImage(std::move(image), canvasRect));
}

void ScreenshotCanvasRenderer::setScrollingViewport(const QRectF& viewport) {
    if (m_renderMode != RenderMode::ScrollingCapture || m_scrollingViewport == viewport)
        return;
    const auto previous = ScreenshotSelectionVisualState::rectangularViewport(m_scrollingViewport);
    m_scrollingViewport = viewport;
    const auto next = ScreenshotSelectionVisualState::rectangularViewport(viewport);
    m_canvas.update(planScreenshotSelectionDamage(previous, next, m_canvas.rect(),
                                                  m_canvas.canvasToViewTransform(), m_maskVisible));
}

void ScreenshotCanvasRenderer::setScrollingResultPreview(
    QImage image, const QRectF& canvasRect, const ScreenshotScrollingCropGuides& cropGuides) {
    const QRectF target = canvasRect.normalized();
    if (m_renderMode != RenderMode::ScrollingCapture || image.isNull() || !finiteRect(target) ||
        !target.isValid() || target.isEmpty()) {
        clearScrollingResultPreview();
        return;
    }
    const bool originalChanged = m_scrollingResultPreviewImage.cacheKey() != image.cacheKey() ||
                                 m_scrollingResultPreviewCanvasRect != target;
    if (!originalChanged && m_scrollingCropGuides == cropGuides) {
        return;
    }
    const QRegion damage = canvasImageDamageRegion(m_scrollingResultPreviewCanvasRect) +
                           canvasImageDamageRegion(target);
    if (originalChanged) {
        if (image.devicePixelRatio() != 1.0) {
            if (!snowCanvasDetachImage(image))
                return;
            image.setDevicePixelRatio(1.0);
        }
        m_scrollingResultPreviewImage = std::move(image);
        m_scrollingResultPreviewCanvasRect = target;
        refreshBaseImageSources();
    }
    m_scrollingCropGuides = cropGuides;
    if (originalChanged) {
        invalidateCachedContent();
        m_canvas.updateBaseImageContent(damage);
    } else {
        updateBackdrop(damage);
    }
}

void ScreenshotCanvasRenderer::clearScrollingResultPreview() {
    if (m_scrollingResultPreviewImage.isNull()) {
        return;
    }
    const QRegion damage = canvasImageDamageRegion(m_scrollingResultPreviewCanvasRect);
    m_scrollingResultPreviewImage = {};
    m_scrollingResultPreviewCanvasRect = {};
    m_scrollingCropGuides = {};
    refreshBaseImageSources();
    invalidateCachedContent();
    m_canvas.updateBaseImageContent(damage);
}

bool ScreenshotCanvasRenderer::hasScrollingResultPreview() const {
    return !m_scrollingResultPreviewImage.isNull();
}

void ScreenshotCanvasRenderer::setImageSource(ScreenshotImageSource source, const QRectF& damage,
                                              const ScreenshotImageSource& samplingSource) {
    QList<QRectF> opaqueRects;
    // DPR normalization can detach the QImage. Check the shared source key first
    // so every overlay reuses the answer for the same captured pixel buffer.
    if (source.isMaterialized()) {
        if (source.imageIsOpaque(source.materializedImage))
            opaqueRects.append(source.materializedCanvasRect);
    } else if (source.isLayered()) {
        for (const ScreenshotImageLayer& layer : source.layers) {
            if (source.imageIsOpaque(layer.image))
                opaqueRects.append(layer.destinationCanvasRect);
        }
    }
    if (source.isMaterialized() && source.materializedImage.devicePixelRatio() != 1.0) {
        if (!snowCanvasDetachImage(source.materializedImage))
            return;
        source.materializedImage.setDevicePixelRatio(1.0);
    }
    m_imageSource = std::move(source);
    m_samplingImageSource = samplingSource.isValid() ? samplingSource : m_imageSource;
    refreshBaseImageSources();
    m_opaqueImageCanvasRects = std::move(opaqueRects);
    m_opaqueCoverageValid = false;
    QList<SnowCanvasBaseImageSource> baseSources;
    if (m_samplingImageSource.isMaterialized()) {
        baseSources.push_back({m_samplingImageSource.materializedImage,
                               m_samplingImageSource.materializedCanvasRect,
                               {}});
    } else {
        for (const auto& layer : m_samplingImageSource.layers) {
            if (!layer.cleanImage.isNull())
                baseSources.push_back({layer.cleanImage, layer.cleanCanvasRect, {}});
            else if (layer.smartEraseSource)
                baseSources.push_back({layer.image, layer.imageCanvasRect, layer.coverage()});
        }
    }
    if (m_imageSource.isMaterialized()) {
        const QRectF& rect = m_imageSource.materializedCanvasRect;
        static_cast<void>(m_canvas.setDistanceCreationPixelScale(
            QSizeF(m_imageSource.materializedImage.width() / rect.width(),
                   m_imageSource.materializedImage.height() / rect.height())));
    }
    const QRegion sourceDamage = canvasImageDamageRegion(damage);
    if (damage.isEmpty())
        m_canvas.setBaseImageSources(baseSources);
    else
        m_canvas.setBaseImageSources(baseSources, sourceDamage);
    invalidateCachedContent();
    if (damage.isEmpty()) {
        m_canvas.update();
        return;
    }
    QRegion repaint = sourceDamage;
    if (!sourceDamage.isEmpty() && m_renderMode == RenderMode::Standard &&
        m_selectionState.backgroundBlurPercent > 0 && m_selectionState.showsEffectsPreview()) {
        const auto transform = m_canvas.canvasToViewTransform();
        const qreal dpr = m_canvas.devicePixelRatioF();
        const auto blur = selectionBackgroundBlurParameters(m_selectionState.backgroundBlurPercent,
                                                            viewScale(transform) * dpr);
        const int padding = qCeil(snowCanvasRegionFilterSupportPixels(blur) / dpr);
        const auto preview = selectionPreviewBounds(m_selectionState, transform).toAlignedRect();
        const auto blurred = sourceDamage.boundingRect()
                                 .adjusted(-padding, -padding, padding, padding)
                                 .intersected(preview);
        // Compound selection previews are part of the input to annotation filters.
        repaint += m_selectionState.region ? m_canvas.repaintRegionForBackdropChange(blurred)
                                           : QRegion(blurred);
    }
    m_canvas.update(repaint);
}

void ScreenshotCanvasRenderer::setImageViewportPhysicalSize(const QSize& size) {
    const QSize normalized = size.isValid() && !size.isEmpty() ? size : QSize();
    if (m_imageViewportPhysicalSize == normalized) {
        return;
    }
    m_imageViewportPhysicalSize = normalized;
    invalidateCachedContent();
    m_canvas.update();
}

void ScreenshotCanvasRenderer::setMaskVisible(bool visible) {
    if (m_maskVisible == visible) {
        return;
    }
    m_maskVisible = visible;
    m_canvas.update();
}

void ScreenshotCanvasRenderer::setSelectionBorderColor(const QColor& color) {
    const QColor next = color.isValid() ? color : QColor(0x40, 0x96, 0xff);
    if (m_selectionBorderColor == next) {
        return;
    }
    m_selectionBorderColor = next;
    if (hasSelection()) {
        m_canvas.update();
    }
}

void ScreenshotCanvasRenderer::setMaskColor(const QColor& color) {
    const QColor next = color.isValid() ? color : QColor(0, 0, 0, 128);
    if (m_maskColor == next) {
        return;
    }
    m_maskColor = next;
    if (m_maskVisible) {
        m_canvas.update();
    }
}

void ScreenshotCanvasRenderer::setGuideLines(const QPointF& cursorPosition,
                                             const QColor& cursorColor,
                                             const QColor& monitorCenterColor) {
    const QColor nextCursorColor = normalizedGuideLineColor(cursorColor);
    const QColor nextMonitorColor = normalizedGuideLineColor(monitorCenterColor);
    const QPoint nextCursorPosition =
        nextCursorColor.alpha() > 0 ? guideLinePixelPosition(cursorPosition) : QPoint();
    const bool nextVisible = nextCursorColor.alpha() > 0 || nextMonitorColor.alpha() > 0 ||
                             m_selectionCenterGuideLineColor.alpha() > 0;
    if (m_guideLineCursorPosition == nextCursorPosition &&
        m_cursorGuideLineColor == nextCursorColor &&
        m_monitorCenterGuideLineColor == nextMonitorColor && m_guideLinesVisible == nextVisible) {
        return;
    }
    const QRegion dirtyRegion = planScreenshotGuideLineDamage(
        m_canvas.rect(), m_guideLineCursorPosition, m_cursorGuideLineColor,
        m_monitorCenterGuideLineColor, nextCursorPosition, nextCursorColor, nextMonitorColor);
    m_guideLineCursorPosition = nextCursorPosition;
    m_cursorGuideLineColor = nextCursorColor;
    m_monitorCenterGuideLineColor = nextMonitorColor;
    m_guideLinesVisible = nextVisible;
    if (!dirtyRegion.isEmpty()) {
#if defined(SNOW_SHOT_BENCH_INTERNALS)
        g_guideLineDamageRegion += dirtyRegion;
        ++g_guideLineUpdateRequests;
#endif
        m_canvas.update(dirtyRegion);
    }
}

void ScreenshotCanvasRenderer::setGuideCursorPosition(const QPointF& cursorPosition) {
    if (m_cursorGuideLineColor.alpha() > 0) {
        setGuideLines(cursorPosition, m_cursorGuideLineColor, m_monitorCenterGuideLineColor);
    }
}

void ScreenshotCanvasRenderer::setSelectionCenterGuideLineColor(const QColor& color) {
    const QColor nextColor = normalizedGuideLineColor(color);
    if (m_selectionCenterGuideLineColor == nextColor) {
        return;
    }
    const auto center =
        selectionCenterGuideLinePosition(m_selectionState, m_canvas.canvasToViewTransform());
    if (center.has_value()) {
        const QRegion dirty = guideLineCrosshairRegion(m_canvas.rect(), *center);
        if (!dirty.isEmpty()) {
            m_canvas.update(dirty);
        }
    }
    m_selectionCenterGuideLineColor = nextColor;
    m_guideLinesVisible = m_cursorGuideLineColor.alpha() > 0 ||
                          m_monitorCenterGuideLineColor.alpha() > 0 || nextColor.alpha() > 0;
}

void ScreenshotCanvasRenderer::setSelectionGridGuide(const QRectF& bounds, const QColor& color) {
    const bool visible = color.isValid() && color.alpha() > 0 && bounds.isValid() &&
                         !bounds.isEmpty() && finiteRect(bounds);
    const QRectF nextBounds = visible ? bounds : QRectF();
    const QColor nextColor = visible ? color : QColor(Qt::transparent);
    if (m_selectionGridGuideBounds == nextBounds && m_selectionGridGuideColor == nextColor) {
        return;
    }

    const QTransform canvasToView = m_canvas.canvasToViewTransform();
    const QRegion dirty = planSelectionGridGuideDamage(
        m_canvas.rect(), canvasToView.mapRect(m_selectionGridGuideBounds),
        canvasToView.mapRect(nextBounds), m_selectionGridGuideColor != nextColor);
    m_selectionGridGuideBounds = nextBounds;
    m_selectionGridGuideColor = nextColor;
    if (!dirty.isEmpty()) {
        m_canvas.update(dirty);
    }
}

void ScreenshotCanvasRenderer::clearGuideLines() {
    setGuideLines({}, Qt::transparent, Qt::transparent);
    setSelectionCenterGuideLineColor(Qt::transparent);
}

void ScreenshotCanvasRenderer::setSelection(const QRectF& selection, bool handlesVisible,
                                            int cornerRadius, int shadowWidth,
                                            const QColor& shadowColor) {
    ScreenshotSelectionVisualState next = m_selectionState;
    next.region.reset();
    next.confirmedRegion = {};
    next.highlightedRegion.reset();
    next.stationaryRegions.reset();
    next.snapGuides.clear();
    next.marquee = {};
    next.bounds = selection.normalized();
    next.present = next.bounds.isValid() && !next.bounds.isEmpty();
    next.handlesVisible = handlesVisible;
    next.presentation = ScreenshotSelectionVisualState::Presentation::Editable;
    next.cornerRadius = next.present ? std::max(0, cornerRadius) : 0;
    next.borderType = ScreenshotSelectionBorderType::Shadow;
    next.effectWidth = next.present ? std::max(0, shadowWidth) : 0;
    next.effectOffset = {};
    next.effectColor = shadowColor.isValid() ? shadowColor : QColor(0x33, 0x33, 0x33);
    applySelectionState(next);
}

void ScreenshotCanvasRenderer::setSelectionRegion(const ScreenshotRegionGeometry& region,
                                                  const ScreenshotRegionGeometry& confirmed,
                                                  const QRectF& marquee, bool subtracting,
                                                  const QColor& danger) {
    auto state = m_selectionState;
    state.highlightedRegion.reset();
    state.stationaryRegions.reset();
    state.snapGuides.clear();
    state.region = region;
    state.confirmedRegion = confirmed;
    state.marquee = marquee;
    state.subtracting = subtracting;
    state.dangerColor = danger;
    state.bounds =
        QRectF(region.boundingRect()).united(QRectF(confirmed.boundingRect())).united(marquee);
    state.present = !state.bounds.isEmpty();
    state.handlesVisible = false;
    state.presentation = ScreenshotSelectionVisualState::Presentation::Editable;
    applySelectionState(state);
}

void ScreenshotCanvasRenderer::applySelectionState(const ScreenshotSelectionVisualState& state) {
    ScreenshotSelectionVisualState next = state;
    next.bounds = next.bounds.normalized();
    next.present = next.present && next.bounds.isValid() && !next.bounds.isEmpty();
    next.cornerRadius = next.present ? std::max(0, next.cornerRadius) : 0;
    next.effectWidth = next.present ? std::max(0, next.effectWidth) : 0;
    if (next.effectWidth == 0)
        next.effectOffset = {};
    next.backgroundOpacityPercent = std::clamp(next.backgroundOpacityPercent, 0, 100);
    next.backgroundBlurPercent =
        next.backgroundOpacityPercent > 0 ? std::clamp(next.backgroundBlurPercent, 0, 100) : 0;
    if (!next.effectColor.isValid()) {
        next.effectColor = QColor(0x33, 0x33, 0x33);
    }
    if (next == m_selectionState) {
        return;
    }
    const ScreenshotSelectionVisualState previous = m_selectionState;
    m_selectionState = next;
    if (m_renderMode == RenderMode::Standard && previous.showsEffectsPreview() &&
        (!next.showsEffectsPreview() || previous.borderType != next.borderType ||
         (previous.region && !next.region) || (previous.effectWidth && !next.effectWidth)))
        releaseEffectCaches();
    const QTransform canvasToViewTransform = m_canvas.canvasToViewTransform();
    if (previous.backgroundBlurPercent != next.backgroundBlurPercent) {
        auto previousWithNextBlur = previous;
        previousWithNextBlur.backgroundBlurPercent = next.backgroundBlurPercent;
        const qreal scale = viewScale(canvasToViewTransform) * m_canvas.devicePixelRatioF();
        if (previousWithNextBlur == next &&
            snowCanvasGaussianBlurKernelsMatch(
                selectionBackgroundBlurParameters(previous.backgroundBlurPercent, scale),
                selectionBackgroundBlurParameters(next.backgroundBlurPercent, scale)))
            return;
    }
    // Appearance and editor decorations do not change the cached selection paths.
    if (previous.bounds != next.bounds || previous.present != next.present ||
        previous.cornerRadius != next.cornerRadius || previous.region != next.region ||
        previous.confirmedRegion != next.confirmedRegion ||
        previous.stationaryRegions != next.stationaryRegions ||
        previous.draftPath != next.draftPath || previous.subtracting != next.subtracting)
        m_selectionViewGeometry = {};
#if defined(SNOW_SHOT_BENCH_INTERNALS)
    if (!canvasToViewTransform.isInvertible()) {
        ++g_selectionDamagePathFallbacks;
    }
#endif
    QRegion dirtyRegion = planScreenshotSelectionDamage(previous, m_selectionState, m_canvas.rect(),
                                                        canvasToViewTransform, m_maskVisible);
    if (m_renderMode == RenderMode::Standard) {
        QRegion backdropBounds;
        for (const auto* selection : {&previous, &std::as_const(next)}) {
            if (selection->region && selection->showsEffectsPreview())
                backdropBounds +=
                    selectionPreviewBounds(*selection, canvasToViewTransform).toAlignedRect();
        }
        if (!backdropBounds.isEmpty()) {
            // Compound previews are painted before annotations. Refresh their filter tiles
            // and repaint any outputs that sample changed backdrop pixels.
            invalidateCachedContent(false);
            dirtyRegion +=
                m_canvas.repaintRegionForBackdropChange(dirtyRegion.intersected(backdropBounds));
        }
    }
    if (m_selectionCenterGuideLineColor.alpha() > 0) {
        dirtyRegion += planCrosshairDamage(
            m_canvas.rect(), selectionCenterGuideLinePosition(previous, canvasToViewTransform),
            selectionCenterGuideLinePosition(m_selectionState, canvasToViewTransform));
    }
#if defined(SNOW_SHOT_BENCH_INTERNALS)
    g_selectionDamageRegion += dirtyRegion;
#endif
    if (!dirtyRegion.isEmpty()) {
        m_canvas.update(dirtyRegion);
    }
}

#if defined(SNOW_SHOT_BENCH_INTERNALS)
ScreenshotSelectionRenderDiagnostics selectionRenderDiagnosticsForCurrentThread() {
    return ScreenshotSelectionRenderDiagnostics{
        regionPixelCount(g_selectionDamageRegion),
        g_selectionDamagePathFallbacks,
        g_selectionBackgroundTileBuilds,
        g_selectionPreviewMaskBuilds,
        g_selectionGeometryBuilds,
    };
}

void resetSelectionRenderDiagnosticsForCurrentThread() {
    g_selectionDamageRegion = {};
    g_selectionDamagePathFallbacks = 0;
    g_selectionBackgroundTileBuilds = 0;
    g_selectionPreviewMaskBuilds = 0;
    g_selectionGeometryBuilds = 0;
}

ScreenshotGuideLineRenderDiagnostics guideLineRenderDiagnosticsForCurrentThread() {
    return ScreenshotGuideLineRenderDiagnostics{
        regionPixelCount(g_guideLineDamageRegion),
        g_guideLineUpdateRequests,
    };
}

void resetGuideLineRenderDiagnosticsForCurrentThread() {
    g_guideLineDamageRegion = {};
    g_guideLineUpdateRequests = 0;
}
#endif

void ScreenshotCanvasRenderer::setSelectionToolbarHovered(bool hovered) {
    ScreenshotSelectionVisualState next = m_selectionState;
    next.toolbarHovered = hovered;
    applySelectionState(next);
}

void ScreenshotCanvasRenderer::setSelectionBorderVisible(bool visible) {
    ScreenshotSelectionVisualState next = m_selectionState;
    next.borderVisible = visible;
    applySelectionState(next);
}

void ScreenshotCanvasRenderer::clearSelection() {
    ScreenshotSelectionVisualState next = m_selectionState;
    next.region.reset();
    next.confirmedRegion = {};
    next.marquee = {};
    next.bounds = QRectF();
    next.present = false;
    next.handlesVisible = true;
    next.presentation = ScreenshotSelectionVisualState::Presentation::Editable;
    next.cornerRadius = 0;
    next.borderType = ScreenshotSelectionBorderType::Shadow;
    next.effectWidth = 0;
    next.effectColor = QColor(0x33, 0x33, 0x33);
    applySelectionState(next);
}

QRegion ScreenshotCanvasRenderer::canvasImageDamageRegion(const QRectF& canvasRect) const {
    if (!canvasRect.isValid() || canvasRect.isEmpty()) {
        return {};
    }
    if (!m_canvas.canvasToViewTransform().isInvertible()) {
        // The display cache is not synchronized; repaint everything rather than
        // risk stale content.
        return QRegion(m_canvas.rect());
    }
    // One pixel of padding covers view-space rounding at the rect edges.
    const QRect viewRect = m_canvas.viewRectForCanvasRect(canvasRect, 1);
    if (viewRect.isEmpty()) {
        return {};
    }
    // Preserve offscreen originals until the canvas expands lens/filter dependencies.
    // Direct QWidget updates and the final dependency region are clipped by the canvas.
    return QRegion(viewRect);
}

void ScreenshotCanvasRenderer::reset() {
    // Clear derived data while the shared selection is still attached. The canvas
    // can be detached from its runtime and need not notify us when sources change.
    clearRenderState();
    const bool hadCachedContent =
        m_imageSource.isValid() || !m_imageViewportPhysicalSize.isEmpty() ||
        m_renderMode != RenderMode::Standard || hasScrollingResultPreview();
    const bool hadState = m_imageSource.isValid() || !m_imageViewportPhysicalSize.isEmpty() ||
                          m_renderMode != RenderMode::Standard || m_maskVisible ||
                          m_selectionState.present || m_selectionState.effectWidth > 0 ||
                          m_selectionState.toolbarHovered || !m_selectionState.borderVisible ||
                          guideLinesVisible();
    m_imageSource = {};
    m_samplingImageSource = {};
    m_baseImageSources.clear();
    m_opaqueImageCanvasRects.clear();
    m_opaqueImageViewCoverage = {};
    m_opaqueCoverageValid = false;
    m_scrollingResultPreviewImage = {};
    m_scrollingResultPreviewCanvasRect = {};
    m_scrollingCropGuides = {};
    m_imageViewportPhysicalSize = QSize();
    m_selectionState = ScreenshotSelectionVisualState{};
    m_renderMode = RenderMode::Standard;
    m_maskVisible = false;
    m_guideLineCursorPosition = {};
    m_cursorGuideLineColor = QColor(0, 0, 0, 0);
    m_selectionCenterGuideLineColor = QColor(0, 0, 0, 0);
    m_selectionGridGuideBounds = {};
    m_selectionGridGuideColor = Qt::transparent;
    m_monitorCenterGuideLineColor = QColor(0, 0, 0, 0);
    m_guideLinesVisible = false;
    m_canvas.setBaseImageSources({});
    if (hadCachedContent) {
        invalidateCachedContent();
    }
    if (hadState) {
        m_canvas.update();
    }
}

void ScreenshotCanvasRenderer::releaseEffectCaches() {
    m_borderCache.reset();
    m_regionShadowRenderer.reset();
    m_selectionBackgroundTiles.clear();
    m_selectionBackgroundBlurScratch.reset();
    m_selectionBackgroundCacheBlurPercent = 0;
    m_selectionCoverage.clear();
    m_selectionBackgroundCachePath = {};
    m_selectionBackgroundDevicePath = {};
    m_selectionBackgroundInteriorTiles.clear();
    m_selectionBackgroundCacheTransform = {};
    m_selectionBackgroundCacheViewport = {};
    m_selectionBackgroundCacheDpr = 0;
}

void ScreenshotCanvasRenderer::clearRenderState() {
    releaseEffectCaches();
    if (m_selectionState.region)
        m_selectionState.region->clearDerivedCache();
    m_selectionState.confirmedRegion.clearDerivedCache();
    m_outlineCache = {};
    m_maskCache = {};
    m_selectionViewGeometry = {};
}

std::uint64_t ScreenshotCanvasRenderer::contentRevision() const {
    return m_contentRevision;
}

std::uint64_t ScreenshotCanvasRenderer::originalBackgroundRevision() const {
    return m_originalBackgroundRevision;
}

QList<SnowCanvasBaseImageSource> ScreenshotCanvasRenderer::baseImageSources() const {
    return m_baseImageSources;
}

void ScreenshotCanvasRenderer::refreshBaseImageSources() {
    m_baseImageSources.clear();
    if (m_renderMode == RenderMode::ScrollingCapture) {
        if (hasScrollingResultPreview())
            m_baseImageSources.append(
                {m_scrollingResultPreviewImage, m_scrollingResultPreviewCanvasRect, {}});
    } else if (m_samplingImageSource.isMaterialized()) {
        m_baseImageSources.append({m_samplingImageSource.materializedImage,
                                   m_samplingImageSource.materializedCanvasRect,
                                   {}});
    } else if (m_samplingImageSource.isLayered()) {
        m_baseImageSources.reserve(m_samplingImageSource.layers.size());
        for (const auto& layer : m_samplingImageSource.layers) {
            if (layer.isValid())
                m_baseImageSources.append({layer.image, layer.imageCanvasRect,
                                           layer.destinationCanvasRect, layer.smartEraseSource});
        }
    }
}

std::optional<SnowCanvasFilterRenderReference>
ScreenshotCanvasRenderer::filterRenderReference() const {
    return std::nullopt;
}

ScreenshotCanvasRenderer::RenderMode ScreenshotCanvasRenderer::renderMode() const {
    return m_renderMode;
}

bool ScreenshotCanvasRenderer::maskVisible() const {
    return m_maskVisible;
}

QColor ScreenshotCanvasRenderer::maskColor() const {
    return m_maskColor;
}

bool ScreenshotCanvasRenderer::guideLinesVisible() const {
    return m_guideLinesVisible || !m_selectionGridGuideBounds.isEmpty();
}

bool ScreenshotCanvasRenderer::hasSelection() const {
    return m_renderMode == RenderMode::ScrollingCapture ? !m_scrollingViewport.isEmpty()
                                                        : m_selectionState.present;
}

bool ScreenshotCanvasRenderer::selectionHandlesVisible() const {
    return m_renderMode != RenderMode::ScrollingCapture && m_selectionState.handlesVisible;
}

int ScreenshotCanvasRenderer::selectionCornerRadius() const {
    return m_selectionState.cornerRadius;
}

int ScreenshotCanvasRenderer::selectionEffectWidth() const {
    return m_selectionState.effectWidth;
}

bool ScreenshotCanvasRenderer::selectionToolbarHovered() const {
    return m_selectionState.toolbarHovered;
}

bool ScreenshotCanvasRenderer::selectionBorderVisible() const {
    return m_renderMode == RenderMode::ScrollingCapture ? hasSelection()
                                                        : m_selectionState.borderVisible;
}

QRectF ScreenshotCanvasRenderer::selection() const {
    return m_renderMode == RenderMode::ScrollingCapture ? m_scrollingViewport
                                                        : m_selectionState.bounds;
}

std::optional<QPointF> ScreenshotCanvasRenderer::selectionGuideCenter() const {
    if (m_renderMode != RenderMode::Standard || m_selectionCenterGuideLineColor.alpha() == 0)
        return std::nullopt;
    return m_selectionState.guideCenter();
}

bool ScreenshotCanvasRenderer::coversWidgetRect(const QRect& widgetRect) const {
    if (!widgetRect.isValid() || widgetRect.isEmpty() || !m_canvas.rect().contains(widgetRect)) {
        return false;
    }

    if (m_renderMode == RenderMode::ScrollingCapture) {
        return true;
    }

    if (m_opaqueImageCanvasRects.isEmpty()) {
        return false;
    }

    const QRect canvasRect = m_canvas.rect();
    const qreal devicePixelRatio = m_canvas.devicePixelRatioF();
    if (m_imageViewportPhysicalSize.isValid() && !m_imageViewportPhysicalSize.isEmpty() &&
        devicePixelRatio > 0.0 && m_imageSource.isMaterialized()) {
        const QRectF targetRect(QPointF(canvasRect.topLeft()),
                                QSizeF(m_imageViewportPhysicalSize.width() / devicePixelRatio,
                                       m_imageViewportPhysicalSize.height() / devicePixelRatio));
        return rectFCovers(targetRect, widgetRect);
    }

    const QTransform canvasToView = m_canvas.canvasToViewTransform();
    if (!canvasToView.isInvertible() || canvasToView.type() > QTransform::TxScale) {
        return false;
    }

    if (!m_opaqueCoverageValid || m_opaqueCoverageTransform != canvasToView ||
        m_opaqueCoverageViewport != canvasRect) {
        m_opaqueImageViewCoverage = {};
        for (const QRectF& rect : m_opaqueImageCanvasRects) {
            const QRectF mappedRect = canvasToView.mapRect(rect);
            if (finiteRect(mappedRect)) {
                m_opaqueImageViewCoverage +=
                    interiorPixelRect(mappedRect.intersected(QRectF(canvasRect)));
            }
        }
        m_opaqueCoverageTransform = canvasToView;
        m_opaqueCoverageViewport = canvasRect;
        m_opaqueCoverageValid = true;
    }
    if (m_opaqueImageViewCoverage.rectCount() == 1) {
        return m_opaqueImageViewCoverage.boundingRect().contains(widgetRect);
    }
    // QRegion::contains(QRect) also returns true for a partial intersection.
    return QRegion(widgetRect).subtracted(m_opaqueImageViewCoverage).isEmpty();
}

void ScreenshotCanvasRenderer::invalidateCachedContent(bool originalChanged) {
    ++m_contentRevision;
    if (originalChanged) {
        m_selectionBackgroundTiles.clear();
        ++m_originalBackgroundRevision;
    }
}

void ScreenshotCanvasRenderer::updateBackdrop(const QRegion& damage) {
    // These layers are painted before the scene. Refresh their filtered output while
    // retaining the pristine background used by erasers and magnifiers.
    invalidateCachedContent(false);
    if (!damage.isEmpty())
        m_canvas.update(m_canvas.repaintRegionForBackdropChange(damage));
}

void ScreenshotCanvasRenderer::renderBeforeCanvas(QPainter& painter,
                                                  const SnowCanvasRenderContext& context) {
    paintBackground(painter, context, false);
    if (context.purpose == SnowCanvasRenderContext::Purpose::ContentSnapshot)
        return;
    if (m_renderMode == RenderMode::Standard && m_selectionState.region &&
        m_selectionState.showsEffectsPreview()) {
        selectionViewGeometry(context);
        paintSelectionPreview(painter, context);
    }
}

void ScreenshotCanvasRenderer::renderOriginalBackground(QPainter& painter,
                                                        const SnowCanvasRenderContext& context) {
    paintBackground(painter, context, true);
}

void ScreenshotCanvasRenderer::paintSelectionBackground(QPainter& painter,
                                                        const SnowCanvasRenderContext& context,
                                                        const QRectF& bounds) {
    // Flatten overlapping layers (notably the cursor patch) before applying
    // opacity. Per-layer alpha would otherwise reveal the covered capture twice.
    const QRect visible = bounds.toAlignedRect().intersected(context.viewportRect);
    if (visible.isEmpty())
        return;
    auto selectionPath = m_selectionViewGeometry.effectivePath;
    if (m_selectionViewGeometry.rectangular)
        selectionPath.addRect(m_selectionViewGeometry.effectiveRect);
    if (m_selectionBackgroundCachePath != selectionPath ||
        m_selectionBackgroundCacheTransform != context.canvasToViewTransform ||
        m_selectionBackgroundCacheDpr != context.devicePixelRatio ||
        m_selectionBackgroundCacheViewport != context.viewportRect) {
        m_selectionBackgroundTiles.clear();
        m_selectionBackgroundInteriorTiles.clear();
        m_selectionBackgroundDevicePath =
            QTransform::fromScale(context.devicePixelRatio, context.devicePixelRatio)
                .map(selectionPath);
        m_selectionBackgroundCachePath = selectionPath;
        m_selectionBackgroundCacheTransform = context.canvasToViewTransform;
        m_selectionBackgroundCacheDpr = context.devicePixelRatio;
        m_selectionBackgroundCacheViewport = context.viewportRect;
    }
    const qreal dpr = context.devicePixelRatio;
    const int blurPercent = m_selectionState.backgroundBlurPercent;
    const qreal scale = viewScale(context.canvasToViewTransform) * dpr;
    auto blur = selectionBackgroundBlurParameters(blurPercent, scale);
    blur.gridOriginInImage = context.canvasToViewTransform.map(QPointF()) * dpr;
    if (m_selectionBackgroundCacheBlurPercent != blurPercent) {
        if (!snowCanvasGaussianBlurKernelsMatch(
                selectionBackgroundBlurParameters(m_selectionBackgroundCacheBlurPercent, scale),
                blur))
            m_selectionBackgroundTiles.clear();
        m_selectionBackgroundCacheBlurPercent = blurPercent;
    }
    const int support = blurPercent > 0 ? snowCanvasRegionFilterSupportPixels(blur) : 0;
    const auto toPixels = QTransform::fromScale(dpr, dpr);
    QRect alignedCapture;
    if (support > 0 && m_imageSource.isMaterialized() && m_imageViewportPhysicalSize.isEmpty() &&
        m_imageSource.materializedImage.format() == QImage::Format_ARGB32_Premultiplied) {
        const QRectF target = toPixels.mapRect(
            context.canvasToViewTransform.mapRect(m_imageSource.materializedCanvasRect));
        const QRect pixels = target.toRect();
        if (target == QRectF(pixels) && pixels.size() == m_imageSource.materializedImage.size())
            alignedCapture = pixels;
    }
    const auto logicalRect = [dpr](const QRect& pixels) {
        return QRectF(pixels.x() / dpr, pixels.y() / dpr, pixels.width() / dpr,
                      pixels.height() / dpr);
    };
    const auto rasterize = [&](const QRect& samples) {
        auto source =
            snowCanvasAllocateZeroedImage(samples.size(), QImage::Format_ARGB32_Premultiplied);
        if (!source.isNull()) {
            QPainter layerPainter(&source);
            layerPainter.setTransform(QTransform(dpr, 0, 0, dpr, -samples.x(), -samples.y()));
            auto full = context;
            full.exposedRegion = logicalRect(samples).toAlignedRect();
            paintBackground(layerPainter, full, true);
        }
        return source;
    };
    const auto render = [&](const QRect& pixels, int padding) {
        const QRect samples = pixels.adjusted(-padding, -padding, padding, padding);
        const bool direct = padding > 0 && alignedCapture.contains(samples);
        const QPoint sourceOrigin = direct ? alignedCapture.topLeft() : samples.topLeft();
        const auto source = direct ? m_imageSource.materializedImage : rasterize(samples);
        if (source.isNull())
            return source;
        QImage image;
        if (padding > 0) {
            if (!m_selectionBackgroundBlurScratch)
                m_selectionBackgroundBlurScratch =
                    std::make_unique<SnowCanvasRegionFilterScratch>();
            image = screenshot_selection_background::blurTile(source, pixels, sourceOrigin, blur,
                                                              *m_selectionBackgroundBlurScratch);
            if (image.isNull())
                return image;
        } else {
            image = source;
        }
        const bool opaqueCapture = direct && !m_opaqueImageCanvasRects.isEmpty();
        if (!opaqueCapture &&
            (padding == 0 || m_selectionBackgroundDevicePath.intersects(QRectF(pixels)))) {
            const QTransform toTile(dpr, 0, 0, dpr, -pixels.x(), -pixels.y());
            const QImage sharp =
                padding > 0 ? source.copy(pixels.translated(-sourceOrigin)) : source;
            image = ScreenshotResultCompositor::maskBackgroundForSelection(
                std::move(image), sharp, toTile.map(selectionPath));
        }
        image.setDevicePixelRatio(dpr);
        return image;
    };
    // A fixed viewport grid survives changes in shadow padding. Cache only
    // exposed tiles, so large high-DPI previews retain their active working set
    // instead of disabling reuse when a full preview would exceed the byte cap.
    // Align tile joins in device pixels, including non-integral display scales.
    const QRect viewportPixels = toPixels.mapRect(QRectF(context.viewportRect)).toAlignedRect();
    // Larger tiles reduce draw overhead when the entire viewport fits. Otherwise
    // use smaller tiles to avoid retaining too much unexposed edge padding.
    const int side = qint64(viewportPixels.width()) * viewportPixels.height() * 4 <=
                             m_selectionBackgroundTiles.maxCost()
                         ? 256
                         : 128;
    const QRect visiblePixels = toPixels.mapRect(QRectF(visible)).toAlignedRect();
    const QPoint origin = viewportPixels.topLeft();
    const int firstX = origin.x() + (visiblePixels.left() - origin.x()) / side * side;
    const int firstY = origin.y() + (visiblePixels.top() - origin.y()) / side * side;
    // One kernel dispatch for adjacent misses shares the sampling halo and lets
    // the existing canvas workers distribute each pass across a wider strip.
    std::array<QRect, 8> pendingTiles;
    std::size_t pendingCount = 0;
    const auto paintPending = [&] {
        if (pendingCount == 0)
            return;
        const QRect strip = pendingTiles.front().united(pendingTiles[pendingCount - 1]);
        auto image = render(strip, support);
        if (image.isNull() && support > 0) {
            image = render(strip, 0);
        } else if (!image.isNull()) {
            for (std::size_t i = 0; i < pendingCount; ++i) {
                const QRect& tile = pendingTiles[i];
                auto cached =
                    pendingCount == 1 ? image : image.copy(tile.translated(-strip.topLeft()));
                const auto bytes = cached.sizeInBytes();
                if (bytes > 0 && bytes <= m_selectionBackgroundTiles.maxCost())
                    m_selectionBackgroundTiles.insert(tile.topLeft(), new QImage(std::move(cached)),
                                                      bytes);
            }
        }
        painter.drawImage(logicalRect(strip).topLeft(), image);
        pendingCount = 0;
    };
    for (int y = firstY; y <= visiblePixels.bottom(); y += side) {
        for (int x = firstX; x <= visiblePixels.right(); x += side) {
            const QRect tile = QRect(x, y, side, side).intersected(viewportPixels);
            const QRectF destination = logicalRect(tile);
            if (!context.exposedRegion.intersects(destination.toAlignedRect().intersected(visible)))
                continue;
            auto interior = m_selectionBackgroundInteriorTiles.constFind(tile.topLeft());
            if (interior == m_selectionBackgroundInteriorTiles.cend())
                interior = m_selectionBackgroundInteriorTiles.insert(
                    tile.topLeft(),
                    m_selectionBackgroundDevicePath.contains(QRectF(tile).adjusted(-1, -1, 1, 1)));
            // Background opacity affects only uncovered pixels. Opaque capture
            // content covers the selected interior; translucent source pixels
            // have their retained background removed by maskBackgroundForSelection.
            // Neither case needs an interior backdrop tile.
            if (*interior)
                continue;
            if (const auto* cached = m_selectionBackgroundTiles.object(tile.topLeft())) {
                const QImage image = *cached;
                paintPending();
                painter.drawImage(destination.topLeft(), image);
                continue;
            }
            if (pendingCount > 0 && pendingTiles[pendingCount - 1].right() + 1 != tile.left())
                paintPending();
            pendingTiles[pendingCount++] = tile;
#if defined(SNOW_SHOT_BENCH_INTERNALS)
            ++g_selectionBackgroundTileBuilds;
#endif
            if (support == 0 || pendingCount == pendingTiles.size())
                paintPending();
        }
        paintPending();
    }
    if (support > 0 && m_selectionBackgroundBlurScratch)
        m_selectionBackgroundBlurScratch->finishFrame();
}

void ScreenshotCanvasRenderer::maskSelectionPreview(QPainter& painter,
                                                    const SnowCanvasRenderContext& context,
                                                    const QRectF& bounds) {
    auto& geometry = m_selectionViewGeometry;
    const auto device = painter.deviceTransform();
    const auto inverse = device.inverted();
    const QRect previewPixels = device.mapRect(bounds).toAlignedRect().intersected(
        device.mapRect(QRectF(context.viewportRect)).toAlignedRect());
    if (previewPixels.isEmpty())
        return;
    auto path = geometry.effectivePath;
    if (geometry.rectangular)
        path.addRect(geometry.effectiveRect);
    // Coverage depends on the selection, not on its shadow padding. Clear the
    // outside separately so width sweeps reuse the same positive-coverage mask.
    const QRect pixels =
        device.mapRect(path.boundingRect())
            .toAlignedRect()
            .intersected(device.mapRect(QRectF(context.viewportRect)).toAlignedRect());
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    for (const QRect& outside : QRegion(previewPixels).subtracted(pixels))
        painter.fillRect(inverse.mapRect(QRectF(outside)), Qt::transparent);
    painter.restore();
    if (pixels.isEmpty())
        return;
    const auto render = [&](const QRect& rect) {
#if defined(SNOW_SHOT_BENCH_INTERNALS)
        ++g_selectionPreviewMaskBuilds;
#endif
        auto mask = snowCanvasAllocateZeroedImage(rect.size(), QImage::Format_Alpha8);
        if (mask.isNull())
            return mask;
        QPainter raster(&mask);
        raster.setRenderHint(QPainter::Antialiasing);
        raster.translate(-rect.topLeft());
        raster.setTransform(device, true);
        raster.fillPath(path, Qt::white);
        return mask;
    };
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    // Rasterize positive coverage exactly as the result compositor does.
    // Filling an inverse path rounds antialiased edge coverage differently.
    auto& coverage = m_selectionCoverage;
    if (coverage.path != path || coverage.pixels != pixels || coverage.transform != device) {
        coverage.clear();
        coverage.path = path;
        coverage.pixels = pixels;
        coverage.transform = device;
        coverage.devicePath = device.map(path);
    }
    constexpr qint64 limit = 16 * 1024 * 1024;
    const qint64 alignedRowBytes = (qint64(pixels.width()) + 3) / 4 * 4;
    if (alignedRowBytes * pixels.height() <= limit) {
        if (coverage.mask.isNull())
            coverage.mask = render(pixels);
        painter.drawImage(inverse.mapRect(QRectF(pixels)), coverage.mask);
    } else {
        // Retain only boundary coverage. Interior pixels are already unchanged by
        // DestinationIn; empty tiles can be cleared directly. Caching either kind
        // needlessly evicts boundary masks when a large preview spans many tiles.
        constexpr int side = 256;
        painter.save();
        // Coverage is already antialiased in physical pixels. Draw its tiles at
        // 1:1 device coordinates, without antialiasing their rectangular joins.
        painter.setWorldTransform(inverse, true);
        painter.setRenderHint(QPainter::Antialiasing, false);
        for (int y = pixels.top(); y <= pixels.bottom(); y += side) {
            for (int x = pixels.left(); x <= pixels.right(); x += side) {
                const QRect tile = QRect(x, y, side, side).intersected(pixels);
                const auto destination = inverse.mapRect(QRectF(tile));
                if (!context.exposedRegion.intersects(destination.toAlignedRect()))
                    continue;
                auto kind = coverage.tileKinds.constFind(tile.topLeft());
                if (kind == coverage.tileKinds.cend()) {
                    const QRectF neighborhood = QRectF(tile).adjusted(-1, -1, 1, 1);
                    const auto classification = coverage.devicePath.contains(neighborhood)
                                                    ? SelectionCoverageCache::TileKind::Interior
                                                : coverage.devicePath.intersects(neighborhood)
                                                    ? SelectionCoverageCache::TileKind::Boundary
                                                    : SelectionCoverageCache::TileKind::Empty;
                    kind = coverage.tileKinds.insert(tile.topLeft(), classification);
                }
                if (*kind == SelectionCoverageCache::TileKind::Interior)
                    continue;
                if (*kind == SelectionCoverageCache::TileKind::Empty) {
                    painter.fillRect(tile, Qt::transparent);
                    continue;
                }
                QImage mask;
                if (const auto* cached = coverage.tiles.object(tile.topLeft())) {
                    mask = *cached;
                } else {
                    mask = render(tile);
                    // Once a frame's boundary working set exceeds the byte cap,
                    // keep the admitted tiles instead of evicting them in scan order.
                    if (!mask.isNull() &&
                        mask.sizeInBytes() <= coverage.tiles.maxCost() - coverage.tiles.totalCost())
                        coverage.tiles.insert(tile.topLeft(), new QImage(mask), mask.sizeInBytes());
                }
                painter.drawImage(tile.topLeft(), mask);
            }
        }
        painter.restore();
    }
}

void ScreenshotCanvasRenderer::paintBackground(QPainter& painter,
                                               const SnowCanvasRenderContext& context,
                                               bool originalOnly) {
    if (m_renderMode == RenderMode::ScrollingCapture) {
        painter.save();
        // Replace every covered device pixel, including fractional-DPI edges.
        // Antialiasing a clear leaves residual canvas/parent background alpha.
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(context.viewportRect, QColor(Qt::transparent));
        painter.restore();
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        if (hasScrollingResultPreview()) {
            const QRectF targetRect =
                context.canvasToViewTransform.mapRect(m_scrollingResultPreviewCanvasRect);
            if (context.exposedRegion.intersects(targetRect.toAlignedRect())) {
                painter.save();
                painter.setRenderHint(
                    QPainter::SmoothPixmapTransform,
                    m_scrollingResultPreviewImage.size() !=
                        QSize(qRound(targetRect.width() * context.devicePixelRatio),
                              qRound(targetRect.height() * context.devicePixelRatio)));
                paintExposedScreenshotImage(painter, targetRect, m_scrollingResultPreviewImage,
                                            QRectF(m_scrollingResultPreviewImage.rect()),
                                            context.exposedRegion);
                const auto& guides = m_scrollingCropGuides;
                if (!originalOnly && (guides.positions[0] || guides.positions[1])) {
                    painter.setClipRegion(context.exposedRegion, Qt::IntersectClip);
                    painter.setClipRect(targetRect, Qt::IntersectClip);
                    painter.setRenderHint(QPainter::Antialiasing, false);
                    QPen pen(Qt::red, 1.0);
                    pen.setCosmetic(true);
                    painter.setPen(pen);
                    const bool horizontal = guides.orientation == Qt::Horizontal;
                    const qreal start = horizontal ? targetRect.top() : targetRect.left();
                    const qreal extent = horizontal ? targetRect.height() : targetRect.width();
                    const qreal halfPixel = 0.5 / context.devicePixelRatio;
                    const qreal lastPixelCenter = std::max(0.0, extent - halfPixel);
                    for (const auto position : guides.positions) {
                        if (!position) {
                            continue;
                        }
                        const qreal coordinate =
                            start + std::min(*position * extent + halfPixel, lastPixelCenter);
                        if (horizontal) {
                            painter.drawLine(QPointF(targetRect.left(), coordinate),
                                             QPointF(targetRect.right(), coordinate));
                        } else {
                            painter.drawLine(QPointF(coordinate, targetRect.top()),
                                             QPointF(coordinate, targetRect.bottom()));
                        }
                    }
                }
                painter.restore();
            }
        }
        return;
    }

    if (!m_imageSource.isValid()) {
        return;
    }

    const bool physicalViewport =
        m_imageViewportPhysicalSize.isValid() && !m_imageViewportPhysicalSize.isEmpty() &&
        context.devicePixelRatio > 0.0 && m_imageSource.isMaterialized();
    if (physicalViewport) {
        const QRectF targetRect(
            QPointF(context.viewportRect.topLeft()),
            QSizeF(m_imageViewportPhysicalSize.width() / context.devicePixelRatio,
                   m_imageViewportPhysicalSize.height() / context.devicePixelRatio));
        if (!context.exposedRegion.intersects(targetRect.toAlignedRect())) {
            return;
        }
        painter.save();
        const auto& image = m_imageSource.materializedImage;
        painter.setRenderHint(QPainter::SmoothPixmapTransform,
                              image.size() != m_imageViewportPhysicalSize);
        paintExposedScreenshotImage(painter, targetRect, image, QRectF(image.rect()),
                                    context.exposedRegion);
        painter.restore();
    } else if (m_imageSource.isMaterialized()) {
        const QRectF targetRect =
            context.canvasToViewTransform.mapRect(m_imageSource.materializedCanvasRect);
        if (context.exposedRegion.intersects(targetRect.toAlignedRect())) {
            painter.save();
            const auto& image = m_imageSource.materializedImage;
            paintExposedScreenshotImage(painter, targetRect, image, QRectF(image.rect()),
                                        context.exposedRegion);
            painter.restore();
        }
    } else {
        for (const ScreenshotImageLayer& layer : m_imageSource.layers) {
            const QRectF targetRect =
                context.canvasToViewTransform.mapRect(layer.destinationCanvasRect);
            if (context.exposedRegion.intersects(targetRect.toAlignedRect())) {
                paintImageLayer(painter, layer, context.canvasToViewTransform,
                                &context.exposedRegion);
            }
        }
    }
}

ScreenshotCanvasRenderer::SelectionViewGeometry&
ScreenshotCanvasRenderer::selectionViewGeometry(const SnowCanvasRenderContext& context) {
    const auto& state = m_selectionState;
    const auto& transform = context.canvasToViewTransform;
    const int borderCornerRadius = state.cornerRadius;
    auto& geometry = m_selectionViewGeometry;
    if (geometry.valid && geometry.canvasToViewTransform == transform &&
        geometry.viewportRect == context.viewportRect &&
        geometry.borderCornerRadius == borderCornerRadius) {
        return geometry;
    }

    geometry = {};
#if defined(SNOW_SHOT_BENCH_INTERNALS)
    ++g_selectionGeometryBuilds;
#endif
    geometry.canvasToViewTransform = transform;
    geometry.viewportRect = context.viewportRect;
    geometry.borderCornerRadius = borderCornerRadius;
    geometry.rectangular = !state.region && state.draftPath.isEmpty() && state.cornerRadius == 0;
    geometry.effectiveRect = transform.mapRect(state.bounds);
    geometry.valid = true;
    if (geometry.rectangular)
        return geometry;

    geometry.draftPath = transform.map(state.draftPath);
    geometry.effectivePath =
        transform.map(state.region ? screenshotRegionPath(*state.region, state.cornerRadius)
                                   : screenshotSelectionPath(state.bounds, {}, state.cornerRadius));

    // The stroke follows the mask opening except for pending region edits and square OCR outlines.
    const bool matchesConfirmed = state.region && *state.region == state.confirmedRegion;
    const bool pendingEdit = state.region && !matchesConfirmed && !state.confirmedRegion.isEmpty();
    if (!pendingEdit && borderCornerRadius == state.cornerRadius) {
        geometry.outlinePath = geometry.effectivePath;
    } else if (state.region) {
        const auto& outline = pendingEdit ? state.confirmedRegion : *state.region;
        geometry.outlinePath = transform.map(screenshotRegionPath(outline, borderCornerRadius));
    } else {
        geometry.outlinePath.addRect(geometry.effectiveRect);
    }

    if (geometry.effectivePath.fillRule() == Qt::OddEvenFill) {
        geometry.maskPath.setFillRule(Qt::OddEvenFill);
        geometry.maskPath.addRect(
            QRectF(context.viewportRect).united(geometry.effectivePath.boundingRect()));
        if (state.present)
            geometry.maskPath.addPath(geometry.effectivePath);
    }
    geometry.maskCacheEligible = matchesConfirmed && state.present && !state.stationaryRegions &&
                                 state.draftPath.isEmpty() &&
                                 geometry.effectivePath.elementCount() > 32;
    geometry.sharedDraftOutline = !state.subtracting && !geometry.draftPath.isEmpty() &&
                                  geometry.draftPath == geometry.outlinePath;
    return geometry;
}

void ScreenshotCanvasRenderer::paintSelectionPreview(QPainter& painter,
                                                     const SnowCanvasRenderContext& context) {
    const QRectF previewBounds =
        selectionPreviewBounds(m_selectionState, context.canvasToViewTransform);
    painter.save();
    painter.setClipRect(previewBounds, Qt::IntersectClip);
    maskSelectionPreview(painter, context, previewBounds);
    painter.setCompositionMode(QPainter::CompositionMode_DestinationOver);
    if (m_selectionState.borderType == ScreenshotSelectionBorderType::Border) {
        const auto path =
            screenshotSelectionPath(m_selectionState.region ? QRectF() : m_selectionState.bounds,
                                    m_selectionState.region, m_selectionState.cornerRadius);
        painter.save();
        painter.setWorldTransform(context.canvasToViewTransform, true);
        ScreenshotSelectionShadowRenderer::renderBorder(
            painter, path, m_selectionState.effectWidth, m_selectionState.effectColor,
            m_selectionState.effectOffset, m_selectionState.region ? &m_borderCache : nullptr);
        painter.restore();
    } else if (m_selectionState.region) {
        m_regionShadowRenderer.render(painter, *m_selectionState.region,
                                      m_selectionState.cornerRadius, m_selectionState.effectWidth,
                                      m_selectionState.effectColor, context.canvasToViewTransform,
                                      context.exposedRegion, m_selectionState.effectOffset);
    } else {
        const qreal scale = viewScale(context.canvasToViewTransform);
        ScreenshotSelectionShadowRenderer::renderResultShadow(
            painter, m_selectionViewGeometry.effectiveRect, m_selectionState.cornerRadius * scale,
            m_selectionState.effectWidth * scale, m_selectionState.effectColor,
            context.devicePixelRatio, QPointF(m_selectionState.effectOffset) * scale);
    }
    if (m_selectionState.backgroundOpacityPercent > 0) {
        painter.setOpacity(m_selectionState.backgroundOpacityPercent / 100.0);
        paintSelectionBackground(painter, context, previewBounds);
        painter.setOpacity(1.0);
    }
    painter.restore();
}

void ScreenshotCanvasRenderer::renderAfterCanvas(QPainter& painter,
                                                 const SnowCanvasRenderContext& context) {
    if (context.purpose == SnowCanvasRenderContext::Purpose::ContentSnapshot)
        return;
    if (m_renderMode == RenderMode::ScrollingCapture) {
        paintCaptureViewport(painter, context);
        return;
    }
    if (!m_maskVisible && !m_selectionState.present && !guideLinesVisible()) {
        return;
    }

    if (m_selectionState.isCaptureViewport()) {
        paintCaptureViewport(painter, context);
        paintSelectionGridGuide(painter, context);
    } else {
        paintEditableSelection(painter, context);
    }
}

void ScreenshotCanvasRenderer::paintCaptureViewport(QPainter& painter,
                                                    const SnowCanvasRenderContext& context) const {
    const bool scrolling = m_renderMode == RenderMode::ScrollingCapture;
    const bool showBorder =
        selectionBorderVisible() && (scrolling || !m_selectionState.toolbarHovered);
    const QPainterStateGuard guard(&painter);
    const auto world = painter.worldTransform();
    const auto device = painter.deviceTransform();
    const QRectF capture = hasSelection() ? screenshotPixelRectForSelection(selection()) : QRect{};
    QRectF viewport(context.viewportRect);
    QRectF opening;
    qreal dx = ScreenshotSelectionVisualState::captureBorderWidth;
    qreal dy = dx;
    if (device.type() <= QTransform::TxScale && device.isInvertible()) {
        // Resolve a single opening for both layers. Camera zoom can cancel the device
        // scale, leaving only floating-point noise at an otherwise integral edge.
        const auto pixels = (context.canvasToViewTransform * device).mapRect(capture);
        opening = pixelAligned(pixels) ? pixels.toRect() : screenshotPixelRectForSelection(pixels);
        viewport = device.mapRect(viewport);
        dx *= std::abs(device.m11());
        dy *= std::abs(device.m22());
        painter.setWorldTransform(device.inverted(), true);
    } else {
        opening = context.canvasToViewTransform.mapRect(capture);
    }
    if (m_maskVisible)
        fillRectangularFrame(painter, viewport, opening.intersected(viewport), m_maskColor);
    if (!scrolling && m_guideLinesVisible) {
        const QPainterStateGuard guideGuard(&painter);
        painter.setWorldTransform(world);
        paintGuideLines(painter, context);
    }
    // Clip only the mask opening. Outlining the intersection would draw a display seam.
    if (showBorder && !opening.isEmpty())
        fillRectangularFrame(painter, opening.adjusted(-dx, -dy, dx, dy), opening,
                             m_selectionBorderColor);
}

void ScreenshotCanvasRenderer::paintGuideLines(QPainter& painter,
                                               const SnowCanvasRenderContext& context) const {
    const QRectF viewport(context.viewportRect);
    paintScreenshotGuideLines(painter, viewport, QPointF(m_guideLineCursorPosition),
                              m_cursorGuideLineColor, m_monitorCenterGuideLineColor,
                              &context.exposedRegion);
    if (const auto center = selectionGuideCenter()) {
        paintScreenshotGuideLineCrosshair(
            painter, viewport, context.canvasToViewTransform.map(*center),
            m_selectionCenterGuideLineColor, false, &context.exposedRegion);
    }
}

void ScreenshotCanvasRenderer::paintSelectionGridGuide(
    QPainter& painter, const SnowCanvasRenderContext& context) const {
    if (m_selectionGridGuideBounds.isEmpty())
        return;
    // The canvas widget already clips its viewport to the paint event's region.
    const bool viewportAlreadyClipped =
        painter.device() == &m_canvas && context.viewportRect == m_canvas.rect();
    paintScreenshotSelectionGridGuide(
        painter, QRectF(context.viewportRect),
        context.canvasToViewTransform.mapRect(m_selectionGridGuideBounds),
        m_selectionGridGuideColor, &context.exposedRegion, viewportAlreadyClipped);
}

void ScreenshotCanvasRenderer::paintEditableSelection(QPainter& painter,
                                                      const SnowCanvasRenderContext& context) {
    const QPainterStateGuard guard(&painter);
    const int visibleCornerRadius = m_selectionState.cornerRadius;
    const bool shaped = m_selectionState.region.has_value();
    auto& geometry = selectionViewGeometry(context);
    const auto& selectionView = geometry.effectiveRect;
    const auto& effectivePath = geometry.effectivePath;
    const auto& outlinePath = geometry.outlinePath;
    if (!geometry.rectangular) {
        painter.setRenderHint(QPainter::Antialiasing, true);
    }

    const bool effectsPreview = m_selectionState.showsEffectsPreview();
    const QRectF previewBounds =
        selectionPreviewBounds(m_selectionState, context.canvasToViewTransform);
    painter.save();
    if (effectsPreview) {
        // Preserve the source at curve edges: the preview supplies its own matte.
        QPainterPath outside;
        outside.addRect(context.viewportRect);
        outside.addRect(previewBounds);
        outside.setFillRule(Qt::OddEvenFill);
        painter.setClipPath(outside, Qt::IntersectClip);
    }
    const bool cachedMask =
        m_maskVisible && geometry.maskCacheEligible &&
        // Small masks are cheaper to fill than to fetch from a selection-sized
        // texture. Cache contours whose edge processing can amortize that blit.
        m_maskCache.draw(painter, effectivePath, m_maskColor, true, context.viewportRect);
    if (m_maskVisible && !cachedMask) {
        const bool rectangularMask =
            geometry.rectangular && m_selectionState.present &&
            paintPixelAlignedRectangularMask(painter, QRectF(context.viewportRect), selectionView,
                                             m_maskColor);
        if (!rectangularMask && m_selectionState.present &&
            effectivePath.fillRule() == Qt::WindingFill) {
            ScreenshotResultCompositor::fillOutsideSelection(painter, context.viewportRect,
                                                             effectivePath, m_maskColor);
        } else if (!rectangularMask) {
            if (geometry.maskPath.isEmpty()) {
                geometry.maskPath.setFillRule(Qt::OddEvenFill);
                geometry.maskPath.addRect(QRectF(context.viewportRect));
                if (m_selectionState.present)
                    geometry.maskPath.addRect(selectionView);
            }
            painter.fillPath(
                m_selectionState.stationaryRegions
                    ? exposedSelectionContours(geometry.maskPath, context.exposedRegion)
                    : geometry.maskPath,
                m_maskColor);
        }
    }
    painter.restore();
    if (m_guideLinesVisible)
        paintGuideLines(painter, context);
    const auto& draftViewPath = geometry.draftPath;
    const bool sharedDraftOutline = geometry.sharedDraftOutline;
    if (!m_selectionState.draftPath.isEmpty()) {
        const auto color =
            m_selectionState.subtracting ? m_selectionState.dangerColor : m_selectionBorderColor;
        QPen pen(color, kSelectionBorderWidth);
        if (m_selectionState.subtracting)
            pen.setStyle(Qt::DashLine);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        // Replacement drafts and their selection outline can be the same curve.
        // Preserve both paint layers, but rasterize that curve only once.
        if (!sharedDraftOutline ||
            !m_outlineCache.draw(painter, draftViewPath, color, false, context.viewportRect))
            painter.drawPath(draftViewPath);
    }
    const bool drawSelection = m_selectionState.present;
    const QColor selectionAccent = m_selectionBorderColor;
    if (drawSelection) {
        if (effectsPreview) {
            if (!shaped) {
                paintSelectionPreview(painter, context);
            } else if (m_selectionState.effectWidth > 0 &&
                       exposesEffectMargin(context.exposedRegion, previewBounds, selectionView)) {
                // Annotations belong to the overall content bounds, not the
                // added shadow margin. Restore only that margin after drawing.
                painter.save();
                QPainterPath margin;
                margin.addRect(previewBounds);
                margin.addRect(selectionView);
                margin.setFillRule(Qt::OddEvenFill);
                painter.setClipPath(margin, Qt::IntersectClip);
                painter.setCompositionMode(QPainter::CompositionMode_Source);
                painter.fillRect(previewBounds, Qt::transparent);
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                paintBackground(painter, context, false);
                paintSelectionPreview(painter, context);
                painter.restore();
            }
            // Checkerboard is a display aid, never a filter's sampling backdrop.
            painter.save();
            painter.setClipRect(previewBounds, Qt::IntersectClip);
            painter.setCompositionMode(QPainter::CompositionMode_DestinationOver);
            painter.fillRect(previewBounds, adqt::widgets::themedCheckerboardBrush(&m_canvas));
            painter.restore();
        }
        if (!m_selectionState.toolbarHovered && m_selectionState.borderVisible) {
            painter.setPen(QPen(selectionAccent, kSelectionBorderWidth));
            painter.setBrush(Qt::NoBrush);
            // Cache in local physical-pixel coordinates. Integer-pixel moves
            // reuse the raster; fractional moves retain their exact sample phase.
            if (geometry.rectangular) {
                if (!selectionView.isEmpty())
                    painter.drawRect(selectionView);
            } else if (!shaped || m_selectionState.stationaryRegions ||
                       (m_selectionState.confirmedRegion.isEmpty() && !sharedDraftOutline) ||
                       !m_outlineCache.draw(painter, outlinePath, selectionAccent, false,
                                            context.viewportRect)) {
                painter.drawPath(m_selectionState.stationaryRegions
                                     ? exposedSelectionContours(outlinePath, context.exposedRegion)
                                     : outlinePath);
            }
            if (m_selectionState.highlightedRegion) {
                QPen pen(selectionAccent, kSelectionBorderWidth);
                pen.setStyle(Qt::DashLine);
                painter.setPen(pen);
                painter.drawPath(
                    context.canvasToViewTransform.map(m_selectionState.highlightedRegion->path()));
            }
            if (!m_selectionState.marquee.isEmpty()) {
                QPen pen(m_selectionState.subtracting ? m_selectionState.dangerColor
                                                      : selectionAccent,
                         kSelectionBorderWidth);
                if (m_selectionState.subtracting)
                    pen.setStyle(Qt::DashLine);
                painter.setPen(pen);
                painter.drawRect(context.canvasToViewTransform.mapRect(m_selectionState.marquee));
            }
        }
    }
    paintSelectionGridGuide(painter, context);
    if (drawSelection) {
        const double minSide = std::min(selectionView.width(), selectionView.height());
        std::array<QPointF, 8> handles{};
        std::size_t handleCount = 0;
        if (!m_selectionState.toolbarHovered && m_selectionState.handlesVisible &&
            visibleCornerRadius <= 0 && minSide > kShowEndHandlesMinSize) {
            handles[handleCount++] = selectionView.topLeft();
            handles[handleCount++] = selectionView.topRight();
            handles[handleCount++] = selectionView.bottomRight();
            handles[handleCount++] = selectionView.bottomLeft();
        }
        if (!m_selectionState.toolbarHovered && m_selectionState.handlesVisible &&
            minSide > kShowMidHandlesMinSize) {
            handles[handleCount++] = QPointF(selectionView.center().x(), selectionView.top());
            handles[handleCount++] = QPointF(selectionView.right(), selectionView.center().y());
            handles[handleCount++] = QPointF(selectionView.center().x(), selectionView.bottom());
            handles[handleCount++] = QPointF(selectionView.left(), selectionView.center().y());
        }
        if (handleCount != 0) {
            painter.setBrush(selectionAccent);
            painter.setPen(QPen(Qt::white, kSelectionHandleStrokeWidth));
            for (std::size_t index = 0; index < handleCount; ++index) {
                painter.drawEllipse(handles[index], kSelectionHandleRadius, kSelectionHandleRadius);
            }
        }
        if (m_selectionState.effectEditorsVisible && !m_selectionState.toolbarHovered) {
            const auto layout = screenshotSelectionEffectLayout(
                m_selectionState.bounds, visibleCornerRadius, context.canvasToViewTransform,
                context.viewportRect);
            if (layout.available) {
                painter.setRenderHint(QPainter::Antialiasing);
                painter.save();
                if (m_selectionState.hoveredEffectHandle !=
                        ScreenshotSelectionEffectHandle::Width &&
                    m_selectionState.activeEffectHandle != ScreenshotSelectionEffectHandle::Width)
                    painter.setOpacity(painter.opacity() * 0.5);
                painter.setPen(QPen(selectionAccent, 1.5 * kScreenshotSelectionShadowControlScale));
                painter.drawLine(layout.shadowAnchor, layout.shadow);
                painter.translate(layout.shadow);
                painter.scale(kScreenshotSelectionShadowControlScale,
                              kScreenshotSelectionShadowControlScale);
                painter.setPen(QPen(Qt::white, 1.5));
                painter.setBrush(selectionAccent);
                painter.drawRoundedRect(QRectF(-6, -6, 12, 12), 3, 3);
                painter.setPen(QPen(Qt::white, 1));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(QRectF(-2, -1, 5, 4), 1, 1);
                painter.drawRoundedRect(QRectF(-3, -3, 5, 4), 1, 1);
                painter.restore();
                const auto handle =
                    screenshotSelectionRadiusHandle(m_selectionState.activeEffectHandle)
                        ? m_selectionState.activeEffectHandle
                        : m_selectionState.hoveredEffectHandle;
                if (screenshotSelectionRadiusHandle(handle)) {
                    painter.setBrush(selectionAccent);
                    painter.setPen(QPen(Qt::white, 1.5));
                    painter.drawEllipse(layout.position(handle), 4, 4);
                }
            }
        }
    }
    snowCanvasPaintSnapGuides(painter, m_selectionState.snapGuides, context.canvasToViewTransform,
                              context.exposedRegion);
}

void ScreenshotCanvasRenderer::setSelectionDraft(const QPainterPath& path,
                                                 const QVector<QPointF>& vertices) {
    auto next = m_selectionState;
    next.draftPath = path;
    next.draftVertices = vertices;
    if (next == m_selectionState)
        return;
    const QRectF before = m_selectionState.draftPath.boundingRect();
    applySelectionState(next);
    QRegion damage(m_canvas.canvasToViewTransform()
                       .mapRect(before.united(path.boundingRect()))
                       .adjusted(-5, -5, 5, 5)
                       .toAlignedRect());
    m_canvas.update(damage);
}
