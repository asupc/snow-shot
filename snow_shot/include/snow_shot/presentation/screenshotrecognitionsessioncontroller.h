#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONSESSIONCONTROLLER_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONSESSIONCONTROLLER_H

#include "snow_shot/presentation/screenshotrecognitioncopy.h"
#include "snow_shot/presentation/screenshotrecognitionmode.h"
#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/screenshotocrrecognitionservice.h"
#include "snow_shot/presentation/screenshotactionresult.h"
#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotexportcoordinator.h"
#include "snow_shot/presentation/screenshotqrrecognitionservice.h"
#include "snow_shot/presentation/screenshotrecognitionresults.h"
#include "snow_shot/presentation/screenshotrecognitionimage.h"
#include "snow_shot/presentation/screenshotrecognitiontoolbarstate.h"
#include "snow_shot/presentation/screenshotrecognitionfileexport.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QCache>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QSet>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

class QMimeData;
class QTextDocument;
class QWidget;
class ScreenshotOcrPresentation;
enum class ScreenshotOcrLineChange { Text, Placement };
class ScreenshotOcrTextEditingSession;
class ScreenshotRecognitionWindow;

struct ScreenshotRecognitionTarget {
    QString key;
    QImage image;
    QRectF canvasRect;
    std::shared_ptr<QTextDocument> formattedTextDocument{};
    QString formattedPlainText{};

    [[nodiscard]] bool isValid() const {
        return !key.isEmpty() && !image.isNull() && canvasRect.isValid() && !canvasRect.isEmpty();
    }

    [[nodiscard]] bool hasFormattedText() const {
        return formattedTextDocument != nullptr;
    }
};

struct ScreenshotRecognitionSessionActions {
    std::function<ScreenshotRecognitionWindow*()> ensureContent;
    std::function<void(std::shared_ptr<ScreenshotOcrPresentation>)> applyOcrPresentation;
    std::function<void(std::shared_ptr<ScreenshotOcrPresentation>)> applyOcrBackground;
    std::function<void(std::shared_ptr<QTextDocument>)> applyFormattedText;
    std::function<void()> clearOcrBackground;
    std::function<void(bool)> setRecognitionVisualState;
    std::function<void(int)> setActiveMode;
    std::function<void(const ScreenshotRecognitionTextState&)> setRecognitionTextState;
    std::function<void(const ScreenshotRecognitionProgress&)> setRecognitionProgress;
    std::function<void()> hideLoading;
    std::function<void(const QString&, bool)> showStatus;
    std::function<void(const QString&)> showRecognition;
    std::function<QColor()> ocrBackgroundColor;
    std::function<void(ScreenshotOcrRequest&)> prepareOcrRenderRequest;
    std::function<bool()> renderRecognitionInWorker;
    // The filtered image is a crop; filteredImageCanvasRect is the canvas-space
    // rect it covers and is invalid when the filtered region is empty.
    std::function<void(std::shared_ptr<ScreenshotOcrPresentation>, QImage, QRectF)>
        applyOcrBackgroundImage;
    // The session already applied these changes. Mapped views copy only the changed fields.
    std::function<void(const ScreenshotOcrPresentation&, const QVector<int>&,
                       ScreenshotOcrLineChange)>
        updateOcrLines;
    std::function<void(bool)> setShowOriginalImage;
    // Shared hosts reject UI publication from cached or retired controllers.
    std::function<bool()> isCurrentSession{};
    // Hosts with a separate display presentation propagate prepared colors to it.
    std::function<void(const ScreenshotOcrPresentation&)> applyOcrColors{};
    // The current host owns export side effects; a standalone session publishes directly.
    std::function<bool(ScreenshotRecognitionCopy)> requestCopy{};
    std::function<void(const QString&)> setFullTextCopyMessage{};
};

class ScreenshotRecognitionSessionController final : public QObject {
    Q_OBJECT

  public:
    using Mode = ScreenshotRecognitionMode;

