#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include "screenshotrecognitioncopyjob_p.h"
#include <QTemporaryDir>
#include <QDesktopServices>
#include <QPainter>
#include <QThreadPool>
#include <QJsonArray>
#include "snow_shot/presentation/screenshotocrlayout.h"

#include "snow_shot/app/editionfeatures.h"

#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotocrvisuals.h"
#include "snow_shot/presentation/screenshotocrtexteditingsession.h"
#include "snow_shot/presentation/screenshotocrtexttransform.h"
#include "snow_shot/presentation/screenshotocrtextlayout.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationstore.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"

#include <QCoreApplication>
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDataStream>
#include <QEvent>
#include <QThreadPool>
#include <QLocale>
#include <QMimeData>
#include <QTextDocument>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>


#include <algorithm>
#include <utility>

namespace {
using ActionOutcome = ScreenshotActionResult::Outcome;



std::shared_ptr<ScreenshotOcrPresentation>
copyTextPresentation(const std::shared_ptr<ScreenshotOcrPresentation>& presentation) {
    if (presentation == nullptr) {
        return {};
    }
    auto copy = std::make_shared<ScreenshotOcrPresentation>();
    copy->selection = presentation->selection;
    copy->lines = presentation->lines;
    copy->colorCache = presentation->colorCache;
    copy->solidBackgroundFill = presentation->solidBackgroundFill;
    copy->prepareForRendering();
    return copy;
}


bool backgroundFillEnabled() {
    return snow_shot::storage::ApplicationStorage::instance()
               .configuration()
               .value(QStringLiteral("text_recognition/fill_style"))
               .toString() == QStringLiteral("background_fill");
}

} // namespace

ScreenshotRecognitionSessionController::ScreenshotRecognitionSessionController(
    ScreenshotOcrRecognitionPort* recognition, ScreenshotQrRecognitionPort* qrRecognition,
    ScreenshotRecognitionSessionActions actions, QObject* parent)
    : QObject(parent), m_actions(std::move(actions)) {
    setProviders(recognition, qrRecognition);
    connect(
        &snow_shot::storage::ApplicationStorage::instance().configuration(),
        &snow_shot::storage::ConfigurationStore::valueChanged, this,
        [this](const QString& key, const QJsonValue&) {
            if (detachedForCopy())
                return;
            if (key == QStringLiteral("text_recognition/show_original_image_preview")) {
                if (!notify(&ScreenshotRecognitionSessionController::updateOriginalImagePreview))
                    return;
                return;
            }
            if (key == QStringLiteral("text_recognition/show_text_highlighting") ||
                key == QStringLiteral("screenshot_ui/selection_mask_color")) {
                notify(&ScreenshotRecognitionSessionController::updateTextHighlighting);
                return;
            }
            if (key == QStringLiteral("text_recognition/fill_style")) {
                if (m_active && m_mode == Mode::Text) {
                    if (!notify(
                            &ScreenshotRecognitionSessionController::updatePendingTextRendering))
                        return;
                    if (m_presentation != nullptr && !editing()) {
                        if (!notify(&ScreenshotRecognitionSessionController::applyPresentation,
                                    m_presentation, QImage{}, QRectF{}))
                            return;
                        if (!notify(&ScreenshotRecognitionSessionController::startTextRender))
                            return;
                    }
                }
                return;
            }
        });
}

ScreenshotRecognitionSessionController::~ScreenshotRecognitionSessionController() {
    m_destroying = true;
    m_actions = {};
    retireContentAttachment();
    // Teardown cancels work without publishing UI state through a partially destroyed owner.
    cancelOutstandingRequests();
    QList<QPointer<QObject>> ownedChildren;
    for (QObject* child : children())
        ownedChildren.append(child);
    for (const auto& child : ownedChildren) {
        if (!child)
            continue;
        disconnect(child, nullptr, this, nullptr);
        child->blockSignals(true);
        delete child.data();
    }
}

void ScreenshotRecognitionSessionController::setProviders(
    ScreenshotOcrRecognitionPort* recognition, ScreenshotQrRecognitionPort* qrRecognition) {
    if (m_recognition == nullptr && recognition != nullptr) {
        m_recognition = recognition;
        connect(recognition, &QObject::destroyed, this,
                [this]() { handleRecognitionProviderDestroyed(Mode::Text); });
    }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (snow_shot::app::edition::qrRecognition && m_qrRecognition == nullptr &&
        qrRecognition != nullptr) {
        m_qrRecognition = qrRecognition;
        connect(qrRecognition, &QObject::destroyed, this,
                [this]() { handleRecognitionProviderDestroyed(Mode::Qr); });
    }
#endif
#if !SNOW_SHOT_ENABLE_QR_RECOGNITION
    Q_UNUSED(qrRecognition)
#endif
}

void ScreenshotRecognitionSessionController::setIndependentEditing(bool enabled) {
    m_independentEditing = enabled;
    updateOriginalImagePreview();
}

void ScreenshotRecognitionSessionController::setTarget(ScreenshotRecognitionTarget target) {
    if (target.key == m_target.key && target.canvasRect == m_target.canvasRect &&
        target.formattedTextDocument == m_target.formattedTextDocument &&
        target.formattedPlainText == m_target.formattedPlainText) {
        if (m_target.image.isNull())
            m_target.image = std::move(target.image);
        return;
    }
    if (!notify(&ScreenshotRecognitionSessionController::resetTargetState))
        return;
    m_target = std::move(target);
    if (m_target.hasFormattedText()) {
        TextCacheEntry entry;
        entry.formatted = true;
        entry.formattedDocument = m_target.formattedTextDocument;
        const QString original = m_target.formattedPlainText.isEmpty()
                                     ? entry.formattedDocument->toPlainText()
                                     : m_target.formattedPlainText;
        entry.editingSession = std::make_shared<ScreenshotOcrTextEditingSession>(original);
        connect(entry.editingSession->document(), &QTextDocument::contentsChanged, this,
                [this, key = m_target.key]() { handleTextDocumentChanged(key); });
        m_textCache.insert(m_target.key, std::move(entry));
    }
}

void ScreenshotRecognitionSessionController::releaseTargetImage() {
    if (!m_active)
        m_target.image = {};
}

void ScreenshotRecognitionSessionController::refreshFormattedTarget(
    QImage image, std::shared_ptr<QTextDocument> document) {
    auto it = m_textCache.find(m_target.key);
    if (!m_target.hasFormattedText() || image.isNull() || !document || it == m_textCache.end() ||
        !it->formatted)
        return;
    m_target.image = std::move(image);
    m_target.formattedTextDocument = std::move(document);
    m_target.formattedPlainText = m_target.formattedTextDocument->toPlainText();
    it->formattedDocument = m_target.formattedTextDocument;
    if (it->editingSession &&
        !invokeOwned(it->editingSession, &ScreenshotOcrTextEditingSession::refreshOriginalText,
                     m_target.formattedPlainText))
        return;
    if (m_active && m_mode == Mode::Text && !editing())
        if (!notify(&ScreenshotRecognitionSessionController::applyFormattedText,
                    m_target.formattedTextDocument))
            return;
    static_cast<void>(updateTextState());
}

ScreenshotRecognitionSessionController::TextCacheEntry
ScreenshotRecognitionSessionController::makeTextCacheEntry(ScreenshotOcrRecognitionResult result) {
    Q_ASSERT(result.error.isEmpty() && result.presentation);
    TextCacheEntry entry;
    result.filteredImage = {};
    entry.recognitionResult = std::move(result);
    entry.presentation = entry.recognitionResult.presentation;
    entry.editingSession = std::make_shared<ScreenshotOcrTextEditingSession>(
        snow_shot::presentation::originalOcrText(*entry.presentation));
    connect(entry.editingSession->document(), &QTextDocument::contentsChanged, this,
            [this, key = m_target.key] { handleTextDocumentChanged(key); });
    return entry;
}

void ScreenshotRecognitionSessionController::reuseCachedTextFrom(
    const ScreenshotRecognitionSessionController& source) {
    if (m_textCache.contains(m_target.key))
        return;
    const auto cached = source.m_textCache.constFind(m_target.key);
    if (cached == source.m_textCache.cend() || !cached->recognitionResult.presentation)
        return;
    // Only the original recognition belongs to the selection. Drafts and document
    // connections remain with the session that created them.
    m_textCache.insert(m_target.key, makeTextCacheEntry(cached->recognitionResult));
}

void ScreenshotRecognitionSessionController::seedRecognitionResults(
    ScreenshotRecognitionResults results) {
    if (!hasTarget() || !results.isValidFor(m_target.key)) {
        return;
    }

    bool textInserted = false;
    if (!m_target.hasFormattedText() && results.text.has_value() && results.text->error.isEmpty() &&
        results.text->presentation != nullptr && !m_textCache.contains(m_target.key)) {
        auto entry = makeTextCacheEntry(std::move(*results.text));
        m_textCache.insert(m_target.key, std::move(entry));
        textInserted = true;
    }


#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (results.qr.has_value() && results.qr->error.isEmpty() && !results.qr->contents.isEmpty() &&
        !m_qrCache.contains(m_target.key)) {
        m_qrResults.insert(m_target.key, *results.qr);
        m_qrCache.insert(m_target.key, results.qr->contents);
    }
#endif

    if (textInserted && m_active && m_mode == Mode::Text) {
        m_textCacheKey = m_target.key;
        m_presentation = m_textCache.value(m_target.key).presentation;
        if (!notify(&ScreenshotRecognitionSessionController::applyPresentation, m_presentation,
                    QImage{}, QRectF{}))
            return;
        if (!notify(&ScreenshotRecognitionSessionController::startTextRender))
            return;
        if (!notify(&ScreenshotRecognitionSessionController::textResultChanged, true))
            return;
    }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_active && m_mode == Mode::Qr) {
        const auto qr = m_qrCache.constFind(m_target.key);
        if (qr != m_qrCache.cend()) {
            m_qrCacheKey = m_target.key;
            if (!notify(&ScreenshotRecognitionSessionController::applyQrContents, qr.value()))
                return;
        }
    }
