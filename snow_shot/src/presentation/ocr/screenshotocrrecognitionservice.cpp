#include "snow_draw_qt/snow_canvas_image.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"
#include "snow_shot/presentation/screenshotocrrecognitionservice.h"
#include "screenshotocrlinegeometry.h"
#include "screenshotocrtransport.h"

#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotocrvisuals.h"
#include "snow_shot/diagnostics/diagnostics.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace {
using namespace snow_shot::ocr::protocol;

void renderFilteredImage(QImage source, const QRectF& canvasRect,
                         const std::shared_ptr<ScreenshotOcrPresentation>& presentation,
                         const QColor& backgroundColor, SnowCanvasRegionFilterScratch* scratch,
                         ScreenshotOcrRecognitionResult& result) {
    if (source.isNull() || presentation == nullptr || !canvasRect.isValid() || canvasRect.isEmpty())
        return;
    if (source.devicePixelRatio() != 1.0 && !snowCanvasDetachImage(source))
        return;
    source.setDevicePixelRatio(1.0);
    auto background =
        renderScreenshotOcrBackground(source, canvasRect, *presentation, backgroundColor, scratch);
    if (result.presentation && !background.applyContrast(*result.presentation))
        return;
    result.filteredImage = std::move(background.image);
    result.filteredImageCanvasRect = background.canvasRect;
}
using snow_shot::ocr::ScreenshotOcrTransport;

} // namespace

class ScreenshotOcrRecognitionService::Impl final {
    friend class ScreenshotOcrRecognitionService;

  public:
    Impl(ScreenshotOcrRecognitionService* owner, const Options& options)
        : m_owner(owner),
          m_shutdownTimeoutMilliseconds(std::max(1, options.shutdownTimeoutMilliseconds)),
          m_beforeLocalRender(options.beforeLocalRender) {
        m_queueClock.start();
        m_localPool->setMaxThreadCount(1);
        if (!options.processPath.trimmed().isEmpty() &&
            !options.detectorModelPath.trimmed().isEmpty() &&
            !options.recognizerModelPath.trimmed().isEmpty() &&
            !options.dictionaryPath.trimmed().isEmpty()) {
            m_assets.runtimeVersion = QString::fromLatin1(kRuntimeVersion);
            m_assets.modelId = QStringLiteral("ppocrv6-small-463ea9f");
            m_assets.processPath = options.processPath;
            m_assets.runtimeDirectory = QFileInfo(options.processPath).absolutePath();
            m_assets.detectorModelPath = options.detectorModelPath;
            m_assets.recognizerModelPath = options.recognizerModelPath;
            m_assets.dictionaryPath = options.dictionaryPath;
            m_assetStatus = {ScreenshotOcrAssetPhase::ReadyOffline, QStringLiteral("assets"), {}};
        } else {
            const QString offlineRoot = options.offlineRoot.trimmed().isEmpty()
                                            ? QDir(QCoreApplication::applicationDirPath())
                                                  .filePath(QStringLiteral("assets/ocr"))
                                            : options.offlineRoot;
            const ScreenshotOcrAssets::Options modelAssetOptions{
                .offlineRoot = offlineRoot,
                .bundledRuntimeRoot = options.bundledRuntimeRoot,
                .paragraphGrouping = false,
            };
            m_assetManager = std::make_unique<ScreenshotOcrAssets>(modelAssetOptions, owner);
            connect(m_assetManager.get(), &ScreenshotOcrAssets::statusChanged, owner,
                    [this](const ScreenshotOcrAssetStatus& status) { m_assetStatus = status; });
            connect(m_assetManager.get(), &ScreenshotOcrAssets::ready, owner,
                    [this](const ScreenshotOcrResolvedAssets& assets) {
                        m_assetPreparing = false;
                        m_assets = assets;
                        scheduleReconcile();
                    });
            connect(m_assetManager.get(), &ScreenshotOcrAssets::failed, owner,
                    [this](const QString& error) {
                        m_assetPreparing = false;
                        qWarning().noquote() << "OCR asset preparation failed:" << error;
                        failPendingForAssetError();
                    });
        }
        if (!options.processPath.isEmpty() && !options.paragraphModelPath.isEmpty()) {
            m_paragraphAssets.runtimeVersion = QString::fromLatin1(kRuntimeVersion);
            m_paragraphAssets.modelId = QStringLiteral("line2para-1-2-956253e");
            m_paragraphAssets.processPath = options.processPath;
            m_paragraphAssets.runtimeDirectory = QFileInfo(options.processPath).absolutePath();
            m_paragraphAssets.paragraphModelPath = options.paragraphModelPath;
        } else {
            ScreenshotOcrAssets::Options paragraphOptions;
            paragraphOptions.offlineRoot = options.offlineRoot.isEmpty()
                                               ? QDir(QCoreApplication::applicationDirPath())
                                                     .filePath(QStringLiteral("assets/ocr"))
                                               : options.offlineRoot;
            paragraphOptions.bundledRuntimeRoot = options.bundledRuntimeRoot;
            paragraphOptions.paragraphGrouping = true;
            m_paragraphAssetManager =
                std::make_unique<ScreenshotOcrAssets>(paragraphOptions, owner);
            connect(m_paragraphAssetManager.get(), &ScreenshotOcrAssets::ready, owner,
                    [this](const ScreenshotOcrResolvedAssets& assets) {
                        m_paragraphPreparing = false;
                        m_paragraphAssets = assets;
                        scheduleReconcile();
                    });
            connect(m_paragraphAssetManager.get(), &ScreenshotOcrAssets::failed, owner,
                    [this](const QString& error) {
                        m_paragraphPreparing = false;
                        const auto pending = m_pending;
                        for (const auto& job : pending)
                            if (job->paragraph)
                                failJobLocked(job, error);
                    });
        }
    }

    bool storageBusy() const {
        return !m_jobs.isEmpty() || m_assetPreparing || m_paragraphPreparing;
    }
    ~Impl() {
        shutdown();
    }

