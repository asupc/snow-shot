#include "snow_shot/presentation/screenshotcursorimagesource.h"
#include "snow_shot/presentation/screenshotexportservice.h"
#include "snow_shot/presentation/screenshotencodingsettings.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"

#include "snow_shot/presentation/screenshotdisplaysession.h"
#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotdefaultstyles.h"
#include "snow_shot/presentation/screenshotresultcompositor.h"
#include "snow_shot/presentation/screenshotselectioncomposition.h"
#include "snow_shot/presentation/screenshotselectionshadowrenderer.h"

#include "screenshotclipboardperfinstrumentation.h"

#include "snow_draw_qt/snow_canvas_runtime.h"

#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QScopeGuard>
#include <QThread>

#include <optional>
#include <utility>

namespace {
using LayoutPlan = std::shared_ptr<const ScreenshotLayoutCompactionPlan>;

LayoutPlan exportLayoutPlan(const ScreenshotResultStyle& style,
                            const ScreenshotSelectionRenderSpec& spec,
                            ScreenshotLayoutCompaction compaction) {
    return ScreenshotResultCompositor::layoutCompactionForContent(spec.pixelSize, style, compaction,
                                                                  spec.scale);
}

bool validExportSize(const ScreenshotResultStyle& style, const ScreenshotSelectionRenderSpec& spec,
                     const LayoutPlan& plan) {
    if (!spec.isValid() || (plan && !plan->isValid()))
        return false;
    const auto size = plan ? plan->outputSize : spec.pixelSize;
    const auto layout = ScreenshotResultCompositor::layoutForContent(
        size, ScreenshotResultCompositor::scaledStyle(style, spec.scale));
    return layout.isValid() &&
           qint64(layout.outputRect.width()) * layout.outputRect.height() <= 100000000;
}

class ScreenshotExportWorker final : public QObject {
  public:
    QImage renderSelection(const QByteArray& documentSession,
                           const SnowCanvasSmartEraseSnapshot& smartErase, const QRect& selection,
                           const ScreenshotResultStyle& style,
                           const QList<CanvasExportSource>& sources,
                           const ScreenshotSelectionRenderSpec& spec = {}, LayoutPlan plan = {},
                           bool renderAnnotations = true) {
        const auto releaseCaches = qScopeGuard([this, &style] {
            if (m_runtime != nullptr && !m_runtime->clearDocumentPreservingViewports()) {
                m_runtime.reset();
            }
            ScreenshotSelectionShadowRenderer::resetCacheForCurrentThread();
            resetScreenshotLayoutCompactionCache();
            if (style.region)
                style.region->clearDerivedCache();
        });
        if (renderAnnotations) {
            {
                SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.ensure_worker_runtime");
                if (!ensureRuntime()) {
                    qWarning("Screenshot selection export failed: stage=worker_runtime");
                    SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.worker_runtime", 1);
                    return {};
                }
            }
            {
                SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.restore_document");
                if (!m_runtime->restoreDocumentSession(documentSession)) {
                    qWarning(
                        "Screenshot selection export failed: stage=restore_document bytes=%lld",
                        static_cast<long long>(documentSession.size()));
                    SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.restore_document", 1);
                    return {};
                }
            }
            m_runtime->restoreSmartEraseSnapshot(smartErase);
        }
        const auto pixelSize = spec.isValid() ? spec.pixelSize : selection.size();
        QImage image =
            renderScreenshotSelection(renderAnnotations ? m_runtime.get() : nullptr, selection,
                                      pixelSize, spec.scale, style, sources, plan.get());
        if (image.isNull()) {
            return {};
        }
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.output_width", image.width());
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.output_height", image.height());
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.output_bytes", image.sizeInBytes());
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.success", 1);
        return image;
    }

    ScreenshotSelectionClipboardResult prepareSelectionClipboard(
        const QByteArray& documentSession, const SnowCanvasSmartEraseSnapshot& smartErase,
        const QRect& selection, const ScreenshotResultStyle& style,
        const QList<CanvasExportSource>& sources, const ScreenshotSelectionRenderSpec& spec,
        ScreenshotImageEncodingOptions encoding, LayoutPlan plan) {
        const auto releasePlan = qScopeGuard([] { resetScreenshotLayoutCompactionCache(); });
        ScreenshotSelectionClipboardResult result;
        result.image =
            renderSelection(documentSession, smartErase, selection, style, sources, spec, plan);
        result.payload = ScreenshotClipboardService::prepareImage(result.image, encoding);
        return result;
    }

  private:
    bool ensureRuntime() {
        if (m_runtime == nullptr) {
            m_runtime = std::make_unique<SnowCanvasRuntime>(
                SnowCanvasRuntimeConfig{snow_shot::presentation::screenshotCanvasStyleDefaults()});
        }
        return m_runtime->isValid();
    }

    std::unique_ptr<SnowCanvasRuntime> m_runtime;
};
} // namespace