#endif
    if (!updateBusyState())
        return;
    if (!updateTextState())
        return;
    if (!notify(&ScreenshotRecognitionSessionController::recognitionResultsChanged))
        return;
    if (textInserted && results.isValidFor(m_target.key)) {
        if (!notify(&ScreenshotRecognitionSessionController::copyPendingSourceText))
            return;
        if (waitingForFullTextRecognition())
            m_copyJob->prepareText();
    }
}

std::optional<ScreenshotOcrRecognitionResult>
ScreenshotRecognitionSessionController::cachedTextRecognitionResult() const {
    if (!hasTarget())
        return std::nullopt;
    const auto text = m_textCache.constFind(m_target.key);
    if (text == m_textCache.cend() || !text->recognitionResult.error.isEmpty() ||
        !text->recognitionResult.presentation)
        return std::nullopt;
    auto result = text->recognitionResult;
    result.filteredImage = {};
    return result;
}

ScreenshotRecognitionResults
ScreenshotRecognitionSessionController::cachedRecognitionResults() const {
    ScreenshotRecognitionResults results;
    if (!hasTarget()) {
        return results;
    }
    results.key = m_target.key;
    results.text = cachedTextRecognitionResult();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (const auto qr = m_qrResults.constFind(m_target.key);
        qr != m_qrResults.cend() && qr->error.isEmpty() && !qr->contents.isEmpty()) {
        results.qr = qr.value();
    }
#endif
    if (results.isEmpty()) {
        results.key.clear();
    }
    return results;
}

ScreenshotRecognitionResults
ScreenshotRecognitionSessionController::recognitionResultsSnapshot() const {
    ScreenshotRecognitionResults results = cachedRecognitionResults();
    if (results.text.has_value()) {
        results.text->presentation = copyTextPresentation(results.text->presentation);
    }
    return results;
}

QHash<QString, QByteArray> ScreenshotRecognitionSessionController::contentCheckpoints() const {
    QHash<QString, QByteArray> result;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    const auto add = [&result](const QString& key, const QString& text) {
        result.insert(key, QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256));
    };
#endif
    if (const auto entry = m_textCache.constFind(m_target.key); entry != m_textCache.cend()) {
        if (entry->editingSession)
            result.insert(QStringLiteral("text"), entry->editingSession->contentCheckpoint());
    }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrResults.contains(m_target.key))
        add(QStringLiteral("qr"), m_qrCache.value(m_target.key).join(u'\n'));
#endif
    return result;
}

QString ScreenshotRecognitionSessionController::activeContentKey() const {
    if (m_mode == Mode::Text)
        return QStringLiteral("text");
    if (m_mode == Mode::Qr)
        return QStringLiteral("qr");
    return {};
}

bool ScreenshotRecognitionSessionController::hasTarget() const {
    return m_target.isValid();
}

void ScreenshotRecognitionSessionController::retryRecognition() {
    if (!m_active || !hasTarget() || busy(m_mode))
        return;
    m_workflowError.clear();
    if (content())
        content()->clearRecognitionError();
    if (m_mode == Mode::Text) {
        m_textCache.remove(m_target.key);
        if (m_recognition)
            notify(&ScreenshotRecognitionSessionController::startTextRecognition,
                   ScreenshotOcrRequestPriority::Interactive);
    } else if (m_mode == Mode::Qr) {
        m_qrCache.remove(m_target.key);
        if (m_qrRecognition)
            notify(&ScreenshotRecognitionSessionController::startQrRecognition);
    }
}

void ScreenshotRecognitionSessionController::prefetchText() {
    if (!hasTarget() || m_textCache.contains(m_target.key) || m_textRequestToken != 0) {
        return;
    }
    if (!notify(&ScreenshotRecognitionSessionController::startTextRecognition,
                ScreenshotOcrRequestPriority::Prefetch))
        return;
}

bool ScreenshotRecognitionSessionController::copySourceTextToClipboard(
    ScreenshotClipboardService::PublicationId publication, std::function<void(bool)> finished) {
    return copyToClipboard(ScreenshotRecognitionCopy::SourceText, nullptr, std::move(finished),
                           publication);
}

bool ScreenshotRecognitionSessionController::prepareSourceText(
    std::function<void(QString)> prepared) {
    const auto entry = m_textCache.constFind(m_target.key);
    if (!hasTarget() || entry == m_textCache.cend())
        return false;
    const snow_shot::storage::TextRecognitionSettings settings;
    const auto* source =
        detachedForCopy() ? std::get_if<CopyJob::Recognition>(&m_copyJob->request.source) : nullptr;
    const auto formatting = source ? source->formatting : settings.defaultFormatting();
    const auto punctuation = source ? source->punctuation : settings.defaultPunctuation();
    if (entry->formatted) {
        prepared(entry->editingSession->originalText());
    } else if (formatting == QStringLiteral("smart")) {
        prepareParagraphs(m_target.key,
                          [prepared = std::move(prepared), punctuation](const auto& grouped) {
                              prepared(snow_shot::presentation::applyOcrTextTransforms(
                                  *grouped, QStringLiteral("keep"), punctuation));
                          });
    } else {
        prepared(snow_shot::presentation::applyOcrTextTransforms(
            entry->editingSession->originalText(), formatting, punctuation));
    }
    return true;
}

void ScreenshotRecognitionSessionController::cancelClipboardCopy() {
    const auto retired = std::exchange(m_copyPublication, 0);
    ScreenshotClipboardService::cancelPublication(retired);
    std::exchange(m_clipboardPreparation, {}).cancel();
    m_clipboardCommit.cancel();
    m_clipboardCommit = {};
    if (retired)
        emit clipboardCopyRetired(retired);
}

bool ScreenshotRecognitionSessionController::prepareClipboardCopy(
    ScreenshotRecognitionCopy intent, const ScreenshotOcrPresentation* displayed,
    ScreenshotClipboardService::PublicationId publication, CopyPrepared prepared) {
    if (!prepared || !ScreenshotClipboardService::publicationCurrent(publication) ||
        (m_attachmentToken && !ownsContentAttachment()))
        return false;
    const QPointer<ScreenshotRecognitionSessionController> self(this);
    const auto transition = m_transitionGeneration;
    if (m_copyPublication && m_copyPublication != publication) {
        cancelClipboardCopy();
        if (!self || transition != m_transitionGeneration ||
            !ScreenshotClipboardService::publicationCurrent(publication) ||
            (m_attachmentToken && !ownsContentAttachment()))
            return false;
    }
    m_copyPublication = publication;
    const auto current = [self, publication, transition] {
        return self && self->m_copyPublication == publication &&
               transition == self->m_transitionGeneration &&
               (!self->m_attachmentToken || self->ownsContentAttachment());
    };
    const auto deliver = [current, prepared = std::move(prepared)](auto mime, QString error = {}) {
        if (current())
            prepared(std::move(mime), std::move(error));
    };
    if (intent == ScreenshotRecognitionCopy::SourceText) {
        return prepareSourceText([deliver](QString text) {
            auto mime = std::make_unique<QMimeData>();
            mime->setText(std::move(text));
            deliver(std::move(mime));
        });
    }
    if (!m_active || !canPublishUi())
        return false;
    if (!current())
        return false;
    if (prepareSmartClipboard(displayed, false, [self, current, deliver](auto mime) {
            if (!current())
                return;
            // A cached paragraph result can arrive inside tool activation. Unwind that
            // call before publication can close the window or invalidate its recognition cache.
            QTimer::singleShot(
                0, self, [deliver, mime = std::move(mime)]() mutable { deliver(std::move(mime)); });
        }))
        return true;
    auto mime = intent == ScreenshotRecognitionCopy::Preview && content()
                    ? content()->previewClipboardMimeData()
                    : captureClipboardContent(displayed, false);
    if (!current())
        return false;
    if (!mime)
        return false;
    deliver(std::move(mime));
    return true;
}

bool ScreenshotRecognitionSessionController::copyToClipboard(
    ScreenshotRecognitionCopy intent, const ScreenshotOcrPresentation* displayed,
    std::function<void(bool)> finished, ScreenshotClipboardService::PublicationId publication) {
    auto* clipboard = QApplication::clipboard();
    if (!clipboard)
        return false;
    if (!publication)
        publication = ScreenshotClipboardService::reservePublication(clipboard);
    if (!ScreenshotClipboardService::publicationCurrent(publication))
        return false;
    const QPointer<ScreenshotRecognitionSessionController> self(this);
    const auto done = [self, publication, finished = std::move(finished)](bool success) {
        if (self && self->m_copyPublication == publication) {
            self->m_copyPublication = 0;
            if (finished)
                finished(success);
        }
    };
    const bool accepted = prepareClipboardCopy(
        intent, displayed, publication, [self, publication, done](auto mime, QString error) {
            if (!ScreenshotClipboardService::publicationCurrent(publication)) {
                done(false);
                return;
            }
            if (!mime) {
                self->notifyStatusMessage(error, true);
                done(false);
                return;
            }
            auto handle = ScreenshotClipboardService::publishMimeData(
                QApplication::clipboard(), self, std::move(mime), publication,
                [self, publication, done](const ScreenshotClipboardCommitResult& result) {
                    if (!self || self->m_copyPublication != publication)
                        return;
                    if (!result.succeeded() && !result.superseded)
                        self->notifyStatusMessage(result.errorString(), true);
                    done(result.published());
                });
            if (!handle.isValid()) {
                if (self && self->m_copyPublication == publication)
                    self->notifyStatusMessage(
                        ScreenshotClipboardCommitResult::writeFailureMessage(), true);
                done(false);
                return;
            }
            if (self && self->m_copyPublication == publication)
                self->m_clipboardCommit = std::move(handle);
            else
                handle.cancel();
        });
    if (!accepted && self && self->m_copyPublication == publication) {
        self->m_copyPublication = 0;
        if (intent != ScreenshotRecognitionCopy::SourceText)
            self->notifyStatusMessage(self->clipboardUnavailableMessage(), true);
    }
    return accepted;
}

QString ScreenshotRecognitionSessionController::clipboardUnavailableMessage() const {
    return QCoreApplication::translate("ScreenshotController",
                                       "No recognition result is available to copy");
}