    ScreenshotRecognitionSessionController(ScreenshotOcrRecognitionPort* recognition,
                                           ScreenshotQrRecognitionPort* qrRecognition,
                                           ScreenshotRecognitionSessionActions actions,
                                           QObject* parent = nullptr);
    ~ScreenshotRecognitionSessionController() override;

    void setTarget(ScreenshotRecognitionTarget target);
    // Retain inactive drafts/history without keeping another crop's full-resolution raster.
    // setTarget with the same identity restores the pixels before the next activation.
    void releaseTargetImage();
    // Independent image editors show results directly, without image overlays or companion windows.
    void setIndependentEditing(bool enabled);
    [[nodiscard]] QHash<QString, QByteArray> contentCheckpoints() const;
    [[nodiscard]] QString activeContentKey() const;
    // Updates an existing formatted target's appearance without resetting session state.
    void refreshFormattedTarget(QImage image, std::shared_ptr<QTextDocument> document);
    void setProviders(ScreenshotOcrRecognitionPort* recognition,
                      ScreenshotQrRecognitionPort* qrRecognition);
    void seedRecognitionResults(ScreenshotRecognitionResults results);
    // A different selection can have cached OCR even before its pixels are rendered again.
    void reuseCachedTextFrom(const ScreenshotRecognitionSessionController& source);
    // A lightweight view of the current target's original OCR, without serializing other modes.
    [[nodiscard]] std::optional<ScreenshotOcrRecognitionResult> cachedTextRecognitionResult() const;
    [[nodiscard]] ScreenshotRecognitionResults cachedRecognitionResults() const;
    [[nodiscard]] ScreenshotRecognitionResults recognitionResultsSnapshot() const;
    [[nodiscard]] bool hasTarget() const;
    [[nodiscard]] bool hasTarget(const QString& key) const {
        return m_target.key == key && hasTarget();
    }
    // A value copy shares the raster and remains valid across reentrant UI callbacks.
    [[nodiscard]] QImage targetImage(const QString& key) const {
        return hasTarget(key) ? m_target.image : QImage{};
    }
    void prefetchText();
    // Copies the current target's original text independently of its displayed view or draft.
    bool copySourceTextToClipboard(ScreenshotClipboardService::PublicationId publication = 0,
                                   std::function<void(bool published)> finished = {});
    void copyFullTextToClipboard(ScreenshotClipboardService::PublicationId publication,
                                 std::function<void(bool published)> finished = {});
    // Release the capture's presentation while preserving work owned by this session.
    void detachForCopy(ScreenshotRecognitionCopy intent,
                       ScreenshotClipboardService::PublicationId publication);
    // Freeze raster input for a fresh selection. Work begins when the host is ready for delivery.
    void setCopySourceRenderer(ScreenshotExportCoordinator::Work render, qint64 workingBytes);
    void cancelFullTextCopy();
    [[nodiscard]] std::shared_ptr<const ScreenshotOcrPresentation>
    displayedTextPresentation() const {
        return m_displayedPresentation.lock();
    }
    void renderTextBackground();
    void activate(Mode mode, ScreenshotClipboardService::PublicationId copySourceOnReady = 0);
    void retryRecognition();
    void deactivate();
    void retireContentAttachment();
    [[nodiscard]] bool ownsContentAttachment() const;
    void invalidate();

    [[nodiscard]] bool active() const;
    [[nodiscard]] bool busy() const;
    [[nodiscard]] bool busy(Mode mode) const;
    [[nodiscard]] ScreenshotRecognitionProgress recognitionProgress() const;
    [[nodiscard]] Mode mode() const;
    [[nodiscard]] bool qrModeActive() const;

    void undoTextEdit();
    void redoTextEdit();