ScreenshotExportService::ScreenshotExportService(ScreenshotExportServiceContext context)
    : m_context(context), m_thread(std::make_unique<QThread>()),
      m_worker(new ScreenshotExportWorker), m_completionContext(new QObject) {
    m_thread->setObjectName(QStringLiteral("ScreenshotExportWorker"));
    m_worker->moveToThread(m_thread.get());
    QObject::connect(m_thread.get(), &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread->start();
}

ScreenshotExportService::~ScreenshotExportService() {
    delete m_completionContext;
    m_completionContext = nullptr;
    if (m_thread != nullptr) {
        m_thread->quit();
        m_thread->wait();
    }
    m_worker = nullptr;
}

bool ScreenshotExportService::requestSelectionResult(const QRect& selection,
                                                     const ScreenshotResultStyle& style,
                                                     QObject* receiver, ImageCallback callback,
                                                     ScreenshotLayoutCompaction compaction) {
    return requestSelectionResultAtScale(selection, style, 1.0, receiver, std::move(callback),
                                         compaction);
}

bool ScreenshotExportService::requestSelectionResultAtScale(const QRect& selection,
                                                            const ScreenshotResultStyle& style,
                                                            qreal scale, QObject* receiver,
                                                            ImageCallback callback,
                                                            ScreenshotLayoutCompaction compaction) {
    if (!receiver || !callback)
        return false;
    auto load = freezeSelectionResult(selection, style, compaction, scale);
    return load && load(receiver, std::move(callback));
}

ScreenshotExportService::SelectionImageLoader
ScreenshotExportService::freezeSelectionResult(const QRect& selection,
                                               const ScreenshotResultStyle& style,
                                               ScreenshotLayoutCompaction compaction, qreal scale) {
    if (!qIsFinite(scale) || scale < 0.1 || scale > 4.0)
        return {};
    if (selection.isEmpty() || m_worker == nullptr || m_thread == nullptr ||
        !m_thread->isRunning()) {
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.invalid_request", 1);
        return {};
    }
    const snow_shot::presentation::clipboard_perf::Stopwatch requestTimer;
    auto smartErase = m_context.runtime.smartEraseSnapshot();
    QByteArray documentSession;
    {
        SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.serialize_document");
        documentSession = m_context.runtime.serializeDocumentSnapshot();
    }
    auto spec = screenshotSelectionRenderSpec(m_context.displaySession, selection);
    spec.scale *= scale;
    spec.pixelSize = screenshotSelectionRenderedPixelSize(selection.size(), spec.scale);
    const auto plan = exportLayoutPlan(style, spec, compaction);
    if (!validExportSize(style, spec, plan))
        return {};
    QList<CanvasExportSource> sources;
    {
        SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.collect_sources");
        sources =
            screenshotDisplayExportSources(m_context.displaySession, selection, spec.pixelSize);
    }
    SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.document_bytes", documentSession.size());
    SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.source_count", sources.size());
    if (documentSession.isEmpty() || sources.isEmpty()) {
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.empty_input", 1);
        return {};
    }
    const QPointer<ScreenshotExportWorker> worker(static_cast<ScreenshotExportWorker*>(m_worker));
    const QPointer<QObject> guardedCompletionContext(m_completionContext);
    return [worker, guardedCompletionContext, documentSession = std::move(documentSession),
            smartErase = std::move(smartErase), selection, style, sources = std::move(sources),
            spec, plan, requestTimer](QObject* receiver, ImageCallback callback) mutable {
        if (!guardedCompletionContext || !worker || !receiver || !callback ||
            documentSession.isEmpty())
            return false;
        const QPointer<QObject> guardedReceiver(receiver);
        const snow_shot::presentation::clipboard_perf::Stopwatch workerQueueTimer;
        SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.schedule_worker");
        const bool scheduled = QMetaObject::invokeMethod(
            worker.data(),
            snow_shot::runtime::trackRuntimeWork(
                [worker, guardedReceiver, guardedCompletionContext,
                 documentSession = std::exchange(documentSession, {}),
                 smartErase = std::move(smartErase), selection, style, sources = std::move(sources),
                 spec, plan, requestTimer, workerQueueTimer,
                 callback = std::move(callback)]() mutable {
                    if (guardedReceiver.isNull() || guardedCompletionContext.isNull())
                        return;
                    snow_shot::presentation::clipboard_perf::duration(
                        "export.worker_queue_delay", workerQueueTimer.elapsedNanoseconds());
                    QImage image = worker->renderSelection(documentSession, smartErase, selection,
                                                           style, sources, spec, plan);
                    smartErase = {};
                    documentSession.clear();
                    sources.clear();
                    if (guardedReceiver.isNull() || guardedCompletionContext.isNull()) {
                        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.receiver_destroyed", 1);
                        return;
                    }
                    const snow_shot::presentation::clipboard_perf::Stopwatch callbackQueueTimer;
                    const bool callbackScheduled = QMetaObject::invokeMethod(
                        guardedCompletionContext,
                        snow_shot::runtime::trackRuntimeWork(
                            [guardedReceiver, guardedCompletionContext, image = std::move(image),
                             callback = std::move(callback), requestTimer,
                             callbackQueueTimer]() mutable {
                                snow_shot::presentation::clipboard_perf::duration(
                                    "export.callback_queue_delay",
                                    callbackQueueTimer.elapsedNanoseconds());
                                snow_shot::presentation::clipboard_perf::duration(
                                    "export.request_to_result", requestTimer.elapsedNanoseconds());
                                if (!guardedReceiver.isNull() &&
                                    !guardedCompletionContext.isNull()) {
                                    callback(std::move(image));
                                }
                            }),
                        Qt::QueuedConnection);
                    if (!callbackScheduled) {
                        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.schedule_callback", 1);
                    }
                }),
            Qt::QueuedConnection);
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER(
            scheduled ? "export.request_scheduled" : "export.failure.schedule_worker", 1);
        return scheduled;
    };
}

bool ScreenshotExportService::requestSelectionClipboard(const QRect& selection,
                                                        const ScreenshotResultStyle& style,
                                                        QObject* receiver,
                                                        ClipboardCallback callback,
                                                        ScreenshotLayoutCompaction compaction) {
    if (selection.isEmpty() || receiver == nullptr || !callback || m_worker == nullptr ||
        m_thread == nullptr || !m_thread->isRunning()) {
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.invalid_clipboard_request", 1);
        return false;
    }

    const QPointer<QObject> guardedReceiver(receiver);
    const QPointer<QObject> guardedCompletionContext(m_completionContext);
    if (!m_context.runtime.prepareForImageExport() || !guardedReceiver || !guardedCompletionContext)
        return false;
    const snow_shot::presentation::clipboard_perf::Stopwatch requestTimer;
    const auto encoding = snow_shot::presentation::screenshotEncodingOptions(
        snow_shot::storage::ScreenshotSettings{});
    auto smartErase = m_context.runtime.smartEraseSnapshot();
    QByteArray documentSession;
    {
        SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.serialize_document");
        documentSession = m_context.runtime.serializeDocumentSnapshot();
    }
    const auto spec = screenshotSelectionRenderSpec(m_context.displaySession, selection);
    const auto plan = exportLayoutPlan(style, spec, compaction);
    if (!validExportSize(style, spec, plan))
        return false;
    QList<CanvasExportSource> sources;
    {
        SNOW_SHOT_CLIPBOARD_PERF_SCOPE("export.collect_sources");
        sources =
            screenshotDisplayExportSources(m_context.displaySession, selection, spec.pixelSize);
    }
    SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.document_bytes", documentSession.size());
    SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.source_count", sources.size());
    if (documentSession.isEmpty() || sources.isEmpty()) {
        SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.empty_input", 1);
        return false;
    }

    auto* worker = static_cast<ScreenshotExportWorker*>(m_worker);

    const snow_shot::presentation::clipboard_perf::Stopwatch workerQueueTimer;
    const bool scheduled = QMetaObject::invokeMethod(
        worker,
        snow_shot::runtime::trackRuntimeWork([worker, guardedReceiver, guardedCompletionContext,
                                              documentSession, smartErase, selection, style,
                                              sources, spec, encoding, plan, requestTimer,
                                              workerQueueTimer,
                                              callback = std::move(callback)]() mutable {
            snow_shot::presentation::clipboard_perf::duration(
                "export.worker_queue_delay", workerQueueTimer.elapsedNanoseconds());
            auto result = std::make_shared<ScreenshotSelectionClipboardResult>(
                worker->prepareSelectionClipboard(documentSession, smartErase, selection, style,
                                                  sources, spec, encoding, plan));
            smartErase = {};
            documentSession.clear();
            sources.clear();
            if (guardedReceiver.isNull() || guardedCompletionContext.isNull()) {
                SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.receiver_destroyed", 1);
                return;
            }
            const snow_shot::presentation::clipboard_perf::Stopwatch callbackQueueTimer;
            const bool callbackScheduled = QMetaObject::invokeMethod(
                guardedCompletionContext,
                snow_shot::runtime::trackRuntimeWork([guardedReceiver, guardedCompletionContext,
                                                      result, callback = std::move(callback),
                                                      requestTimer, callbackQueueTimer]() mutable {
                    snow_shot::presentation::clipboard_perf::duration(
                        "export.callback_queue_delay", callbackQueueTimer.elapsedNanoseconds());
                    snow_shot::presentation::clipboard_perf::duration(
                        "export.request_to_result", requestTimer.elapsedNanoseconds());
                    if (!guardedReceiver.isNull() && !guardedCompletionContext.isNull()) {
                        callback(std::move(*result));
                    }
                }),
                Qt::QueuedConnection);
            if (!callbackScheduled) {
                SNOW_SHOT_CLIPBOARD_PERF_COUNTER("export.failure.schedule_callback", 1);
            }
        }),
        Qt::QueuedConnection);
    SNOW_SHOT_CLIPBOARD_PERF_COUNTER(
        scheduled ? "export.clipboard_request_scheduled" : "export.failure.schedule_worker", 1);
    return scheduled;
}