void ScreenshotRecognitionSessionController::copyPendingSourceText() {
    if (m_pendingSourceCopy && hasTextResult())
        copySourceTextToClipboard(std::exchange(m_pendingSourceCopy, 0));
}

void ScreenshotRecognitionSessionController::activate(
    Mode mode, ScreenshotClipboardService::PublicationId copySourceOnReady) {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (!snow_shot::app::editionRecognitionModeAvailable(static_cast<int>(mode)))
        return;
    if (copySourceOnReady &&
        (mode != Mode::Text || !hasTarget() ||
         (!m_textCache.contains(m_target.key) &&
          (!m_recognition || !screenshotOcrImageWithinPixelLimit(m_target.image.size())))))
        return;
    cancelClipboardCopy();
    m_pendingSourceCopy = copySourceOnReady;
    if (copySourceOnReady && m_active && m_mode == Mode::Text && !editing() &&
        !showOriginalImage() && ownsContentAttachment() &&
        (hasTextResult() || m_textRequestToken)) {
        copyPendingSourceText();
        return;
    }
    const auto transition = ++m_transitionGeneration;
    m_uiPublicationEnabled = true;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (!hasTarget()) {
        if (!showStatus(tr("Unable to read the selected screenshot"), true))
            return;
        return;
    }
    if (!m_active || mode != m_mode || copySourceOnReady) {
        if (!notify(&ScreenshotRecognitionSessionController::setShowOriginalImage, false))
            return;
    }
    if (!notify(&ScreenshotRecognitionSessionController::clearTextEditingState))
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (mode != Mode::Text && m_textRenderRequestToken != 0) {
        if (m_recognition != nullptr) {
            m_recognition->cancel(m_textRenderRequestToken);
        }
        m_textRenderRequestToken = 0;
        ++m_textRenderGeneration;
    }
    m_workflowError.clear();
    m_mode = mode;
    m_active = true;
    if (!notify(&ScreenshotRecognitionSessionController::attachContent) || !lifetime ||
        transition != m_transitionGeneration)
        return;
    if (m_actions.setRecognitionVisualState) {
        if (!notifyUiCallback(m_actions.setRecognitionVisualState, true))
            return;
    }
    if (m_actions.setActiveMode) {
        if (!notifyUiCallback(m_actions.setActiveMode, static_cast<int>(mode)))
            return;
    }

    m_presentation.reset();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrContents.clear();
    m_qrCacheKey.clear();
#endif
    m_textCacheKey.clear();
    if (!notify(&ScreenshotRecognitionSessionController::clearContent))
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (m_actions.clearOcrBackground) {
        if (!notifyUiCallback(m_actions.clearOcrBackground))
            return;
    }
    if (m_textRequestToken &&
        (!notify(&ScreenshotRecognitionSessionController::updatePendingTextRendering) ||
         transition != m_transitionGeneration))
        return;
    if (mode == Mode::Text) {
        const auto cached = m_textCache.constFind(m_target.key);
        if (cached != m_textCache.cend()) {
            m_textCacheKey = m_target.key;
            if (cached->formatted) {
                m_presentation.reset();
                if (!notify(&ScreenshotRecognitionSessionController::applyFormattedText,
                            cached->formattedDocument))
                    return;
            } else {
                m_presentation = cached->presentation;
                if (!notify(&ScreenshotRecognitionSessionController::applyPresentation,
                            m_presentation, QImage{}, QRectF{}))
                    return;
                if (!notify(&ScreenshotRecognitionSessionController::startTextRender))
                    return;
            }
            if (!notify(&ScreenshotRecognitionSessionController::textResultChanged, true))
                return;
            if (!m_independentEditing && cached->editing) {
                m_editing = true;
                m_editingKey = m_target.key;
                if (!notify(&ScreenshotRecognitionSessionController::beginTextEditing))
                    return;
            }
        } else if (m_textRequestToken != 0 && m_recognition != nullptr) {
            static_cast<void>(m_recognition->reprioritize(
                m_textRequestToken, ScreenshotOcrRequestPriority::Interactive));
            if (!showRecognitionMessage())
                return;
        } else {
            if (!notify(&ScreenshotRecognitionSessionController::startTextRecognition,
                        ScreenshotOcrRequestPriority::Interactive))
                return;
        }
    } else if (mode == Mode::Qr) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        const auto cached = m_qrCache.constFind(m_target.key);
        if (cached != m_qrCache.cend()) {
            m_qrCacheKey = m_target.key;
            if (!notify(&ScreenshotRecognitionSessionController::applyQrContents, cached.value()))
                return;
        } else {
            if (!notify(&ScreenshotRecognitionSessionController::startQrRecognition))
                return;
        }
#endif
    }
    if (!updateBusyState())
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (!updateTextState() || transition != m_transitionGeneration)
        return;
    copyPendingSourceText();
}

void ScreenshotRecognitionSessionController::deactivate() {
    m_pendingSourceCopy = 0;
    cancelClipboardCopy();
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    const auto transition = ++m_transitionGeneration;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (!notify(&ScreenshotRecognitionSessionController::setShowOriginalImage, false))
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (!m_active && !ownsContentAttachment()) {
        retireContentAttachment();
        return;
    }
    if (!notify(&ScreenshotRecognitionSessionController::clearTextEditingState))
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    const bool wasActive = m_active;
    m_active = false;
    if (m_recognition != nullptr && m_textRenderRequestToken != 0) {
        m_recognition->cancel(m_textRenderRequestToken);
    }
    m_textRenderRequestToken = 0;
    ++m_textRenderGeneration;
    if (m_recognition != nullptr && m_textRequestToken != 0 && !waitingForFullTextRecognition()) {
        ++m_textGeneration;
        m_recognition->cancel(std::exchange(m_textRequestToken, 0));
    } else if (m_textRequestToken != 0) {
        if (!notify(&ScreenshotRecognitionSessionController::updatePendingTextRendering))
            return;
    }
    m_presentation.reset();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrContents.clear();
    m_qrCacheKey.clear();
#endif
    if (!notify(&ScreenshotRecognitionSessionController::clearContent))
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (m_actions.clearOcrBackground) {
        if (!notifyUiCallback(m_actions.clearOcrBackground))
            return;
    }
    if (wasActive && m_actions.setRecognitionVisualState) {
        if (!notifyUiCallback(m_actions.setRecognitionVisualState, false))
            return;
    }
    if (wasActive && m_actions.setActiveMode) {
        if (!notifyUiCallback(m_actions.setActiveMode, -1))
            return;
    }
    if (!hideRecognitionMessage())
        return;
    if (!updateBusyState())
        return;
    if (!updateTextState())
        return;
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (lifetime && transition == m_transitionGeneration)
        retireContentAttachment();
}

void ScreenshotRecognitionSessionController::invalidate() {
    if (!notify(&ScreenshotRecognitionSessionController::resetTargetState))
        return;
    m_textCache.clear();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrCache.clear();
#endif
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrResults.clear();
#endif
    m_textCacheKey.clear();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrCacheKey.clear();
#endif
    m_editingKey.clear();
    m_target = {};
    notify(&ScreenshotRecognitionSessionController::textResultChanged, false);
}

void ScreenshotRecognitionSessionController::resetTargetState() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    const auto transition = m_transitionGeneration;
    // Cancellation belongs to the outgoing attachment: publish its final busy
    // state before deactivate retires that attachment. Ordinary tool switching
    // still preserves cached background work.
    cancelOutstandingRequests();
    if (!lifetime || transition != m_transitionGeneration)
        return;
    if (!notify(&ScreenshotRecognitionSessionController::deactivate) || !lifetime || m_active)
        return;

    // Raw recognition payloads survive a target change, but editing state belongs to
    // the target that is currently visible and must not leak into another target.
    for (auto it = m_textCache.begin(); it != m_textCache.end(); ++it) {
        if (it->editingSession != nullptr) {
            if (!invokeOwned(it->editingSession, &ScreenshotOcrTextEditingSession::establishHistory,
                             it->editingSession->originalText()))
                return;
        }
        it->editing = false;
        it->defaultTransformsApplied = false;
    }
    if (!lifetime)
        return;
    ++m_textGeneration;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    ++m_qrGeneration;
#endif
    m_textCacheKey.clear();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrCacheKey.clear();
#endif
    m_editingKey.clear();
    m_target = {};
    if (!updateTextState())
        return;
}

bool ScreenshotRecognitionSessionController::active() const {
    return m_active && !detachedForCopy();
}

bool ScreenshotRecognitionSessionController::busy() const {
    return busy(Mode::Text) || busy(Mode::Qr);
}

bool ScreenshotRecognitionSessionController::busy(Mode mode) const {
    return hasPendingWork(mode);
}

bool ScreenshotRecognitionSessionController::hasPendingWork(Mode mode) const {
    switch (mode) {
    case Mode::Text:
        return m_textRequestToken != 0 ||
               (!detachedForCopy() && m_textRenderRequestToken != 0);
    case Mode::Qr:
        return m_qrRequestToken != 0;
    }
    return false;
}

ScreenshotRecognitionSessionController::Mode ScreenshotRecognitionSessionController::mode() const {
    return m_mode;
}

bool ScreenshotRecognitionSessionController::qrModeActive() const {
    return snow_shot::app::edition::qrRecognition && m_active && m_mode == Mode::Qr;
}

void ScreenshotRecognitionSessionController::undoTextEdit() {
    if (!m_active || !m_editing || m_textDocument == nullptr) {
        return;
    }
    const auto entry = m_textCache.value(m_editingKey);
    const auto session = currentEditingSession(entry);
    if (session != nullptr) {
        if (!invokeOwned(session, &ScreenshotOcrTextEditingSession::undo))
            return;
    }
}

void ScreenshotRecognitionSessionController::redoTextEdit() {
    if (!m_active || !m_editing || m_textDocument == nullptr) {
        return;
    }
    const auto entry = m_textCache.value(m_editingKey);
    const auto session = currentEditingSession(entry);
    if (session != nullptr) {
        if (!invokeOwned(session, &ScreenshotOcrTextEditingSession::redo))
            return;
    }
}