    void beginTextEditing();
    void toggleTextEditing();
    void synchronizeUiState() const;
    void endTextEditing();
    void resetTextEditing();
    void applyTextFormatting(const QString& value);
    void applyTextPunctuation(const QString& value);
    [[nodiscard]] bool editing() const;
    // Image-based OCR presentation is visible and eligible for recognition-image export.
    [[nodiscard]] bool originalImageVisible() const;
    // Freeze the attached on-image view and its currently displayed background for image output.
    [[nodiscard]] std::optional<ScreenshotRecognitionImageSnapshot>
    imageExportSnapshot(QImage image, const QRectF& canvasRect, QImage filteredImage,
                        const QRectF& filteredCanvasRect) const;
    void setShowOriginalImage(bool show);
    [[nodiscard]] bool showOriginalImage() const {
        return m_showOriginalImage;
    }
    [[nodiscard]] bool hasTextResult() const;
    [[nodiscard]] QString textDraft() const;
    [[nodiscard]] QString sourceTextDraft() const;
    [[nodiscard]] QString originalText() const;
    // Immediately available formats only. Use prepareClipboardCopy for rendered overlays.
    [[nodiscard]] std::unique_ptr<QMimeData>
    recognitionClipboardMimeData(const ScreenshotOcrPresentation* displayedPresentation = nullptr,
                                 bool copyFullTextResult = false);
    [[nodiscard]] QString clipboardUnavailableMessage() const;
    using CopyPrepared = std::function<void(std::unique_ptr<QMimeData>, QString)>;
    // Returns whether the request was accepted. Preparation may finish in a later event turn.
    bool prepareClipboardCopy(ScreenshotRecognitionCopy intent,
                              const ScreenshotOcrPresentation* displayed,
                              ScreenshotClipboardService::PublicationId publication,
                              CopyPrepared prepared);
    // Start delivery only after the capture has closed. The reservation belongs to the job.
    void prepareBackgroundCopy(CopyPrepared prepared);
    bool copyToClipboard(ScreenshotRecognitionCopy intent,
                         const ScreenshotOcrPresentation* displayed = nullptr,
                         std::function<void(bool)> finished = {},
                         ScreenshotClipboardService::PublicationId publication = 0);
    // Returns true when a smart full-text copy was accepted (possibly asynchronously).
    bool prepareSmartClipboard(const ScreenshotOcrPresentation* displayedPresentation,
                               bool copyFullTextResult,
                               std::function<void(std::unique_ptr<QMimeData>)> completion);
    [[nodiscard]] std::optional<ScreenshotRecognitionFileSnapshot> fileExportSnapshot();
    void setTextDraft(const QString& text);
    [[nodiscard]] QJsonObject workflowState() const;
    [[nodiscard]] QJsonObject workflowResult() const;
    [[nodiscard]] bool editWorkflow(const QJsonObject& params);
    void cancelWorkflow();

  signals:
    void clipboardCopyRetired(quint64 publication);
    void textEditingChanged(bool editing);
    void textResultChanged(bool available);
    void textDraftChanged(const QString& text);
    void recognitionResultsChanged();
    void workflowStateChanged() const;

  private:
    friend struct ScreenshotRecognitionCopyTestAccess;

