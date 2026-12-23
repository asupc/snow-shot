// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"

#include <QMimeData>
#include <variant>

namespace adqt::widgets {
class AdMessageHandle;
}

// One operation owns the reservation and all asynchronous copy work. The session keeps
// the recognition providers and their caches, including requests already in flight.
struct ScreenshotRecognitionSessionController::CopyJob final : QObject {
    using Session = ScreenshotRecognitionSessionController;
    using Publication = ScreenshotClipboardService::PublicationId;
    enum class Destination { Clipboard, CaptureExport };
    enum class Stage {
        Detached,
        SourceImage,
        ToolResult,
        Recognition,
        Formatting,
        Publishing,
        Finished
    };
    struct Recognition {
        QString formatting;
        QString punctuation;
    };
    struct Draft {
        QString text;
    };
    struct PendingDraft {
        std::shared_ptr<ScreenshotOcrTextEditingSession> editor;
    };
    struct ToolResult {
    };
    struct SourceImage {
        ScreenshotExportCoordinator::Work render;
        qint64 workingBytes;
    };
    struct Request {
        std::optional<SourceImage> image;
        std::variant<Recognition, Draft, PendingDraft, ToolResult> source;
        std::unique_ptr<QMimeData> selection;
    };

    CopyJob(Session& session, Publication publication, Destination destination, Request request);
    static Request snapshot(Session& session, ScreenshotRecognitionCopy intent);
    void start();
    [[nodiscard]] bool processingResult() const;
    void showBackgroundMessage();
    bool eventFilter(QObject* watched, QEvent* event) override;
    [[nodiscard]] bool closeBackgroundMessage();
    void invalidateProvider(QString error);
    void prepareToolResult();
    void renderSource(SourceImage image);
    void prepareText();
    void prepareEditor(const PendingDraft& draft);
    void textReady(QString text);
    void publish(QString text);
    void deliver(std::unique_ptr<QMimeData> mime, QString error = {});
    bool finish(ScreenshotActionResult result, std::unique_ptr<QMimeData> mime = {});
    [[nodiscard]] bool current() const;
    [[nodiscard]] bool detached() const {
        return destination == Destination::CaptureExport;
    }

    Session& session;
    const Publication publication;
    const Destination destination;
    Request request;
    Stage stage = Stage::Detached;
    QString invalidationError;
    CopyPrepared prepared;
    std::function<void(bool)> published;
    bool fullTextCopyMessageShown = false;
    QPointer<adqt::widgets::AdMessageHandle> backgroundMessage;
    ScreenshotExportJobHandle imageJob;
    ScreenshotClipboardCommitHandle commit;
};