void ScreenshotRecognitionSessionController::cancelParagraphPreparations() {
    m_pendingFormatting.reset();
    ++m_formattingGeneration;
    const auto pending = std::exchange(m_paragraphPreparations, {});
    if (m_recognition)
        for (const auto& state : pending)
            if (state->token)
                m_recognition->cancel(state->token);
}

void ScreenshotRecognitionSessionController::prepareParagraphs(
    const QString& key,
    std::function<void(std::shared_ptr<ScreenshotOcrPresentation>)> completion) {
    const auto source = m_textCache.value(key).presentation;
    if (!source || key != m_target.key)
        return;
    QVector<QPolygonF> quads;
    for (const auto& line : source->lines)
        quads.push_back(line.quad);
    auto state = m_paragraphPreparations.value(key);
    if (state && (state->source != source || state->quads != quads ||
                  state->image.cacheKey() != m_target.image.cacheKey() ||
                  state->canvasRect != m_target.canvasRect)) {
        if (state->token && m_recognition)
            m_recognition->cancel(state->token);
        m_paragraphPreparations.remove(key);
        state.reset();
    }
    if (state) {
        if (state->result)
            completion(state->result);
        else
            state->waiting.push_back(std::move(completion));
        return;
    }
    state = std::make_shared<ParagraphPreparation>();
    state->source = source;
    state->image = m_target.image;
    state->canvasRect = m_target.canvasRect;
    state->quads = std::move(quads);
    state->waiting.push_back(std::move(completion));
    m_paragraphPreparations.insert(key, state);
    const QPointer<ScreenshotRecognitionSessionController> guard(this);
    auto finish = [guard, key, state](ScreenshotOcrParagraphResult result) {
        if (guard)
            guard->finishParagraphPreparation(key, state, std::move(result));
    };
    if (source->lines.size() < 2) {
        ScreenshotOcrParagraphResult result;
        if (!source->lines.isEmpty())
            result.groups = {{0}};
        finish(std::move(result));
        return;
    }
    if (m_recognition)
        state->token = m_recognition->groupParagraphs(
            {state->image, state->canvasRect, state->quads}, this, finish);
    if (guard && !state->token && !state->result)
        finishParagraphPreparation(key, state, std::nullopt);
}

void ScreenshotRecognitionSessionController::finishParagraphPreparation(
    QString key, std::shared_ptr<ParagraphPreparation> state,
    std::optional<ScreenshotOcrParagraphResult> result) {
    if (m_paragraphPreparations.value(key) != state || m_target.key != key ||
        m_textCache.value(key).presentation != state->source)
        return;
    QVector<QPolygonF> currentQuads;
    for (const auto& line : state->source->lines)
        currentQuads.push_back(line.quad);
    if (currentQuads != state->quads || m_target.image.cacheKey() != state->image.cacheKey() ||
        m_target.canvasRect != state->canvasRect) {
        m_paragraphPreparations.remove(key);
        return;
    }
    state->token = 0;
    const auto lines =
        result && result->error.isEmpty()
            ? snow_shot::presentation::mergeOcrParagraphs(state->source->lines, result->groups)
            : std::nullopt;
    const QPointer<ScreenshotRecognitionSessionController> guard(this);
    auto output = state->source;
    if (lines) {
        output = std::make_shared<ScreenshotOcrPresentation>();
        output->selection = state->source->selection;
        output->lines = *lines;
        state->result = output;
    } else {
        m_paragraphPreparations.remove(key);
        if (!showStatus(tr("Paragraph grouping is unavailable. Using the original OCR lines"),
                        false))
            return;
    }
    const auto waiting = std::exchange(state->waiting, {});
    for (const auto& callback : waiting) {
        if (!guard || guard->m_target.key != key)
            break;
        callback(output);
    }
}

bool ScreenshotRecognitionSessionController::prepareSmartClipboard(
    const ScreenshotOcrPresentation* displayedPresentation, bool copyFullTextResult,
    std::function<void(std::unique_ptr<QMimeData>)> completion) {
    if (m_mode != Mode::Text || (!copyFullTextResult && editing()))
        return false;
    const snow_shot::storage::TextRecognitionSettings settings;
    if (settings.defaultFormatting() != QStringLiteral("smart"))
        return false;
    const QString key = m_textCacheKey.isEmpty() ? m_target.key : m_textCacheKey;
    const auto entry = m_textCache.value(key);
    if (entry.formatted || !entry.presentation)
        return false;
    if (!copyFullTextResult &&
        ((displayedPresentation && displayedPresentation->hasTextSelection()) ||
         entry.presentation->hasTextSelection() ||
         (content() && content()->textSelectionClipboardMimeData())))
        return false;
    const auto transition = m_transitionGeneration;
    prepareParagraphs(key, [this, transition, punctuation = settings.defaultPunctuation(),
                            completion = std::move(completion)](auto grouped) {
        if (transition != m_transitionGeneration)
            return;
        auto mime = std::make_unique<QMimeData>();
        mime->setText(snow_shot::presentation::applyOcrTextTransforms(
            snow_shot::presentation::originalOcrText(*grouped), QStringLiteral("keep"),
            punctuation));
        completion(std::move(mime));
    });
    return true;
}

void ScreenshotRecognitionSessionController::formatEditorParagraphs(
    const std::shared_ptr<ScreenshotOcrTextEditingSession>& editor,
    std::optional<QString> initialPunctuation) {
    const auto key = m_editingKey;
    const auto generation = ++m_formattingGeneration;
    m_pendingFormatting = PendingFormatting{generation, editor->document()->revision(), editor};
    prepareParagraphs(key, [this, key, editor, generation,
                            punctuation = std::move(initialPunctuation)](const auto& grouped) {
        if (!m_pendingFormatting || m_pendingFormatting->generation != generation)
            return;
        const auto pending = std::exchange(m_pendingFormatting, std::nullopt);
        if (!m_editing || key != m_editingKey ||
            editor->document()->revision() != pending->revision)
            return;
        const auto text = snow_shot::presentation::originalOcrText(*grouped);
        const bool alive =
            punctuation
                ? invokeOwned(editor, &ScreenshotOcrTextEditingSession::applyInitialTransforms,
                              QStringLiteral("smart"), *punctuation, text)
                : invokeOwned(editor, &ScreenshotOcrTextEditingSession::setFormatting,
                              QStringLiteral("smart"), text);
        if (alive)
            updateTextState();
    });
}

void ScreenshotRecognitionSessionController::beginTextEditing() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (!m_active || m_mode != Mode::Text || !hasTextResult()) {
        return;
    }
    m_editing = true;
    m_editingKey = m_textCacheKey.isEmpty() ? m_target.key : m_textCacheKey;
    auto it = m_textCache.find(m_editingKey);
    std::shared_ptr<QTextDocument> documentOwner;
    if (it != m_textCache.end()) {
        it->editing = true;
        if (!it->formatted && !it->defaultTransformsApplied && it->editingSession != nullptr) {
            it->defaultTransformsApplied = true;
            const snow_shot::storage::TextRecognitionSettings settings;
            const QString formatting = settings.defaultFormatting();
            const auto session = it->editingSession;
            if (!invokeOwned(session, &ScreenshotOcrTextEditingSession::applyInitialTransforms,
                             formatting == QStringLiteral("smart") ? QStringLiteral("keep")
                                                                   : formatting,
                             formatting == QStringLiteral("smart") ? QString{}
                                                                   : settings.defaultPunctuation(),
                             QString{}))
                return;
            if (formatting == QStringLiteral("smart") && it->presentation) {
                formatEditorParagraphs(session, settings.defaultPunctuation());
                if (!lifetime)
                    return;
            }
        }
        m_textDocument = it->editingSession != nullptr ? it->editingSession->document() : nullptr;
        if (it->editingSession)
            documentOwner = {it->editingSession, m_textDocument.data()};
    }
    if (content() != nullptr && m_textDocument != nullptr) {
        if (m_actions.clearOcrBackground) {
            if (!notifyUiCallback(m_actions.clearOcrBackground))
                return;
        }
        m_displayedPresentation.reset();
        content()->clearOcrPresentation();
        content()->showTextEditor(std::move(documentOwner));
        if (!lifetime)
            return;
    }
    if (!notify(&ScreenshotRecognitionSessionController::textEditingChanged, true))
        return;
    if (!updateTextState())
        return;
}

void ScreenshotRecognitionSessionController::toggleTextEditing() {
    if (m_editing)
        endTextEditing();
    else
        beginTextEditing();
}

void ScreenshotRecognitionSessionController::synchronizeUiState() const {
    if (!updateBusyState())
        return;
    if (m_actions.setShowOriginalImage) {
        if (!notifyUiCallback(m_actions.setShowOriginalImage, m_showOriginalImage))
            return;
    }
    if (m_active && m_actions.setActiveMode) {
        if (!notifyUiCallback(m_actions.setActiveMode, static_cast<int>(m_mode)))
            return;
    }
    updateTextState();
}

void ScreenshotRecognitionSessionController::endTextEditing() {
    if (m_editing)
        restoreSourceTextPresentation();
}

void ScreenshotRecognitionSessionController::restoreSourceTextPresentation() {
    if (!hasTextResult())
        return;
    auto it = m_textCache.find(m_editingKey);
    if (it != m_textCache.end())
        it->editing = false;
    m_editing = false;
    m_editingKey.clear();
    m_textDocument = nullptr;
    if (content() != nullptr)
        content()->hideTextEditor();
    const auto entry = m_textCache.value(m_textCacheKey);
    if (entry.formatted) {
        if (!notify(&ScreenshotRecognitionSessionController::applyFormattedText,
                    entry.formattedDocument))
            return;
    } else {
        if (!notify(&ScreenshotRecognitionSessionController::applyPresentation, entry.presentation,
                    QImage{}, QRectF{}))
            return;
        if (!notify(&ScreenshotRecognitionSessionController::startTextRender))
            return;
    }
    if (!notify(&ScreenshotRecognitionSessionController::textEditingChanged, false))
        return;
    updateTextState();
}