    RequestToken enqueue(RequestToken token, ScreenshotOcrRequest request, QObject* receiver,
                         Completion completion,
                         std::optional<ScreenshotOcrParagraphRequest> paragraph = {},
                         ParagraphCompletion paragraphCompletion = {}) {
        auto job = makeJob(token, std::move(request), receiver, std::move(completion));
        job->paragraph = std::move(paragraph);
        job->paragraphCompletion = std::move(paragraphCompletion);
        {
            if (m_stopping) {
                QObject::disconnect(job->receiverDestroyed);
                return 0;
            }
            if (m_jobs.size() >= kMaximumOutstandingRequests) {
                QObject::disconnect(job->receiverDestroyed);
                return 0;
            }
            qsizetype receiverRequests = 0;
            for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it) {
                if (it.value()->receiver == receiver) {
                    ++receiverRequests;
                }
            }
            if (receiverRequests >= kMaximumOutstandingRequestsPerReceiver) {
                QObject::disconnect(job->receiverDestroyed);
                return 0;
            }
            job->queuedAtMilliseconds = m_queueClock.elapsed();
            m_jobs.insert(token, job);
            m_pending.push_back(job);
        }
        m_deliveryQueue.push_back(job);
        if (job->paragraph && job->paragraph->quads.size() < 2) {
            m_pending.erase(std::remove(m_pending.begin(), m_pending.end(), job), m_pending.end());
            QTimer::singleShot(0, m_owner, [this, alive = m_alive, job] {
                if (!alive->load() || job->cancelled.load())
                    return;
                if (!job->paragraph->quads.isEmpty())
                    job->paragraphGroups = {{0}};
                deliver(job, {});
            });
            return token;
        }
        if (m_sessionState == SessionState::Failed)
            m_sessionState = SessionState::Empty;
        if (!screenshotOcrImageWithinPixelLimit(job->imageSize)) {
            failJob(job, QCoreApplication::translate("ScreenshotOcrController",
                                                     "Text recognition failed"));
        }
        scheduleReconcile();
        return token;
    }

    RequestToken render(RequestToken token, ScreenshotOcrRequest request, QObject* receiver,
                        Completion completion) {
        auto job = makeJob(token, std::move(request), receiver, std::move(completion));
        {
            if (m_stopping) {
                QObject::disconnect(job->receiverDestroyed);
                return 0;
            }
            if (m_jobs.size() >= kMaximumOutstandingRequests) {
                QObject::disconnect(job->receiverDestroyed);
                return 0;
            }
            qsizetype receiverRequests = 0;
            for (auto it = m_jobs.cbegin(); it != m_jobs.cend(); ++it) {
                if (it.value()->receiver == receiver) {
                    ++receiverRequests;
                }
            }
            if (receiverRequests >= kMaximumOutstandingRequestsPerReceiver) {
                QObject::disconnect(job->receiverDestroyed);
                return 0;
            }
            m_jobs.insert(token, job);
            job->running = true;
            job->localRendering = true;
            job->submittedAt = 0;
            job->completedAt = 0;
            ++m_localRenderingCount;
        }
        const QPointer<ScreenshotOcrRecognitionService> service(m_owner);
        const auto alive = m_alive;
        m_localPool->start(QRunnable::create([service, job, alive,
                                              beforeRender = m_beforeLocalRender]() {
            if (alive->load(std::memory_order_acquire) &&
                !job->cancelled.load(std::memory_order_acquire) && beforeRender)
                beforeRender();
            SnowCanvasRegionFilterScratch scratch;
            ScreenshotOcrRecognitionResult result;
            if (alive->load(std::memory_order_acquire) &&
                !job->cancelled.load(std::memory_order_acquire)) {
                auto& request = job->request;
                if (request.prepareVisualColors) {
                    const auto colors = request.colorSource.value_or(ScreenshotOcrColorSource{
                        request.image, request.canvasRect, request.presentation});
                    prepareScreenshotOcrTextColors(*colors.presentation, colors.image,
                                                   colors.canvasRect, &job->cancelled);
                    prepareScreenshotOcrFillColors(*colors.presentation, colors.image,
                                                   colors.canvasRect, request.backgroundFill,
                                                   &job->cancelled);
                    result.presentation = colors.presentation;
                    if (request.presentation != colors.presentation)
                        request.presentation->applyPreparedColors(*colors.presentation);
                }
                if (request.rendersBackground() && !job->cancelled.load(std::memory_order_acquire))
                    renderFilteredImage(std::move(request.image), request.canvasRect,
                                        request.presentation, request.backgroundColor, &scratch,
                                        result);
                if (request.rendersBackground() && result.filteredImage.isNull()) {
                    result.error = QCoreApplication::translate("ScreenshotOcrController",
                                                               "Text recognition failed");
                }
            }
            QMetaObject::invokeMethod(
                service,
                [service, job, alive, result = std::move(result)]() mutable {
                    if (alive->load(std::memory_order_acquire) && service != nullptr &&
                        service->m_impl != nullptr) {
                        service->m_impl->finishLocalJob(job, std::move(result));
                    }
                },
                Qt::QueuedConnection);
        }));
        return token;
    }

    void cancel(RequestToken token) {
        auto it = m_jobs.find(token);
        if (it == m_jobs.end() || it.value()->cancelled.exchange(true))
            return;
        const auto job = it.value();
        auto fields = jobFields(job);
        fields.insert(QStringLiteral("outcome"), QStringLiteral("cancelled"));
        fields.insert(QStringLiteral("stage"), job->processSubmitted ? QStringLiteral("worker")
                                               : job->localRendering ? QStringLiteral("render")
                                                                     : QStringLiteral("queue"));
        snow_shot::diagnostics::logEvent(QStringLiteral("snow_shot.ocr"),
                                         QStringLiteral("ocr.cancelled"), fields);
        m_pending.erase(std::remove(m_pending.begin(), m_pending.end(), job), m_pending.end());
        if (m_staged == job) {
            sendFrame(makeFrame(kDiscardImage, token));
            m_staged.reset();
        }
        if (job->processSubmitted) {
            sendFrame(makeFrame(kCancel, token));
            if (m_pending.empty()) {
                m_processState = ProcessState::Stopping;
                m_active.reset();
                m_runningCount = 0;
                job->running = job->processSubmitted = false;
                stopTransport(ScreenshotOcrTransport::StopReason::Cancelled);
            }
        }
        QObject::disconnect(job->receiverDestroyed);
        if (!job->request.renderOnly) {
            job->result.emplace();
            drainCompletions();
        }
        if (!job->running && !job->localRendering && m_transferring != job)
            m_jobs.remove(token);
        scheduleReconcile();
    }

    bool reprioritize(RequestToken token, ScreenshotOcrRequestPriority priority) {
        auto it = m_jobs.find(token);
        if (it == m_jobs.end() || it.value()->cancelled.load())
            return false;
        it.value()->request.priority = priority;
        scheduleReconcile();
        return true;
    }

    bool setRendering(RequestToken token, ScreenshotOcrRendering rendering,
                      const QColor& backgroundColor, bool backgroundFill) {
        auto it = m_jobs.find(token);
        if (it == m_jobs.end() || it.value()->request.renderOnly || it.value()->localRendering ||
            it.value()->cancelled.load())
            return false;
        auto& request = it.value()->request;
        request.rendering = rendering;
        request.backgroundColor = request.rendersBackground() ? backgroundColor : QColor();
        request.backgroundFill = request.rendersBackground() && backgroundFill;
        return true;
    }

    int liveWorkerCount() const {
        return m_transport != nullptr && !processStopping()
                   ? std::min(1, m_runningCount + static_cast<int>(m_pending.size()))
                   : 0;
    }

    qint64 processId() const {
        return m_transport != nullptr ? m_childPid : 0;
    }
    QString processPath() const {
        return m_transport != nullptr
                   ? (assetsReady() ? m_assets.processPath : m_paragraphAssets.processPath)
                   : QString();
    }

    bool modelFilesReady() const {
        return assetsReady();
    }
    ScreenshotOcrAssetStatus assetStatus() const {
        return m_assetStatus;
    }

  private:
    enum class ProcessState { Absent, Starting, Ready, Stopping };
    enum class SessionState { Empty, Preparing, Ready, Failed };
    enum class BufferState { Empty, Attaching, Ready, Detaching };

    struct Job {
        snow_shot::runtime::RuntimeActivityLease activity =
            snow_shot::runtime::RuntimeActivityTracker::shared().acquire();
        Job() {
            elapsed.start();
        }
        QElapsedTimer elapsed;
        RequestToken token = 0;
        ScreenshotOcrRequest request;
        QSize imageSize;
        QPointer<QObject> receiver;
        Completion completion;
        std::optional<ScreenshotOcrParagraphRequest> paragraph;
        ParagraphCompletion paragraphCompletion;
        QVector<QVector<int>> paragraphGroups;
        QMetaObject::Connection receiverDestroyed;
        std::atomic_bool cancelled{false};
        bool running = false;
        bool processSubmitted = false;
        bool localRendering = false;
        qint64 submittedAt = -1;
        qint64 completedAt = -1;
        qint64 childPid = 0;
        qint64 queuedAtMilliseconds = 0;
        std::optional<ScreenshotOcrRecognitionResult> result;
    };

    std::shared_ptr<Job> makeJob(RequestToken token, ScreenshotOcrRequest request,
                                 QObject* receiver, Completion completion) {
        auto job = std::make_shared<Job>();
        job->token = token;
        job->imageSize = request.image.size();
        job->request = std::move(request);
        job->receiver = receiver;
        job->completion = std::move(completion);
        QPointer<ScreenshotOcrRecognitionService> service(m_owner);
        job->receiverDestroyed =
            QObject::connect(receiver, &QObject::destroyed, m_owner, [service, token]() {
                if (service != nullptr)
                    service->cancel(token);
            });
        return job;
    }

    bool ensureProcess() {
        if ((!assetsReady() && !m_paragraphAssets.valid()) || m_stopping)
            return false;
        if (m_transport != nullptr)
            return !processStopping();
        if (m_pending.empty())
            return true;
        m_processState = ProcessState::Starting;
        m_slotBytes = 0;
        m_sessionState = SessionState::Empty;
        m_bufferState = BufferState::Empty;
        m_staged.reset();
        m_transferring.reset();
        m_readBuffer.clear();
        m_childPid = 0;

        const quint64 generation = ++m_processGeneration;
        const auto alive = m_alive;
        const auto valid = [this, alive, generation]() {
            return alive->load(std::memory_order_acquire) && generation == m_processGeneration;
        };
        m_transport = new ScreenshotOcrTransport(
            m_owner,
            {[this, valid](qint64 pid) {
                 if (valid())
                     m_childPid = pid;
             },
             [this, valid](QByteArray bytes) {
                 if (valid())
                     readProcessOutput(bytes);
             },
             [this, valid](int code, QProcess::ExitStatus) {
                 if (!valid())
                     return;
                 if (processStopping())
                     finishShutdown();
                 else
                     processFailed("process_exit", {}, {{QStringLiteral("exit_code"), code}});
             },
             [this, valid](const QString& stage, const QString& error, QJsonObject fields) {
                 if (valid())
                     processFailed(stage.toLatin1().constData(), error, std::move(fields));
             }});
        // Each transport owns one child-process lifetime. Retiring its thread
        // also releases the I/O stack when OCR returns to idle.
        m_transportThreads.erase(std::remove_if(m_transportThreads.begin(),
                                                m_transportThreads.end(),
                                                [](const auto& thread) { return thread.isNull(); }),
                                 m_transportThreads.end());
        m_transportThread = new QThread(m_owner);
        m_transportThread->setObjectName(QStringLiteral("snow-ocr-transport"));
        m_transportThreads.emplace_back(m_transportThread);
        m_transport->moveToThread(m_transportThread);
        QObject::connect(m_transportThread, &QThread::finished, m_transport, &QObject::deleteLater);
        QObject::connect(m_transportThread, &QThread::finished, m_transportThread,
                         &QObject::deleteLater);
        m_transportThread->start();
        const auto& diagnostics = snow_shot::diagnostics::DiagnosticsService::instance();
        const auto environment = diagnostics.childProcessEnvironment();
        const auto& assets = assetsReady() ? m_assets : m_paragraphAssets;
        m_childRuntimeVersion = assets.runtimeVersion;
        QMetaObject::invokeMethod(
            m_transport,
            snow_shot::runtime::trackRuntimeWork([transport = m_transport, assets, environment]() {
                transport->start(assets, environment);
            }),
            Qt::QueuedConnection);
        QTimer::singleShot(5000, m_owner, [this, valid]() {
            if (valid() && m_transport != nullptr && !processReady() && !processStopping())
                processFailed("ready_timeout");
        });
        return true;
    }

    void sendFrame(const QByteArray& frame) {
        if (m_transport != nullptr)
            QMetaObject::invokeMethod(
                m_transport,
                snow_shot::runtime::trackRuntimeWork(
                    [transport = m_transport, frame]() { transport->send(frame); }),
                Qt::QueuedConnection);
    }

    void stopTransport(ScreenshotOcrTransport::StopReason reason) {
        if (m_transport != nullptr) {
            m_transport->requestStop(reason);
            const bool force = reason == ScreenshotOcrTransport::StopReason::Cancelled;
            QMetaObject::invokeMethod(
                m_transport,
                snow_shot::runtime::trackRuntimeWork(
                    [transport = m_transport, force]() { transport->stop(force); }),
                Qt::QueuedConnection);
        }
    }

    void releaseTransport(
        ScreenshotOcrTransport::StopReason reason = ScreenshotOcrTransport::StopReason::None) {
        if (m_transport != nullptr) {
            m_transport->requestStop(reason);
            m_transport->deleteLater();
            m_transport = nullptr;
        }
        if (m_transportThread != nullptr) {
            m_transportThread->quit();
            m_transportThread = nullptr;
        }
        ++m_processGeneration;
    }

    QJsonObject jobFields(const std::shared_ptr<Job>& job) const {
        const qint64 now = job->elapsed.elapsed();
        return {{QStringLiteral("operation"), QString::number(job->token)},
                {QStringLiteral("child_pid"), job->childPid},
                {QStringLiteral("duration_ms"), now},
                {QStringLiteral("queue_ms"), job->submittedAt < 0 ? now : job->submittedAt},
                {QStringLiteral("worker_ms"),
                 job->submittedAt < 0
                     ? 0
                     : (job->completedAt < 0 ? now : job->completedAt) - job->submittedAt},
                {QStringLiteral("render_ms"), job->completedAt < 0 ? 0 : now - job->completedAt},
                {QStringLiteral("width"), job->imageSize.width()},
                {QStringLiteral("height"), job->imageSize.height()},
                {QStringLiteral("priority"),
                 job->request.priority == ScreenshotOcrRequestPriority::Interactive
                     ? QStringLiteral("interactive")
                     : QStringLiteral("prefetch")}};
    }

    bool processReady() const {
        return m_processState == ProcessState::Ready;
    }
    bool processStopping() const {
        return m_processState == ProcessState::Stopping;
    }
    void scheduleReconcile() {
        if (m_reconcileScheduled || m_stopping)
            return;
        m_reconcileScheduled = true;
        QTimer::singleShot(0, m_owner, [this, alive = m_alive]() {
            if (!alive->load())
                return;
            m_reconcileScheduled = false;
            reconcile();
        });
    }
    void prepareAssets() {
        if (m_assetManager == nullptr) {
            failPendingForAssetError();
            return;
        }
        if (m_assetPreparing)
            return;
        m_assetPreparing = true;
        m_assetManager->prepare();
    }
    void prepareSession() {
        m_sessionState = SessionState::Preparing;
        QByteArray payload;
        appendU8(payload, 0); // Reserved protocol 8 resize field.
        appendU8(payload, 0); // Fixed accuracy-first detector policy.
        appendU8(payload, 0); // Fixed CPU execution.
        appendString(payload, m_assets.detectorModelPath);
        appendString(payload, m_assets.recognizerModelPath);
        appendString(payload, m_assets.dictionaryPath);
        sendFrame(makeFrame(kPrepareSession, ++m_sessionOperation, payload));
    }
    void releaseBuffer() {
        if (m_bufferState != BufferState::Ready || m_transferring != nullptr)
            return;
        m_bufferState = BufferState::Detaching;
        sendFrame(makeFrame(kDetachBuffer, m_bufferGeneration));
    }
    void flushPending() {
        scheduleReconcile();
    }

    void reconcile() {
        if (m_stopping || processStopping())
            return;
        if (m_pending.empty() && m_runningCount == 0) {
            if (m_transport != nullptr) {
                m_processState = ProcessState::Stopping;
                stopTransport(ScreenshotOcrTransport::StopReason::Shutdown);
            }
            return;
        }
        const bool undelivered =
            std::any_of(m_pending.begin(), m_pending.end(), [this](const auto& job) {
                return job != m_staged && !job->cancelled.load();
            });
        if (!undelivered && m_transferring == nullptr)
            releaseBuffer();
        const bool paragraph = (m_active && m_active->paragraph.has_value()) ||
                               (!m_pending.empty() && m_pending.front()->paragraph.has_value());
        if (paragraph && !m_paragraphAssets.valid()) {
            if (!m_paragraphPreparing && m_paragraphAssetManager) {
                m_paragraphPreparing = true;
                m_paragraphAssetManager->prepare();
            } else if (!m_paragraphAssetManager) {
                failJobLocked(m_pending.front(), QStringLiteral("paragraph model is unavailable"));
            }
            return;
        }
        if (!paragraph && !assetsReady()) {
            prepareAssets();
            return;
        }
        if (!ensureProcess() || !processReady())
            return;

        // Only one transfer may own the mapping, and only one copied image waits ahead.
        std::shared_ptr<Job> nextImage;
        qsizetype largest = 0;
        for (const auto& job : m_pending) {
            if (job == m_staged || job == m_transferring || job->cancelled.load())
                continue;
            if (nextImage == nullptr)
                nextImage = job;
            largest = std::max(largest, static_cast<qsizetype>(job->imageSize.width()) *
                                            job->imageSize.height() * 4);
        }
        if (m_transferring == nullptr) {
            if (nextImage == nullptr)
                releaseBuffer();
            else if (m_staged == nullptr) {
                if (m_bufferState == BufferState::Empty) {
                    m_slotBytes = kSlotHeaderBytes + largest;
                    m_bufferState = BufferState::Attaching;
                    ++m_bufferGeneration;
                    m_transferSequence = 0;
                    QMetaObject::invokeMethod(m_transport,
                                              snow_shot::runtime::trackRuntimeWork(
                                                  [transport = m_transport, bytes = m_slotBytes,
                                                   generation = m_bufferGeneration]() {
                                                      transport->allocateBuffer(bytes, generation);
                                                  }),
                                              Qt::QueuedConnection);
                } else if (m_bufferState == BufferState::Ready) {
                    const qsizetype bytes = static_cast<qsizetype>(nextImage->imageSize.width()) *
                                            nextImage->imageSize.height() * 4;
                    if (bytes > m_slotBytes - kSlotHeaderBytes)
                        releaseBuffer();
                    else {
                        m_transferring = nextImage;
                        const auto sequence = ++m_transferSequence;
                        QMetaObject::invokeMethod(
                            m_transport,
                            snow_shot::runtime::trackRuntimeWork(
                                [transport = m_transport, image = nextImage->request.image,
                                 sequence, token = nextImage->token]() {
                                    transport->submit(image, sequence, token);
                                }),
                            Qt::QueuedConnection);
                    }
                }
            }
        }
        if (m_runningCount != 0 || m_sessionState == SessionState::Preparing)
            return;
        if (m_pending.empty())
            return;
        if (!paragraph && m_sessionState == SessionState::Empty) {
            prepareSession();
            return;
        }
        if (m_staged != nullptr && (paragraph || m_sessionState == SessionState::Ready)) {
            const auto job = m_staged;
            if (m_pending.front() != job) {
                processFailed("queue_order");
                return;
            }
            m_pending.erase(m_pending.begin());
            m_staged.reset();
            m_active = job;
            job->running = job->processSubmitted = true;
            job->submittedAt = job->elapsed.elapsed();
            job->childPid = m_childPid;
            m_runningCount = 1;
            auto fields = jobFields(job);
            fields.insert(QStringLiteral("pending_count"), static_cast<int>(m_pending.size()));
            snow_shot::diagnostics::logEvent(QStringLiteral("snow_shot.ocr"),
                                             QStringLiteral("ocr.submitted"), fields);
            if (job->paragraph) {
                QByteArray payload;
                appendString(payload, m_paragraphAssets.paragraphModelPath);
                appendU8(payload, 0); // Fixed CPU execution.
                appendU32(payload, static_cast<quint32>(job->paragraph->quads.size()));
                const auto rect = job->request.canvasRect;
                for (const auto& quad : job->paragraph->quads)
                    for (const auto& point : quad) {
                        appendF32(payload,
                                  static_cast<float>((point.x() - rect.left()) *
                                                     job->imageSize.width() / rect.width()));
                        appendF32(payload,
                                  static_cast<float>((point.y() - rect.top()) *
                                                     job->imageSize.height() / rect.height()));
                    }
                sendFrame(makeFrame(kGroupParagraphs, job->token, payload));
            } else {
                sendFrame(makeFrame(kRecognize, job->token));
            }
            scheduleReconcile();
        }
    }
    void readProcessOutput(const QByteArray& bytes) {
        const auto generation = m_processGeneration;
        m_readBuffer.append(bytes);
        while (m_readBuffer.size() >= 20) {
            const QByteArray magicBytes("SOCR", 4);
            const qsizetype magicPosition = m_readBuffer.indexOf(magicBytes);
            if (magicPosition < 0) {
                if (m_readBuffer.size() > 3)
                    m_readBuffer.remove(0, m_readBuffer.size() - 3);
                return;
            }
            if (magicPosition > 0)
                m_readBuffer.remove(0, magicPosition);
            if (m_readBuffer.size() < 20)
                return;
            const quint32 magic =
                static_cast<quint32>(static_cast<quint8>(m_readBuffer.at(0))) |
                (static_cast<quint32>(static_cast<quint8>(m_readBuffer.at(1))) << 8) |
                (static_cast<quint32>(static_cast<quint8>(m_readBuffer.at(2))) << 16) |
                (static_cast<quint32>(static_cast<quint8>(m_readBuffer.at(3))) << 24);
            const quint16 version = static_cast<quint16>(
                static_cast<quint8>(m_readBuffer.at(4)) |
                (static_cast<unsigned int>(static_cast<quint8>(m_readBuffer.at(5))) << 8));
            const quint16 kind = static_cast<quint16>(
                static_cast<quint8>(m_readBuffer.at(6)) |
                (static_cast<unsigned int>(static_cast<quint8>(m_readBuffer.at(7))) << 8));
            qsizetype offset = 8;
            quint64 id = 0;
            quint32 length = 0;
            if (!takeU64(m_readBuffer, offset, &id) || !takeU32(m_readBuffer, offset, &length) ||
                magic != kProtocolMagic || version != kProtocolVersion ||
                length > static_cast<quint32>(kMaximumFrameBytes)) {
                processFailed("protocol_frame");
                return;
            }
            if (m_readBuffer.size() < 20 + static_cast<qsizetype>(length))
                return;
            const QByteArray payload = m_readBuffer.mid(20, static_cast<qsizetype>(length));
            m_readBuffer.remove(0, 20 + static_cast<qsizetype>(length));
            if (kind == kReady)
                handleReady(payload);
            else if (kind == kComplete)
                handleComplete(id, payload);
            else if (kind == kParagraphsComplete)
                handleParagraphsComplete(id, payload);
            else
                handleControl(kind, id, payload);
            if (generation != m_processGeneration)
                return;
            // ShutdownAck precedes process exit. Keep ownership until finished().
        }
    }

    void handleControl(quint16 kind, quint64 id, const QByteArray& payload) {
        if (kind == kBufferAttached && id == m_bufferGeneration &&
            m_bufferState == BufferState::Attaching) {
            m_bufferState = BufferState::Ready;
        } else if (kind == kBufferDetached && id == m_bufferGeneration &&
                   m_bufferState == BufferState::Detaching) {
            QMetaObject::invokeMethod(
                m_transport, snow_shot::runtime::trackRuntimeWork([transport = m_transport]() {
                    transport->releaseBuffer();
                }),
                Qt::QueuedConnection);
            m_bufferState = BufferState::Empty;
            m_slotBytes = 0;
        } else if (kind == kImageConsumed && m_transferring != nullptr &&
                   id == m_transferring->token) {
            qsizetype offset = 0;
            quint64 generation = 0, sequence = 0;
            if (!takeU64(payload, offset, &generation) || !takeU64(payload, offset, &sequence) ||
                offset != payload.size() || generation != m_bufferGeneration ||
                sequence != m_transferSequence) {
                processFailed("transfer_ack");
                return;
            }
            if (m_transferring->cancelled.load() ||
                std::find(m_pending.begin(), m_pending.end(), m_transferring) == m_pending.end()) {
                sendFrame(makeFrame(kDiscardImage, id));
                m_jobs.remove(id);
            } else
                m_staged = m_transferring;
            m_transferring.reset();
        } else if (kind == kSessionReady && id == m_sessionOperation &&
                   m_sessionState == SessionState::Preparing) {
            if (payload.size() != 1) {
                processFailed("session_ack");
                return;
            }
            const bool ok = payload.at(0) == 1;
            m_sessionState = ok ? SessionState::Ready : SessionState::Failed;
            if (!ok && !m_pending.empty())
                failPendingForAssetError();
        } else if (kind != 7) {
            processFailed("control_ack");
            return;
        }
        scheduleReconcile();
    }

    void handleReady(const QByteArray& payload) {
        qsizetype offset = 0;
        quint8 ok = 0;
        QString provider, runtimeVersion;
        quint32 protocolVersion = 0;
        if (!takeU8(payload, offset, &ok) || !takeString(payload, offset, &provider) ||
            !takeString(payload, offset, &runtimeVersion) ||
            !takeU32(payload, offset, &protocolVersion) || offset != payload.size() || ok == 0 ||
            runtimeVersion != m_childRuntimeVersion || protocolVersion != kProtocolVersion) {
            processFailed("handshake");
            return;
        }
        snow_shot::diagnostics::logEvent(
            QStringLiteral("snow_shot.ocr"), QStringLiteral("ocr.process_ready"),
            {{QStringLiteral("backend"), provider},
             {QStringLiteral("version"), runtimeVersion},
             {QStringLiteral("child_pid"), m_childPid},
             {QStringLiteral("stage"), QStringLiteral("command_channel")},
             {QStringLiteral("outcome"), QStringLiteral("ready")}});

        m_processState = ProcessState::Ready;
        if (assetsReady())
            m_assetStatus = {ScreenshotOcrAssetPhase::ReadyOffline, QStringLiteral("assets"), {}};
        flushPending();
        maybeShutdownProcess();
    }

    void handleParagraphsComplete(quint64 id, const QByteArray& payload) {
        const auto job = m_jobs.value(id);
        if (processStopping())
            return;
        if (!job || !job->paragraph || !job->processSubmitted || m_active != job) {
            processFailed("paragraph_completion_ownership");
            return;
        }
        ScreenshotOcrRecognitionResult delivery;
        qsizetype offset = 0;
        quint8 status = 0;
        quint32 count = 0;
        bool valid = takeU8(payload, offset, &status);
        const auto lineCount = job->paragraph->quads.size();
        QVector<bool> seen(lineCount, false);
        if (valid && status == 1) {
            valid = takeU32(payload, offset, &count) && count <= lineCount;
            for (quint32 group = 0; valid && group < count; ++group) {
                quint32 members = 0;
                valid = takeU32(payload, offset, &members) && members > 0 && members <= lineCount;
                QVector<int> indices;
                for (quint32 member = 0; valid && member < members; ++member) {
                    quint32 index = 0;
                    valid = takeU32(payload, offset, &index) && index < lineCount && !seen[index];
                    if (valid) {
                        seen[index] = true;
                        indices.push_back(static_cast<int>(index));
                    }
                }
                job->paragraphGroups.push_back(std::move(indices));
            }
            valid = valid && std::all_of(seen.cbegin(), seen.cend(), [](bool v) { return v; });
        } else if (valid && (status == 0 || status == 2)) {
            valid = takeString(payload, offset, &delivery.error) && !delivery.error.isEmpty();
        } else {
            valid = false;
        }
        if (!valid || offset != payload.size())
            delivery.error = QStringLiteral("invalid paragraph result");
        if (!delivery.error.isEmpty())
            job->paragraphGroups.clear();
        job->running = job->processSubmitted = false;
        job->completedAt = job->elapsed.elapsed();
        m_active.reset();
        m_runningCount = 0;
        deliver(job, std::move(delivery));
        scheduleReconcile();
    }

    void handleComplete(quint64 id, const QByteArray& payload) {
        if (processStopping())
            return;
        std::shared_ptr<Job> job;
        ScreenshotOcrRecognitionResult result;
        {
            auto it = m_jobs.find(id);
            if (it == m_jobs.end() || !it.value()->processSubmitted || m_active != it.value()) {
                processFailed("completion_ownership");
                return;
            }
            job = it.value();
            job->completedAt = job->elapsed.elapsed();
            qsizetype offset = 0;
            quint8 status = 0;
            if (!takeU8(payload, offset, &status)) {
                failJobLocked(job, QCoreApplication::translate("ScreenshotOcrController",
                                                               "Text recognition failed"));
                return;
            }
            if (status == 0) {
                QString error;
                takeString(payload, offset, &error);
                result.error = error.isEmpty()
                                   ? QCoreApplication::translate("ScreenshotOcrController",
                                                                 "Text recognition failed")
                                   : error;
            } else if (status == 1) {
                QString ignored;
                quint32 lineCount = 0;
                if (!takeString(payload, offset, &ignored) ||
                    !takeU32(payload, offset, &lineCount) || lineCount > 100000) {
                    failJobLocked(job, QCoreApplication::translate("ScreenshotOcrController",
                                                                   "Text recognition failed"));
                    return;
                }
                result.presentation = std::make_shared<ScreenshotOcrPresentation>();
                result.presentation->selection = job->request.canvasRect.toAlignedRect();
                result.presentation->lines.reserve(static_cast<qsizetype>(lineCount));
                for (quint32 index = 0; index < lineCount; ++index) {
                    QString text;
                    float confidence = 0.0F;
                    if (!takeString(payload, offset, &text) ||
                        !takeF32(payload, offset, &confidence)) {
                        failJobLocked(job, QCoreApplication::translate("ScreenshotOcrController",
                                                                       "Text recognition failed"));
                        return;
                    }
                    ScreenshotOcrLine line;
                    line.quad.reserve(4);
                    for (int corner = 0; corner < 4; ++corner) {
                        float x = 0, y = 0;
                        if (!takeF32(payload, offset, &x) || !takeF32(payload, offset, &y) ||
                            !std::isfinite(x) || !std::isfinite(y)) {
                            failJobLocked(job,
                                          QCoreApplication::translate("ScreenshotOcrController",
                                                                      "Text recognition failed"));
                            return;
                        }
                        line.quad.push_back({static_cast<qreal>(x), static_cast<qreal>(y)});
                    }
                    line.text = std::move(text);
                    line.confidence = static_cast<qreal>(confidence);
                    result.presentation->lines.push_back(std::move(line));
                }
            } else {
                result.error = QCoreApplication::translate("ScreenshotOcrController",
                                                           "Text recognition failed");
            }
            if (m_active == job)
                m_active.reset();
            job->running = false;
            job->processSubmitted = false;
            --m_runningCount;
            const bool prepareLines =
                !job->cancelled.load() && result.error.isEmpty() &&
                result.presentation != nullptr &&
                (!result.presentation->lines.isEmpty() || job->request.rendersBackground());
            if (prepareLines) {
                job->localRendering = true;
                ++m_localRenderingCount;
            }
        }
        if (job->localRendering) {
            const QImage source = job->request.image;
            const QRectF canvasRect = job->request.canvasRect;
            const QColor background = job->request.backgroundColor;
            const auto rendering = job->request.rendering;
            const bool backgroundFill = job->request.backgroundFill;
            const QPointer<ScreenshotOcrRecognitionService> service(m_owner);
            const auto alive = m_alive;
            m_localPool->start(
                QRunnable::create([service, job, alive, beforeRender = m_beforeLocalRender,
                                   result = std::move(result), source, canvasRect, background,
                                   rendering, backgroundFill]() mutable {
                    if (alive->load(std::memory_order_acquire) &&
                        !job->cancelled.load(std::memory_order_acquire) && beforeRender)
                        beforeRender();
                    if (alive->load(std::memory_order_acquire) && !job->cancelled.load()) {
                        snow_shot::ocr::prepareDetectedLineGeometry(result.presentation->lines,
                                                                    source.size(), canvasRect);
                        if (rendering != ScreenshotOcrRendering::None) {
                            result.presentation->prepareForRendering();
                            prepareScreenshotOcrTextColors(*result.presentation, source, canvasRect,
                                                           &job->cancelled);
                        }
                        if (rendering == ScreenshotOcrRendering::TextAndBackground &&
                            !job->cancelled.load()) {
                            SnowCanvasRegionFilterScratch scratch;
                            prepareScreenshotOcrFillColors(*result.presentation, source, canvasRect,
                                                           backgroundFill, &job->cancelled);
                            if (!job->cancelled.load())
                                renderFilteredImage(source, canvasRect, result.presentation,
                                                    background, &scratch, result);
                        }
                    }
                    QMetaObject::invokeMethod(
                        service,
                        [service, job, alive, result = std::move(result)]() mutable {
                            if (alive->load(std::memory_order_acquire) && service != nullptr &&
                                service->m_impl != nullptr) {
                                service->m_impl->finishLocalJob(job, std::move(result));
                            }
                        },
                        Qt::QueuedConnection);
                }));
        } else {
            deliver(job, std::move(result));
        }
        flushPending();
        maybeShutdownProcess();
    }

    void deliver(const std::shared_ptr<Job>& job, ScreenshotOcrRecognitionResult result) {
        auto fields = jobFields(job);
        fields.insert(QStringLiteral("outcome"), job->cancelled.load() ? QStringLiteral("cancelled")
                                                 : result.error.isEmpty()
                                                     ? QStringLiteral("succeeded")
                                                     : QStringLiteral("failed"));
        snow_shot::diagnostics::DiagnosticsService::instance().record(
            result.error.isEmpty() || job->cancelled.load() ? QtInfoMsg : QtWarningMsg,
            QStringLiteral("snow_shot.ocr"), QStringLiteral("ocr.finished"), result.error, fields);
        if (job->request.renderOnly) {
            QObject::disconnect(job->receiverDestroyed);
            m_jobs.remove(job->token);
            if (!job->cancelled.load() && job->receiver != nullptr) {
                if (job->paragraphCompletion)
                    job->paragraphCompletion({std::move(job->paragraphGroups), result.error});
                else if (job->completion)
                    job->completion(std::move(result));
            }
            return;
        }
        job->result = std::move(result);
        drainCompletions();
        if (job->cancelled.load() && !job->running && !job->localRendering)
            m_jobs.remove(job->token);
    }

    void drainCompletions() {
        if (m_delivering)
            return;
        m_delivering = true;
        while (!m_deliveryQueue.empty() && m_deliveryQueue.front()->result.has_value()) {
            const auto job = m_deliveryQueue.front();
            m_deliveryQueue.pop_front();
            if (!job->running && !job->localRendering && m_transferring != job)
                m_jobs.remove(job->token);
            QObject::disconnect(job->receiverDestroyed);
            auto result = std::move(*job->result);
            job->result.reset();
            if (!job->cancelled.load() && job->receiver != nullptr) {
                if (job->paragraphCompletion)
                    job->paragraphCompletion({std::move(job->paragraphGroups), result.error});
                else if (job->completion)
                    job->completion(std::move(result));
            }
        }
        m_delivering = false;
    }

    void finishLocalJob(const std::shared_ptr<Job>& job, ScreenshotOcrRecognitionResult result) {
        {
            auto it = m_jobs.find(job->token);
            if (it == m_jobs.end())
                return;
            job->localRendering = false;
            if (m_localRenderingCount > 0)
                --m_localRenderingCount;
        }
        deliver(job, std::move(result));
        maybeShutdownProcess();
    }

    void failJob(const std::shared_ptr<Job>& job, const QString& error) {
        {
            failJobLocked(job, error);
        }
        maybeShutdownProcess();
    }

    void failJobLocked(const std::shared_ptr<Job>& job, const QString& error) {
        m_pending.erase(std::remove(m_pending.begin(), m_pending.end(), job), m_pending.end());
        if (m_staged == job) {
            sendFrame(makeFrame(kDiscardImage, job->token));
            m_staged.reset();
        }
        job->running = job->processSubmitted = false;
        if (m_active == job) {
            m_active.reset();
            m_runningCount = 0;
        }
        ScreenshotOcrRecognitionResult result;
        result.error = error;
        deliver(job, std::move(result));
        scheduleReconcile();
    }

    void processFailed(const char* stage, const QString& error = {}, QJsonObject fields = {}) {
        if (m_transport == nullptr || m_stopping || processStopping())
            return;
        fields.insert(QStringLiteral("stage"), QString::fromLatin1(stage));
        fields.insert(QStringLiteral("status"),
                      processReady() ? QStringLiteral("ready") : QStringLiteral("starting"));
        fields.insert(QStringLiteral("child_pid"), m_childPid);
        fields.insert(QStringLiteral("version"), m_childRuntimeVersion);
        fields.insert(QStringLiteral("outcome"), QStringLiteral("failed"));
        snow_shot::diagnostics::DiagnosticsService::instance().record(
            QtWarningMsg, QStringLiteral("snow_shot.ocr"), QStringLiteral("ocr.process_failed"),
            error, fields);
        std::vector<std::shared_ptr<Job>> failed;
        for (const auto& job : m_deliveryQueue) {
            if (!job->localRendering && !job->result.has_value())
                failed.push_back(job);
        }
        for (auto it = m_jobs.begin(); it != m_jobs.end();) {
            if (it.value()->cancelled.load() && !it.value()->localRendering)
                it = m_jobs.erase(it);
            else
                ++it;
        }
        m_pending.clear();
        m_staged.reset();
        m_transferring.reset();
        m_active.reset();
        m_runningCount = 0;

        releaseTransport(ScreenshotOcrTransport::StopReason::Failure);
        m_processState = ProcessState::Absent;
        m_sessionState = SessionState::Empty;
        m_bufferState = BufferState::Empty;
        m_slotBytes = 0;
        const QString message =
            error.isEmpty() || qstrcmp(stage, "start_failed") != 0
                ? QCoreApplication::translate("ScreenshotOcrController",
                                              "Text recognition components could not be prepared")
                : QCoreApplication::translate(
                      "ScreenshotOcrController",
                      "The text recognition component could not be started: %1")
                      .arg(error);
        for (const auto& job : failed) {
            job->childPid = m_childPid;
            failJobLocked(job, message);
        }
    }

    void failPendingForAssetError() {
        const QString message =
            m_assetStatus.error == QStringLiteral("store_runtime_invalid")
                ? QCoreApplication::translate(
                      "ScreenshotOcrController",
                      "The packaged text recognition runtime is missing or damaged. Repair or "
                      "reinstall Snow Shot from Microsoft Store")
            : m_assetStatus.error == QStringLiteral("bundled_runtime_invalid")
                ? QCoreApplication::translate(
                      "ScreenshotOcrController",
                      "The bundled text recognition runtime is damaged or incompatible. Reinstall "
                      "Snow Shot for this Mac")
                : QCoreApplication::translate("ScreenshotOcrController",
                                              "Text recognition components could not be prepared");
        const auto failed = m_pending;
        for (const auto& job : failed)
            if (!job->paragraph)
                failJobLocked(job, message);
    }

    bool assetsReady() const {
        return m_assets.valid();
    }

    void maybeShutdownProcess() {
        scheduleReconcile();
    }

    void finishShutdown() {
        releaseTransport();

        m_processState = ProcessState::Absent;
        m_sessionState = SessionState::Empty;
        m_bufferState = BufferState::Empty;
        m_staged.reset();
        m_transferring.reset();
        m_slotBytes = 0;
        scheduleReconcile();
    }

    void beginShutdown() {
        m_alive->store(false, std::memory_order_release);
        {
            m_stopping = true;
            for (const auto& job : std::as_const(m_jobs)) {
                job->cancelled.store(true, std::memory_order_release);
                QObject::disconnect(job->receiverDestroyed);
            }
            m_jobs.clear();
            m_pending.clear();
            m_localRenderingCount = 0;
            releaseTransport(ScreenshotOcrTransport::StopReason::Shutdown);
        }
    }

    void drainShutdown() {
        // Deleting the pool would wait for in-flight renders unconditionally;
        // orphan it past the deadline. Its runnables hold only shared state, a
        // QPointer to the service and the liveness flag, so completing after
        // destruction is safe.
        if (m_localPool && !m_localPool->waitForDone(m_shutdownTimeoutMilliseconds)) {
            qWarning("OCR render workers did not stop within %d milliseconds; abandoning them",
                     m_shutdownTimeoutMilliseconds);
            m_localPool.release();
        }
        for (const auto& thread : m_transportThreads) {
            if (thread.isNull())
                continue;
            thread->quit();
            if (!thread->wait(kTransportStopTimeoutMilliseconds)) {
                qWarning("OCR transport thread did not stop within %lu milliseconds; still waiting",
                         kTransportStopTimeoutMilliseconds);
                // A running QThread must never be destroyed. Retiring threads
                // are included so an earlier child cannot outlive the service.
                thread->wait();
            }
        }
    }

    void shutdown() {
        beginShutdown();
        drainShutdown();
    }

    ScreenshotOcrRecognitionService* m_owner = nullptr;
    const int m_shutdownTimeoutMilliseconds;
    const std::function<void()> m_beforeLocalRender;
    ScreenshotOcrResolvedAssets m_assets;
    ScreenshotOcrResolvedAssets m_paragraphAssets;
    std::unique_ptr<ScreenshotOcrAssets> m_paragraphAssetManager;
    bool m_paragraphPreparing = false;
    ScreenshotOcrAssetStatus m_assetStatus;
    std::unique_ptr<ScreenshotOcrAssets> m_assetManager;
    QHash<RequestToken, std::shared_ptr<Job>> m_jobs;
    std::vector<std::shared_ptr<Job>> m_pending;
    std::shared_ptr<Job> m_active;
    std::unique_ptr<QThreadPool> m_localPool = std::make_unique<QThreadPool>();
    QElapsedTimer m_queueClock;
    std::shared_ptr<std::atomic_bool> m_alive = std::make_shared<std::atomic_bool>(true);
    QThread* m_transportThread = nullptr;
    std::vector<QPointer<QThread>> m_transportThreads;
    ScreenshotOcrTransport* m_transport = nullptr;
    qsizetype m_slotBytes = 0;
    int m_runningCount = 0, m_localRenderingCount = 0;
    QByteArray m_readBuffer;
    QString m_childRuntimeVersion;
    qint64 m_childPid = 0;
    bool m_stopping = false;
    quint64 m_processGeneration = 0;
    ProcessState m_processState = ProcessState::Absent;
    SessionState m_sessionState = SessionState::Empty;
    BufferState m_bufferState = BufferState::Empty;
    quint64 m_sessionOperation = 0, m_bufferGeneration = 0, m_transferSequence = 0;
    bool m_assetPreparing = false, m_reconcileScheduled = false, m_delivering = false;
    std::shared_ptr<Job> m_transferring, m_staged;
    std::deque<std::shared_ptr<Job>> m_deliveryQueue;
};

