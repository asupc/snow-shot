#include "previewrenderer.h"
#include "snow_shot/presentation/screenshotimagerendering.h"

#include <QPainter>
#include <algorithm>

namespace snow_shot::presentation {
namespace {
bool paintImage(QPainter& painter, const PreviewRenderPlan& plan, const QImage& image,
                const PreviewRenderPlan::Image& layer) {
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, layer.linear);
    return paintExposedScreenshotImage(painter, plan.destinationPixels, image, layer.sourcePixels,
                                       QRegion(QRect(QPoint(), plan.pixelSize)));
}
} // namespace

bool PreviewFrame::prepare(const PreviewRenderPlan& plan, const QImage& source, qreal dpr) {
    if (!m_image.isNull() && m_plan == plan) {
        if (!qFuzzyCompare(m_image.devicePixelRatio(), dpr))
            setOutputScale(dpr);
        return true;
    }
    if (!allocate(plan.pixelSize))
        return false;

    // Source replaces even translucent pixels. Only padding and letterboxing
    // need a clear, so the common 1:1 path writes each pixel once.
    if (!plan.destinationPixels.contains(QRectF(m_image.rect())))
        m_image.fill(Qt::transparent);
    QPainter painter(&m_image);
    if (!paintImage(painter, plan, source, plan.layer))
        return false;
    m_image.setDevicePixelRatio(dpr);
    m_plan = plan;
    return true;
}
} // namespace snow_shot::presentation