void ScreenshotRecognitionSessionController::resetTextEditing() {
    if (m_editing) {
        auto it = m_textCache.find(m_editingKey);
        if (it != m_textCache.end() && it->editingSession != nullptr) {
            it->editingSession->clearTransforms();
            if (!invokeOwned(it->editingSession, &ScreenshotOcrTextEditingSession::replaceText,
                             it->editingSession->originalText()))
                return;
        }
    }
    if (!updateTextState())
        return;
}

void ScreenshotRecognitionSessionController::applyTextFormatting(const QString& value) {
    if (!m_editing) {
        if (!notify(&ScreenshotRecognitionSessionController::beginTextEditing))
            return;
    }
    const auto entry = m_textCache.value(m_editingKey);
    const auto session = currentEditingSession(entry);
    if (session != nullptr) {
        if (value == QStringLiteral("smart") && entry.presentation) {
            formatEditorParagraphs(session, std::nullopt);
            return;
        }
        ++m_formattingGeneration;
        m_pendingFormatting.reset();
        if (!invokeOwned(session, &ScreenshotOcrTextEditingSession::setFormatting, value,
                         session->text()))
            return;
        if (!updateTextState())
            return;
    }
}

void ScreenshotRecognitionSessionController::applyTextPunctuation(const QString& value) {
    if (!m_editing) {
        if (!notify(&ScreenshotRecognitionSessionController::beginTextEditing))
            return;
    }
    const auto entry = m_textCache.value(m_editingKey);
    const auto session = currentEditingSession(entry);
    if (session != nullptr) {
        if (!invokeOwned(session, &ScreenshotOcrTextEditingSession::setPunctuation, value))
            return;
        if (!updateTextState())
            return;
    }
}

bool ScreenshotRecognitionSessionController::editing() const {
    return m_editing;
}

void ScreenshotRecognitionSessionController::setShowOriginalImage(bool show) {
    show = show && m_active;
    if (m_showOriginalImage == show) {
        return;
    }
    m_showOriginalImage = show;
    if (content() != nullptr) {
        content()->setShowOriginalImage(show);
    }
    if (m_actions.setShowOriginalImage) {
        if (!notifyUiCallback(m_actions.setShowOriginalImage, show))
            return;
    }
}

bool ScreenshotRecognitionSessionController::originalImageVisible() const {
    return m_active && m_mode == Mode::Text && !editing() && !m_showOriginalImage;
}

std::optional<ScreenshotRecognitionImageSnapshot>
ScreenshotRecognitionSessionController::imageExportSnapshot(
    QImage image, const QRectF& canvasRect, QImage filteredImage,
    const QRectF& filteredCanvasRect) const {
    const auto* view = content();
    if (!view || !originalImageVisible() ||
        !snow_shot::storage::TextRecognitionSettings().saveRecognitionResultAsImage())
        return std::nullopt;

    auto snapshot = view->imageSnapshot(std::move(image), canvasRect, std::move(filteredImage),
                                        filteredCanvasRect);
    if (snapshot)
        snapshot->displayedBackgroundOnly = true;
    return snapshot;
}

bool ScreenshotRecognitionSessionController::hasTextResult() const {
    const QString key = m_textCacheKey.isEmpty() ? m_target.key : m_textCacheKey;
    return !key.isEmpty() && m_textCache.contains(key);
}

QString ScreenshotRecognitionSessionController::textDraft() const {
    const QString key = m_editingKey.isEmpty() ? m_textCacheKey : m_editingKey;
    const auto entry = m_textCache.value(key);
    const auto session = currentEditingSession(entry);
    return session != nullptr ? session->text() : QString{};
}

QString ScreenshotRecognitionSessionController::sourceTextDraft() const {
    const QString key = m_editingKey.isEmpty() ? m_textCacheKey : m_editingKey;
    const auto session = m_textCache.value(key).editingSession;
    return session != nullptr ? session->text() : QString{};
}

QString ScreenshotRecognitionSessionController::originalText() const {
    const QString key = m_editingKey.isEmpty() ? m_textCacheKey : m_editingKey;
    const auto session = m_textCache.value(key).editingSession;
    return session != nullptr ? session->originalText() : QString{};
}

std::optional<ScreenshotRecognitionFileSnapshot>
ScreenshotRecognitionSessionController::fileExportSnapshot() {
    if (!m_active)
        return std::nullopt;
    if (m_mode == Mode::Qr) {
        const QString contents = m_qrContents.join(QLatin1Char('\n'));
        return ScreenshotRecognitionFileSnapshot{ScreenshotRecognitionFileKind::Qr, contents};
    }
    if (m_mode == Mode::Text) {
        const QString contents = textDraft().isEmpty() ? originalText() : textDraft();
        return ScreenshotRecognitionFileSnapshot{ScreenshotRecognitionFileKind::Text, contents};
    }
    return std::nullopt;
}


std::unique_ptr<QMimeData> ScreenshotRecognitionSessionController::recognitionClipboardMimeData(
    const ScreenshotOcrPresentation* displayedPresentation, bool copyFullTextResult) {
    return captureClipboardContent(displayedPresentation, copyFullTextResult);
}

std::unique_ptr<QMimeData> ScreenshotRecognitionSessionController::captureClipboardContent(
    const ScreenshotOcrPresentation* displayedPresentation, bool copyFullTextResult) {
    if (m_attachmentToken && !ownsContentAttachment())
        return {};
    // Result widgets own their text selections. Resolve those before falling
    // back to complete cached results; conversion Copy above intentionally exports source.
    if (!copyFullTextResult && m_active && content()) {
        if (auto selected = content()->textSelectionClipboardMimeData())
            return selected;
    }
    auto mimeData = std::make_unique<QMimeData>();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_mode == Mode::Qr) {
        if (m_qrCacheKey.isEmpty() || !m_qrCache.contains(m_qrCacheKey)) {
            return {};
        }
        mimeData->setText(m_qrContents.join(QLatin1Char('\n')));
        return mimeData;
    }
#endif
    if (!copyFullTextResult && editing()) {
        if (!hasTextResult())
            return {};
        mimeData->setText(textDraft());
        return mimeData;
    }
    if (displayedPresentation == nullptr && !hasTextResult())
        return {};

    const QString key = m_textCacheKey.isEmpty() ? m_target.key : m_textCacheKey;
    const auto entry = m_textCache.value(key);
    const auto* presentation =
        displayedPresentation != nullptr ? displayedPresentation : entry.presentation.get();
    if (!copyFullTextResult && presentation != nullptr && presentation->hasTextSelection()) {
        mimeData->setText(presentation->selectedText());
    } else if (entry.formatted) {
        mimeData->setText(displayedPresentation == nullptr
                              ? originalText()
                              : snow_shot::presentation::originalOcrText(*displayedPresentation));
    } else {
        const snow_shot::storage::TextRecognitionSettings settings;
        const auto prepared = m_paragraphPreparations.value(key);
        const auto* copySource = settings.defaultFormatting() == QStringLiteral("smart") &&
                                         prepared && prepared->result &&
                                         prepared->source == entry.presentation
                                     ? prepared->result.get()
                                     : presentation;
        mimeData->setText(snow_shot::presentation::applyOcrTextTransforms(
            copySource ? snow_shot::presentation::originalOcrText(*copySource) : originalText(),
            settings.defaultFormatting(), settings.defaultPunctuation()));
    }
    return mimeData;
}

void ScreenshotRecognitionSessionController::setTextDraft(const QString& text) {
    const QString key = m_editingKey.isEmpty() ? m_textCacheKey : m_editingKey;
    auto it = m_textCache.find(key);
    if (it == m_textCache.end()) {
        return;
    }
    const auto session = currentEditingSession(*it);
    if (session != nullptr) {
        if (!invokeOwned(session, &ScreenshotOcrTextEditingSession::replaceText, text))
            return;
    }
}

void ScreenshotRecognitionSessionController::startTextRecognition(
    ScreenshotOcrRequestPriority priority) {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (!hasTarget() || m_recognition == nullptr || m_textRequestToken != 0 ||
        !screenshotOcrImageWithinPixelLimit(m_target.image.size())) {
        if (m_active && hasTarget() && !screenshotOcrImageWithinPixelLimit(m_target.image.size())) {
            if (!showStatus(tr("Text recognition is unavailable for screenshots larger than 4K"),
                            false))
                return;
        }
        return;
    }
    const quint64 generation = ++m_textGeneration;
    const QString key = m_target.key;
    if (m_active && m_mode == Mode::Text && !showRecognitionMessage())
        return;
    ScreenshotOcrRequest request;
    request.image = m_target.image;
    request.canvasRect = m_target.canvasRect;
    request.priority = priority;
    request.rendering = recognitionRendering();
    request.backgroundFill = request.rendersBackground() && backgroundFillEnabled();
    if (!lifetime)
        return;
    if (request.rendersBackground() && m_actions.ocrBackgroundColor) {
        const auto backgroundColor = m_actions.ocrBackgroundColor;
        request.backgroundColor = backgroundColor();
        if (!lifetime)
            return;
    }
    const auto callbackCompleted = std::make_shared<bool>(false);
    const auto token = m_recognition->recognize(
        std::move(request), this,
        [this, lifetime, generation, key,
         callbackCompleted](ScreenshotOcrRecognitionResult output) {
            *callbackCompleted = true;
            if (!lifetime)
                return;
            if (generation == m_textGeneration) {
                m_textRequestToken = 0;
            }
            if (!notify(&ScreenshotRecognitionSessionController::handleTextOutput, generation, key,
                        std::move(output)))
                return;
        });
    if (!lifetime || generation != m_textGeneration)
        return;
    m_textRequestToken = *callbackCompleted ? 0 : token;
    if (!updateBusyState())
        return;
    if (m_textRequestToken == 0 && !*callbackCompleted) {
        m_pendingSourceCopy = 0;
        const QString error = tr("Text recognition request could not be prepared");
        if (waitingForFullTextRecognition()) {
            if (!m_copyJob->finish({ActionOutcome::Failed, error}))
                return;
        } else if (m_active) {
            if (!showStatus(error, true))
                return;
        }
        if (!hideRecognitionMessage())
            return;
    }
}