ScreenshotOcrRecognitionService::ScreenshotOcrRecognitionService(QObject* parent)
    : ScreenshotOcrRecognitionService(Options{}, parent) {}
ScreenshotOcrRecognitionService::ScreenshotOcrRecognitionService(const Options& options,
                                                                 QObject* parent)
    : ScreenshotOcrRecognitionPort(parent), m_impl(std::make_unique<Impl>(this, options)),
      m_storageOptions(options) {}
ScreenshotOcrRecognitionService::~ScreenshotOcrRecognitionService() = default;

ScreenshotOcrRecognitionPort::RequestToken ScreenshotOcrRecognitionService::groupParagraphs(
    ScreenshotOcrParagraphRequest request, QObject* receiver, ParagraphCompletion completion) {
    if (!receiver || !completion || !m_impl || request.quads.size() > 10000)
        return 0;
    if (request.quads.size() >= 2 && (request.image.isNull() || !request.canvasRect.isValid()))
        return 0;
    for (const auto& quad : request.quads) {
        if (quad.size() != 4)
            return 0;
        for (const auto& point : quad)
            if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
                return 0;
    }
    ScreenshotOcrRequest image;
    image.image = request.image;
    image.canvasRect = request.canvasRect;
    do {
        ++m_nextToken;
    } while (m_nextToken == 0);
    return m_impl->enqueue(m_nextToken, std::move(image), receiver, {}, std::move(request),
                           std::move(completion));
}