    struct ParagraphPreparation {
        std::shared_ptr<ScreenshotOcrPresentation> source;
        QImage image;
        QRectF canvasRect;
        QVector<QPolygonF> quads;
        std::shared_ptr<ScreenshotOcrPresentation> result;
        ScreenshotOcrRecognitionPort::RequestToken token = 0;
        QVector<std::function<void(std::shared_ptr<ScreenshotOcrPresentation>)>> waiting;
    };
    QHash<QString, std::shared_ptr<ParagraphPreparation>> m_paragraphPreparations;
    struct PendingFormatting {
        quint64 generation;
        int revision;
        std::weak_ptr<ScreenshotOcrTextEditingSession> editor;
    };
    std::optional<PendingFormatting> m_pendingFormatting;
    quint64 m_formattingGeneration = 0;
    void formatEditorParagraphs(const std::shared_ptr<ScreenshotOcrTextEditingSession>& editor,
                                std::optional<QString> initialPunctuation);
    void
    prepareParagraphs(const QString& key,
                      std::function<void(std::shared_ptr<ScreenshotOcrPresentation>)> completion);
    void finishParagraphPreparation(QString key, std::shared_ptr<ParagraphPreparation> state,
                                    std::optional<ScreenshotOcrParagraphResult> result);
    void cancelParagraphPreparations();
    bool prepareSourceText(std::function<void(QString)> prepared);
    struct CopyJob;
    std::unique_ptr<CopyJob> m_copyJob;
    [[nodiscard]] bool detachedForCopy() const;
    [[nodiscard]] bool detachedCopyObsolete() const;
    void suspendTextPresentation();
    [[nodiscard]] bool waitingForFullTextRecognition() const;
    void copyPendingSourceText();
    ScreenshotClipboardService::PublicationId m_pendingSourceCopy = 0;
    void cancelClipboardCopy();
    [[nodiscard]] std::unique_ptr<QMimeData>
    captureClipboardContent(const ScreenshotOcrPresentation* displayedPresentation,
                            bool copyFullTextResult);
    ScreenshotClipboardService::PublicationId m_copyPublication = 0;
    ScreenshotExportJobHandle m_clipboardPreparation;
    ScreenshotClipboardCommitHandle m_clipboardCommit;
    [[nodiscard]] bool canPublishUi() const;
    template <typename Callback, typename... Arguments>
    bool notifyCurrentHostCallback(Callback callback, Arguments&&... arguments) const {
        if (m_destroying)
            return true;
        const QPointer<const ScreenshotRecognitionSessionController> lifetime(this);
        const auto generation = m_transitionGeneration;
        const auto isCurrent = m_actions.isCurrentSession;
        const bool current = !isCurrent || isCurrent();
        if (!lifetime || generation != m_transitionGeneration)
            return false;
        if (!current)
            return true;
        if (!notifyCallback(std::move(callback), std::forward<Arguments>(arguments)...))
            return false;
        if (!lifetime || generation != m_transitionGeneration)
            return false;
        const bool stillCurrent = !isCurrent || isCurrent();
        return lifetime && generation == m_transitionGeneration && stillCurrent;
    }
    template <typename Callback, typename... Arguments>
    bool notifyUiCallback(Callback callback, Arguments&&... arguments) const {
        if (!canPublishUi())
            return true;
        const QPointer<const ScreenshotRecognitionSessionController> lifetime(this);
        const auto generation = m_transitionGeneration;
        if (!notifyCallback(std::move(callback), std::forward<Arguments>(arguments)...))
            return false;
        return lifetime && generation == m_transitionGeneration && canPublishUi();
    }
    template <typename Callback, typename... Arguments>
    bool notifyCallback(Callback callback, Arguments&&... arguments) const {
        if (m_destroying)
            return true;
        const QPointer<const ScreenshotRecognitionSessionController> lifetime(this);
        auto values = std::make_tuple(std::forward<Arguments>(arguments)...);
        std::apply(std::move(callback), values);
        return !lifetime.isNull();
    }
    template <typename Signal, typename... Arguments>
    bool notify(Signal signal, Arguments&&... arguments) const {
        return notifyCallback(
            [this, signal](auto&... values) {
                (const_cast<ScreenshotRecognitionSessionController*>(this)->*signal)(values...);
            },
            std::forward<Arguments>(arguments)...);
    }
    template <typename Owner, typename Method, typename... Arguments>
    bool invokeOwned(std::shared_ptr<Owner> owner, Method method, Arguments&&... arguments) const {
        return notifyCallback(
            [owner = std::move(owner), method](auto&... values) { ((*owner).*method)(values...); },
            std::forward<Arguments>(arguments)...);
    }
    struct TextCacheEntry {
        ScreenshotOcrRecognitionResult recognitionResult;
        std::shared_ptr<ScreenshotOcrPresentation> presentation;
        std::shared_ptr<QTextDocument> formattedDocument;
        bool formatted = false;
        std::shared_ptr<ScreenshotOcrTextEditingSession> editingSession;
        bool editing = false;
        bool defaultTransformsApplied = false;
    };