void ScreenshotRecognitionSessionController::suspendTextPresentation() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (m_recognition && m_textRequestToken)
        m_recognition->setRendering(m_textRequestToken, ScreenshotOcrRendering::None);
    if (!lifetime)
        return;
    ++m_textRenderGeneration;
    const auto token = std::exchange(m_textRenderRequestToken, 0);
    if (token && m_recognition)
        m_recognition->cancel(token);
}

void ScreenshotRecognitionSessionController::renderTextBackground() {
    if (m_active && m_mode == Mode::Text) {
        if (!notify(&ScreenshotRecognitionSessionController::startTextRender))
            return;
    }
}

void ScreenshotRecognitionSessionController::startTextRender() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (!m_active || m_mode != Mode::Text || !hasTarget() || m_recognition == nullptr ||
        editing() || m_presentation == nullptr ||
        (!m_actions.applyOcrBackgroundImage && !m_actions.applyOcrPresentation && !content())) {
        return;
    }
    if (m_textRenderRequestToken != 0) {
        m_recognition->cancel(m_textRenderRequestToken);
        m_textRenderRequestToken = 0;
    }
    const quint64 generation = ++m_textRenderGeneration;
    const QString key = m_target.key;
    const auto presentation = m_presentation;
    ScreenshotOcrRequest request;
    request.image = m_target.image;
    request.canvasRect = m_target.canvasRect;
    request.priority = ScreenshotOcrRequestPriority::Interactive;
    request.presentation = presentation;
    if (m_actions.applyOcrBackgroundImage)
        request.rendering = ScreenshotOcrRendering::TextAndBackground;
    request.prepareVisualColors = true;
    request.backgroundFill = backgroundFillEnabled();
    const auto backgroundColor = m_actions.ocrBackgroundColor;
    request.backgroundColor = backgroundColor ? backgroundColor() : QColor();
    if (!lifetime)
        return;
    if (m_actions.prepareOcrRenderRequest) {
        const auto prepare = m_actions.prepareOcrRenderRequest;
        prepare(request);
        if (!lifetime)
            return;
    }
    if (generation != m_textRenderGeneration || presentation != m_presentation || !m_recognition)
        return;
    // Laid-out text and selection stay on the GUI thread. A transformed host still samples
    // colors in the original image's pixel space.
    if (request.presentation != presentation ||
        request.image.cacheKey() != m_target.image.cacheKey() ||
        request.canvasRect != m_target.canvasRect) {
        request.colorSource =
            ScreenshotOcrColorSource{m_target.image, m_target.canvasRect,
                                     std::make_shared<ScreenshotOcrPresentation>(*presentation)};
    }
    if (request.presentation)
        request.presentation = std::make_shared<ScreenshotOcrPresentation>(*request.presentation);
    const auto callbackCompleted = std::make_shared<bool>(false);
    const bool expectsBackground = request.rendersBackground();
    const auto token = m_recognition->render(
        std::move(request), this,
        [this, generation, key, presentation, expectsBackground,
         callbackCompleted](ScreenshotOcrRecognitionResult output) {
            *callbackCompleted = true;
            if (generation == m_textRenderGeneration) {
                m_textRenderRequestToken = 0;
            }
            const QPointer<ScreenshotRecognitionSessionController> guard(this);
            const bool current = generation == m_textRenderGeneration && key == m_target.key &&
                                 m_presentation == presentation && m_active &&
                                 m_mode == Mode::Text && !editing();
            if (!current) {
                updateBusyState();
                return;
            }
            // Color-only requests intentionally return no image. For a background refresh,
            // the existing pixels and their contrast must survive a failed render together.
            if (!output.error.isEmpty() || (expectsBackground && output.filteredImage.isNull())) {
                if (updateBusyState())
                    hideRecognitionMessage();
                return;
            }
            QVector<int> changedLines;
            if (output.presentation &&
                presentation->applyPreparedColors(*output.presentation, &changedLines)) {
                if (m_actions.applyOcrColors) {
                    if (!notifyUiCallback(m_actions.applyOcrColors, std::cref(*presentation)))
                        return;
                } else if (auto* window = content()) {
                    window->updateOcrColors(changedLines);
                }
                if (!guard || generation != m_textRenderGeneration ||
                    m_presentation != presentation)
                    return;
            }
            if (expectsBackground && m_actions.applyOcrBackgroundImage) {
                if (!notifyUiCallback(m_actions.applyOcrBackgroundImage, m_presentation,
                                      std::move(output.filteredImage),
                                      output.filteredImageCanvasRect))
                    return;
            }
            if (!updateBusyState())
                return;
            hideRecognitionMessage();
        });
    if (!lifetime)
        return;
    m_textRenderRequestToken = token;
    if (*callbackCompleted) {
        m_textRenderRequestToken = 0;
    }
    if (!updateBusyState())
        return;
    notify(&ScreenshotRecognitionSessionController::recognitionResultsChanged);
}

void ScreenshotRecognitionSessionController::cancelQrRecognition() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    ++m_qrGeneration;
    const auto token = std::exchange(m_qrRequestToken, 0);
    if (m_qrRecognition) {
        m_qrRecognition->endRecognitionSession(this);
        if (token)
            m_qrRecognition->cancel(token);
    }
#endif
}

void ScreenshotRecognitionSessionController::startQrRecognition() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (!hasTarget() || m_qrRecognition == nullptr || m_qrRequestToken != 0 ||
        !screenshotOcrImageWithinPixelLimit(m_target.image.size())) {
        if (m_qrRecognition == nullptr) {
            if (!showStatus(tr("Barcode recognition service is unavailable"), true))
                return;
        }
        return;
    }
    const quint64 generation = ++m_qrGeneration;
    const QString key = m_target.key;
    if (!showRecognitionMessage())
        return;
    const auto callbackCompleted = std::make_shared<bool>(false);
    const auto token = m_qrRecognition->recognizeForSession(
        m_target.image, this,
        [this, generation, key, callbackCompleted](ScreenshotQrRecognitionResult result) {
            *callbackCompleted = true;
            if (generation == m_qrGeneration) {
                m_qrRequestToken = 0;
            }
            handleQrOutput(generation, key, std::move(result));
        });
    if (!lifetime)
        return;
    m_qrRequestToken = token;
    if (*callbackCompleted) {
        m_qrRequestToken = 0;
    }
    if (!updateBusyState())
        return;
    if (m_qrRequestToken == 0 && !*callbackCompleted) {
        if (!showStatus(tr("Barcode recognition request could not be prepared"), true))
            return;
        if (!hideRecognitionMessage())
            return;
    }
#endif
}

bool ScreenshotRecognitionSessionController::retirePreviousTextResult() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    const auto generation = m_textGeneration;
    const auto transition = m_transitionGeneration;
    cancelParagraphPreparations();
    if (!lifetime || generation != m_textGeneration)
        return false;
    if (!notify(&ScreenshotRecognitionSessionController::clearTextEditingState) ||
        generation != m_textGeneration || transition != m_transitionGeneration)
        return false;
    m_textCache.remove(m_target.key);
    m_presentation.reset();
    return true;
}

void ScreenshotRecognitionSessionController::handleTextOutput(
    quint64 generation, const QString& key, ScreenshotOcrRecognitionResult output) {
    if (generation != m_textGeneration || key != m_target.key) {
        return;
    }

    if (!output.error.isEmpty() || output.presentation == nullptr) {
        m_pendingSourceCopy = 0;
        const QString error = output.error.isEmpty() ? tr("Text recognition failed") : output.error;
        if (waitingForFullTextRecognition()) {
            if (!m_copyJob->finish({ActionOutcome::Failed, error}))
                return;
        } else if (m_mode == Mode::Text && (m_active || detachedForCopy())) {
            if (!showStatus(error, true))
                return;
        }
        if (!hideRecognitionMessage())
            return;
        if (!updateBusyState())
            return;
        return;
    }
    QImage filteredImage = std::move(output.filteredImage);
    if (backgroundFillEnabled() != output.presentation->solidBackgroundFill) {
        // An already-running render may complete after the fill preference changes.
        filteredImage = {};
    }
    QRectF filteredImageCanvasRect = output.filteredImageCanvasRect;
    m_textCache.insert(key, makeTextCacheEntry(std::move(output)));
    if (m_active && m_mode == Mode::Text) {
        m_textCacheKey = key;
        m_presentation = m_textCache.value(key).presentation;
        if (!notify(&ScreenshotRecognitionSessionController::applyPresentation, m_presentation,
                    filteredImage, filteredImageCanvasRect))
            return;
        if (filteredImage.isNull()) {
            if (!notify(&ScreenshotRecognitionSessionController::startTextRender))
                return;
        }
        if (!notify(&ScreenshotRecognitionSessionController::textResultChanged, true))
            return;
    }
    if (!hideRecognitionMessage())
        return;
    if (!updateBusyState())
        return;
    if (!updateTextState())
        return;
    if (!notify(&ScreenshotRecognitionSessionController::recognitionResultsChanged))
        return;
    if (generation == m_textGeneration && key == m_target.key) {
        if (!notify(&ScreenshotRecognitionSessionController::copyPendingSourceText))
            return;
        if (waitingForFullTextRecognition())
            m_copyJob->prepareText();
    }
}

void ScreenshotRecognitionSessionController::handleQrOutput(quint64 generation, const QString& key,
                                                            ScreenshotQrRecognitionResult result) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (generation != m_qrGeneration || key != m_target.key)
        return;
    if (!result.error.isEmpty()) {
        if (m_active && m_mode == Mode::Qr) {
            if (!showStatus(result.error, true))
                return;
        }
        if (!hideRecognitionMessage())
            return;
        updateBusyState();
        return;
    }
    m_qrCache.insert(key, result.contents);
    m_qrResults.insert(key, result);
    if (m_active && m_mode == Mode::Qr) {
        m_qrCacheKey = key;
        if (!notify(&ScreenshotRecognitionSessionController::applyQrContents, result.contents))
            return;
        if (result.contents.isEmpty() &&
            !showStatus(tr("No barcode was recognized"), false))
            return;
    }
    if (!hideRecognitionMessage())
        return;
    if (!updateBusyState())
        return;
    notify(&ScreenshotRecognitionSessionController::recognitionResultsChanged);
#else
    Q_UNUSED(generation)
    Q_UNUSED(key)
    Q_UNUSED(result)
#endif
}
bool ScreenshotRecognitionSessionController::ownsContentAttachment() const {
    return m_content && m_content->ownsAttachment(this, m_attachmentToken);
}

bool ScreenshotRecognitionSessionController::canPublishUi() const {
    return !m_destroying && m_uiPublicationEnabled &&
           (!m_actions.isCurrentSession || m_actions.isCurrentSession()) &&
           (m_attachmentToken ? ownsContentAttachment() : m_content == nullptr);
}

void ScreenshotRecognitionSessionController::retireContentAttachment() {
    m_displayedPresentation.reset();
    m_pendingSourceCopy = 0;
    cancelClipboardCopy();
    ++m_transitionGeneration;
    m_uiPublicationEnabled = false;
    QObject::disconnect(m_recognitionRetryConnection);
    m_recognitionRetryConnection = {};
    if (m_content)
        m_content->detachSession(this, m_attachmentToken);
    m_attachmentToken = 0;
}

void ScreenshotRecognitionSessionController::attachContent() {
    if (!m_active || (m_actions.isCurrentSession && !m_actions.isCurrentSession()))
        return;
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    const auto generation = m_transitionGeneration;
    if (!m_content && m_actions.ensureContent) {
        const auto create = m_actions.ensureContent;
        const QPointer<ScreenshotRecognitionWindow> created = create();
        if (!lifetime || generation != m_transitionGeneration || !m_active)
            return;
        if (m_actions.isCurrentSession && !m_actions.isCurrentSession())
            return;
        m_content = created;
    }
    if (!m_content)
        return;
    {
        QObject::disconnect(m_recognitionRetryConnection);
        const QPointer<ScreenshotRecognitionSessionController> session(this);
        const QPointer<ScreenshotRecognitionWindow> view = m_content;
        const auto token = view->attachSession(
            this,
            {[session](ScreenshotRecognitionCopy intent, const ScreenshotOcrPresentation* displayed,
                       std::function<void()> onCopied) {
                 if (!session || !session->ownsContentAttachment())
                     return false;
                 if (const auto request = session->m_actions.requestCopy)
                     return request(intent);
                 return session->copyToClipboard(intent, displayed,
                                                 [onCopied = std::move(onCopied)](bool success) {
                                                     if (success && onCopied)
                                                         onCopied();
                                                 });
             },
             [session] {
                 if (session)
                     session->cancelClipboardCopy();
             },
             {}});
        if (!session || !view || generation != session->m_transitionGeneration ||
            !view->ownsAttachment(session, token))
            return;
        m_attachmentToken = token;
        m_recognitionRetryConnection =
            connect(view, &ScreenshotRecognitionWindow::recognitionRetryRequested, this,
                    [session, view, token] {
                        if (session && view && view->ownsAttachment(session, token))
                            session->retryRecognition();
                    });
    }
    m_uiPublicationEnabled = true;
    content()->setShowOriginalImage(m_showOriginalImage);
    if (!lifetime || generation != m_transitionGeneration)
        return;
    if (!notify(&ScreenshotRecognitionSessionController::updateTextHighlighting))
        return;
    ensureContent();
}

void ScreenshotRecognitionSessionController::ensureContent() {
    // Background completions may publish to an existing attachment, never acquire one.
    notify(&ScreenshotRecognitionSessionController::updateOriginalImagePreview);
}

void ScreenshotRecognitionSessionController::updateTextHighlighting() const {
    if (content() != nullptr) {
        content()->setTextHighlighting(
            snow_shot::storage::TextRecognitionSettings().showTextHighlighting(),
            snow_shot::storage::ScreenshotUiSettings().selectionMaskColor());
    }
}

void ScreenshotRecognitionSessionController::clearContent() {
    m_displayedPresentation.reset();
    const QPointer<ScreenshotRecognitionSessionController> session(this);
    const QPointer<ScreenshotRecognitionWindow> view = content();
    const auto token = m_attachmentToken;
    const auto generation = m_transitionGeneration;
    const auto clear = [session, view, token, generation](auto method, auto... arguments) {
        if (session && view && session->m_transitionGeneration == generation &&
            view->ownsAttachment(session, token))
            (view.data()->*method)(arguments...);
    };
    clear(&ScreenshotRecognitionWindow::clearRecognitionError);
    clear(&ScreenshotRecognitionWindow::clearOcrPresentation);
    clear(&ScreenshotRecognitionWindow::clearFormattedText);
    clear(&ScreenshotRecognitionWindow::clearQrContents);
}

void ScreenshotRecognitionSessionController::applyPresentation(
    const std::shared_ptr<ScreenshotOcrPresentation>& presentation, QImage filteredImage,
    QRectF filteredImageCanvasRect) {
    m_presentation = presentation;
    if (!notify(&ScreenshotRecognitionSessionController::ensureContent))
        return;
    if (presentation && presentation->solidBackgroundFill && !backgroundFillEnabled()) {
        prepareScreenshotOcrFillColors(*presentation, {}, {}, false);
    }
    const auto publish = [this, presentation, apply = m_actions.applyOcrPresentation] {
        auto* view = content();
        if (!view && !apply)
            return;
        if (view)
            view->setOcrCopyDefaultsEnabled(true);
        m_displayedPresentation = presentation;
        if (apply)
            apply(presentation);
        else
            view->setOcrPresentation(presentation);
    };
    if (!notifyUiCallback(publish))
        return;
    if (m_actions.applyOcrBackground) {
        if (!notifyUiCallback(m_actions.applyOcrBackground, presentation))
            return;
    }
    if (!filteredImage.isNull() && m_actions.applyOcrBackgroundImage) {
        if (!notifyUiCallback(m_actions.applyOcrBackgroundImage, presentation,
                              std::move(filteredImage), filteredImageCanvasRect))
            return;
    }
}

void ScreenshotRecognitionSessionController::applyQrContents(const QStringList& contents) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrContents = contents;
    if (!notify(&ScreenshotRecognitionSessionController::ensureContent))
        return;
    if (content() != nullptr)
        content()->showQrContents(contents);
#else
    Q_UNUSED(contents)
#endif
}

void ScreenshotRecognitionSessionController::handleTextDocumentChanged(const QString& key) {
    auto it = m_textCache.find(key);
    if (it == m_textCache.end() || it->editingSession == nullptr) {
        return;
    }
    const auto session = it->editingSession;
    session->recordCurrentText();
    if (key == (m_editingKey.isEmpty() ? m_textCacheKey : m_editingKey)) {
        if (!notify(&ScreenshotRecognitionSessionController::textDraftChanged, session->text()))
            return;
    }
    if (!updateTextState())
        return;
}

ScreenshotOcrRendering ScreenshotRecognitionSessionController::recognitionRendering() const {
    if (detachedForCopy())
        return ScreenshotOcrRendering::None;
    // Prefetches and pinned windows can reuse the ink colors when the text is displayed.
    if (!m_active || m_mode != Mode::Text)
        return ScreenshotOcrRendering::Text;
    const auto renderInWorker = m_actions.renderRecognitionInWorker;
    return m_actions.applyOcrBackgroundImage && (!renderInWorker || renderInWorker())
               ? ScreenshotOcrRendering::TextAndBackground
               : ScreenshotOcrRendering::Text;
}

void ScreenshotRecognitionSessionController::updatePendingTextRendering() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    if (m_recognition == nullptr || m_textRequestToken == 0) {
        return;
    }
    const auto rendering = recognitionRendering();
    if (!lifetime)
        return;
    const bool shouldRender = rendering == ScreenshotOcrRendering::TextAndBackground;
    const auto getBackgroundColor = m_actions.ocrBackgroundColor;
    const QColor backgroundColor =
        shouldRender && getBackgroundColor ? getBackgroundColor() : QColor();
    if (!lifetime)
        return;
    static_cast<void>(m_recognition->setRendering(m_textRequestToken, rendering, backgroundColor,
                                                  shouldRender && backgroundFillEnabled()));
}

void ScreenshotRecognitionSessionController::applyFormattedText(
    const std::shared_ptr<QTextDocument>& document) {
    if (!notify(&ScreenshotRecognitionSessionController::ensureContent))
        return;
    if (m_actions.applyFormattedText) {
        if (!notifyUiCallback(m_actions.applyFormattedText, document))
            return;
    } else if (content() != nullptr) {
        content()->showFormattedText(document);
    }
}

void ScreenshotRecognitionSessionController::clearTextEditingState() {
    m_pendingFormatting.reset();
    ++m_formattingGeneration;
    for (auto it = m_textCache.begin(); it != m_textCache.end(); ++it) {
        it->editing = false;
    }
    m_editing = false;
    m_editingKey.clear();
    m_textDocument = nullptr;
    if (content() != nullptr) {
        content()->hideTextEditor();
    }
    notify(&ScreenshotRecognitionSessionController::textEditingChanged, false);
}

ScreenshotRecognitionProgress ScreenshotRecognitionSessionController::recognitionProgress() const {
    ScreenshotRecognitionProgress progress;
    progress.ocr = busy(Mode::Text);
    progress.qr = busy(Mode::Qr);
    return progress;
}
bool ScreenshotRecognitionSessionController::publishRecognitionProgress() const {
    return !m_actions.setRecognitionProgress ||
           notifyUiCallback(m_actions.setRecognitionProgress, recognitionProgress());
}

bool ScreenshotRecognitionSessionController::updateBusyState() const {
    return notify(&ScreenshotRecognitionSessionController::workflowStateChanged) &&
           publishRecognitionProgress();
}

bool ScreenshotRecognitionSessionController::updateTextState() const {
    if (!notify(&ScreenshotRecognitionSessionController::updateOriginalImagePreview))
        return false;
    if (!notify(&ScreenshotRecognitionSessionController::workflowStateChanged))
        return false;
    if (m_actions.setRecognitionTextState) {
        ScreenshotRecognitionTextState text;
        using TextMode = ScreenshotRecognitionTextState::Mode;
        text.available = hasTextResult() && m_active && m_mode == Mode::Text;
        text.canChangeModel = false;
        if (text.available && editing())
            text.mode = TextMode::Editing;
        const auto entry = m_textCache.constFind(m_editingKey);
        if (text.available && text.editing() && entry != m_textCache.cend()) {
            if (const auto editor = currentEditingSession(*entry)) {
                text.formatting = editor->formatting();
                text.punctuation = editor->punctuation();
                text.canUndo = editor->canUndo();
                text.canRedo = editor->canRedo();
                text.canReset = editor->canUndo() || editor->canRedo();
            }
        }
        if (!notifyUiCallback(m_actions.setRecognitionTextState, text))
            return false;
    }
    return true;
}
void ScreenshotRecognitionSessionController::updateOriginalImagePreview() const {
    const QPointer<const ScreenshotRecognitionSessionController> session(this);
    const QPointer<ScreenshotRecognitionWindow> view = content();
    if (!view) {
        return;
    }
    const auto token = m_attachmentToken;
    const auto generation = m_transitionGeneration;
    const auto publish = [session, view, token, generation](auto method, auto... arguments) {
        if (session && view && session->m_transitionGeneration == generation &&
            view->ownsAttachment(session, token))
            (view.data()->*method)(arguments...);
    };
    const bool showSource = m_active && m_mode == Mode::Text;
    const QImage source = showSource ? m_target.image : QImage{};
    const QRectF canvasRect = showSource ? m_target.canvasRect : QRectF{};
    const bool originalPreview =
        showSource && !m_independentEditing &&
        snow_shot::storage::TextRecognitionSettings().showOriginalImagePreview();
    if (!showSource) {
        publish(&ScreenshotRecognitionWindow::setOriginalImagePreviewEnabled, false, false);
        publish(&ScreenshotRecognitionWindow::setOriginalImagePreviewSource, source, canvasRect);
        return;
    }
    // The default image describes the screenshot selection. Embedded hosts can
    // provide their displayed image and viewport mapping without replacing it.
    publish(&ScreenshotRecognitionWindow::setOriginalImagePreviewSource, source, canvasRect);
    publish(&ScreenshotRecognitionWindow::setOriginalImagePreviewEnabled, originalPreview, false);
}

QString ScreenshotRecognitionSessionController::recognitionMessage() const {
    switch (m_mode) {
    case Mode::Text:
        return tr("Recognizing text");
    case Mode::Qr:
        return tr("Recognizing barcode");
    }
    Q_UNREACHABLE();
}
bool ScreenshotRecognitionSessionController::showRecognitionMessage() const {
    if (m_destroying || (m_mode == Mode::Text && waitingForFullTextRecognition()))
        return true;
    const QString message = recognitionMessage();
    if (m_actions.showRecognition) {
        return notifyUiCallback(m_actions.showRecognition, message);
    } else if (m_actions.showStatus) {
        return notifyUiCallback(m_actions.showStatus, message, false);
    }
    return true;
}

bool ScreenshotRecognitionSessionController::hideRecognitionMessage() const {
    if (m_destroying)
        return true;
    if ((!m_active || !busy()) && m_actions.hideLoading) {
        return notifyUiCallback(m_actions.hideLoading);
    }
    return true;
}

bool ScreenshotRecognitionSessionController::notifyStatusMessage(const QString& message,
                                                                 bool error) const {
    if (message.isEmpty() || !m_actions.showStatus)
        return true;
    return notifyCurrentHostCallback(m_actions.showStatus, message, error);
}

bool ScreenshotRecognitionSessionController::showStatus(QString message, bool error) const {
    if (m_destroying)
        return true;
    if (error)
        m_workflowError = message;
    if (!notify(&ScreenshotRecognitionSessionController::workflowStateChanged))
        return false;
    return notifyStatusMessage(message, error);
}

void ScreenshotRecognitionSessionController::cancelOutstandingRequests() {
    ++m_textGeneration;
    ++m_textRenderGeneration;
    const auto textRequest = std::exchange(m_textRequestToken, 0);
    const auto textRender = std::exchange(m_textRenderRequestToken, 0);
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    cancelFullTextCopy();
    if (!lifetime)
        return;
    m_pendingSourceCopy = 0;
    cancelClipboardCopy();
    cancelParagraphPreparations();
    if (m_recognition != nullptr && textRequest != 0)
        m_recognition->cancel(textRequest);
    if (m_recognition != nullptr && textRender != 0)
        m_recognition->cancel(textRender);
    cancelQrRecognition();
    hideRecognitionMessage();
}
void ScreenshotRecognitionSessionController::handleRecognitionProviderDestroyed(Mode mode) {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    bool requestWasPending = false;
    if (mode == Mode::Text) {
        m_pendingSourceCopy = 0;
        requestWasPending = m_textRequestToken != 0;
        m_textRequestToken = 0;
        m_textRenderRequestToken = 0;
        ++m_textRenderGeneration;
        ++m_textGeneration;
        if (waitingForFullTextRecognition()) {
            if (!m_copyJob->finish({ActionOutcome::Failed, tr("Text recognition failed")}))
                return;
            requestWasPending = false;
        }
        if (const auto paragraph = m_paragraphPreparations.value(m_target.key);
            paragraph && !paragraph->result) {
            if (!notify(&ScreenshotRecognitionSessionController::finishParagraphPreparation,
                        m_target.key, paragraph, std::nullopt))
                return;
        }
    } else if (mode == Mode::Qr) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        requestWasPending = m_qrRequestToken != 0;
        m_qrRequestToken = 0;
        ++m_qrGeneration;
#endif
    }
    if (!updateBusyState())
        return;
    if (!updateTextState())
        return;
    if (!hideRecognitionMessage())
        return;
    if (requestWasPending) {
        const QString message =
            mode == Mode::Text ? tr("Text recognition failed") : tr("Barcode recognition failed");
        showStatus(message, true);
    }
}
ScreenshotRecognitionWindow* ScreenshotRecognitionSessionController::content() const {
    return ownsContentAttachment() ? m_content.data() : nullptr;
}

QJsonObject ScreenshotRecognitionSessionController::workflowState() const {
    const QString kind = m_mode == Mode::Qr ? QStringLiteral("qr") : QStringLiteral("text");
    return {{QStringLiteral("active"), m_active},
            {QStringLiteral("kind"), kind},
            {QStringLiteral("busy"), busy(m_mode)},
            {QStringLiteral("error"), m_workflowError},
            {QStringLiteral("editing"), m_editing}};
}
QJsonObject ScreenshotRecognitionSessionController::workflowResult() const {
    QJsonObject result;
    if (!m_active)
        return result;
    if (m_mode == Mode::Text && hasTextResult()) {
        result.insert(QStringLiteral("kind"), QStringLiteral("text"));
        result.insert(QStringLiteral("text"), textDraft());
        result.insert(QStringLiteral("source_text"), sourceTextDraft());
        const auto entry = m_textCache.value(m_target.key);
        QJsonArray lines;
        const auto presentation = entry.presentation;
        if (presentation)
            for (const auto& line : presentation->lines) {
                QJsonArray quad;
                for (const auto& point : line.quad)
                    quad.append(QJsonArray{point.x(), point.y()});
                lines.append(QJsonObject{{QStringLiteral("text"), line.text},
                                         {QStringLiteral("confidence"), line.confidence},
                                         {QStringLiteral("quad"), quad}});
            }
        result.insert(QStringLiteral("lines"), lines);
    }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    else if (m_mode == Mode::Qr && m_qrResults.contains(m_target.key)) {
        result = {{QStringLiteral("kind"), QStringLiteral("qr")},
                  {QStringLiteral("contents"), QJsonArray::fromStringList(m_qrContents)},
                  {QStringLiteral("text"), m_qrContents.join(u'\n')}};
    }
#endif
    return result;
}
bool ScreenshotRecognitionSessionController::editWorkflow(const QJsonObject& params) {
    if (!m_active || workflowState().value(QStringLiteral("busy")).toBool())
        return false;
    const auto action = params.value(QStringLiteral("action")).toString();
    if (action == QStringLiteral("show_original")) {
        if (!notify(&ScreenshotRecognitionSessionController::setShowOriginalImage,
                    params.value(QStringLiteral("enabled")).toBool()))
            return false;
        return true;
    }
    if (m_mode == Mode::Text && hasTextResult()) {
        if (action == QStringLiteral("set_text")) {
            if (!notify(&ScreenshotRecognitionSessionController::beginTextEditing))
                return false;
            setTextDraft(params.value(QStringLiteral("text")).toString());
        } else if (action == QStringLiteral("reset_text"))
            resetTextEditing();
        else if (action == QStringLiteral("format") || action == QStringLiteral("punctuation")) {
            const auto value = params.value(QStringLiteral("value")).toString();
            const QStringList allowed =
                action == QStringLiteral("format")
                    ? QStringList{QStringLiteral("none"), QStringLiteral("keep"),
                                  QStringLiteral("remove"), QStringLiteral("smart")}
                    : QStringList{QStringLiteral("none"), QStringLiteral("half"),
                                  QStringLiteral("full")};
            if (!allowed.contains(value))
                return false;
            if (!notify(&ScreenshotRecognitionSessionController::beginTextEditing))
                return false;
            if (action == QStringLiteral("format"))
                applyTextFormatting(value == QStringLiteral("none") ? QString() : value);
            else
                applyTextPunctuation(value == QStringLiteral("none") ? QString() : value);
        } else if (action == QStringLiteral("undo"))
            undoTextEdit();
        else if (action == QStringLiteral("redo"))
            redoTextEdit();
        else
            return false;
        return true;
    }
    return false;
}
void ScreenshotRecognitionSessionController::cancelWorkflow() {
    const QPointer<ScreenshotRecognitionSessionController> lifetime(this);
    cancelOutstandingRequests();
    if (!lifetime)
        return;
}
