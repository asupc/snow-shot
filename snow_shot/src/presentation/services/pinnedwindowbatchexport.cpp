// SPDX-License-Identifier: GPL-3.0-or-later
#include "pinnedwindowbatchexport_p.h"
#include "imageimportsourcereader_p.h"
#include "screenshotbatchfileexport_p.h"
#include "screenshotexportmemory_p.h"
#include "screenshotpinnedrenderbytes_p.h"

#include "snow_shot/presentation/pinnedwindowgroupmanager.h"
#include "snow_shot/presentation/screenshotexportcoordinator.h"
#include "snow_shot/presentation/screenshotpinnedwindow.h"
#include "snow_shot/storage/settingsadapters.h"
#include "widgets/message.h"
#include "widgets/notification.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QPointer>
#include <QTimer>

#include <limits>
#include <memory>
#include <utility>

namespace snow_shot::presentation {
namespace {
using adqt::widgets::AdMessage;
using adqt::widgets::AdMessageHandle;
using adqt::widgets::AdMessageService;
using adqt::widgets::AdNotification;
using adqt::widgets::AdNotificationService;
using BatchExport = ScreenshotBatchFileExport;

constexpr qint64 kCopyWorkingBytes = 1024 * 1024;

QString loadError() {
    return QCoreApplication::translate("PinnedWindowManagement",
                                       "The image could not be loaded");
}

ScreenshotExportTaskResult loadFailure(QString error, const ScreenshotExportCancellation& cancel) {
    if (cancel.isCancellationRequested())
        return ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Cancelled, {});
    return ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Source,
                                               error.isEmpty() ? loadError() : std::move(error));
}

ScreenshotExportTaskResult fileFailure(QString error, const ScreenshotExportCancellation& cancel) {
    return ScreenshotExportTaskResult::failure(cancel.isCancellationRequested()
                                                   ? ScreenshotExportFailureStage::Cancelled
                                                   : ScreenshotExportFailureStage::File,
                                               std::move(error));
}

ScreenshotExportTaskResult writeImage(const QImage& image, const QString& path,
                                      const QString& fileName,
                                      const ScreenshotBatchFileOptions& options,
                                      const ScreenshotExportCancellation& cancel) {
    auto pdf = options.pdf;
    if (options.format == ScreenshotImageFileFormat::Pdf)
        pdf.title = QFileInfo(fileName).completeBaseName();
    auto saved = ScreenshotImageFileService::write(
        image, path, options.format, pdf, [&] { return cancel.isCancellationRequested(); },
        options.encoding);
    return saved.succeeded() ? ScreenshotExportTaskResult{}
                             : fileFailure(std::move(saved.error), cancel);
}

qint64 imageEncodingBytes(QSize size, const ScreenshotBatchFileOptions& options) {
    auto bytes =
        screenshot_export_memory::encodingWorkingBytes(size, options.format, options.encoding, 0);
    const auto raster = screenshot_pinned_render::rasterBytes(size);
    if (!raster || !screenshot_pinned_render::addBytes(bytes, *raster))
        return std::numeric_limits<qint64>::max();
    return bytes;
}

BatchExport::File savedPin(QString id, const ScreenshotPinnedRenderPreparation& preparation,
                           const ScreenshotBatchFileOptions& options) {
    return {{u'.' + ScreenshotImageFileService::extension(options.format)},
            kCopyWorkingBytes,
            [id = std::move(id), preparation,
             options](const QString& path, const QString& fileName, const auto& cancel) {
                const auto source = readImageImportPinnedRecord(
                    id, [&] { return cancel.isCancellationRequested(); },
                    [&](qint64 bytes) { return cancel.reserveWorkingBytes(bytes); }, preparation,
                    ScreenshotPinnedRenderMode::SourceResolution);
                if (source.image.isNull() || !source.error.isEmpty())
                    return loadFailure(source.error, cancel);
                if (!cancel.reserveWorkingBytes(imageEncodingBytes(source.image.size(), options)))
                    return loadFailure({}, cancel);
                return writeImage(source.image, path, fileName, options, cancel);
            }};
}

std::shared_ptr<ScreenshotExportArtifact> artifactFromSnapshot(
    ScreenshotPinnedImageSnapshot snapshot, QString* error) {
    if (!snapshot.error.isEmpty() || !snapshot.source.isValid()) {
        if (error)
            *error = snapshot.error.isEmpty() ? loadError() : std::move(snapshot.error);
        return {};
    }
    return std::make_shared<ScreenshotExportArtifact>(std::move(snapshot.source));
}

class PinnedWindowBatchExportSession final : public QObject {
  public:
    PinnedWindowBatchExportSession(QWidget* owner, PinnedWindowBatchExportRequest request,
                                   ScreenshotPinnedImageSnapshotRequest requestPinned)
        : QObject(owner), m_owner(owner), m_request(std::move(request)),
          m_requestPinned(std::move(requestPinned)),
          m_copyFiles(m_request.action == PinnedWindowBatchExportAction::CopyFiles),
          m_options(ScreenshotBatchFileOptions::fromSettings(m_copyFiles)),
          m_renderPreparation(captureScreenshotPinnedRenderPreparation()),
          m_export(m_options, m_request.recordIds.size(),
                   m_copyFiles ? ScreenshotClipboardService::reservePublication(
                                     QApplication::clipboard())
                               : 0,
                   [this](qsizetype index, BatchExport::ItemReady ready) {
                       load(index, std::move(ready));
                   },
                   [this](BatchExport::Result result) { showResult(std::move(result)); }) {
        QTimer::singleShot(0, this, [this] { begin(); });
    }

    ~PinnedWindowBatchExportSession() override {
        m_export.cancel();
        closeProgress();
    }

  private:
    void begin() {
        const QPointer guard(this);
        QString folder;
        if (!m_copyFiles) {
            const storage::ScreenshotSettings settings;
            folder = QFileDialog::getExistingDirectory(
                m_owner, QCoreApplication::translate("PinnedWindowManagement",
                                                     "Save selected images"),
                ScreenshotImageFileService::saveDialogDirectory(settings.lastManualSaveDirectory(),
                                                                settings.imageSaveDirectory()));
            if (!guard)
                return;
            if (folder.isEmpty()) {
                deleteLater();
                return;
            }
        }
        AdMessage::Request message;
        message.key = QStringLiteral("pinnedBatchExport");
        message.content =
            QCoreApplication::translate("PinnedWindowManagement", "Exporting selected images…");
        message.durationMs = 0;
        auto* loading = AdMessageService::loading(std::move(message), m_owner);
        if (guard) {
            m_loading = loading;
            m_export.start(folder);
        }
    }

    void load(qsizetype index, BatchExport::ItemReady ready) {
        const QString id = m_request.recordIds.at(index);
        if (!m_requestPinned) {
            ready(savedPin(id, m_renderPreparation, m_options));
            return;
        }
        auto loaded = [guard = QPointer(this), id, ready = std::move(ready)](
                          std::optional<ScreenshotPinnedImageSnapshot> snapshot) {
            if (!guard)
                return;
            if (!snapshot) {
                ready(savedPin(id, guard->m_renderPreparation, guard->m_options));
                return;
            }
            QString error;
            auto artifact = artifactFromSnapshot(std::move(*snapshot), &error);
            if (!artifact)
                ready(error);
            else
                ready(BatchExport::Image{std::move(artifact)});
        };
        m_requestPinned(id, m_renderPreparation.exportOptions, std::move(loaded));
    }

    void closeProgress() {
        if (const auto loading = std::exchange(m_loading, {}))
            loading->close();
    }

    void showResult(BatchExport::Result exported) {
        const QPointer guard(this);
        closeProgress();
        if (!guard)
            return;
        AdNotification::Request result;
        result.type = exported.succeeded == 0 ? AdNotification::Type::Error
                      : exported.failed       ? AdNotification::Type::Warning
                                              : AdNotification::Type::Success;
        result.title =
            QCoreApplication::translate("PinnedWindowManagement", "Batch export finished");
        result.description =
            QCoreApplication::translate("PinnedWindowManagement", "Succeeded %1. Failed %2.")
                .arg(exported.succeeded)
                .arg(exported.failed);
        if (exported.outcome == BatchExport::Outcome::Superseded)
            exported.error = QCoreApplication::translate(
                "PinnedWindowManagement", "The clipboard changed before the files could be copied");
        if (exported.failed && !exported.error.isEmpty())
            result.description += u'\n' + exported.error;
        deleteLater();
        AdNotificationService::open(std::move(result), m_owner);
    }

    const QPointer<QWidget> m_owner;
    const PinnedWindowBatchExportRequest m_request;
    const ScreenshotPinnedImageSnapshotRequest m_requestPinned;
    const bool m_copyFiles;
    const ScreenshotBatchFileOptions m_options;
    const ScreenshotPinnedRenderPreparation m_renderPreparation;
    BatchExport m_export;
    QPointer<AdMessageHandle> m_loading;
};

ScreenshotExportJobHandle requestPinnedDragImage(
    QObject& receiver, PinnedWindowGroupManager* pins, const QString& id,
    ScreenshotPinnedDragExport::ItemReady ready) {
    if (auto* pin = pins ? pins->liveWindow(id) : nullptr) {
        pin->requestRenderedImageSnapshot(
            [guard = QPointer(&receiver), ready = std::move(ready)](
                ScreenshotPinnedImageSnapshot snapshot) mutable {
                if (!guard)
                    return;
                QString error;
                auto artifact = artifactFromSnapshot(std::move(snapshot), &error);
                QTimer::singleShot(0, guard, [ready = std::move(ready),
                                               artifact = std::move(artifact),
                                               error = std::move(error)]() mutable {
                    ready(std::move(artifact), std::move(error));
                });
            },
            ScreenshotPinnedRenderMode::SourceResolution);
        return {};
    }

    auto loaded = std::make_shared<ImageImportSource>();
    auto job = ScreenshotExportCoordinator::shared().submit(
        &receiver, ScreenshotExportCoordinator::Priority::Foreground,
        [id, loaded, preparation = captureScreenshotPinnedRenderPreparation()](
            const ScreenshotExportCancellation& cancel) {
            if (cancel.isCancellationRequested())
                return ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Cancelled,
                                                           {});
            *loaded = readImageImportPinnedRecord(
                id, [&] { return cancel.isCancellationRequested(); },
                [&](qint64 bytes) { return cancel.reserveWorkingBytes(bytes); }, preparation,
                ScreenshotPinnedRenderMode::SourceResolution);
            if (cancel.isCancellationRequested())
                return ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Cancelled,
                                                           {});
            if (loaded->image.isNull() || !loaded->error.isEmpty())
                return ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Source,
                                                           std::move(loaded->error));
            return ScreenshotExportTaskResult{};
        },
        [loaded, ready = std::move(ready)](ScreenshotExportTaskResult result) mutable {
            if (!result.succeeded()) {
                ready({}, result.failureStage == ScreenshotExportFailureStage::Source &&
                                   !result.error.isEmpty()
                               ? std::move(result.error)
                               : loadError());
                return;
            }
            ready(std::make_shared<ScreenshotExportArtifact>(
                      ScreenshotExportSource::fromImage(std::move(loaded->image))),
                  {});
        });
    if (!job.isValid())
        QTimer::singleShot(0, &receiver,
                           [ready = std::move(ready)] { ready({}, loadError()); });
    return job;
}
} // namespace

void startPinnedWindowImageDrag(ScreenshotPinnedDragExport& drag, QStringList recordIds,
                                PinnedWindowGroupManager& pins,
                                ScreenshotPinnedDragExport::Completion completion,
                                std::function<bool()> canStart, QObject* gesture) {
    drag.start(
        recordIds.size(),
        [recordIds = std::move(recordIds), &pins](QObject& receiver, qsizetype index,
                                                  ScreenshotPinnedDragExport::ItemReady ready) {
            return requestPinnedDragImage(receiver, &pins, recordIds.at(index), std::move(ready));
        },
        std::move(completion), std::move(canStart), gesture);
}

QObject* startPinnedWindowBatchExport(QWidget* owner, PinnedWindowBatchExportRequest request,
                                      ScreenshotPinnedImageSnapshotRequest requestPinned) {
    if (!owner || request.recordIds.isEmpty())
        return nullptr;
    return new PinnedWindowBatchExportSession(owner, std::move(request), std::move(requestPinned));
}

} // namespace snow_shot::presentation