ScreenshotOcrRecognitionPort::RequestToken
ScreenshotOcrRecognitionService::recognize(ScreenshotOcrRequest request, QObject* receiver,
                                           Completion completion) {
    if (request.image.isNull() || !request.canvasRect.isValid() || request.canvasRect.isEmpty() ||
        receiver == nullptr || !completion || m_impl == nullptr)
        return 0;
    do {
        ++m_nextToken;
    } while (m_nextToken == 0);
    return m_impl->enqueue(m_nextToken, std::move(request), receiver, std::move(completion));
}
ScreenshotOcrRecognitionPort::RequestToken
ScreenshotOcrRecognitionService::render(ScreenshotOcrRequest request, QObject* receiver,
                                        Completion completion) {
    if (request.image.isNull() || !request.canvasRect.isValid() || request.canvasRect.isEmpty() ||
        request.presentation == nullptr ||
        (request.colorSource && request.colorSource->presentation == nullptr) ||
        receiver == nullptr || !completion || m_impl == nullptr)
        return 0;
    request.renderOnly = true;
    if (!request.prepareVisualColors)
        request.rendering = ScreenshotOcrRendering::TextAndBackground;
    do {
        ++m_nextToken;
    } while (m_nextToken == 0);
    return m_impl->render(m_nextToken, std::move(request), receiver, std::move(completion));
}
bool ScreenshotOcrRecognitionService::setRendering(RequestToken token,
                                                   ScreenshotOcrRendering rendering,
                                                   const QColor& backgroundColor,
                                                   bool backgroundFill) {
    return m_impl != nullptr && token != 0 &&
           m_impl->setRendering(token, rendering, backgroundColor, backgroundFill);
}
void ScreenshotOcrRecognitionService::cancel(RequestToken token) {
    if (m_impl != nullptr && token != 0)
        m_impl->cancel(token);
}
bool ScreenshotOcrRecognitionService::reprioritize(RequestToken token,
                                                   ScreenshotOcrRequestPriority priority) {
    return m_impl != nullptr && token != 0 && m_impl->reprioritize(token, priority);
}
bool ScreenshotOcrRecognitionService::modelFilesReady() const {
    return m_impl != nullptr && m_impl->modelFilesReady();
}
ScreenshotOcrAssetStatus ScreenshotOcrRecognitionService::assetStatus() const {
    return m_impl != nullptr ? m_impl->assetStatus() : ScreenshotOcrAssetStatus{};
}

int ScreenshotOcrRecognitionService::liveWorkerCount() const {
    return m_impl != nullptr ? m_impl->liveWorkerCount() : 0;
}

bool ScreenshotOcrRecognitionService::storageBusy() const {
    return m_impl && m_impl->storageBusy();
}
void ScreenshotOcrRecognitionService::suspendStorage() {
    if (!m_impl)
        return;
    m_impl->beginShutdown();
    m_suspendedImpl = std::move(m_impl);
}
void ScreenshotOcrRecognitionService::drainStorage() {
    if (m_suspendedImpl)
        m_suspendedImpl->drainShutdown();
}
void ScreenshotOcrRecognitionService::resumeStorage() {
    m_suspendedImpl.reset();
    m_impl = std::make_unique<Impl>(this, m_storageOptions);
}

qint64 ScreenshotOcrRecognitionService::processId() const {
    return m_impl != nullptr ? m_impl->processId() : 0;
}
QString ScreenshotOcrRecognitionService::processPath() const {
    return m_impl != nullptr ? m_impl->processPath() : QString();
}