    [[nodiscard]] std::shared_ptr<ScreenshotOcrTextEditingSession>
    currentEditingSession(const TextCacheEntry& entry) const {
        return entry.editingSession;
    }

    void startTextRecognition(ScreenshotOcrRequestPriority priority);
    [[nodiscard]] bool retirePreviousTextResult();
    void startTextRender();
    void startQrRecognition();
    void cancelQrRecognition();
    TextCacheEntry makeTextCacheEntry(ScreenshotOcrRecognitionResult result);
    void handleTextOutput(quint64 generation, const QString& key,
                          ScreenshotOcrRecognitionResult output);
    void handleQrOutput(quint64 generation, const QString& key,
                        ScreenshotQrRecognitionResult result);
    void ensureContent();
    void attachContent();
    void clearContent();
    void applyPresentation(const std::shared_ptr<ScreenshotOcrPresentation>& presentation,
                           QImage filteredImage = {}, QRectF filteredImageCanvasRect = {});
    void applyFormattedText(const std::shared_ptr<QTextDocument>& document);
    void applyQrContents(const QStringList& contents);
    void handleTextDocumentChanged(const QString& key);
    void clearTextEditingState();
    void restoreSourceTextPresentation();
    void cancelOutstandingRequests();
    void resetTargetState();
    void handleRecognitionProviderDestroyed(Mode mode);
    [[nodiscard]] ScreenshotRecognitionWindow* content() const;
    [[nodiscard]] bool hasPendingWork(Mode mode) const;
    bool updateBusyState() const;
    bool updateTextState() const;
    void updateOriginalImagePreview() const;
    void updateTextHighlighting() const;
    [[nodiscard]] ScreenshotOcrRendering recognitionRendering() const;
    void updatePendingTextRendering();
    [[nodiscard]] QString recognitionMessage() const;
    bool showRecognitionMessage() const;
    bool hideRecognitionMessage() const;
    bool notifyStatusMessage(const QString& message, bool error) const;
    bool showStatus(QString message, bool error) const;
    bool publishRecognitionProgress() const;

    QPointer<ScreenshotOcrRecognitionPort> m_recognition;
    QPointer<ScreenshotQrRecognitionPort> m_qrRecognition;
    ScreenshotRecognitionSessionActions m_actions;
    bool m_destroying = false;
    ScreenshotRecognitionTarget m_target;
    QPointer<ScreenshotRecognitionWindow> m_content;
    quint64 m_attachmentToken = 0;
    quint64 m_transitionGeneration = 0;
    bool m_uiPublicationEnabled = true;
    QMetaObject::Connection m_recognitionRetryConnection;
    QHash<QString, TextCacheEntry> m_textCache;
    QHash<QString, QStringList> m_qrCache;
    QHash<QString, ScreenshotQrRecognitionResult> m_qrResults;
    std::shared_ptr<ScreenshotOcrPresentation> m_presentation;
    std::weak_ptr<ScreenshotOcrPresentation> m_displayedPresentation;
    QString m_textCacheKey;
    QString m_qrCacheKey;
    QStringList m_qrContents;
    QPointer<QTextDocument> m_textDocument;
    QString m_editingKey;
    ScreenshotOcrRecognitionPort::RequestToken m_textRequestToken = 0;
    ScreenshotOcrRecognitionPort::RequestToken m_textRenderRequestToken = 0;
    ScreenshotQrRecognitionPort::RequestToken m_qrRequestToken = 0;
    quint64 m_textGeneration = 0;
    quint64 m_textRenderGeneration = 0;
    quint64 m_qrGeneration = 0;
    mutable QString m_workflowError;
    Mode m_mode = Mode::Text;
    bool m_active = false;
    bool m_showOriginalImage = false;
    bool m_independentEditing = false;
    bool m_editing = false;
};

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONSESSIONCONTROLLER_H
