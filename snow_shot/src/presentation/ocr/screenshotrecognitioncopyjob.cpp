// SPDX-License-Identifier: GPL-3.0-or-later
#include "screenshotrecognitioncopyjob_p.h"

#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotocrtexteditingsession.h"
#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "widgets/message.h"

#include <QApplication>
#include <QClipboard>
#include <QEvent>
#include <QTimer>

using ActionOutcome = ScreenshotActionResult::Outcome;

ScreenshotRecognitionSessionController::CopyJob::CopyJob(Session& owner, Publication id,
                                                         Destination target, Request input)
    : session(owner), publication(id), destination(target), request(std::move(input)) {}

bool ScreenshotRecognitionSessionController::CopyJob::current() const {
    return stage != Stage::Finished && ScreenshotClipboardService::publicationCurrent(publication);
}

bool ScreenshotRecognitionSessionController::detachedForCopy() const {
    return m_copyJob && m_copyJob->detached();
}

bool ScreenshotRecognitionSessionController::detachedCopyObsolete() const {
    return detachedForCopy() && (!m_copyJob->current() || !m_copyJob->invalidationError.isEmpty());
}

ScreenshotRecognitionSessionController::CopyJob::Request
ScreenshotRecognitionSessionController::CopyJob::snapshot(Session& owner,
                                                          ScreenshotRecognitionCopy intent) {
    Request input;
    const bool manual = intent == ScreenshotRecognitionCopy::Result;
    const auto mode = manual ? owner.m_mode : Mode::Text;
    auto* view = owner.content();
    if (manual && view && (mode == Mode::Text || mode == Mode::Qr))
        input.selection = view->textSelectionClipboardMimeData();

    if (mode != Mode::Text) {
        input.source = ToolResult{};
        return input;
    }

    if (manual && !input.selection) {
        const auto displayed = owner.displayedTextPresentation();
        if (displayed && displayed->hasTextSelection()) {
            input.selection = std::make_unique<QMimeData>();
            input.selection->setText(displayed->selectedText());
        }
    }
    if (input.selection)
        return input;

    const auto entry = owner.m_textCache.constFind(owner.m_target.key);
    if (owner.m_editing && entry != owner.m_textCache.cend() && entry->editingSession) {
        const auto& editor = entry->editingSession;
        const auto& formatting = owner.m_pendingFormatting;
        if (formatting && formatting->editor.lock() == editor &&
            formatting->revision == editor->document()->revision())
            input.source = PendingDraft{editor};
        else
            input.source = Draft{editor->text()};
    } else {
        const snow_shot::storage::TextRecognitionSettings settings;
        input.source = Recognition{settings.defaultFormatting(), settings.defaultPunctuation()};
    }
    return input;
}

void ScreenshotRecognitionSessionController::detachForCopy(
    ScreenshotRecognitionCopy intent, ScreenshotClipboardService::PublicationId publication) {
    Q_ASSERT(!m_copyJob);
    const bool manual = intent == ScreenshotRecognitionCopy::Result;
    // A new OCR command can retry an earlier failure. A transferred request can still
    // fail synchronously while its view is closing.
    if (!manual || !m_active)
        m_workflowError.clear();
    m_copyJob = std::make_unique<CopyJob>(*this, publication, CopyJob::Destination::CaptureExport,
                                          CopyJob::snapshot(*this, intent));
    const auto copyMode = manual ? m_mode : Mode::Text;
    qApp->removeEventFilter(this);
    retireContentAttachment();
    m_content.clear();
    m_actions = {};
    if (copyMode != m_mode) {
        // Only an explicit OCR command changes tools. A result copy must keep its provider.
        cancelQrRecognition();
        m_mode = copyMode;
    }
    // Non-text providers still need their active mode through model discovery and parsing.
    // The text pipeline has a dedicated headless path shared with full-text copying.
    m_active = m_mode != Mode::Text;
    suspendTextPresentation();
}

void ScreenshotRecognitionSessionController::setCopySourceRenderer(
    ScreenshotExportCoordinator::Work render, qint64 workingBytes) {
    Q_ASSERT(detachedForCopy() && m_copyJob->stage == CopyJob::Stage::Detached &&
             !m_target.key.isEmpty() && m_target.image.isNull() && render);
    m_copyJob->request.image = CopyJob::SourceImage{std::move(render), workingBytes};
}

void ScreenshotRecognitionSessionController::CopyJob::renderSource(SourceImage image) {
    stage = Stage::SourceImage;
    imageJob = ScreenshotExportCoordinator::shared().submit(
        this, ScreenshotExportCoordinator::Priority::Foreground, std::move(image.render),
        [this](ScreenshotExportTaskResult result) {
            if (stage != Stage::SourceImage)
                return;
            imageJob = {};
            if (result.failureStage == ScreenshotExportFailureStage::Cancelled) {
                finish({ActionOutcome::Cancelled});
            } else if (!result.succeeded() || result.image.isNull()) {
                deliver({}, QCoreApplication::translate("ScreenshotRecognitionSessionController",
                                                        "Unable to read the selected screenshot"));
            } else {
                session.m_target.image = std::move(result.image);
                stage = Stage::Recognition;
                prepareText();
            }
        },
        image.workingBytes);
    if (!imageJob.isValid())
        deliver({}, QCoreApplication::translate("ScreenshotController",
                                                "The screenshot export queue is full"));
}

void ScreenshotRecognitionSessionController::prepareBackgroundCopy(CopyPrepared prepared) {
    Q_ASSERT(detachedForCopy() && !m_copyJob->prepared && prepared);
    m_copyJob->prepared = std::move(prepared);
    // Measure from capture dismissal, even when the provider was already running.
    QTimer::singleShot(200, Qt::PreciseTimer, m_copyJob.get(), &CopyJob::showBackgroundMessage);
    QTimer::singleShot(0, m_copyJob.get(), &CopyJob::start);
}

bool ScreenshotRecognitionSessionController::CopyJob::processingResult() const {
    if (stage == Stage::Recognition || stage == Stage::ToolResult)
        return session.hasPendingWork(session.m_mode);
    return false;
}

void ScreenshotRecognitionSessionController::CopyJob::showBackgroundMessage() {
    if (backgroundMessage || !current())
        return;
    if (!processingResult()) {
        // A slow source render or model lookup can postpone the first real request.
        // Recheck the settled state on the next transition, keeping the original deadline.
        if (stage == Stage::SourceImage || stage == Stage::Recognition ||
            stage == Stage::ToolResult) {
            connect(&session, &Session::workflowStateChanged, this, &CopyJob::showBackgroundMessage,
                    Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        }
        return;
    }
    adqt::widgets::AdMessage::Request message;
    message.type = adqt::widgets::AdMessage::Type::Loading;
    message.durationMs = 0;
    message.content = session.recognitionMessage();
    const QPointer<CopyJob> guard(this);
    auto* handle = adqt::widgets::AdMessageService::openOnCursorScreen(std::move(message));
    // Opening a desktop message can synchronously supersede or destroy the job.
    if (guard && current() && processingResult() && handle && handle->isOpen()) {
        backgroundMessage = handle;
        handle->noticeWidget()->installEventFilter(this);
    } else if (handle) {
        handle->close();
    }
}

bool ScreenshotRecognitionSessionController::CopyJob::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::LanguageChange || !backgroundMessage ||
        watched != backgroundMessage->noticeWidget() || !current())
        return false;
    const QPointer<QObject> notice(watched);
    backgroundMessage->setContent(session.recognitionMessage());
    return notice.isNull();
}

bool ScreenshotRecognitionSessionController::CopyJob::closeBackgroundMessage() {
    if (!backgroundMessage)
        return true;
    const QPointer<CopyJob> guard(this);
    const auto previous = stage;
    std::exchange(backgroundMessage, {})->close();
    return guard && stage == previous;
}

void ScreenshotRecognitionSessionController::copyFullTextToClipboard(
    ScreenshotClipboardService::PublicationId publication, std::function<void(bool)> finished) {
    const QPointer<ScreenshotRecognitionSessionController> self(this);
    cancelFullTextCopy();
    if (!self || !ScreenshotClipboardService::publicationCurrent(publication)) {
        if (finished)
            finished(false);
        return;
    }
    m_copyJob = std::make_unique<CopyJob>(*this, publication, CopyJob::Destination::Clipboard,
                                          CopyJob::Request{});
    m_copyJob->published = std::move(finished);
    m_copyJob->start();
}

void ScreenshotRecognitionSessionController::CopyJob::invalidateProvider(QString error) {
    // Source rendering owns a completed snapshot and no longer depends on the provider.
    if (stage == Stage::SourceImage || stage == Stage::Finished)
        return;
    // Teardown can change settings before the host has installed its completion callback.
    invalidationError = std::move(error);
    if (stage != Stage::Detached)
        finish({ActionOutcome::Failed, invalidationError});
}

void ScreenshotRecognitionSessionController::CopyJob::start() {
    if (!current()) {
        finish({ActionOutcome::Superseded});
        return;
    }
    if (!invalidationError.isEmpty()) {
        finish({ActionOutcome::Failed, invalidationError});
        return;
    }
    ScreenshotClipboardService::observePublication(publication, this,
                                                   [this] { finish({ActionOutcome::Superseded}); });
    if (std::holds_alternative<ToolResult>(request.source)) {
        stage = Stage::ToolResult;
        // A provider may clear its token before updating its cache and reporting an
        // error. Inspect the settled result after its callback returns.
        connect(&session, &Session::workflowStateChanged, this, &CopyJob::prepareToolResult,
                Qt::QueuedConnection);
        connect(&session, &Session::recognitionResultsChanged, this, &CopyJob::prepareToolResult,
                Qt::QueuedConnection);
        prepareToolResult();
        return;
    }
    if (request.selection) {
        deliver(std::move(request.selection));
        return;
    }
    if (auto* draft = std::get_if<Draft>(&request.source)) {
        textReady(std::move(draft->text));
        return;
    }
    if (const auto* pending = std::get_if<PendingDraft>(&request.source)) {
        prepareEditor(*pending);
        return;
    }

    if (request.image) {
        renderSource(std::move(*request.image));
        return;
    }
    stage = Stage::Recognition;
    const QPointer<CopyJob> guard(this);
    if (session.m_textRequestToken) {
        if (session.m_active && session.m_mode == Mode::Text && session.m_actions.hideLoading &&
            (!session.notifyCallback(session.m_actions.hideLoading) || !guard))
            return;
    }
    prepareText();
    if (guard && stage != Stage::Finished && session.m_actions.setFullTextCopyMessage) {
        fullTextCopyMessageShown = true;
        session.notifyCallback(session.m_actions.setFullTextCopyMessage,
                               QCoreApplication::translate("ScreenshotRecognitionSessionController",
                                                           "Preparing text to copy…"));
    }
}

void ScreenshotRecognitionSessionController::CopyJob::prepareEditor(const PendingDraft& draft) {
    stage = Stage::Formatting;
    const auto pending = session.m_paragraphPreparations.value(session.m_target.key);
    // The formatter may already have finished during teardown. Join only its existing
    // callback, never enqueue new paragraph work for a resolved editor.
    if (!session.m_pendingFormatting || !pending || pending->result) {
        textReady(draft.editor->text());
        return;
    }
    pending->waiting.push_back(
        [guard = QPointer<CopyJob>(this), editor = draft.editor](const auto&) {
            if (guard)
                guard->textReady(editor->text());
        });
}

bool ScreenshotRecognitionSessionController::waitingForFullTextRecognition() const {
    return m_copyJob && m_copyJob->stage == CopyJob::Stage::Recognition;
}

void ScreenshotRecognitionSessionController::CopyJob::prepareText() {
    if (stage != Stage::Recognition)
        return;
    if (!current()) {
        finish({ActionOutcome::Superseded});
        return;
    }
    const auto entry = session.m_textCache.constFind(session.m_target.key);
    if (entry == session.m_textCache.cend()) {
        if (session.m_textRequestToken && session.m_recognition) {
            static_cast<void>(session.m_recognition->reprioritize(
                session.m_textRequestToken, ScreenshotOcrRequestPriority::Interactive));
        } else if (detached() && !session.m_workflowError.isEmpty()) {
            finish({ActionOutcome::Failed, session.m_workflowError});
        } else if (!session.hasTarget() || !session.m_recognition) {
            finish({ActionOutcome::Failed,
                    QCoreApplication::translate("ScreenshotRecognitionSessionController",
                                                "Text recognition failed")});
        } else if (!screenshotOcrImageWithinPixelLimit(session.m_target.image.size())) {
            finish({ActionOutcome::Failed,
                    QCoreApplication::translate(
                        "ScreenshotRecognitionSessionController",
                        "Text recognition is unavailable for screenshots larger than 4K")});
        } else {
            session.startTextRecognition(ScreenshotOcrRequestPriority::Interactive);
        }
        return;
    }
    if (entry->editingSession->originalText().trimmed().isEmpty()) {
        textReady({});
    } else {
        stage = Stage::Formatting;
        if (!closeBackgroundMessage())
            return;
        if (!session.prepareSourceText([guard = QPointer<CopyJob>(this)](QString text) {
                if (guard)
                    guard->textReady(std::move(text));
            }))
            finish({ActionOutcome::Failed, session.clipboardUnavailableMessage()});
    }
}

void ScreenshotRecognitionSessionController::CopyJob::prepareToolResult() {
    if (stage != Stage::ToolResult)
        return;
    if (!current()) {
        finish({ActionOutcome::Superseded});
        return;
    }
    if (session.busy(session.m_mode))
        return;
    if (!closeBackgroundMessage())
        return;
    const QPointer<CopyJob> guard(this);
    auto mime = session.recognitionClipboardMimeData();
    if (!guard)
        return;
    if (!mime) {
        deliver({}, session.m_workflowError);
        return;
    }
    // A selected source span can consist entirely of whitespace, including a LaTeX CRLF.
    // Only an unselected plain-text result needs the empty-result check.
    if (request.selection)
        deliver(std::move(request.selection));
    else if (mime->hasText() && mime->formats().size() == 1 && mime->text().trimmed().isEmpty())
        deliver({});
    else
        deliver(std::move(mime));
}

void ScreenshotRecognitionSessionController::CopyJob::textReady(QString text) {
    if (!closeBackgroundMessage())
        return;
    if (!current()) {
        finish({ActionOutcome::Superseded});
        return;
    }
    if (!detached()) {
        publish(std::move(text));
        return;
    }
    if (request.selection) {
        deliver(std::move(request.selection));
        return;
    }
    if (text.trimmed().isEmpty()) {
        deliver({});
        return;
    }
    auto mime = std::make_unique<QMimeData>();
    mime->setText(std::move(text));
    deliver(std::move(mime));
}

void ScreenshotRecognitionSessionController::CopyJob::deliver(std::unique_ptr<QMimeData> mime,
                                                              QString error) {
    const auto outcome = mime ? ActionOutcome::Succeeded : ActionOutcome::Failed;
    finish({outcome, std::move(error)}, std::move(mime));
}

void ScreenshotRecognitionSessionController::CopyJob::publish(QString text) {
    stage = Stage::Publishing;
    auto mime = std::make_unique<QMimeData>();
    mime->setText(std::move(text));
    const QPointer<CopyJob> guard(this);
    auto handle = ScreenshotClipboardService::publishMimeData(
        QApplication::clipboard(), this, std::move(mime), publication,
        [this](const ScreenshotClipboardCommitResult& result) {
            finish(ScreenshotActionResult::fromClipboard(result));
        });
    if (!guard)
        handle.cancel();
    else if (!handle.isValid())
        finish({ActionOutcome::Failed, ScreenshotClipboardCommitResult::writeFailureMessage()});
    else
        commit = std::move(handle);
}

void ScreenshotRecognitionSessionController::cancelFullTextCopy() {
    if (!m_copyJob || m_copyJob->stage == CopyJob::Stage::Finished)
        return;
    ScreenshotClipboardService::cancelPublication(m_copyJob->publication);
    m_copyJob->finish({ActionOutcome::Cancelled});
}

bool ScreenshotRecognitionSessionController::CopyJob::finish(ScreenshotActionResult result,
                                                             std::unique_ptr<QMimeData> mime) {
    if (stage == Stage::Finished)
        return true;
    if (stage != Stage::Publishing && result.outcome != ActionOutcome::Cancelled && !current()) {
        result = {ActionOutcome::Superseded};
        mime.reset();
    }
    stage = Stage::Finished;
    std::exchange(imageJob, {}).cancel();
    std::exchange(commit, {}).cancel();
    if (!closeBackgroundMessage())
        return false;
    if (session.m_destroying)
        return true;
    const QPointer<Session> owner(&session);
    if (detached()) {
        // This session has no other consumer. Release provider work immediately, even if
        // the host defers deletion until the event loop returns.
        auto ready = std::move(prepared);
        if (result.outcome == ActionOutcome::Superseded || !invalidationError.isEmpty()) {
            session.cancelOutstandingRequests();
        }
        if (owner && ready)
            ready(std::move(mime), std::move(result.detail));
        return !owner.isNull();
    }

    // Retire before UI callbacks. They can synchronously start a new copy.
    auto retired = std::move(session.m_copyJob);
    if (fullTextCopyMessageShown && session.m_actions.setFullTextCopyMessage &&
        !session.notifyCallback(session.m_actions.setFullTextCopyMessage, QString{}))
        return false;
    if (result.outcome == ActionOutcome::Failed && !result.detail.isEmpty() &&
        !session.showStatus(result.detail, true))
        return false;
    if (published)
        published(result.succeeded());
    return !owner.isNull();
}
