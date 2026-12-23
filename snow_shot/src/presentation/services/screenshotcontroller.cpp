#include "snow_shot/presentation/recordinginputs.h"
#include "snow_shot/presentation/screenshotcapturecommands.h"
#include "snow_shot/presentation/screenshotcanvastoolmapping.h"
#include "snow_shot/presentation/screenshotcanvastools.h"
#include "snow_shot/presentation/screenshotmanualsave.h"
#include "screenshotsaveexportpipeline.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"
#include "snow_shot/diagnostics/diagnostics.h"
#include "snow_shot/presentation/screenshotcursorimagesource.h"
#include "../pinned/screenshotclipboardplacementgeometry.h"
#include "snow_shot/presentation/screenshotstylebinding.h"
#include "snow_shot/presentation/screenshotqrcontroller.h"
#include "snow_shot/presentation/screenshotencodingsettings.h"
#include "snow_shot/presentation/pinnedgeometry.h"
#include "snow_shot/presentation/screenshotautofiltercontroller.h"
#include "snow_shot/presentation/screenshotsourceimagecomposer.h"
#include "snow_shot/presentation/screenshotcontroller.h"
#include "snow_shot/presentation/screenshotdocumentpresentation.h"
#include "snow_shot/presentation/screenshotexporttasks.h"
#ifdef SNOW_SHOT_CONTROLLER_LIFETIME_TESTS
#include "../../../tests/screenshot_controller_test_access.h"
#include "../capture/screenshotscrollingpipeline.h"
#endif
#include "snow_shot/presentation/screenshotexportnaming.h"
#include "snow_shot/presentation/screenshotlivewindowrequest.h"
#include "snow_shot/presentation/globalshortcuttypes.h"
#include "snow_shot/presentation/screenshotprintservice.h"
#include "snow_shot/presentation/screenshotairdropservice.h"
#include "screenshotprintinteractionguard.h"
#include "screenshotprintcompletion.h"
#include "screenshotairdropcompletion.h"
#include "screenshotdeferredpresentation_p.h"
#include "snow_shot/presentation/screenshotcontentdrop.h"
#include "snow_shot/presentation/screenshotoverlaycanvaspresenter.h"
#include "snow_shot/presentation/screenshottoolbarpresentationstatefactory.h"
#include "snow_shot/platform/screenshotnative.h"
#include <QJsonDocument>
#include <QThread>
#include <QSysInfo>
#include <cmath>
#include "snow_shot/platform/screenshotnative.h"
#ifdef Q_OS_MACOS
#include "snow_shot/presentation/apppermissionservice.h"
#include "snow_shot/platform/macos/recapturefocus.h"
#include "snow_shot/platform/macos/applicationactivation.h"
#include "snow_shot/platform/macos/screenshotsessionfocus.h"
#endif
#include "snow_shot/presentation/pinnedwindowgroupmanager.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/shortcuts/shortcutdisplayservice.h"

#include "snow_shot/app/editionfeatures.h"

#include "snow_shot/platform/physicalcursor.h"
#include "snow_shot/platform/windowcaptureexclusion.h"
#include "snow_shot/platform/windows/windowchrome.h"
#include "snow_shot/presentation/screenshotcaptureruntimeadapter.h"
#include "snow_shot/presentation/screenshotcapturestate.h"
#include "snow_shot/presentation/screenshotcaptureworkflow.h"
#include "../capture/camerashuttersound.h"
#include "snow_shot/presentation/screenshotcanvascolorsampler.h"
#include "snow_shot/presentation/screenshotcanvascolorsamplerwindow.h"
#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotclipboardcontent.h"
#include "snow_shot/presentation/screenshotfilepinbatch.h"
#include "snow_shot/presentation/screenshotpinsourcetracker.h"
#include "snow_shot/presentation/screenshotcolorpickercontroller.h"
#include "snow_shot/presentation/screenshotdisplayconfigurationobserver.h"
#include "snow_shot/platform/selectedfiles.h"
#include "snow_shot/presentation/screenshotdefaultstyles.h"
#include "snow_shot/presentation/canvasdrawingpreferences.h"
#include "snow_shot/presentation/screenshotcanvastoolstyles.h"
#include "snow_shot/presentation/screenshotdisplaysession.h"
#include "snow_shot/presentation/screenshotexportservice.h"
#include "snow_shot/presentation/screenshotexportartifact.h"
#include "snow_shot/presentation/screenshothidpiimagescaling.h"
#include "snow_shot/presentation/screenshotexportcoordinator.h"
#include "snow_shot/presentation/screenshotimagefileservice.h"
#include "snow_shot/presentation/screenshotrecognitionfileexport.h"
#include "snow_shot/presentation/screenshotsaveasfiledialog.h"
#include "snow_shot/presentation/screenshotdialogowner.h"
#include "snow_shot/presentation/components/windowconfirmation.h"
#include "widgets/modal.h"
#include "widgets/message.h"
#include "snow_shot/presentation/screenshotactionresult.h"
#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include "snow_shot/presentation/screenshotgeometry.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/presentation/screenshotintelligentselectionmodel.h"
#include "snow_shot/presentation/screenshotinteractionstate.h"
#include "snow_shot/presentation/screenshotmessageservice.h"
#include "snow_shot/presentation/screenshotocrcontroller.h"
#include "snow_shot/presentation/screenshotocrrecognitionservice.h"
#include "snow_shot/presentation/screenshotqrrecognitionservice.h"
#include "snow_shot/presentation/screenshotselectioneditworkflow.h"
#include "snow_shot/presentation/screenshotselectionpin.h"
#include "snow_shot/presentation/screenshotselectionexportuiservices.h"
#include "snow_shot/presentation/screenshotselectionlimits.h"
#include "snow_shot/presentation/screenshotselectionmodel.h"
#include "snow_shot/presentation/screenshotselectionresizeworkflow.h"
#include "snow_shot/presentation/screenshotselectionsettingsstore.h"
#include "snow_shot/presentation/screenshotuipreferences.h"
#include "snow_shot/presentation/screenshotscrollingcapturecontroller.h"
#include "snow_shot/presentation/screenshotoverlaycoordinator.h"
#include "snow_shot/presentation/screenshotoverlayinteractionadapter.h"
#include "snow_shot/presentation/screenshotoverlayinputhandler.h"
#include "snow_shot/presentation/screenshotoverlayshortcutcontroller.h"
#include "snow_shot/presentation/screenshotoverlaywindow.h"
#include "snow_shot/presentation/screenshotpresentationservices.h"
#include "snow_shot/presentation/screenshotpinnedwindow.h"
#include "snow_shot/presentation/screenshotselectorcoordinator.h"
#include "snow_shot/presentation/screenshotselectorworkflow.h"
#include "snow_shot/presentation/screenshotshortcutexitconfirmation.h"
#include "snow_shot/presentation/screenshottoolbarcommands.h"
#include "snow_shot/presentation/screenshottoolbarpresenter.h"
#include "snow_shot/presentation/screenshottoolbarwindow.h"
#include "snow_shot/presentation/screenshottoolcommandworkflow.h"
#include "snow_shot/presentation/screenrecordingcontroller.h"
#include "snow_shot/presentation/screenrecordingfolder.h"
#include "snow_shot/presentation/windowshortcutmanager.h"
#include "../pinned/screenshotpintoperfinstrumentation.h"
#include "../recording/screenshotrecordingworkflow.h"
#include "../capture/windowcaptureexclusion.h"
#include "../capture/windowinputtransparency.h"
#include "../capture/screenshotcaptureinputblockers.h"

#include "snow_draw_qt/snow_canvas_runtime.h"
#include "snow_draw_qt/snow_canvas_widget.h"
#include "widgets/color_picker.h"
#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcessEnvironment>
#include <QPointer>
#include <QRectF>
#include <QScreen>
#include <QScopedValueRollback>
#include <QSet>
#include <QUrl>
#include <QMimeData>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <QHash>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if defined(Q_OS_WIN) || defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
constexpr auto kCopyMessageKey = "screenshot-copy";
constexpr auto kSaveMessageKey = "screenshot-save";
constexpr auto kPinClipboardMessageKey = "screenshot-pin-clipboard";
constexpr int kRecaptureHideTimeoutMs = 1000;
constexpr int kRecaptureHidePollIntervalMs = 10;

using ExportTrigger = snow_shot::storage::ExportTrigger;
using ExportTask = snow_shot::storage::ExportTask;

// Derive the export scale from shared native rows when a pin also needs original-size pixels.
std::shared_ptr<ScreenshotExportArtifact> scaledExport(ScreenshotExportSource source, qreal scale,
                                                       ScreenshotExportTasks& tasks) {
    if (scale != 1.0 && tasks.pin && !tasks.pinSource) {
        tasks.pinSource = std::make_shared<ScreenshotExportArtifact>(std::move(source));
        source = ScreenshotExportSource::fromArtifact(tasks.pinSource);
    }
    return std::make_shared<ScreenshotExportArtifact>(std::move(source).withOutputScale(scale));
}

bool subscribePinnedImage(const ScreenshotPinnedSelectionResultHandle& result, QObject* receiver,
                          std::function<void(QImage)> ready) {
    return result.subscribe(receiver, [ready = std::move(ready)](bool succeeded, QImage image) {
        ready(succeeded ? std::move(image) : QImage{});
    });
}

using CaptureAction = ScreenshotController::CaptureAction;
using snow_shot::presentation::ScreenshotCaptureCommand;
using ClipboardPublication = ScreenshotClipboardService::PublicationId;
using ActionOutcome = ScreenshotActionResult::Outcome;

enum class ActionFeedback { Capture, Desktop };

struct CaptureStartOptions {
    CaptureAction action = CaptureAction::None;
    ScreenshotCaptureWorkflow::StartMode mode = ScreenshotCaptureWorkflow::StartMode::Normal;
    ScreenshotController::CaptureOrigin origin = ScreenshotController::CaptureOrigin::Other;
};

struct CaptureCommandInvocation {
    ActionFeedback feedback = ActionFeedback::Capture;
    bool quickOcr = false;
    bool directExport = false;
};

struct PendingCaptureCommand {
    const ScreenshotCaptureCommand* command = nullptr;
    CaptureCommandInvocation invocation;

    [[nodiscard]] bool copiesRecognizedText() const {
        return command && invocation.directExport &&
               (command->pending == CaptureAction::RecognizeText ||
                command->pending == CaptureAction::RecognizeTextAndCopy);
    }
};

struct CaptureActionStart {
    bool accepted = false;
    QString error{};
};

QString captureActionMessage(CaptureAction action, bool success) {
    switch (action) {
    case CaptureAction::Copy:
        return success ? QCoreApplication::translate("ScreenshotController",
                                                     "Screenshot copied to clipboard")
                       : QCoreApplication::translate(
                             "ScreenshotController",
                             "The screenshot could not be copied to the clipboard");
    case CaptureAction::Pin:
        return success ? QCoreApplication::translate("ScreenshotController",
                                                     "Screenshot pinned to screen")
                       : QCoreApplication::translate("ScreenshotController",
                                                     "The selected screenshot could not be pinned");
    case CaptureAction::RecognizeText:
    case CaptureAction::RecognizeTextAndCopy:
        return success
                   ? QCoreApplication::translate("ScreenshotController", "Text copied to clipboard")
                   : QCoreApplication::translate("ScreenshotRecognitionSessionController",
                                                 "Text recognition failed");
    case CaptureAction::QuickSave:
        return success ? QCoreApplication::translate("ScreenshotController", "Screenshot saved")
                       : QCoreApplication::translate("ScreenshotController",
                                                     "The screenshot could not be saved");
    default:
        Q_UNREACHABLE();
    }
}

struct RecognitionCopyMessages {
    QString success;
    QString empty;
};

RecognitionCopyMessages recognitionCopyMessages(ScreenshotRecognitionMode mode) {
    using Mode = ScreenshotRecognitionMode;
    switch (mode) {
    case Mode::Text:
        return {QCoreApplication::translate("ScreenshotController", "Text copied to clipboard"),
                QCoreApplication::translate("ScreenshotController", "No text recognized")};
    case Mode::Qr:
        return {QCoreApplication::translate("ScreenshotController",
                                            "Barcode content copied to clipboard"),
                QCoreApplication::translate("ScreenshotController", "No barcode recognized")};
    }
    Q_UNREACHABLE();
}
void showSilentResult(bool success, QString text) {
    adqt::widgets::AdMessage::Request message;
    message.type =
        success ? adqt::widgets::AdMessage::Type::Success : adqt::widgets::AdMessage::Type::Error;
    message.content = std::move(text);
    adqt::widgets::AdMessageService::openOnCursorScreen(std::move(message));
}

struct ScreenshotImageOutputOptions {
    ScreenshotExportTasks tasks;
    qreal imageScale = 1.0;
    ScreenshotClipboardService::PublicationId publication = 0;
    ActionFeedback feedback = ActionFeedback::Capture;
    QString successMessage{};
};

ScreenshotActionResult fileActionResult(const ScreenshotExportTaskResult& result) {
    if (result.succeeded())
        return {ActionOutcome::Succeeded};
    if (result.failureStage == ScreenshotExportFailureStage::Cancelled)
        return {ActionOutcome::Cancelled};
    return {ActionOutcome::Failed, result.error};
}

QString exportQueueFullMessage() {
    return QCoreApplication::translate("ScreenshotController",
                                       "The screenshot export queue is full");
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
ScreenshotExportJobHandle saveRecognitionFile(QObject* receiver,
                                              ScreenshotRecognitionFileSnapshot snapshot,
                                              QString path,
                                              std::optional<QString> quickSaveBaseName,
                                              ScreenshotExportCoordinator::Completion complete) {
    const auto workingBytes = ScreenshotRecognitionFileExport::estimatedWorkingBytes(snapshot);
    return ScreenshotExportCoordinator::shared().submit(
        receiver, ScreenshotExportCoordinator::Priority::Foreground,
        [snapshot = std::move(snapshot), path = std::move(path),
         baseName =
             std::move(quickSaveBaseName)](const ScreenshotExportCancellation& cancellation) {
            const auto cancelled = [&] { return cancellation.isCancellationRequested(); };
            const auto saved =
                baseName
                    ? ScreenshotRecognitionFileExport::quickSave(snapshot, path, *baseName,
                                                                 cancelled)
                    : ScreenshotRecognitionFileExport::saveToPath(snapshot, path, true, cancelled);
            if (!saved.succeeded())
                return ScreenshotExportTaskResult::failure(
                    saved.wasCancelled ? ScreenshotExportFailureStage::Cancelled
                                       : ScreenshotExportFailureStage::File,
                    saved.error);
            ScreenshotExportTaskResult result;
            result.savedPath = saved.path;
            return result;
        },
        std::move(complete), workingBytes);
}
#endif

struct ScreenshotSelectionImageOutput {
    ScreenshotExportSource source;
    qreal scale = 1.0;
    QSize sourceSize{};
};

template <typename Function> class ScopeExit final {
  public:
    explicit ScopeExit(Function function) : m_function(std::move(function)) {}
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
    ScopeExit(ScopeExit&& other) noexcept
        : m_function(std::move(other.m_function)), m_active(std::exchange(other.m_active, false)) {}
    ~ScopeExit() {
        if (m_active) {
            m_function();
        }
    }

  private:
    Function m_function;
    bool m_active = true;
};

template <typename Function> ScopeExit<Function> makeScopeExit(Function function) {
    return ScopeExit<Function>(std::move(function));
}

} // namespace

struct ScreenshotController::Impl final : public ScreenshotToolbarCommandSink,
                                          public ScreenshotSelectionToolbarCommandSink {
    using CapturedDisplay = CapturedDisplayModel;

    using PendingSelectionAction = ScreenshotController::CaptureAction;

    explicit Impl(ScreenshotController& controller,
                  snow_shot::presentation::PinnedWindowGroupManager* groupManager,
                  ScreenshotOcrRecognitionPort* sharedOcrRecognition);

    void createPresentationInfrastructure();
    void createSelectionWorkflows();
    [[nodiscard]] bool ensureRecognitionFeature();
    [[nodiscard]] bool ensureScrollingFeature();
    [[nodiscard]] bool ensureRecordingFeature();
    [[nodiscard]] bool ensureExportFeature();
    void restoreSelectionPreferences();
    [[nodiscard]] bool ensureCanvasSamplingUi();
    auto deactivateRecognition(
        ScreenshotToolActivationReason reason = ScreenshotToolActivationReason::Command);
    void invalidateRecognitionSession();
    void createSelectorWorkflow();
    void createToolCommandWorkflow();
    void createCaptureRuntimeAdapter();
    void createCaptureWorkflow();
    bool screenshotCursorVisible() const override {
        return m_displaySession.cursorVisible;
    }
    bool screenshotCursorAvailable() const override;
    bool setScreenshotCursorVisible(bool visible) override;
    void createDisplayConfigurationObserver();
    void createOverlayInputPipeline();
    void createToolbarCommands();
    void connectSelectorSignals();
    void reloadUiPreferences();
    snow_shot::SmartSelectionMode smartSelectionModeForCurrentRequest() const;
    void updateSmartSelectionSettingForCurrentSession(snow_shot::SmartSelectionMode mode);
    void shutdown();
    void handleCapturePresented();
    void resetPendingCaptureRequest();
    [[nodiscard]] std::function<void()> beginSelectionCaptureActivity();
    [[nodiscard]] bool beginCapture(CaptureStartOptions options = {});
    void setPendingSelectionAction(PendingSelectionAction action);
    CaptureCommandInvocation commandInvocation(const ScreenshotCaptureCommand& command,
                                               bool quickOcr) const;
    void showDesktopActionResult(CaptureAction action, ScreenshotActionResult result);
    CaptureActionStart copyRecognitionInBackground(CaptureAction action, bool userInitiated = true);
    void handleSelectionConfirmed();
    void startAutomaticQrRecognition();
    void scheduleAutomaticQrRecognition();
    void synchronizeAutomaticQr();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    void cancelScheduledAutomaticQrRecognition();
    void tryStartScheduledAutomaticQrRecognition();
#endif
    void synchronizeQrToolbar();
    [[nodiscard]] bool applyDocumentPresentation(ScreenshotDocumentPresentation document);
    void handleAutomaticTextRecognitionAction(bool available);
    void scheduleCaptureAvailabilityUpdate();
    [[nodiscard]] bool canBeginCapture(bool includeCaptureSuspension = true,
                                       bool includePreparation = true) const;
    [[nodiscard]] ScreenshotOverlayWindow* overlayUnderCursor() const;
    [[nodiscard]] ScreenshotOverlayWindow* overlayForWidget(QWidget* widget) const;
    [[nodiscard]] ScreenshotOverlayWindow* keyboardOwnerOverlay() const;
    void rememberKeyboardOwner(QWidget* widget = nullptr);
    void restoreKeyboardOwnerQueued(ScreenshotOverlayWindow* overlay);
    [[nodiscard]] snow_shot::presentation::ScreenshotCaptureCommandState
    commandState(const snow_shot::presentation::ScreenshotCaptureCommand& command) const;
    [[nodiscard]] bool recognitionSelectionTooLarge() const;
    [[nodiscard]] bool scrollingFileOnly() const;
    bool invoke(ScreenshotToolbarCommandSink::Action action) override;
    bool invokeCaptureCommand(const ScreenshotCaptureCommand& command,
                              CaptureCommandInvocation invocation);
    bool canActivateDrawingShortcut(const QString& toolId) const;
    [[nodiscard]] bool activateScreenshotShortcut(const QString& actionId,
                                                  CaptureOrigin origin = CaptureOrigin::Other);
    [[nodiscard]] bool requestCancelCaptureViaShortcut();
    [[nodiscard]] bool canStartScrollingScreenshot() const;
    [[nodiscard]] bool requestScrollingScreenshot(ScreenshotScrollingRecognitionMode mode);
    [[nodiscard]] bool beginScrollingScreenshot(ScreenshotScrollingRecognitionMode mode,
                                                bool presentationJustHidden);
    void showScrollingInterfacePrompt(ScreenshotOverlayWindow* dialogOwner,
                                      ScreenshotScrollingRecognitionMode mode);
    void cancelPendingScrollingStart(bool restorePresentation);
    void restoreScrollingStartPresentation();
    [[nodiscard]] bool stopScrollingCapture(bool restoreScreenshotPresentation);
    [[nodiscard]] std::optional<QRect> activeScrollingViewport() const;
    // A viewport can move independently of the editable selection during an async handoff.
    struct CaptureSelectionRevision {
        quint64 captureEpoch;
        quint64 selectionRevision;
        std::optional<QRect> viewport;
        bool operator==(const CaptureSelectionRevision&) const = default;
    };
    [[nodiscard]] CaptureSelectionRevision captureSelectionRevision() const {
        return {m_captureEpoch, m_selection.changeRevision(), activeScrollingViewport()};
    }
    [[nodiscard]] QRect captureBounds() const;
    [[nodiscard]] QRectF dialogSelectionBounds() const;
    void placeScrollingToolbar(WId previousId);
    void activateEditingTool(std::optional<SnowCanvasTool> canvasTool,
                             ScreenshotToolActivationReason reason);
    [[nodiscard]] bool activateTool(ScreenshotActiveTool tool,
                                    ScreenshotToolActivationReason reason);
    [[nodiscard]] auto toolActivationGuard() const;
    [[nodiscard]] auto beginToolActivation();
    void syncActiveTool();
    void commitRecognitionTool(ScreenshotActiveTool tool);
    enum class RecognitionIntent { Activate, Restore };
    void activateRecognitionTool(ScreenshotActiveTool tool,
                                 RecognitionIntent intent = RecognitionIntent::Activate,
                                 CaptureCommandInvocation invocation = {});
    void activateRecognitionToolForSelection(ScreenshotActiveTool tool);
    [[nodiscard]] std::optional<quint64> beginImageExport();
    enum class ShutterSoundTiming { CaptureStart, ExportStart };
    [[nodiscard]] bool shouldPlayShutterSound(ShutterSoundTiming timing) const;
    void playExportShutterSound(bool userInitiated = true);
    [[nodiscard]] bool imageExportCurrent(quint64 generation) const;
    [[nodiscard]] bool imageExportNotificationCurrent(quint64 generation) const;
    [[nodiscard]] bool finishImageExport(quint64 generation);
    void terminateCapture(ScreenshotCaptureEndReason reason);
    void detachCaptureForExport(
        ScreenshotCaptureFocusDisposition focus = ScreenshotCaptureFocusDisposition::KeepCurrent,
        std::optional<quint64> deferredGeneration = std::nullopt);
    void scheduleDeferredExportCleanup(quint64 generation);
    void completeScrollingResultExport(quint64 generation);
    void restoreToolUiAfterScrollingCapture();
    [[nodiscard]] bool resetCanvasEditingState(bool preserveTool = false);
    [[nodiscard]] bool prepareCanvasForImageExport(bool preserveTool = false);
    [[nodiscard]] QPoint canvasColorPhysicalPositionAt(ScreenshotOverlayWindow* overlay,
                                                       const QPointF& localPosition) const;
    [[nodiscard]] QImage canvasColorPreviewAtPhysicalPoint(ScreenshotOverlayWindow* overlay,
                                                           const QPoint& physicalPosition);
    void updateCanvasColorSamplingPreview(ScreenshotOverlayWindow* overlay,
                                          const QPointF& localPosition);
    void updateCanvasColorSamplingPreviewAtPhysicalPoint(ScreenshotOverlayWindow* overlay,
                                                         const QPoint& physicalPosition);
    void setCanvasColorSamplingActive(bool enabled);
    void setCanvasColorSamplingShortcutScope(bool enabled);
    void clearCanvasColorSampling();
    [[nodiscard]] bool moveCursorOnePixel(const QPoint& direction);
    [[nodiscard]] bool canRecapture() const;
    void prepareRecaptureWindows(quint64 generation);
    void waitForRecaptureWindowsHidden(quint64 generation);
    void beginRecaptureCapture(quint64 generation,
                               const QVector<std::uint32_t>& excludedWindowIds = {});
    void finishRecapture(bool succeeded, bool reportFailure);
    void restoreRecaptureWindows();

    void undoCanvasEdit() override;
    void redoCanvasEdit() override;
    void requestRecapture() override;
    void setSelectionBackgroundOpacityPercent(int percent) override {
        updateSelectionBackgroundOpacity(percent, false);
    }
    void previewSelectionBackgroundOpacity(std::optional<int> percent) override {
        if (percent && !canEditSelectionBackground())
            return;
        if (m_interaction.setSelectionBackgroundPreviewOpacity(percent))
            m_presentationServices->requestSelectionEffectPresentation();
    }
    void adjustSelectionBackgroundOpacityFromWheel(int delta) override {
        updateSelectionBackgroundOpacity(
            m_selection.backgroundOpacityPercent() + std::clamp(delta, -100, 100), true);
    }
    void updateSelectionBackgroundOpacity(int percent, bool continuous) {
        if (!canEditSelectionBackground())
            return;
        if (m_selection.setBackgroundOpacityPercent(percent)) {
            m_selectionSettings->setBackgroundOpacityPercent(
                m_selection.backgroundOpacityPercent());
            if (continuous)
                m_presentationServices->requestSelectionEffectPresentation();
            else
                m_presentationServices->updateOverlayState();
        }
    }
    void setSelectionBackgroundBlurPercent(int percent) override {
        const bool clearedPreview = m_interaction.setSelectionBackgroundPreviewBlur(std::nullopt);
        if (canEditSelectionBackground() && m_selection.setBackgroundBlurPercent(percent)) {
            m_selectionSettings->setBackgroundBlurPercent(m_selection.backgroundBlurPercent());
            m_presentationServices->updateOverlayState();
        } else if (clearedPreview) {
            m_presentationServices->requestSelectionEffectPresentation();
        }
    }
    void previewSelectionBackgroundBlur(std::optional<int> percent) override {
        if (percent && !canEditSelectionBackground())
            return;
        if (m_interaction.setSelectionBackgroundPreviewBlur(percent))
            m_presentationServices->requestSelectionEffectPresentation();
    }
    bool canEditSelectionBackground() const {
        return m_interaction.canEditSelectionProperties() && m_selection.hasPixelSelection() &&
               !m_interaction.dragging() && !m_selection.constructionActive() &&
               !m_selection.regionOperationActive();
    }
    void setSelectionBackgroundPreviewVisible(bool visible) override {
        if (!m_interaction.canEditSelectionProperties() ||
            m_interaction.selectionBackgroundPreviewVisible() == visible)
            return;
        m_interaction.setSelectionBackgroundPreviewVisible(visible);
        m_presentationServices->updateOverlayState();
    }
    void setLayoutCompaction(bool enabled, int spacing) override {
        if (!m_interaction.canEditSelectionProperties() || m_interaction.dragging() ||
            !m_selection.layoutCompactionAvailable())
            return;
        if (m_selection.setLayoutCompaction({enabled, spacing})) {
            m_selectionSettings->setLayoutCompaction(m_selection.layoutCompaction());
            m_presentationServices->updateOverlayState();
        }
    }
    void setScreenshotRegionType(int type) override {
        m_overlayInputHandler->setRegionType(ScreenshotRegionType(type));
    }
    void addScreenshotRegion() override {
        m_overlayInputHandler->beginRegionOperation(false);
    }
    void subtractScreenshotRegion() override {
        m_overlayInputHandler->beginRegionOperation(true);
    }
    void setSelectionDisplayUnit(ScreenshotSelectionDisplayUnit unit) override;
    void setSelectionToolbarHidden(bool hidden) override;
    void setMoveTool() override;
    void setCanvasTool(SnowCanvasTool tool) override;
    void prepareAutoFilter();
    void fillAutoFilterCategory(const QString& category) override {
        if (m_autoFilterController) {
            m_autoFilterController->fillCategory(category);
        }
    }
    void setWatermarkConfigFromToolbar(const SnowCanvasWatermarkConfig& config) override;
    void setSpotlightConfigFromToolbar(const SnowCanvasSpotlightConfig& config) override;
    void previewSpotlightFromToolbar(const SnowCanvasSpotlightConfig& config) override;
    void previewWatermarkFromToolbar(const SnowCanvasWatermarkConfig& config) override;
    void setFilterStyleFromToolbar(const SnowCanvasFilterStyle& style, quint32 properties) override;
    void setOcrTool() override;
    void recognizeTextAndCopy() override;
    void enableCopyAfterRecognitionFromToolbar() override;
    void setQrTool() override;
    void setShowOriginalImage(bool show) override;
    void toggleTextEditing() override;
    void resetTextEditing() override;
    void applyTextFormatting(const QString& value) override;
    void applyTextPunctuation(const QString& value) override;
    void startScrollingScreenshot() override;
    void setScrollingScreenshotRecognitionMode(ScreenshotScrollingRecognitionMode mode) override;
    void setScrollingScreenshotAutoScroll(bool enabled) override;
    void setScrollingScreenshotAutoScrollReversed(bool reversed) override;
    void setScrollingScreenshotAutoScrollIntervalMs(int milliseconds) override;
    void beginScrollingSelectionMove(ScreenshotScrollingRecognitionMode axis,
                                     QPointF position) override;
    void updateScrollingSelectionMove(QPointF position) override;
    void endScrollingSelectionMove() override;
    void pinSelectionToScreen() override {
        pinSelection(true);
    }
    CaptureActionStart pinSelection(bool userInitiated,
                                    ActionFeedback feedback = ActionFeedback::Capture);
    void pinWindowSelectionToScreen() override;
    [[nodiscard]] ScreenshotExportSource::ImagePinPlacement
    scrollingPinPlacement(const QRect& viewport) const;
    void cancelLivePinInitialization();
    void completePinExport(bool success, quint64 generation,
                           std::shared_ptr<ScreenshotExportArtifact> artifact,
                           ScreenshotImageOutputOptions output, bool scrolling);
    void pinClipboardContentToScreen();
    void pinSelectedFilesToScreen(snow_shot::platform::SelectedFileTarget target);
    void cancelContentPin();
    void cancelPendingClipboardReservation();
    [[nodiscard]] bool clipboardPinPending() const;
    ScreenshotFilePinBatch::Present
    filePinPresenter(QScreen* screen, snow_shot::storage::PinnedWindowCreationSource source,
                     ScreenshotFilePinBatch::DuplicateFilter filter,
                     bool initialAnnotationMode = false,
                     ScreenshotSelectionExportUiServices::PinnedCompletion completion = {});
    ScreenshotFilePinBatch::DuplicateFilter filePinDuplicateFilter(const QString& action);
    void restorePinnedWindows();
    void restoreActivePinnedGroupWindows();
    void printSelection() override;
    void airDropSelection() override;
    void cancelNativeImageDialog();
    void saveSelectionToFile() override;
    void saveSelectionWithSnowDialog();
    void saveRecognitionResultWithSystemDialog(const ScreenshotRecognitionFileSnapshot& snapshot);
    [[nodiscard]] ScreenshotSelectionImageOutput selectionImageOutput(ScreenshotExportTasks& tasks);
    void prepareFollowUpPin(ScreenshotExportTasks& tasks,
                            std::optional<QRect> recognitionBounds = std::nullopt);
    [[nodiscard]] std::shared_ptr<ScreenshotExportArtifact>
    nativeImageOutputArtifact(ScreenshotExportTasks& tasks);
    void saveSelectionWithSystemDialog(ScreenshotSelectionImageOutput output,
                                       ScreenshotExportTasks tasks);
    void quickSaveSelection() override {
        quickSaveSelection(ActionFeedback::Capture);
    }
    CaptureActionStart quickSaveSelection(ActionFeedback feedback);
    [[nodiscard]] qreal imageExportScale() const;
    void saveSourceToFile(ScreenshotExportSource source, const QString& outputPath,
                          ScreenshotImageFileFormat format, ScreenshotPdfOptions pdf,
                          ScreenshotImageEncodingOptions encoding, quint64 generation,
                          qreal outputScale, ScreenshotExportTasks tasks);
    void completeFileSave(ScreenshotExportTaskResult result, quint64 generation,
                          std::shared_ptr<ScreenshotExportArtifact> artifact = {},
                          bool manualSave = true,
                          ActionFeedback feedback = ActionFeedback::Capture);
    void cancelCapture() override;
    void cancelCaptureWithFocus(ScreenshotCaptureFocusDisposition focus);
    void copySelectionToClipboard() override;
    CaptureActionStart copySelection(bool userInitiated,
                                     ActionFeedback feedback = ActionFeedback::Capture);
    void publishRecognitionPayload(std::unique_ptr<QMimeData> mime,
                                   ScreenshotImageOutputOptions output, bool userInitiated);
    snow_shot::storage::ScreenshotExportContext captureExportContext(const QString& directory,
                                                                     const QString& filename) const;
    ScreenshotExportTasks tasksFor(ExportTrigger trigger, bool userInitiated = true);
    void saveImageForCopy(QImage image, quint64 generation, ScreenshotImageOutputOptions output,
                          std::optional<ScreenshotClipboardPlacement> placement = {},
                          std::optional<ScreenshotClipboardAppearance> appearance = {});
    void saveScrollingSnapshotForCopy(ScreenshotScrollingSnapshot snapshot, quint64 generation,
                                      ScreenshotImageOutputOptions output);
    void exportArtifact(std::shared_ptr<ScreenshotExportArtifact> artifact, quint64 generation,
                        ScreenshotImageOutputOptions output);
    void completeCopyExport(bool success, quint64 generation,
                            std::shared_ptr<ScreenshotExportArtifact> artifact = {});
    void startScreenRecording() override;
    void replicateStyleEdit(const SnowCanvasStyleEdit& edit, SnowCanvasWidget* source) override {
        m_displaySession.forEachOverlay([&](qsizetype, ScreenshotOverlayWindow* overlay) {
            if (overlay != nullptr && overlay->canvas() != nullptr && overlay->canvas() != source) {
                snow_shot::presentation::replicateScreenshotStyleEdit(*overlay->canvas(), edit);
            }
        });
    }
    void setShapeStyleFromToolbar(const SnowCanvasShapeStyle& style, quint32 properties,
                                  SnowCanvasShapeKind kind) override;
    void setTextStyleFromToolbar(const SnowCanvasTextStyle& style, quint32 properties) override;
    void setSequenceNumberStyleFromToolbar(const SnowCanvasSerialNumberStyle& style) override;
    void setSequenceNumberStyleFromToolbar(const SnowCanvasSerialNumberStyle& style,
                                           quint32 properties);
    void decrementSelectedSequenceNumbers() override;
    void incrementSelectedSequenceNumbers() override;
    void createTextForSelectedSequenceNumber() override;
    void reorderSelectedElements(SnowCanvasSelectionOrder order) override;
    void alignSelectedElements(SnowCanvasSelectionAlignment alignment) override;
    void setSelectedElementsOpacity(qreal opacity) override;
    void duplicateSelectedElements() override;
    QByteArray selectedDrawTemplatePayload() override;
    void insertDrawTemplate(const QByteArray& payload) override;
    void deleteSelectedElements() override;
    void deleteAllElements() override;
    void repositionToolbarForContentChange() override;
    void repositionToolbarForPresentationChange() override;
    void toggleSelectionAspectRatioLockFromToolbar() override;
    void
    setSelectionAspectRatioPresetFromToolbar(ScreenshotSelectionAspectRatioPreset preset) override;
    ScreenshotSelectionToolbarQuickSets selectionQuickSetsForToolbar() const override;
    void applySelectionParamsFromToolbar(const ScreenshotSelectionParams& params) override;
    void openSelectionResizeModalFromToolbar() override;
    void hideColorPickersForScreenshotUi() override;
    void hideColorPicker();
    void updateGuideLinesForScreenshotUi(const QPoint& globalPosition) override;
    void beginCanvasColorSampling(adqt::widgets::AdColorPicker* picker) override;
    void adjustSelectionFromToolbar(int minDx, int minDy, int maxDx, int maxDy) override;
    void setSelectionCornerRadiusFromToolbar(int radius) override;
    void setSelectionEffectWidthFromToolbar(int effectWidth) override;
    void adjustSelectionEffectsFromWheel(int radiusDelta, int effectDelta) override {
        m_selectionEditWorkflow->adjustSelectionEffectsFromWheel(radiusDelta, effectDelta);
    }
    void setSelectionToolbarHovered(bool hovered) override;
    void setSelectionToolbarPopupVisible(bool visible) override;

    ScreenshotController& owner;
    ScreenshotDeferredPresentation m_deferredPresentation;
    std::function<std::function<void()>()> m_prepareCaptureAcquisition;
    bool m_capturePreparing = false;
    bool m_shuttingDown = false;
    ScreenshotSelectorCoordinator* m_selectorCoordinator = nullptr;
    ScreenshotCaptureState m_captureState;
    std::unique_ptr<snow_shot::presentation::WindowShortcutManager> m_windowShortcutManager;
    snow_shot::presentation::WindowShortcutManager::InputSuspensionHandle
        m_selectionToolbarPopupInputSuspension = 0;
    std::unique_ptr<ScreenshotOverlayEventAdapter> m_overlayEventAdapter;
    std::unique_ptr<ScreenshotOverlayCoordinator> m_overlayCoordinator;
    std::unique_ptr<ScreenshotPresentationServices> m_presentationServices;
    std::unique_ptr<ScreenshotCaptureRuntimeAdapter> m_captureRuntime;
    std::unique_ptr<ScreenshotCaptureWorkflow> m_captureWorkflow;
    std::unique_ptr<ScreenshotDisplayConfigurationObserver> m_displayConfigurationObserver;
    std::unique_ptr<ScreenshotSelectionSettingsStore> m_selectionSettings;
    std::unique_ptr<ScreenshotExportService> m_exportService;
    std::unique_ptr<ScreenshotSelectionExportUiServices> m_selectionExportUiServices;
    snow_shot::presentation::PinnedWindowGroupManager* m_groupManager = nullptr;
    std::unique_ptr<ScreenshotSelectionEditWorkflow> m_selectionEditWorkflow;
    std::unique_ptr<snow_shot::platform::PhysicalCursor> m_physicalCursor;
    std::unique_ptr<ScreenshotColorPickerController> m_colorPickerController;
    std::unique_ptr<ScreenshotCanvasColorSamplingSession> m_canvasColorSampling;
    ScreenshotCanvasColorSampler m_canvasColorSampler;
    std::unique_ptr<ScreenshotToolbarPresenter> m_toolbarPresenter;
    std::unique_ptr<ScreenshotToolCommandWorkflow> m_toolCommandWorkflow;
    quint64 m_toolActivationGeneration = 0;
    quint64 m_queuedRecognitionRequestId = 0;
    ScreenshotOcrRecognitionPort* m_ocrRecognition = nullptr;
    std::unique_ptr<ScreenshotOcrRecognitionService> m_ownedOcrRecognition;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    struct AutomaticQrConfirmation {
        quint64 sessionId;
        quint64 captureEpoch;
    };
    std::unique_ptr<ScreenshotQrRecognitionPort> m_qrRecognition;
    std::unique_ptr<ScreenshotQrController> m_qrController;
    QTimer m_qrConfirmationTimer;
    std::optional<AutomaticQrConfirmation> m_pendingQrConfirmation;
    std::optional<quint64> m_qrScannedSession;
    QPointer<ScreenshotToolPalette> m_qrPalette;
#endif
    std::unique_ptr<ScreenshotMessageService> m_messages;
    std::unique_ptr<ScreenshotOcrController> m_ocrController;
    QPointer<adqt::widgets::AdModal> m_copyAfterRecognitionPrompt;
    std::unique_ptr<ScreenshotSelectionResizeWorkflow> m_selectionResizeWorkflow;
    std::unique_ptr<ScreenshotScrollingCaptureController> m_scrollingCaptureController;
    struct PendingScrollingStart {
        QPointer<adqt::widgets::AdModal> modal;
        QPointer<ScreenshotOverlayWindow> keyboardOwner;
        quint64 sessionId;
        quint64 selectionRevision;
        snow_shot::presentation::WindowShortcutManager::InputSuspensionHandle suspension;
    };
    std::optional<PendingScrollingStart> m_pendingScrollingStart;
    bool m_scrollingInterfaceAcknowledged = false;
    bool m_scrollingToolbarMoved = false;
    WId m_scrollingDragToolbarId = 0;
    std::unique_ptr<ScreenshotOverlayInputHandler> m_overlayInputHandler;
    std::unique_ptr<ScreenshotOverlayShortcutController> m_overlayShortcutController;
    std::unique_ptr<snow_shot::presentation::ScreenshotShortcutExitConfirmation>
        m_shortcutExitConfirmation;
    std::unique_ptr<ScreenshotSelectorWorkflow> m_selectorWorkflow;
    QPointer<ScreenshotOverlayWindow> m_keyboardOwnerOverlay;
    bool m_canvasColorSamplingCursorOverridden = false;
    std::unique_ptr<snow_shot::presentation::WindowCaptureExclusion> m_recaptureExclusion;
    std::unique_ptr<snow_shot::presentation::WindowInputTransparency> m_recaptureInputTransparency;
#if defined(Q_OS_WIN) || defined(_WIN32)
    std::unique_ptr<snow_shot::platform::windows::CursorRefresh> m_recaptureCursorRefresh;
#endif
#ifdef Q_OS_MACOS
    QPointer<QWidget> m_captureBackgroundWindow;
    std::unique_ptr<snow_shot::platform::macos::ScreenshotSessionFocus> m_sessionFocus =
        snow_shot::platform::macos::createScreenshotSessionFocus(
            {}, [this] { return m_captureBackgroundWindow.data(); });
    std::unique_ptr<snow_shot::platform::macos::RecaptureFocus> m_recaptureFocus;
    QPointer<ScreenshotOverlayWindow> m_recaptureKeyboardOwner;
#endif
    QVector<QPointer<QWidget>> m_recaptureHiddenWindows;
    QElapsedTimer m_recaptureHideTimer;
    quint64 m_recaptureGeneration = 0;
    bool m_recaptureBusy = false;
    quint64 m_imageExportGeneration = 0;
    std::function<void()> m_playShutterSound = playCameraShutterSound;
#ifdef SNOW_SHOT_CONTROLLER_LIFETIME_TESTS
    std::function<QString(const QString&, QString*)> m_manualSaveDialogForTest;
#endif
    std::shared_ptr<snow_shot::presentation::LiveWindowSource> m_livePinInitializing;
    QSet<quint64> m_activeImageExports;
    std::function<void()> m_cancelSaveDialog;
    std::function<void()> m_cancelNativeImageDialog;
    QPointer<ScreenshotPrintService> m_printService;
    std::shared_ptr<ScreenshotExportArtifact> m_printArtifact;
    bool m_printPending = false;
    QPointer<ScreenshotAirDropService> m_airDropService;
    std::shared_ptr<ScreenshotExportArtifact> m_airDropArtifact;
    bool m_airDropPending = false;
    QHash<quint64, quint64> m_imageExportCaptureEpochs;
    quint64 m_captureEpoch = 0;
    ScreenshotExportJobHandle m_exportJob;
    std::vector<std::weak_ptr<ScreenshotExportArtifact>> m_saveArtifacts;
    QHash<quint64, ScreenshotExportJobHandle> m_recognitionSaveJobs;
    quint64 m_nextRecognitionSaveId = 0;
    ScreenshotClipboardCommitScope m_clipboardScope;
    ScreenshotExportJobHandle m_clipboardPinJob;
    QString m_pendingClipboardReservation;
    ScreenshotFilePinBatch m_filePinBatch;
    ScreenshotFilePinQueue m_filePinQueue;
    quint64 m_clipboardPinGeneration = 0;
    ScreenshotPinSourceTracker m_pinSources{QApplication::clipboard()};
    snow_shot::storage::PinnedSourceIdentity m_pendingClipboardIdentity;
    QString m_pendingClipboardGroup;
    bool m_pendingClipboardShake = false;
    bool m_clipboardDecodeBeforePresentation = false;
    PendingCaptureCommand m_pendingCaptureCommand;
    QSet<QObject*> m_backgroundCopies;
    bool m_ocrFromQuickOcrAction = false;
    quint64 m_ocrActivationId = 0;
    quint64 m_ocrAutoActionHandledActivationId = 0;
    SnowCanvasRuntime m_canvasRuntime;
    std::unique_ptr<ScreenshotAutoFilterController> m_autoFilterController;
    ScreenshotGeometryMapper m_geometry;
    ScreenshotDisplaySession m_displaySession;
    ScreenshotInteractionState m_interaction;
    ScreenshotSelectionModel m_selection;
    ScreenshotIntelligentSelectionModel m_intelligentSelection;
    QSet<SnowCanvasTool> m_quickSelectionDisabledTools;
    std::function<bool(bool, bool, bool, bool)> m_recordingPermissionCheck;
#ifdef Q_OS_MACOS
    std::optional<snow_shot::presentation::AppPermissionSnapshot> m_recordingPreviewPermissions;
#endif
    std::unique_ptr<ScreenRecordingController> m_screenRecordingController;
    bool m_constructingRecognitionFeature = false;
    bool m_constructingScrollingFeature = false;
    bool m_constructingRecordingFeature = false;
    bool m_constructingExportFeature = false;
    bool m_constructingCanvasSamplingUi = false;
};

ScreenshotController::Impl::Impl(ScreenshotController& controller,
                                 snow_shot::presentation::PinnedWindowGroupManager* groupManager,
                                 ScreenshotOcrRecognitionPort* sharedOcrRecognition)
    : owner(controller),
      m_deferredPresentation(controller,
                             {[this] {
                                  const QPointer<ScreenshotController> guard(&owner);
                                  m_captureWorkflow->prewarmResources();
                                  if (guard && m_captureState.sessionId == 0 &&
                                      m_captureState.sessionState ==
                                          ScreenshotSessionState::IdlePrepared &&
                                      m_overlayCoordinator->toolbar() == nullptr) {
                                      // Build the hidden toolbar in the startup pass so the first
                                      // capture can dispatch its display and selector results
                                      // sooner.
                                      static_cast<void>(m_overlayCoordinator->ensureToolbar());
                                  }
                              },
                              [this] {
                                  if (!ensureExportFeature() || !m_selectionExportUiServices)
                                      return;
                                  QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
                                  if (!screen)
                                      screen = QGuiApplication::primaryScreen();
                                  m_selectionExportUiServices->prewarmPinnedWindow(screen);
                              },
                              [this] {
                                  if (ensureExportFeature() && m_selectionExportUiServices)
                                      m_selectionExportUiServices->restorePersistedWindows();
                              }}),
      m_groupManager(groupManager), m_ocrRecognition(sharedOcrRecognition),
      m_canvasRuntime(
          SnowCanvasRuntimeConfig{snow_shot::presentation::screenshotCanvasToolStyleDefaults()}) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrConfirmationTimer.setSingleShot(true);
    QObject::connect(&m_qrConfirmationTimer, &QTimer::timeout, &owner,
                     [this] { tryStartScheduledAutomaticQrRecognition(); });
#endif
    createPresentationInfrastructure();
    reloadUiPreferences();
    snow_shot::presentation::bindCanvasDrawingPreferences(
        m_canvasRuntime, owner, [this](const QSet<SnowCanvasTool>& tools) {
            m_quickSelectionDisabledTools = tools;
            if (m_presentationServices != nullptr) {
                m_presentationServices->setQuickSelectionDisabledTools(tools);
            }
        });
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    if (storage.isInitialized()) {
        QObject::connect(
            &storage.configuration(), &snow_shot::storage::ConfigurationStore::valueChanged, &owner,
            [this](const QString& key, const QJsonValue& value) {
                if (key == QStringLiteral("screenshot_selection/smart_selection")) {
                    updateSmartSelectionSettingForCurrentSession(
                        smartSelectionModeForCurrentRequest());
                } else if (key == QStringLiteral("screenshot/capture_ui_in_scrolling_screenshot")) {
                    if (m_scrollingCaptureController)
                        static_cast<void>(m_scrollingCaptureController->restart());
                } else if (key == QStringLiteral("screenshot/auto_recognize_qr_code")) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
                    cancelScheduledAutomaticQrRecognition();
                    if (m_qrController)
                        m_qrController->setEnabled(value.toBool());
#endif
                    if (value.toBool())
                        startAutomaticQrRecognition();
                    synchronizeQrToolbar();
                } else if (key.startsWith(QStringLiteral("screenshot_ui/"))) {
                    reloadUiPreferences();
                } else if (key.startsWith(QStringLiteral("screenshot_shortcuts/")) &&
                           m_presentationServices != nullptr) {
                    m_presentationServices->reloadConfiguredShortcuts();
                    if (!m_interaction.inactive()) {
                        m_presentationServices->updateOverlayState();
                    }
                }
            });
    }
    createSelectionWorkflows();
    createSelectorWorkflow();
    createToolCommandWorkflow();
    createCaptureRuntimeAdapter();
    createCaptureWorkflow();
    createDisplayConfigurationObserver();
    createOverlayInputPipeline();
    createToolbarCommands();
    connectSelectorSignals();
}

snow_shot::SmartSelectionMode
ScreenshotController::Impl::smartSelectionModeForCurrentRequest() const {
    return snow_shot::storage::ApplicationStorage::instance().smartSelectionMode();
}

void ScreenshotController::Impl::updateSmartSelectionSettingForCurrentSession(
    snow_shot::SmartSelectionMode mode) {
    if (!m_interaction.inactive() && m_selectorWorkflow != nullptr)
        m_selectorWorkflow->updateSmartSelectionMode(mode);
}

void ScreenshotController::Impl::reloadUiPreferences() {
    ScreenshotUiPreferences preferences;
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    if (storage.isInitialized()) {
        const snow_shot::storage::ScreenshotUiSettings settings;
        preferences.selectionTransitionAnimation = settings.selectionTransitionAnimation();
        preferences.selectionDisplayUnit =
            screenshotSelectionDisplayUnitFromId(settings.selectionDisplayUnit());
        preferences.colorPickerDisplayMode =
            screenshotColorPickerDisplayModeFromString(settings.colorPickerDisplayMode());
        preferences.selectionBorderColor = settings.selectionBorderColor();
        preferences.selectionMaskColor = settings.selectionMaskColor();
        preferences.shortcutHintOpacity =
            static_cast<qreal>(settings.shortcutHintOpacity()) / 100.0;
        preferences.screenshotAreaTypeHintEnabled = settings.screenshotAreaTypeHintEnabled();
        preferences.showGuidesByDefault = settings.showGuidesByDefault();
        preferences.adaptiveGuideColors = settings.adaptiveGuideColors();
        preferences.cursorGuideLineColor = settings.cursorGuideLineColor();
        preferences.selectionCenterGuideLineColor = settings.selectionCenterGuideLineColor();
        preferences.selectionGridGuideLineColor = settings.selectionGridGuideLineColor();
        preferences.monitorCenterGuideLineColor = settings.monitorCenterGuideLineColor();
        preferences.colorPickerCenterGuideLineColor = settings.colorPickerCenterGuideLineColor();
    }
    if (m_presentationServices)
        m_presentationServices->setUiPreferences(preferences);
}

void ScreenshotController::Impl::hideColorPicker() {
    if (m_presentationServices)
        m_presentationServices->discardColorPickerPresentation();
    m_colorPickerController->hide();
}

ScreenshotOverlayWindow* ScreenshotController::Impl::overlayUnderCursor() const {
    const QPoint cursorPosition = m_displaySession.logicalCursorPosition();
    ScreenshotOverlayWindow* result = nullptr;
    m_displaySession.forEachActiveOverlay(
        [&result, &cursorPosition](qsizetype, const CapturedDisplayModel& display,
                                   ScreenshotOverlayWindow* overlay) {
            if (result == nullptr && overlay != nullptr && overlay->isVisible() &&
                display.logicalRect.contains(cursorPosition, false)) {
                result = overlay;
            }
        });
    return result;
}

ScreenshotOverlayWindow* ScreenshotController::Impl::overlayForWidget(QWidget* widget) const {
    if (widget == nullptr) {
        return nullptr;
    }

    QWidget* widgetWindow = widget->window();
    QWindow* widgetHandle = widgetWindow != nullptr ? widgetWindow->windowHandle() : nullptr;
    ScreenshotOverlayWindow* result = nullptr;
    m_displaySession.forEachActiveOverlay(
        [widget, widgetWindow, widgetHandle, &result](qsizetype, const CapturedDisplayModel&,
                                                      ScreenshotOverlayWindow* overlay) {
            if (result != nullptr || overlay == nullptr) {
                return;
            }
            if (widget == overlay || overlay->isAncestorOf(widget) || widgetWindow == overlay) {
                result = overlay;
                return;
            }

            QWindow* candidate = widgetHandle;
            QSet<QWindow*> visited;
            while (candidate != nullptr && !visited.contains(candidate)) {
                visited.insert(candidate);
                if (candidate == overlay->windowHandle()) {
                    result = overlay;
                    return;
                }
                candidate = candidate->transientParent();
            }

            // Before a QtTool surface has a native handle, Qt retains the
            // QObject parent used by setParent(owner, Qt::Tool).
            for (QWidget* parent = widgetWindow != nullptr ? widgetWindow->parentWidget() : nullptr;
                 parent != nullptr; parent = parent->parentWidget()) {
                if (parent == overlay || parent->window() == overlay) {
                    result = overlay;
                    return;
                }
            }
        });
    return result;
}

ScreenshotOverlayWindow* ScreenshotController::Impl::keyboardOwnerOverlay() const {
    if (m_keyboardOwnerOverlay != nullptr && m_keyboardOwnerOverlay->isVisible()) {
        return m_keyboardOwnerOverlay.data();
    }
    if (ScreenshotOverlayWindow* focused = overlayForWidget(QApplication::focusWidget())) {
        return focused;
    }
    return overlayUnderCursor();
}

void ScreenshotController::Impl::rememberKeyboardOwner(QWidget* widget) {
    ScreenshotOverlayWindow* overlay = overlayForWidget(widget);
    if (overlay != nullptr && overlay->isVisible()) {
        m_keyboardOwnerOverlay = overlay;
    }
}

void ScreenshotController::Impl::restoreKeyboardOwnerQueued(ScreenshotOverlayWindow* overlay) {
    QPointer<ScreenshotOverlayWindow> target(overlay != nullptr ? overlay : keyboardOwnerOverlay());
    if (target == nullptr) {
        return;
    }
    m_keyboardOwnerOverlay = target;
    const quint64 presentationGeneration = target->presentationGeneration();
    const QPointer<ScreenshotController> controller(&owner);
    QTimer::singleShot(0, &owner, [target, controller, presentationGeneration]() {
        if (!controller || target == nullptr ||
            !target->isPresentationCurrent(presentationGeneration) || !target->isVisible()) {
            return;
        }
        target->raise();
        target->activateWindow();
        if (target == nullptr || !target->isPresentationCurrent(presentationGeneration) ||
            !target->isVisible()) {
            return;
        }
        if (target->canvas() != nullptr) {
            target->canvas()->setFocus(Qt::OtherFocusReason);
        }
        if (target == nullptr || !target->isPresentationCurrent(presentationGeneration) ||
            !target->isVisible()) {
            return;
        }
        target->commitInitialSelectionCursor();
        QTimer::singleShot(0, target, [target, controller, presentationGeneration]() {
            if (!controller || target == nullptr ||
                !target->isPresentationCurrent(presentationGeneration) || !target->isVisible()) {
                return;
            }
            target->activateWindow();
            if (target == nullptr || !target->isPresentationCurrent(presentationGeneration) ||
                !target->isVisible()) {
                return;
            }
            if (target->canvas() != nullptr) {
                target->canvas()->setFocus(Qt::OtherFocusReason);
            }
        });
    });
}

snow_shot::presentation::ScreenshotCaptureCommandState ScreenshotController::Impl::commandState(
    const snow_shot::presentation::ScreenshotCaptureCommand& command) const {
    using Sink = ScreenshotToolbarCommandSink;
    snow_shot::presentation::ScreenshotCaptureCommandState state;
    state.supported = snow_shot::app::editionActionToolAvailable(command.item);
    state.checked = command.tool && *command.tool == m_interaction.activeTool();
    if (!state.supported || m_interaction.inactive() ||
        (command.requiresInteractiveImage && scrollingFileOnly()))
        return state;
    state.enabled = true;
    if (command.tool && isScreenshotRecognitionTool(*command.tool)) {
        state.enabled = !recognitionSelectionTooLarge();
    } else if (command.execute == &Sink::requestRecapture) {
        state.busy = m_recaptureBusy;
        state.enabled = canRecapture();
    } else if (command.execute == &Sink::undoCanvasEdit ||
               command.execute == &Sink::redoCanvasEdit) {
        if (const auto* toolbar = m_overlayCoordinator->toolbar(); toolbar && toolbar->palette())
            state.enabled = toolbar->palette()->canActivateScreenshotShortcut(command.shortcut);
        else
            state.enabled = command.execute == &Sink::undoCanvasEdit ? m_canvasRuntime.canUndo()
                                                                     : m_canvasRuntime.canRedo();
    }
    return state;
}

bool ScreenshotController::Impl::recognitionSelectionTooLarge() const {
    const auto pixels =
        screenshotSelectionRenderSpec(m_displaySession, m_selection.pixelSelection()).pixelSize;
    return !pixels.isEmpty() && !screenshotOcrImageWithinPixelLimit(pixels);
}

bool ScreenshotController::Impl::scrollingFileOnly() const {
    return m_scrollingCaptureController &&
           isScrollingScreenshotFileOnly(m_scrollingCaptureController->trimmedSize());
}

bool ScreenshotController::Impl::canActivateDrawingShortcut(const QString& toolId) const {
    if (const auto* toolbar = m_overlayCoordinator->toolbar())
        return toolbar->palette() && toolbar->palette()->canActivateDrawingShortcut(toolId);
    // Option cycling requires the active tool's controls. Ordinary drawing commands
    // can be preflighted before committing a provisional region or presenting its toolbar.
    return toolId == QStringLiteral("reset_canvas") ||
           ScreenshotToolPalette::drawingShortcutTool(toolId).has_value();
}

bool ScreenshotController::Impl::invoke(ScreenshotToolbarCommandSink::Action action) {
    const auto* command = snow_shot::presentation::captureCommandForAction(action);
    return command &&
           invokeCaptureCommand(*command, commandInvocation(*command, false));
}

bool ScreenshotController::Impl::invokeCaptureCommand(const ScreenshotCaptureCommand& command,
                                                      CaptureCommandInvocation invocation) {
    if (!commandState(command).enabled)
        return false;
    if (command.pending == CaptureAction::RecognizeText) {
        activateRecognitionTool(ScreenshotActiveTool::Ocr, RecognitionIntent::Activate, invocation);
        return true;
    }
    if (command.pending == CaptureAction::RecognizeTextAndCopy)
        return copyRecognitionInBackground(command.pending).accepted;
    (this->*command.execute)();
    return true;
}

bool ScreenshotController::Impl::activateScreenshotShortcut(const QString& actionId,
                                                            CaptureOrigin origin) {
    const auto* command = snow_shot::presentation::captureCommandForShortcut(actionId);
    if (!command)
        return false;
    const auto state = commandState(*command);
    if (!state.enabled)
        return false;
    const auto invocation =
        commandInvocation(*command, origin == CaptureOrigin::GlobalShortcut);
    if (command->pending == CaptureAction::RecognizeTextAndCopy)
        return invokeCaptureCommand(*command, invocation);
    if (auto* toolbar = m_overlayCoordinator->toolbar()) {
        if (auto* palette = toolbar->palette()) {
            if (m_interaction.selecting())
                toolbar->setRecognitionEnabled(
                    makeScreenshotToolbarPresentationState(m_interaction, m_selection)
                        .ocrAvailable);
            if ((invocation.feedback == ActionFeedback::Desktop || invocation.quickOcr) &&
                !state.checked)
                return palette->canActivateScreenshotShortcut(actionId) &&
                       invokeCaptureCommand(*command, invocation);
            return palette->activateScreenshotShortcut(actionId);
        }
    }
    if (state.checked) {
        setMoveTool();
        return true;
    }
    return invokeCaptureCommand(*command, invocation);
}

bool ScreenshotController::Impl::requestCancelCaptureViaShortcut() {
    const bool confirmationRequired =
        snow_shot::storage::ScreenshotSettings().confirmBeforeExitingViaShortcut();
    if (!confirmationRequired) {
        return invoke(&ScreenshotToolbarCommandSink::cancelCapture);
    }

    rememberKeyboardOwner(QApplication::focusWidget());
    const QPointer<ScreenshotOverlayWindow> keyboardOwner(keyboardOwnerOverlay());
    const QRectF dialogSelection = dialogSelectionBounds();
    ScreenshotOverlayWindow* dialogOwner = screenshotSelectionDialogOwner(
        m_displaySession, m_geometry, dialogSelection, keyboardOwner.data());
    if (dialogOwner == nullptr) {
        dialogOwner = overlayUnderCursor();
    }
    return m_shortcutExitConfirmation != nullptr &&
           m_shortcutExitConfirmation->request(true, dialogOwner);
}

void ScreenshotController::Impl::createPresentationInfrastructure() {
    m_windowShortcutManager =
        std::make_unique<snow_shot::presentation::WindowShortcutManager>(&owner);
    m_overlayEventAdapter = std::make_unique<ScreenshotOverlayEventAdapter>();
    m_overlayCoordinator = std::make_unique<ScreenshotOverlayCoordinator>(
        *m_overlayEventAdapter, m_canvasRuntime, *m_windowShortcutManager);
    QObject::connect(qApp, &QApplication::focusChanged, &owner,
                     [this](QWidget*, QWidget* focused) { rememberKeyboardOwner(focused); });
    m_messages = std::make_unique<ScreenshotMessageService>(
        m_displaySession, m_geometry, m_selection, [this]() {
            return m_overlayCoordinator != nullptr ? m_overlayCoordinator->toolbar() : nullptr;
        });
    m_physicalCursor = std::make_unique<snow_shot::platform::PhysicalCursor>();
    m_colorPickerController = std::make_unique<ScreenshotColorPickerController>(
        *m_overlayCoordinator, m_geometry, m_displaySession, *m_physicalCursor);
    m_toolbarPresenter = std::make_unique<ScreenshotToolbarPresenter>(*m_overlayCoordinator,
                                                                      m_geometry, m_displaySession);
    m_selectorCoordinator = new ScreenshotSelectorCoordinator(
        &owner, {}, [this] { return smartSelectionModeForCurrentRequest(); },
        [this] { return m_intelligentSelection.smartSelectionMode(); });
    m_selectionSettings = std::make_unique<ScreenshotSelectionSettingsStore>();
    m_presentationServices =
        std::make_unique<ScreenshotPresentationServices>(ScreenshotPresentationServicesContext{
            m_captureState,
            *m_overlayCoordinator,
            *m_toolbarPresenter,
            *m_colorPickerController,
            m_geometry,
            m_displaySession,
            m_interaction,
            m_selection,
            m_intelligentSelection,
            m_quickSelectionDisabledTools,
            [this] { synchronizeAutomaticQr(); },
            {},
            ScreenshotPresentationFrameScheduler::Backend::Automatic,
            [this] { return activeScrollingViewport(); },
        });
    QObject::connect(&snow_shot::shortcuts::ShortcutDisplayService::instance(),
                     &snow_shot::shortcuts::ShortcutDisplayService::displayChanged, &owner,
                     [this]() {
                         if (m_presentationServices != nullptr && !m_interaction.inactive()) {
                             m_presentationServices->updateOverlayState();
                         }
                     });
}

bool ScreenshotController::Impl::ensureRecognitionFeature() {
    if (m_ocrController != nullptr) {
        return true;
    }
    if (m_constructingRecognitionFeature || m_overlayCoordinator == nullptr ||
        m_colorPickerController == nullptr) {
        return false;
    }

    const QScopedValueRollback<bool> constructingGuard(m_constructingRecognitionFeature, true);
    ScreenshotOcrRecognitionService::Options ocrOptions;
    ocrOptions.offlineRoot =
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("assets/ocr"));
    if (m_ocrRecognition == nullptr) {
        m_ownedOcrRecognition =
            std::make_unique<ScreenshotOcrRecognitionService>(ocrOptions, &owner);
        m_ocrRecognition = m_ownedOcrRecognition.get();
    }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (!m_qrRecognition)
        m_qrRecognition = std::make_unique<ScreenshotQrRecognitionService>(&owner);
#endif
    m_ocrController = std::make_unique<ScreenshotOcrController>(
        ScreenshotOcrControllerContext{
            m_captureState,
            m_interaction,
            m_selection,
            m_displaySession,
            m_geometry,
            *m_overlayCoordinator,
            *m_ocrRecognition,
            [this](ScreenshotActiveTool tool) { commitRecognitionTool(tool); },
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
            m_qrRecognition.get(),
#else
            nullptr,
#endif
            [this]() { hideColorPicker(); },
            [this]() { cancelCapture(); },
            [this](const QPointF& canvasPosition) {
                return m_overlayInputHandler != nullptr
                           ? m_overlayInputHandler->selectionResizeDragModeAtCanvasPosition(
                                 canvasPosition)
                           : ScreenshotSelectionDragMode::None;
            },
            [this](const QPointF& canvasPosition) {
                return m_overlayInputHandler != nullptr &&
                       m_overlayInputHandler->beginSelectionResizeAtCanvasPosition(canvasPosition);
            },
            [this](const QPointF& canvasPosition) {
                if (m_overlayInputHandler != nullptr) {
                    m_overlayInputHandler->updateSelectionResizeAtCanvasPosition(canvasPosition);
                }
            },
            [this](const QPointF& canvasPosition) {
                if (m_overlayInputHandler != nullptr) {
                    m_overlayInputHandler->finishSelectionResizeAtCanvasPosition(canvasPosition);
                }
            },
            m_windowShortcutManager.get(),
            [this] { return requestCancelCaptureViaShortcut(); },
            [this] { return copyRecognitionInBackground(CaptureAction::Copy).accepted; },
        },
        &owner);
    QObject::connect(m_ocrController.get(), &ScreenshotOcrController::textResultChanged, &owner,
                     [this](bool available) { handleAutomaticTextRecognitionAction(available); });
    return true;
}

bool ScreenshotController::Impl::ensureScrollingFeature() {
    if (m_scrollingCaptureController != nullptr) {
        return true;
    }
    if (m_constructingScrollingFeature || m_overlayCoordinator == nullptr) {
        return false;
    }
    const QScopedValueRollback<bool> constructingGuard(m_constructingScrollingFeature, true);
    m_scrollingCaptureController = std::make_unique<ScreenshotScrollingCaptureController>(
        ScreenshotScrollingCaptureControllerContext{
            m_displaySession,
            m_geometry,
            *m_overlayCoordinator,
            [this]() { return m_captureState.restoreOriginalScreenColors; },
            []() {
                return snow_shot::storage::ScreenshotSettings().captureUiInScrollingScreenshot();
            },
            [this](const snow_shot::CaptureFailure& failure) {
                if (m_shuttingDown || !m_interaction.scrollingCapture())
                    return;
                setMoveTool();
                if (failure.silent())
                    return;
                if (failure.kind == snow_shot::CaptureFailure::Kind::OutputTooLarge) {
                    m_messages->warning(
                        QStringLiteral("scrolling-output-too-large"),
                        QCoreApplication::translate("ScreenshotController",
                                                    "Image too large. Processing stopped"));
                } else {
                    m_messages->warning(
                        QStringLiteral("scrolling-capture-failed"),
                        QCoreApplication::translate(
                            "ScreenshotController",
                            "Scrolling capture stopped. Check screen permissions and display "
                            "settings, then try again"));
                }
            },
            [this] { return m_captureState.presentationSuppressed; },
        },
        &owner);
    m_scrollingCaptureController->setAutoScrollIntervalMs(
        snow_shot::storage::ScreenshotSettings().scrollingAutoScrollIntervalMs());
    QObject::connect(m_scrollingCaptureController.get(),
                     &ScreenshotScrollingCaptureController::viewportMoved, &owner, [this] {
                         if (m_shuttingDown)
                             return;
                         const auto* toolbar = m_overlayCoordinator->toolbar();
                         const auto previousId = toolbar ? toolbar->internalWinId() : 0;
                         m_presentationServices->updateOverlayState();
                         placeScrollingToolbar(previousId);
                     });
    QObject::connect(m_scrollingCaptureController.get(),
                     &ScreenshotScrollingCaptureController::stateChanged, &owner, [this] {
                         if (m_shuttingDown)
                             return;
                         if (auto* toolbar = m_overlayCoordinator->toolbar();
                             toolbar && toolbar->palette())
                             toolbar->palette()->setScrollingFileOnly(scrollingFileOnly());
                     });
    return m_scrollingCaptureController != nullptr;
}

bool ScreenshotController::Impl::ensureRecordingFeature() {
    if (m_screenRecordingController != nullptr) {
        return true;
    }
    if (m_constructingRecordingFeature) {
        return false;
    }
    const QScopedValueRollback<bool> constructingGuard(m_constructingRecordingFeature, true);
    m_screenRecordingController = std::make_unique<ScreenRecordingController>(&owner);
    QObject::connect(m_screenRecordingController.get(),
                     &ScreenRecordingController::newRecordingRequested, &owner,
                     &ScreenshotController::captureAndStartScreenRecording);
    QObject::connect(m_screenRecordingController.get(),
                     &ScreenRecordingController::exportNotificationRequested, &owner,
                     &ScreenshotController::recordingExportNotificationRequested);
    QObject::connect(m_screenRecordingController.get(),
                     &ScreenRecordingController::captureActivityChanged, &owner,
                     [this](bool active) {
                         emit owner.captureActivityChanged(QStringLiteral("recording"), active);
                     });
    m_screenRecordingController->setPermissionCheck(m_recordingPermissionCheck);
#ifdef Q_OS_MACOS
    if (m_recordingPreviewPermissions)
        m_screenRecordingController->setPreviewPermissionSnapshot(*m_recordingPreviewPermissions);
#endif
    return m_screenRecordingController != nullptr;
}

bool ScreenshotController::Impl::ensureCanvasSamplingUi() {
    if (m_canvasColorSampling != nullptr) {
        return true;
    }
    if (m_constructingCanvasSamplingUi) {
        return false;
    }
    const QScopedValueRollback<bool> constructingGuard(m_constructingCanvasSamplingUi, true);
    m_canvasColorSampling = std::make_unique<ScreenshotCanvasColorSamplingSession>(owner);
    return m_canvasColorSampling != nullptr;
}

// Check that no other tool activation or capture took over during a Qt callback.
auto ScreenshotController::Impl::toolActivationGuard() const {
    return [this, lifetime = QPointer(&owner), session = m_captureState.sessionId,
            generation = m_toolActivationGeneration] {
        return lifetime && generation == m_toolActivationGeneration &&
               session == m_captureState.sessionId && !m_interaction.inactive();
    };
}

auto ScreenshotController::Impl::beginToolActivation() {
    ++m_toolActivationGeneration;
    return toolActivationGuard();
}

auto ScreenshotController::Impl::deactivateRecognition(ScreenshotToolActivationReason reason) {
    const auto current = beginToolActivation();
    if (!m_ocrController)
        return current;
    const bool wasActive = m_ocrController->active();
    if (reason == ScreenshotToolActivationReason::SelectionResize) {
        m_ocrController->deactivateForSelectionResize();
    } else {
        m_ocrController->deactivate();
    }
    if (wasActive && current())
        restoreKeyboardOwnerQueued(nullptr);
    return current;
}

void ScreenshotController::Impl::invalidateRecognitionSession() {
    ++m_toolActivationGeneration;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    cancelScheduledAutomaticQrRecognition();
    if (m_qrController)
        m_qrController->invalidate();
#endif
    if (m_ocrController != nullptr) {
        m_ocrController->invalidateSession();
    }
}

void ScreenshotController::Impl::createSelectionWorkflows() {
    m_selectionResizeWorkflow =
        std::make_unique<ScreenshotSelectionResizeWorkflow>(*m_selectionSettings);
    m_selectionEditWorkflow =
        std::make_unique<ScreenshotSelectionEditWorkflow>(ScreenshotSelectionEditWorkflowContext{
            owner,
            m_captureState,
            m_displaySession,
            m_geometry,
            m_interaction,
            m_selection,
            ScreenshotSelectionEditUiActions{
                [this]() { m_presentationServices->updateOverlayState(); },
                [this]() { m_presentationServices->showSelectionToolbar(); },
                [this]() { m_presentationServices->moveToolbar(); },
                [this]() { m_presentationServices->repositionToolbarForContentChange(); },
                [this]() {
                    if (!m_captureWorkflow->suppressCaptureToolbar()) {
                        m_presentationServices->showToolbar();
                    }
                },
                [this](QObject* modalParent, const ScreenshotSelectionResizeRequest& request,
                       ScreenshotApplySelectionCallback applySelection) {
                    return m_selectionResizeWorkflow->open(modalParent, request,
                                                           std::move(applySelection));
                },
                [this]() { hideColorPicker(); },
                [this](bool suppressed) {
                    m_presentationServices->setColorPickerSuppressed(suppressed);
                },
                [this]() { m_presentationServices->requestSelectionEffectPresentation(); },
            },
            [this](const ScreenshotSelectionParams& params) {
                m_selectionSettings->setSelectionEffects(params);
            },
            [this](ScreenshotSelectionAspectRatioPreset preset, bool locked) {
                m_selectionSettings->setAspectRatioPreference(preset, locked);
            },
        });
}

bool ScreenshotController::Impl::ensureExportFeature() {
    if (m_exportService != nullptr && m_selectionExportUiServices != nullptr) {
        return true;
    }
    if (m_constructingExportFeature || m_selectionSettings == nullptr) {
        return false;
    }

    const QScopedValueRollback<bool> constructingGuard(m_constructingExportFeature, true);
    auto exportService = std::make_unique<ScreenshotExportService>(ScreenshotExportServiceContext{
        m_displaySession,
        m_canvasRuntime,
        m_geometry,
    });
    auto exportUiServices = std::make_unique<ScreenshotSelectionExportUiServices>(
        m_ocrRecognition, nullptr,
        [controller = QPointer<ScreenshotController>(&owner)]() {
            if (controller != nullptr) {
                emit controller->showMainWindowRequested();
            }
        },
        [controller = QPointer<ScreenshotController>(&owner)]() {
            ScreenshotPinnedRecognitionProviders providers;
            if (controller == nullptr || controller->m_impl == nullptr ||
                !controller->m_impl->ensureRecognitionFeature()) {
                return providers;
            }
            providers.recognition = controller->m_impl->m_ocrRecognition;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
            providers.qrRecognition = controller->m_impl->m_qrRecognition.get();
#endif
            return providers;
        },
        m_groupManager, [this] { m_deferredPresentation.requestRestore(); });
    exportUiServices->setPresentationSuspended(m_captureWorkflow &&
                                               m_captureWorkflow->captureSuspended());
    m_exportService = std::move(exportService);
    exportUiServices->setRestoreFailureHandler([this]() {
        m_messages->error(QStringLiteral("restore-pinned"),
                          owner.tr("The pinned window could not be restored"));
    });
    exportUiServices->setVisibilityFailureHandler([this]() {
        m_messages->error(QStringLiteral("hide-pinned"),
                          owner.tr("The pinned windows could not be hidden"));
    });
    m_selectionExportUiServices = std::move(exportUiServices);
    return true;
}

void ScreenshotController::Impl::createSelectorWorkflow() {
    m_selectorWorkflow =
        std::make_unique<ScreenshotSelectorWorkflow>(ScreenshotSelectorWorkflowContext{
            m_captureState,
            *m_selectorCoordinator,
            *m_overlayCoordinator,
            m_displaySession,
            m_geometry,
            m_interaction,
            m_selection,
            m_intelligentSelection,
            ScreenshotSelectorPresentationCallbacks{
                [this]() { m_presentationServices->updateOverlayState(); },
                [this]() { m_presentationServices->refreshCursorPresentation(); },
                [this]() { m_presentationServices->hideToolbar(); },
                [this]() { m_presentationServices->updateOverlayCursors(); },
                [this](quint64 sessionId) {
                    if (m_captureWorkflow != nullptr) {
                        m_captureWorkflow->handleInitialSmartSelectionResolved(sessionId);
                    }
                },
            },
        });
}

void ScreenshotController::Impl::createToolCommandWorkflow() {
    m_toolCommandWorkflow =
        std::make_unique<ScreenshotToolCommandWorkflow>(ScreenshotToolCommandWorkflowContext{
            m_captureState,
            ScreenshotToolCommandActions{
                [this]() {
                    return m_intelligentSelection.smartSelectionEnabled() &&
                           m_selectorCoordinator->ready();
                },
                [this]() { m_selectorWorkflow->startRefresh(); },
                [this](const QPoint& physicalPoint) {
                    static_cast<void>(m_selectorWorkflow->updateSelectionAt(physicalPoint));
                },
                [this]() { m_selectorWorkflow->clearSelection(); },
                [this](bool enabled) {
                    m_overlayCoordinator->setCanvasInteractionEnabled(m_displaySession, enabled);
                },
                [this](SnowCanvasTool tool) {
                    m_overlayCoordinator->setCanvasTool(m_displaySession, tool);
                },
                [this](SnowCanvasShapeStyle* outStyle) {
                    return m_overlayCoordinator->tryCurrentRectangleStyle(m_displaySession,
                                                                          outStyle);
                },
                [this](const SnowCanvasShapeStyle& style, quint32 properties,
                       SnowCanvasShapeKind kind) {
                    m_overlayCoordinator->setShapeStylePatch(m_displaySession, style, properties,
                                                             kind);
                },
                [this](const SnowCanvasFilterStyle& style, quint32 properties) {
                    m_overlayCoordinator->setFilterStyle(m_displaySession, style, properties);
                },
                [this](const SnowCanvasWatermarkConfig& config) {
                    m_overlayCoordinator->setWatermarkConfig(m_displaySession, config);
                },
                [this](const SnowCanvasSpotlightConfig& config) {
                    m_overlayCoordinator->setSpotlightConfig(m_displaySession, config);
                },
                [this](const SnowCanvasTextStyle& style, quint32 properties) {
                    m_overlayCoordinator->setTextStyle(m_displaySession, style, properties);
                },
                [this](const SnowCanvasSerialNumberStyle& style,
                       std::optional<quint32> properties) {
                    m_overlayCoordinator->setSequenceNumberStyle(m_displaySession, style,
                                                                 properties);
                },
                [this](qint64 delta) {
                    m_overlayCoordinator->adjustSelectedSequenceNumbers(m_displaySession, delta);
                },
                [this]() {
                    m_overlayCoordinator->createTextForSelectedSequenceNumber(m_displaySession);
                },
                [this](int direction) {
                    return m_overlayCoordinator->stepToolbarStrokeWidth(direction);
                },
                [this]() { m_presentationServices->updateOverlayState(); },
                [this]() { m_presentationServices->updateOverlayCursors(); },
                [this]() { m_presentationServices->raiseToolbarForCanvasInteraction(); },
            },
            m_displaySession,
            m_geometry,
            m_interaction,
            m_selection,
            m_intelligentSelection,
        });
}

void ScreenshotController::Impl::createCaptureRuntimeAdapter() {
    m_captureRuntime =
        std::make_unique<ScreenshotCaptureRuntimeAdapter>(ScreenshotCaptureRuntimeAdapterContext{
            *m_selectorCoordinator,
            *m_selectorWorkflow,
            *m_overlayCoordinator,
            m_canvasRuntime,
        });
}

void ScreenshotController::Impl::createCaptureWorkflow() {
    m_captureWorkflow =
        std::make_unique<ScreenshotCaptureWorkflow>(ScreenshotCaptureWorkflowContext{
            m_captureState,
            *m_captureRuntime,
            m_geometry,
            m_displaySession,
            m_interaction,
            m_selection,
            m_intelligentSelection,
            ScreenshotCapturePresentationCallbacks{
                [this]() { m_presentationServices->updateOverlayState(); },
                [this]() { m_presentationServices->refreshCursorPresentation(); },
                [this]() { handleCapturePresented(); },
                []() {},
                [this]() { m_presentationServices->resetPresentation(); },
                [this]() {
                    cancelPendingScrollingStart(false);
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
                    cancelScheduledAutomaticQrRecognition();
#endif
                    // A recapture may be hiding the same windows that this session is retiring.
                    // Release the native exclusion without restoring those windows.
                    if (m_recaptureBusy) {
                        m_recaptureHiddenWindows.clear();
#ifdef Q_OS_MACOS
                        m_recaptureKeyboardOwner.clear();
#endif
                        if (!m_captureWorkflow->recaptureInProgress()) {
                            finishRecapture(false, false);
                        }
                    }
                    cancelNativeImageDialog();
                    clearCanvasColorSampling();
                    if (m_selectionResizeWorkflow != nullptr) {
                        m_selectionResizeWorkflow->cancel();
                    }
                },
            },
            [this](ScreenshotCaptureEndReason reason) { terminateCapture(reason); },
            [this]() { return smartSelectionModeForCurrentRequest(); },
            [this]() {
                if (m_overlayCoordinator != nullptr) {
                    m_overlayCoordinator->refreshCanvasCreationStyles(
                        m_displaySession,
                        snow_shot::presentation::screenshotCanvasToolStyleDefaults());
                }
            },
            [this]() { restoreSelectionPreferences(); },
            []() { return snow_shot::storage::ScreenshotSettings().restoreOriginalScreenColors(); },
            []() {
                return snow_shot::storage::ScreenshotSettings().showCursor(
                    snow_shot::storage::ScreenshotType::Normal);
            },
            [this](bool succeeded, const QString& errorMessage) {
                finishRecapture(succeeded, !succeeded && !errorMessage.isEmpty());
            },
            []() { return QCursor::pos(); },
            [this]() { return shouldPlayShutterSound(ShutterSoundTiming::CaptureStart); },
            [this]() { m_playShutterSound(); },
            [](bool) {},
            [this]([[maybe_unused]] ScreenshotCaptureFocusDisposition focus) {
#ifdef Q_OS_MACOS
                m_sessionFocus->beforeHide(focus ==
                                           ScreenshotCaptureFocusDisposition::RestorePrevious);
#endif
            },
            [] {},
            [this](const QString& error) {
                // Acquisition can fail before the background copy owns desktop feedback.
                if (m_pendingCaptureCommand.invocation.feedback == ActionFeedback::Desktop ||
                    m_pendingCaptureCommand.copiesRecognizedText()) {
                    QTimer::singleShot(0, &owner, [error] { showSilentResult(false, error); });
                }
            },
        });
}

bool ScreenshotController::Impl::applyDocumentPresentation(
    ScreenshotDocumentPresentation document) {
    if (document.displays.isEmpty() || document.canvasHistory.isEmpty())
        return false;

    const bool pointSources =
        std::any_of(document.displays.cbegin(), document.displays.cend(),
                    [](const auto& display) { return display.canvasUsesPoints; });
    QRect currentBounds;
    m_displaySession.forEachActiveDisplay(
        [&currentBounds](qsizetype, const CapturedDisplayModel& display) {
            currentBounds = currentBounds.united(
                ScreenshotGeometryMapper::displayCanvasRect(display).toAlignedRect());
        });
    if (pointSources) {
        m_displaySession.forEachImageSource(
            [&currentBounds](qsizetype, const CapturedDisplayModel& source) {
                currentBounds = currentBounds.united(source.imageSourceCanvasRect);
            });
    }
    const QRect bounds = pointSources
                             ? currentBounds.united(document.recordedCanvasBounds)
                             : currentBounds;
    if (!m_selection.applyParams(document.selection, bounds) && !document.selection.region)
        return false;

    SnowCanvasRuntime replacement(
        SnowCanvasRuntimeConfig{snow_shot::presentation::screenshotCanvasStyleDefaults()});
    if (!replacement.restoreDocumentSession(document.canvasHistory) &&
        !replacement.restoreDocumentHistory(document.canvasHistory)) {
        return false;
    }
    const QByteArray documentHistory = replacement.serializeDocumentHistory();
    if (documentHistory.isEmpty() ||
        !m_canvasRuntime.restoreDocumentHistoryPreservingEditorStyles(documentHistory)) {
        return false;
    }

    QVector<CapturedDisplayModel> sources;
    if (pointSources) {
        sources.reserve(document.displays.size());
        for (const auto& saved : document.displays) {
            CapturedDisplayModel source;
            source.stableId = saved.stableId;
            source.name = saved.name;
            source.nativeDisplayId = saved.nativeDisplayId;
            source.image = saved.image;
            source.cursorPatch = saved.cursorPatch;
            source.cursorPixelRect = saved.cursorPixelRect;
            source.imageSourceCanvasRect = saved.sourceCanvasRect.value_or(
                QRect(saved.sourceCanvasOrigin.value_or(QPoint()), saved.image.size()));
            source.canvasRect = source.imageSourceCanvasRect;
            source.canvasUsesPoints = saved.canvasUsesPoints;
            source.backingScale =
                saved.backingScale > 0
                    ? saved.backingScale
                    : std::max(source.image.width() / double(source.canvasRect.width()),
                               source.image.height() / double(source.canvasRect.height()));
            source.active = true;
            sources.push_back(std::move(source));
        }
    }
    m_displaySession.setImageSources(std::move(sources));
    m_displaySession.cursorVisible = document.cursorVisible;
    m_displaySession.cursorAvailable = document.cursorAvailable;

    QVector<qsizetype> current;
    m_displaySession.forEachActiveDisplay(
        [&current](qsizetype index, const CapturedDisplayModel&) { current.push_back(index); });
    QVector<int> matchedSaved(current.size(), -1);
    QVector<bool> savedUsed(document.displays.size(), false);
    auto matchPass = [&](auto matches) {
        for (qsizetype currentOrder = 0; currentOrder < current.size(); ++currentOrder) {
            if (matchedSaved[currentOrder] >= 0)
                continue;
            const CapturedDisplayModel& display =
                m_displaySession.displayAt(current[currentOrder]);
            for (qsizetype savedIndex = 0; savedIndex < document.displays.size(); ++savedIndex) {
                if (!savedUsed[savedIndex] && matches(display, document.displays[savedIndex])) {
                    matchedSaved[currentOrder] = static_cast<int>(savedIndex);
                    savedUsed[savedIndex] = true;
                    break;
                }
            }
        }
    };
    matchPass([](const CapturedDisplayModel& currentDisplay,
                 const ScreenshotDocumentDisplay& savedDisplay) {
        return !currentDisplay.stableId.isEmpty() &&
               currentDisplay.stableId == savedDisplay.stableId;
    });
    matchPass([](const CapturedDisplayModel& currentDisplay,
                 const ScreenshotDocumentDisplay& savedDisplay) {
        return !currentDisplay.name.isEmpty() && currentDisplay.name == savedDisplay.name;
    });
    matchPass([](const CapturedDisplayModel&, const ScreenshotDocumentDisplay&) { return true; });

    for (qsizetype currentOrder = 0; currentOrder < current.size(); ++currentOrder) {
        CapturedDisplayModel& display = m_displaySession.displayAt(current[currentOrder]);
        display.cursorPatch = {};
        display.cursorPixelRect = {};
        const int savedIndex = matchedSaved[currentOrder];
        if (savedIndex < 0) {
            display.image = QImage();
            display.imageSourceCanvasRect = QRect();
            continue;
        }
        const auto& saved = document.displays[savedIndex];
        display.image = saved.image;
        display.cursorPatch = saved.cursorPatch;
        display.cursorPixelRect = saved.cursorPixelRect;
        const auto monitorOrigin =
            ScreenshotGeometryMapper::displayCanvasRect(display).topLeft().toPoint();
        display.imageSourceCanvasRect = saved.sourceCanvasRect.value_or(
            QRect(saved.sourceCanvasOrigin.value_or(monitorOrigin), saved.image.size()));
        if (!saved.canvasUsesPoints && !saved.sourceCanvasOrigin &&
            display.imageSourceCanvasRect.topLeft() != monitorOrigin) {
            display.imageSourceCanvasRect = QRect(monitorOrigin, saved.image.size());
        }
    }

    m_interaction.cancelDrag();
    m_intelligentSelection.setSmartSelectionSuppressed(false);
    m_intelligentSelection.clearTransientState();
    if (!m_selection.hasPixelSelection())
        m_interaction.returnToSelectionMode(false);
    else
        m_interaction.confirmSelection();
    return true;
}

void ScreenshotController::Impl::handleCapturePresented() {
    if (auto* toolbar = m_overlayCoordinator->toolbar())
        toolbar->synchronizeCursorState();
    if (ensureExportFeature() && m_selectionExportUiServices != nullptr) {
        const auto* invocationDisplay = m_displaySession.startupDisplay();
        QScreen* screen = invocationDisplay ? invocationDisplay->screen.data() : nullptr;
        if (screen == nullptr) {
            screen = QGuiApplication::primaryScreen();
        }
        m_selectionExportUiServices->prewarmPinnedWindow(screen);
    }
}

void ScreenshotController::Impl::createDisplayConfigurationObserver() {
    m_displayConfigurationObserver = std::make_unique<ScreenshotDisplayConfigurationObserver>(
        [this](ScreenshotDisplayConfigurationObserver::Change change) {
            if (change == ScreenshotDisplayConfigurationObserver::Change::Recovery) {
                if (m_captureWorkflow)
                    m_captureWorkflow->handleDisplayRecovery();
                return;
            }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
            cancelScheduledAutomaticQrRecognition();
            if (m_qrController)
                m_qrController->invalidate();
#endif
            if (auto cancel = std::exchange(m_cancelSaveDialog, {}))
                cancel();
            cancelPendingScrollingStart(true);
            if (activeScrollingViewport()) {
                setMoveTool();
                m_messages->warning(
                    QStringLiteral("scrolling-display-changed"),
                    QCoreApplication::translate("ScreenshotController",
                                                "Scrolling capture stopped because the display "
                                                "configuration changed. Select the region again"));
            }
            if (m_captureWorkflow != nullptr) {
                m_captureWorkflow->handleDisplayConfigurationChanged();
            }
        },
        &owner);
    m_displayConfigurationObserver->connectApplicationSignals(qApp);
    m_displayConfigurationObserver->observeCurrentScreens();
}

void ScreenshotController::Impl::createOverlayInputPipeline() {
    m_shortcutExitConfirmation =
        std::make_unique<snow_shot::presentation::ScreenshotShortcutExitConfirmation>(
            *m_windowShortcutManager,
            [this] { invoke(&ScreenshotToolbarCommandSink::cancelCapture); },
            [this](QWidget* overlay) {
                restoreKeyboardOwnerQueued(static_cast<ScreenshotOverlayWindow*>(overlay));
            },
            &owner);
    const auto localShortcutInputAllowed = [this](const QKeyEvent* recognitionCopy) {
        using ShortcutManager = snow_shot::presentation::WindowShortcutManager;
        QWidget* focus = QApplication::focusWidget();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        if (m_qrController && m_qrController->ownsInput(focus))
            return false;
#endif
        if (ShortcutManager::focusAcceptsTextInput(focus) &&
            !(recognitionCopy && m_ocrController && m_ocrController->ownsTextEditorInput(focus) &&
              ShortcutManager::shortcutPreservesTextEditing(*recognitionCopy)))
            return false;
        bool allowed = true;
        m_displaySession.forEachOverlay([&allowed](qsizetype, ScreenshotOverlayWindow* overlay) {
            if (overlay && overlay->canvas() && overlay->canvas()->hasActiveTextEditing())
                allowed = false;
        });
        return allowed;
    };
    ScreenshotOverlayInputActions actions{
        [this](const QPoint& physicalPoint) {
            return m_selectorWorkflow->returnToSelection(physicalPoint);
        },
        [this](const QPoint& physicalPoint) {
            static_cast<void>(m_selectorWorkflow->requestHitTest(physicalPoint));
        },
        [this]() { m_selectorCoordinator->resetHitTestState(); },
        [this](ScreenshotOverlayWindow* overlay, ScreenshotSelectionDragMode dragMode) {
            m_overlayCoordinator->setOverlayCursor(overlay, dragMode);
        },
        [this]() { m_presentationServices->hideMainToolbar(); },
        [this]() { m_presentationServices->updateOverlayState(); },
        [this]() {
            if (!m_captureWorkflow->suppressCaptureToolbar()) {
                m_presentationServices->showToolbar();
            }
        },
        [this]() { m_presentationServices->showSelectionToolbar(); },
        [this]() { cancelCapture(); },
        [this](int delta) { return m_toolCommandWorkflow->stepStrokeWidth(delta); },
        [this](int delta) { return m_overlayCoordinator->stepToolbarSelectionOpacity(delta); },
        [this](int delta) { return m_overlayCoordinator->stepToolbarSpotlightOpacity(delta); },
        [this](int delta) { return m_overlayCoordinator->stepToolbarFilterIntensity(delta); },
        [this](int delta) {
            return m_overlayCoordinator->stepToolbarBrushFilterStrokeWidth(delta);
        },
        [this](int delta) { return m_overlayCoordinator->stepToolbarWatermarkFontSize(delta); },
        [this]() { copySelectionToClipboard(); },
        [localShortcutInputAllowed] { return localShortcutInputAllowed(nullptr); },
        [this](const QString& actionId) { return activateScreenshotShortcut(actionId); },
        [this](const QString& toolId) {
            ScreenshotToolbarWindow* toolbar =
                m_overlayCoordinator != nullptr ? m_overlayCoordinator->ensureToolbar() : nullptr;
            return toolbar != nullptr && toolbar->activateDrawingShortcut(toolId);
        },
        [this](ScreenshotOverlayWindow* overlay, const QPointF& localPosition) {
            m_presentationServices->requestColorPickerPresentation(overlay, localPosition);
        },
        [this](ScreenshotOverlayWindow* overlay, const QPointF& localPosition) {
            m_presentationServices->updatePointerPresentation(overlay, localPosition);
        },
        [this](const QPointF& virtualPosition) {
            m_presentationServices->requestSelectionDragColorPickerPresentation(virtualPosition);
        },
        [this]() {
            m_presentationServices->flushColorPickerPresentation();
            return m_colorPickerController->copyColorToClipboard(
                m_presentationServices->colorPickerContext());
        },
        [this]() {
            m_presentationServices->flushColorPickerPresentation();
            return m_colorPickerController->cycleFormat(
                m_presentationServices->colorPickerContext());
        },
        [this]() {
            m_presentationServices->flushColorPickerPresentation();
            return m_colorPickerController->toggleCoordinateMode(
                m_presentationServices->colorPickerContext());
        },
        [this](const QPoint& direction) { return moveCursorOnePixel(direction); },
        [this]() { handleSelectionConfirmed(); },
        [this](ScreenshotActiveTool tool, ScreenshotToolActivationReason reason) {
            return activateTool(tool, reason);
        },
        [this]() {
            if (m_canvasColorSampling)
                m_canvasColorSampling->end();
            m_canvasColorSampler.reset();
            setCanvasColorSamplingActive(false);
        },
        [this](ScreenshotOverlayWindow* overlay, const QPointF& localPosition) {
            const QImage preview = canvasColorPreviewAtPhysicalPoint(
                overlay, canvasColorPhysicalPositionAt(overlay, localPosition));
            return m_canvasColorSampling && m_canvasColorSampling->commit(preview, [this]() {
                m_canvasColorSampler.reset();
                setCanvasColorSamplingActive(false);
            });
        },
        [this]() {
            const ScreenshotToolbarWindow* toolbar =
                m_overlayCoordinator != nullptr ? m_overlayCoordinator->toolbar() : nullptr;
            return toolbar != nullptr && toolbar->isVisible();
        },
        [this](ScreenshotOverlayWindow* overlay, const QPointF& localPosition) {
            updateCanvasColorSamplingPreview(overlay, localPosition);
        },
        [this]() { return m_physicalCursor != nullptr && m_physicalCursor->isSupported(); },
        [this]() { return canRecapture(); },
        [this]() { return requestCancelCaptureViaShortcut(); },
        [this](const QPoint& point, quint32 displayId) {
            if (m_selectorWorkflow)
                static_cast<void>(m_selectorWorkflow->requestHitTest(point, displayId));
        },
        [this](const QString& actionId) {
            const auto* command = snow_shot::presentation::captureCommandForShortcut(actionId);
            return command && commandState(*command).enabled;
        },
        [this](const QString& toolId) { return canActivateDrawingShortcut(toolId); },
        [this](ScreenshotSelectionIntent intent) {
            if (intent == ScreenshotSelectionIntent::SupersedeWithCommand) {
                resetPendingCaptureRequest();
                m_captureWorkflow->enableCaptureToolbar();
            } else if (m_captureWorkflow->suppressCaptureToolbar()) {
                return;
            }
            if (auto* toolbar = m_overlayCoordinator->ensureToolbar()) {
                toolbar->suppressRememberedDrawingTool();
            }
        },
    };
    actions.currentLogicalCursorPosition = [this] {
        return m_displaySession.logicalCursorPosition();
    };
    actions.toggleGuidesForCurrentSession = [this] {
        return m_presentationServices->toggleGuideLines();
    };
    actions.cursorVisibilityAvailable = [this] { return screenshotCursorAvailable(); };
    actions.toggleCursorVisibility = [this] {
        return setScreenshotCursorVisible(!m_displaySession.cursorVisible);
    };
    actions.setEffectCursor = [](ScreenshotOverlayWindow* overlay,
                                 ScreenshotSelectionEffectHandle handle) {
        ScreenshotOverlayCanvasPresenter::setOverlayEffectCursor(overlay, handle);
    };
    actions.previewSelectionEffect = [this](ScreenshotSelectionEffectHandle handle, int value) {
        m_selectionEditWorkflow->previewSelectionEffect(handle, value);
    };
    actions.commitSelectionEffects = [this] { m_selectionEditWorkflow->commitSelectionEffects(); };
    actions.effectCanvas = [](const ScreenshotOverlayWindow* overlay) {
        return overlay != nullptr ? overlay->canvas() : nullptr;
    };
    actions.persistSelectionAspectRatioPreference =
        [this](ScreenshotSelectionAspectRatioPreset preset, bool locked) {
            m_selectionSettings->setAspectRatioPreference(preset, locked);
        };
    actions.requestSelectionDragPresentation = [this] {
        m_presentationServices->requestSelectionDragPresentation();
    };
    actions.adjustSelectionFromToolbar = [this](int minDx, int minDy, int maxDx, int maxDy) {
        m_selectionEditWorkflow->adjustSelectionFromToolbar(minDx, minDy, maxDx, maxDy);
    };
    actions.regionOperationAvailable = [this] { return !m_recaptureBusy; };
    actions.recognitionCopyInputAllowed = [localShortcutInputAllowed](const QKeyEvent& event) {
        return localShortcutInputAllowed(&event);
    };
    m_overlayInputHandler =
        std::make_unique<ScreenshotOverlayInputHandler>(ScreenshotOverlayInputHandlerContext{
            m_captureState,
            m_interaction,
            m_selection,
            m_intelligentSelection,
            m_geometry,
            m_displaySession,
            actions,
        });
    m_overlayShortcutController = std::make_unique<ScreenshotOverlayShortcutController>(
        *m_windowShortcutManager, *m_overlayInputHandler, m_interaction, m_intelligentSelection,
        std::move(actions), &owner);
    m_overlayEventAdapter->setEventTargets(
        *m_overlayInputHandler,
        [this]() { m_presentationServices->raiseToolbarForCanvasInteraction(); },
        [this](ScreenshotOverlayWindow* overlay, const QPointF& position) {
            m_presentationServices->updateCanvasPointerPresentation(overlay, position);
        });
}

bool ScreenshotController::Impl::moveCursorOnePixel(const QPoint& direction) {
    const bool canvasColorSampling =
        m_overlayInputHandler != nullptr && m_overlayInputHandler->canvasColorSamplingActive();
    if (m_physicalCursor == nullptr || m_colorPickerController == nullptr ||
        m_presentationServices == nullptr ||
        (!canvasColorSampling && !m_interaction.cursorMovementEnabled())) {
        return false;
    }

    // Cursor movement also serves recognition and the dedicated canvas eyedropper.
    if (m_captureState.presentationSuppressed || m_captureState.captureInProgress ||
        m_interaction.inactive() || m_interaction.scrollingCapture()) {
        return false;
    }

    const auto result = m_physicalCursor->movePixels(direction, 1, [this, canvasColorSampling] {
        if (canvasColorSampling)
            return;
        if (auto* overlay = overlayForWidget(QWidget::mouseGrabber()))
            overlay->confirmPendingCanvasDrag();
    });
    if (!result.commandApplied()) {
        return false;
    }
    // A successful native warp supersedes queued hover samples, even if its
    // resulting position could not be read or canvas sampling owns the cursor.
    m_presentationServices->discardColorPickerPresentation();
    if (!result.position.has_value()) {
        return true;
    }

    if (canvasColorSampling) {
        const CapturedDisplayModel* display =
            m_geometry.displayForPhysicalPoint(m_displaySession, result.position.value());
        ScreenshotOverlayWindow* overlay = m_displaySession.overlayForDisplay(display);
        if (display != nullptr && overlay != nullptr) {
            updateCanvasColorSamplingPreviewAtPhysicalPoint(overlay, result.position.value());
        }
        return true;
    }
    // A silent native warp dispatches input synchronously and may change the selection.
    m_presentationServices->refreshCursorPresentation(result.position);
    return true;
}

bool ScreenshotController::Impl::canRecapture() const {
    if (m_recaptureBusy || m_captureWorkflow == nullptr ||
        m_captureWorkflow->recaptureInProgress() ||
        m_captureState.sessionState != ScreenshotSessionState::Editing ||
        m_captureState.captureInProgress || !m_interaction.moveToolActive() ||
        m_interaction.dragging() || m_interaction.scrollingCapture() ||
        m_selection.regionOperationActive()) {
        return false;
    }
    if (snow_shot::presentation::WindowShortcutManager::focusAcceptsTextInput(
            QApplication::focusWidget())) {
        return false;
    }
    bool textEditing = false;
    m_displaySession.forEachOverlay([&textEditing](qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr && overlay->canvas() != nullptr &&
            overlay->canvas()->hasActiveTextEditing()) {
            textEditing = true;
        }
    });
    return !textEditing;
}

void ScreenshotController::Impl::setSelectionDisplayUnit(ScreenshotSelectionDisplayUnit unit) {
    if (!snow_shot::storage::ScreenshotUiSettings().setSelectionDisplayUnit(
            screenshotSelectionDisplayUnitId(unit))) {
        reloadUiPreferences();
    }
}

void ScreenshotController::Impl::setSelectionToolbarHidden(bool hidden) {
    if (m_overlayCoordinator != nullptr) {
        m_overlayCoordinator->setSelectionToolbarHidden(hidden);
    }
    if (!hidden && m_presentationServices != nullptr) {
        m_presentationServices->showSelectionToolbar();
    }
}

void ScreenshotController::Impl::requestRecapture() {
    if (!canRecapture()) {
        return;
    }

    cancelLivePinInitialization();
    m_recaptureBusy = true;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrController)
        m_qrController->setSuspended(true);
#endif
    const quint64 generation = ++m_recaptureGeneration;
    if (ScreenshotToolbarWindow* toolbar = m_overlayCoordinator->toolbar()) {
        toolbar->setRecaptureBusy(true);
    }
#if defined(Q_OS_WIN) || defined(_WIN32)
    if (m_captureState.captureCursor) {
        m_recaptureCursorRefresh =
            std::make_unique<snow_shot::platform::windows::CursorRefresh>(&owner);
    }
#endif
    prepareRecaptureWindows(generation);
}

void ScreenshotController::Impl::prepareRecaptureWindows(quint64 generation) {
    if (!m_recaptureBusy || generation != m_recaptureGeneration) {
        return;
    }

    const QVector<QWidget*> visibleWindows =
        m_overlayCoordinator->visibleRecaptureWindows(m_displaySession);


#if defined(Q_OS_WIN) || defined(_WIN32)
    if (snow_shot::platform::windows::supportsWindowCaptureExclusion()) {
        m_recaptureExclusion = std::make_unique<snow_shot::presentation::WindowCaptureExclusion>(
            snow_shot::platform::windows::setWindowExcludedFromCapture);
        m_recaptureInputTransparency =
            std::make_unique<snow_shot::presentation::WindowInputTransparency>(
                snow_shot::platform::windows::setWindowInputTransparent);
        bool excludedAll = true;
        for (QWidget* window : std::as_const(visibleWindows)) {
            if (!m_recaptureExclusion->exclude(window) ||
                !m_recaptureInputTransparency->enable(window)) {
                excludedAll = false;
                break;
            }
        }
        if (excludedAll) {
            beginRecaptureCapture(generation);
            return;
        }
        m_recaptureExclusion->restore();
        m_recaptureExclusion.reset();
        m_recaptureInputTransparency.reset();
    }
#endif

    m_recaptureHiddenWindows.clear();
    m_recaptureHiddenWindows.reserve(visibleWindows.size());
    for (QWidget* window : std::as_const(visibleWindows)) {
        m_recaptureHiddenWindows.push_back(window);
        window->hide();
    }
    m_recaptureHideTimer.start();
    QTimer::singleShot(0, &owner,
                       [this, generation]() { waitForRecaptureWindowsHidden(generation); });
}

void ScreenshotController::Impl::waitForRecaptureWindowsHidden(quint64 generation) {
    if (!m_recaptureBusy || generation != m_recaptureGeneration) {
        return;
    }

    bool hidden = true;
    for (const QPointer<QWidget>& window : std::as_const(m_recaptureHiddenWindows)) {
        if (window.isNull()) {
            continue;
        }
        bool nativeVisible = false;
#if defined(Q_OS_WIN) || defined(_WIN32)
        nativeVisible = snow_shot::platform::windows::isNativeWindowVisible(window.data());
#endif
        if (window->isVisible() || nativeVisible) {
            hidden = false;
            break;
        }
    }

    if (hidden) {
#if defined(Q_OS_WIN) || defined(_WIN32)
        if (!snow_shot::platform::windows::flushWindowComposition()) {
            finishRecapture(false, true);
            return;
        }
#endif
        beginRecaptureCapture(generation);
        return;
    }
    if (m_recaptureHideTimer.hasExpired(kRecaptureHideTimeoutMs)) {
        finishRecapture(false, true);
        return;
    }
    QTimer::singleShot(kRecaptureHidePollIntervalMs, &owner,
                       [this, generation]() { waitForRecaptureWindowsHidden(generation); });
}

void ScreenshotController::Impl::beginRecaptureCapture(
    quint64 generation, const QVector<std::uint32_t>& excludedWindowIds) {
    if (!m_recaptureBusy || generation != m_recaptureGeneration || m_captureWorkflow == nullptr) {
        finishRecapture(false, false);
        return;
    }
#if defined(Q_OS_WIN) || defined(_WIN32)
    if (m_recaptureCursorRefresh != nullptr) {
        m_recaptureCursorRefresh->refresh([this, generation](bool ready) {
            if (!m_recaptureBusy || generation != m_recaptureGeneration) {
                return;
            }
            if (!ready || !m_captureWorkflow->startRecapture()) {
                finishRecapture(false, true);
            }
        });
        return;
    }
#endif
    if (!m_captureWorkflow->startRecapture(excludedWindowIds)) {
        finishRecapture(false, false);
    }
}

void ScreenshotController::Impl::restoreRecaptureWindows() {
#ifdef Q_OS_MACOS
    m_recaptureFocus.reset();
    const QPointer<ScreenshotOverlayWindow> keyboardOwner = m_recaptureKeyboardOwner;
    m_recaptureKeyboardOwner.clear();
    if (keyboardOwner && keyboardOwner->isVisible() &&
        m_captureState.sessionState == ScreenshotSessionState::Editing) {
        snow_shot::platform::macos::activateWindow(keyboardOwner);
        restoreKeyboardOwnerQueued(keyboardOwner);
    }
#endif
#if defined(Q_OS_WIN) || defined(_WIN32)
    m_recaptureCursorRefresh.reset();
    const bool inputSurfacesChanged =
        m_recaptureInputTransparency != nullptr || !m_recaptureHiddenWindows.isEmpty();
#endif
    m_recaptureInputTransparency.reset();
    if (m_recaptureExclusion != nullptr) {
        m_recaptureExclusion->restore();
        m_recaptureExclusion.reset();
    }
    for (const QPointer<QWidget>& window : std::as_const(m_recaptureHiddenWindows)) {
        if (!window.isNull()) {
            window->show();
        }
    }
    m_recaptureHiddenWindows.clear();
#if defined(Q_OS_WIN) || defined(_WIN32)
    if (inputSurfacesChanged && !snow_shot::platform::windows::refreshCursorUnderPointer()) {
        qWarning("Could not refresh the cursor after restoring recapture windows");
    }
#endif
}

void ScreenshotController::Impl::finishRecapture(bool succeeded, bool reportFailure) {
    if (!m_recaptureBusy) {
        return;
    }
    ++m_recaptureGeneration;
    restoreRecaptureWindows();
    m_recaptureBusy = false;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrController)
        m_qrController->setSuspended(false);
#endif
    if (ScreenshotToolbarWindow* toolbar =
            m_overlayCoordinator != nullptr ? m_overlayCoordinator->toolbar() : nullptr) {
        toolbar->setRecaptureBusy(false);
        toolbar->synchronizeCursorState();
    }

    if (succeeded) {
        ++m_captureEpoch;
        invalidateRecognitionSession();
        startAutomaticQrRecognition();
        if (m_autoFilterController != nullptr) {
            m_autoFilterController->resetSession();
        }
        return;
    }
    if (reportFailure && m_messages != nullptr &&
        m_captureState.sessionState == ScreenshotSessionState::Editing) {
        m_messages->error(
            QStringLiteral("recapture"),
            QCoreApplication::translate("ScreenshotController", "Could not recapture the screen"));
    }
}

bool ScreenshotController::Impl::screenshotCursorAvailable() const {
    return m_displaySession.cursorAvailable && !m_captureState.captureInProgress &&
           !m_recaptureBusy && !m_interaction.scrollingCapture() &&
           (m_captureState.sessionState == ScreenshotSessionState::Editing ||
            m_captureState.sessionState == ScreenshotSessionState::OverlayVisible);
}

bool ScreenshotController::Impl::setScreenshotCursorVisible(bool visible) {
    if (!screenshotCursorAvailable())
        return false;
    if (visible == m_displaySession.cursorVisible)
        return true;
    m_displaySession.cursorVisible = visible;
    QRectF damage;
    m_displaySession.forEachImageSource([&](qsizetype, const CapturedDisplayModel& display) {
        const QRectF cursor = screenshotCursorCanvasRect(display);
        if (!cursor.isEmpty())
            damage = damage.isEmpty() ? cursor : damage.united(cursor);
    });
    const bool hasImageSources = m_displaySession.hasImageSources();
    const ScreenshotImageSource imageSource = screenshotDisplaySessionImageSource(m_displaySession);
    m_displaySession.forEachActiveOverlay(
        [&](qsizetype, const CapturedDisplayModel& display, ScreenshotOverlayWindow* overlay) {
            if (hasImageSources)
                overlay->setScreenshotImageSource(imageSource, damage, imageSource);
            else
                overlay->setScreenshotImageSource(screenshotDisplayImageSource(display, visible),
                                                  damage, imageSource);
        });
    const QPointer<ScreenshotController> lifetime(&owner);
    invalidateRecognitionSession();
    if (!lifetime)
        return true;
    // The source pixels changed. Leave recognition through the normal tool transition
    // unless a callback has already activated another tool or recognition session.
    if (isScreenshotRecognitionTool(m_interaction.activeTool()) &&
        (!m_ocrController || !m_ocrController->active()))
        setMoveTool();
    if (!lifetime)
        return true;
    if (m_autoFilterController)
        m_autoFilterController->resetSession();
    if (auto* toolbar = m_overlayCoordinator->toolbar())
        toolbar->synchronizeCursorState();
    m_presentationServices->updateOverlayState();
    m_presentationServices->refreshCursorPresentation();
    return true;
}

void ScreenshotController::Impl::createToolbarCommands() {
    m_overlayCoordinator->setToolbarCommandSinks(*this, *this);
}

void ScreenshotController::Impl::undoCanvasEdit() {
    if (m_ocrController != nullptr && m_ocrController->qrModeActive()) {
        return;
    }
    if (m_ocrController != nullptr && m_ocrController->editing()) {
        m_ocrController->undoTextEdit();
        return;
    }
    m_overlayCoordinator->undoCanvasEdit();
}

void ScreenshotController::Impl::redoCanvasEdit() {
    if (m_ocrController != nullptr && m_ocrController->qrModeActive()) {
        return;
    }
    if (m_ocrController != nullptr && m_ocrController->editing()) {
        m_ocrController->redoTextEdit();
        return;
    }
    m_overlayCoordinator->redoCanvasEdit();
}

void ScreenshotController::Impl::connectSelectorSignals() {
    QObject::connect(m_selectorCoordinator,
                     &ScreenshotSelectorCoordinator::accessibilityPermissionRequired, &owner,
                     [this] {
                         if (!m_interaction.inactive())
                             m_messages->warning(
                                 QStringLiteral("smart-selection-permission"),
                                 QCoreApplication::translate(
                                     "ScreenshotController",
                                     "Smart selection is using window mode. Enable Accessibility "
                                     "access in screenshot settings to select window elements"));
                     });
    QObject::connect(m_selectorCoordinator, &ScreenshotSelectorCoordinator::refreshFinished, &owner,
                     [this](bool ok) { m_selectorWorkflow->handleRefreshFinished(ok); });
    QObject::connect(m_selectorCoordinator, &ScreenshotSelectorCoordinator::initialResultReady,
                     &owner, [this](bool ok, const QVector<QRectF>& hitRects, quint32 displayId) {
                         m_selectorWorkflow->handleInitialResult(ok, hitRects, displayId);
                     });
    QObject::connect(m_selectorCoordinator, &ScreenshotSelectorCoordinator::refinementReady, &owner,
                     [this](const QVector<QRectF>& rects, quint32 displayId, bool replacePath) {
                         m_selectorWorkflow->handleRefinement(rects, displayId, replacePath);
                     });
    QObject::connect(m_selectorCoordinator, &ScreenshotSelectorCoordinator::targetChanged, &owner,
                     [this]() { m_selectorWorkflow->handleTargetChanged(); });
}

void ScreenshotController::Impl::syncActiveTool() {
    // Scrolling has its own toolbar presentation even though its interaction tool is Move.
    if (m_interaction.inactive() || m_interaction.scrollingCapture())
        return;
    if (auto* toolbar = m_overlayCoordinator->toolbar())
        toolbar->setActiveTool(
            snow_shot::presentation::paletteToolForActiveTool(m_interaction.activeTool()));
}

void ScreenshotController::Impl::commitRecognitionTool(ScreenshotActiveTool tool) {
    if (m_interaction.inactive())
        return;
    const bool wasFiltering = m_interaction.activeTool() == ScreenshotActiveTool::AutoFilter;
    if (tool == ScreenshotActiveTool::Move)
        m_interaction.setMoveTool(m_selection.hasPixelSelection(), false);
    else
        m_interaction.setCanvasTool(tool);
    // Auto Filter draws a separate overlay even when recognition hides canvas content.
    // Switch it off only on commit, and restore it if a later recognition switch fails.
    const bool filtering = tool == ScreenshotActiveTool::AutoFilter;
    if (wasFiltering != filtering) {
        const auto current = toolActivationGuard();
        const auto canvasTool = filtering ? SnowCanvasTool::AutoFilter : SnowCanvasTool::Select;
        m_overlayCoordinator->setCanvasTool(m_displaySession, canvasTool);
        if (!current())
            return;
    }
    syncActiveTool();
}

void ScreenshotController::Impl::setCanvasTool(SnowCanvasTool tool) {
    activateEditingTool(tool, ScreenshotToolActivationReason::Command);
}

void ScreenshotController::Impl::setMoveTool() {
    activateEditingTool(std::nullopt, ScreenshotToolActivationReason::Command);
}

void ScreenshotController::Impl::activateEditingTool(std::optional<SnowCanvasTool> canvasTool,
                                                     ScreenshotToolActivationReason reason) {
    if (m_interaction.inactive())
        return;
    const auto current = deactivateRecognition(reason);
    if (!current())
        return;
    const bool stopped = stopScrollingCapture(true);
    if (!current())
        return;
    if (!canvasTool)
        static_cast<void>(resetCanvasEditingState());
    else if (*canvasTool == SnowCanvasTool::AutoFilter)
        prepareAutoFilter();
    if (!current())
        return;

    if (canvasTool)
        m_toolCommandWorkflow->setCanvasTool(*canvasTool);
    else
        m_toolCommandWorkflow->setMoveTool();
    if (!current())
        return;
    syncActiveTool();
    if (current() && canvasTool == SnowCanvasTool::AutoFilter)
        m_autoFilterController->validate();
    if (current() && stopped)
        restoreToolUiAfterScrollingCapture();
}

bool ScreenshotController::Impl::activateTool(ScreenshotActiveTool tool,
                                              ScreenshotToolActivationReason reason) {
    if (m_interaction.inactive())
        return false;
    if (isScreenshotRecognitionTool(tool) && reason == ScreenshotToolActivationReason::Command) {
        // A queued request replaces older requests, but must let an in-flight switch
        // to Move finish before checking the selection on the next event loop turn.
        const auto current = toolActivationGuard();
        const auto request = ++m_queuedRecognitionRequestId;
        const auto revision = m_interaction.selectionModeRevision();
        QTimer::singleShot(0, &owner, [this, tool, current, request, revision] {
            if (current() && request == m_queuedRecognitionRequestId &&
                m_interaction.selectionModeRevision() == revision)
                activateRecognitionToolForSelection(tool);
        });
        return true;
    }

    const QPointer<ScreenshotController> lifetime(&owner);
    if (isScreenshotRecognitionTool(tool)) {
        // Resize and reselection restore synchronously before presenting the region.
        activateRecognitionToolForSelection(tool);
    } else {
        const auto canvasTool = snow_shot::presentation::canvasToolForActiveTool(tool);
        if (!canvasTool && tool != ScreenshotActiveTool::Move)
            return false;
        activateEditingTool(canvasTool, reason);
    }
    return lifetime && !m_interaction.inactive() && m_interaction.activeTool() == tool;
}

void ScreenshotController::Impl::activateRecognitionToolForSelection(ScreenshotActiveTool tool) {
    if (!m_interaction.moveToolActive() || m_interaction.dragging() ||
        !m_selection.hasPixelSelection()) {
        return;
    }

    activateRecognitionTool(tool, RecognitionIntent::Restore);
}

void ScreenshotController::Impl::setOcrTool() {
    invoke(&ScreenshotToolbarCommandSink::setOcrTool);
}

void ScreenshotController::Impl::recognizeTextAndCopy() {
    static_cast<void>(copyRecognitionInBackground(CaptureAction::RecognizeTextAndCopy));
}

void ScreenshotController::Impl::enableCopyAfterRecognitionFromToolbar() {
    using adqt::widgets::AdModal;
    using snow_shot::storage::ScreenshotSettings;
    if (m_copyAfterRecognitionPrompt || m_interaction.inactive() ||
        m_interaction.activeTool() != ScreenshotActiveTool::Ocr)
        return;

    const auto current = toolActivationGuard();
    const auto enable = [this, current] {
        if (!ScreenshotSettings().setAutoExecuteAfterTextRecognition(
                QStringLiteral("copy_text_and_end_screenshot")))
            qWarning("Could not save copy after recognition setting");
        if (current())
            recognizeTextAndCopy();
    };
    if (ScreenshotSettings().copyAfterRecognitionPromptShown()) {
        enable();
        return;
    }

    rememberKeyboardOwner(QApplication::focusWidget());
    const QPointer<ScreenshotOverlayWindow> keyboardOwner(keyboardOwnerOverlay());
    auto* dialogOwner = screenshotSelectionDialogOwner(m_displaySession, m_geometry,
                                                       dialogSelectionBounds(), keyboardOwner);
    auto* modal = snow_shot::presentation::modal_window::createConfirmation(
        &owner, dialogOwner, {.preferredWidth = 540, .windowModality = Qt::ApplicationModal});
    m_copyAfterRecognitionPrompt = modal;
    modal->setObjectName(QStringLiteral("screenshotCopyAfterRecognitionPrompt"));
    const auto translate = [modal] {
        modal->setWindowTitle(QCoreApplication::translate(
            "ScreenshotController", "Copy recognized text and end screenshot"));
        modal->setText(QCoreApplication::translate(
            "ScreenshotController",
            "With this option enabled, starting text recognition in the screenshot window will "
            "immediately end the current screenshot session. Once recognition is complete, the "
            "recognized text will be copied to the clipboard. You can change this behavior later "
            "under “Auto execute after text recognition” in the screenshot settings."));
        modal->setRejectText(QCoreApplication::translate("ScreenshotController", "Cancel"));
        modal->setAcceptText(
            QCoreApplication::translate("ScreenshotController", "Copy and end screenshot"));
    };
    translate();
    QObject::connect(&snow_shot::presentation::LanguageManager::instance(),
                     &snow_shot::presentation::LanguageManager::languageChanged, modal, translate);
    const auto suspension = m_windowShortcutManager->suspendInput();
    QObject::connect(modal, &AdModal::finished, &owner,
                     [this, suspension, current, keyboardOwner, enable](AdModal::DialogCode code) {
                         m_copyAfterRecognitionPrompt.clear();
                         m_windowShortcutManager->resumeInput(suspension);
                         if (!current())
                             return;
                         if (code == AdModal::DialogCode::Accepted)
                             enable();
                         else
                             restoreKeyboardOwnerQueued(keyboardOwner);
                     });
    QObject::connect(modal, &AdModal::openChanged, modal, [](bool open) {
        if (open && !ScreenshotSettings().markCopyAfterRecognitionPromptShown())
            qWarning("Could not save copy after recognition prompt");
    });
    modal->open();
}

void ScreenshotController::Impl::activateRecognitionTool(ScreenshotActiveTool tool,
                                                         RecognitionIntent intent,
                                                         CaptureCommandInvocation invocation) {
    if (m_interaction.inactive())
        return;

    const auto current = beginToolActivation();
    if (!ensureRecognitionFeature() || !current())
        return;
    const bool stopped = stopScrollingCapture(true);
    if (!current())
        return;
    // The stopped capture cannot be restored if recognition fails to open.
    if (stopped && m_interaction.scrollingCapture())
        m_interaction.setMoveTool(m_selection.hasPixelSelection(), false);

    if (tool == ScreenshotActiveTool::Ocr && intent != RecognitionIntent::Restore) {
        ++m_ocrActivationId;
        m_ocrFromQuickOcrAction = invocation.quickOcr;
        if (invocation.directExport) {
            m_ocrAutoActionHandledActivationId = m_ocrActivationId;
            static_cast<void>(copyRecognitionInBackground(CaptureAction::RecognizeText));
            return;
        }
        static_cast<void>(resetCanvasEditingState(/*preserveTool=*/true));
        if (!current())
            return;
    }
    m_ocrController->activate(tool);
    if (!current())
        return;
    m_presentationServices->updateOverlayState();
    if (current() && stopped)
        restoreToolUiAfterScrollingCapture();
}

void ScreenshotController::Impl::handleAutomaticTextRecognitionAction(bool available) {
    if (!available || m_ocrController == nullptr || !m_ocrController->active() ||
        m_ocrController->mode() != ScreenshotOcrController::Mode::Text ||
        !m_ocrController->hasTextResult()) {
        return;
    }
    if (m_ocrAutoActionHandledActivationId == m_ocrActivationId) {
        return;
    }

    m_ocrAutoActionHandledActivationId = m_ocrActivationId;

    const QString action =
        snow_shot::storage::ScreenshotSettings().autoExecuteAfterTextRecognition();
    if (action == QStringLiteral("copy_text") ||
        (m_ocrFromQuickOcrAction && action == QStringLiteral("quick_copy_text"))) {
        static_cast<void>(
            m_ocrController->copyRecognitionToClipboard(ScreenshotRecognitionCopy::SourceText));
    } else if (action == QStringLiteral("enable_edit_mode")) {
        m_ocrController->beginTextEditing();
    }
}

void ScreenshotController::Impl::setQrTool() {
    activateRecognitionTool(ScreenshotActiveTool::Qr);
}

void ScreenshotController::Impl::setShowOriginalImage(bool show) {
    if (m_ocrController != nullptr) {
        m_ocrController->setShowOriginalImage(show);
    }
}

void ScreenshotController::Impl::toggleTextEditing() {
    if (m_ocrController != nullptr)
        m_ocrController->toggleTextEditing();
}

void ScreenshotController::Impl::resetTextEditing() {
    if (m_ocrController != nullptr) {
        m_ocrController->resetTextEditing();
    }
}

void ScreenshotController::Impl::applyTextFormatting(const QString& value) {
    if (m_ocrController != nullptr) {
        m_ocrController->applyTextFormatting(value);
    }
}

void ScreenshotController::Impl::applyTextPunctuation(const QString& value) {
    if (m_ocrController != nullptr) {
        m_ocrController->applyTextPunctuation(value);
    }
}

std::optional<QRect> ScreenshotController::Impl::activeScrollingViewport() const {
    if (m_scrollingCaptureController && m_scrollingCaptureController->active())
        return m_scrollingCaptureController->canvasSelection();
    return std::nullopt;
}

QRect ScreenshotController::Impl::captureBounds() const {
    if (const auto viewport = activeScrollingViewport())
        return *viewport;
    return m_selection.pixelSelection();
}

QRectF ScreenshotController::Impl::dialogSelectionBounds() const {
    if (const auto viewport = activeScrollingViewport())
        return *viewport;
    return m_selection.normalizedSelection();
}

bool ScreenshotController::Impl::stopScrollingCapture(bool restoreScreenshotPresentation) {
    cancelPendingScrollingStart(restoreScreenshotPresentation);
    // A failed stream stops itself before asking the editor to switch tools.
    const bool active = activeScrollingViewport().has_value();
    if (!active && !m_interaction.scrollingCapture())
        return false;
    if (active)
        m_scrollingCaptureController->stop(restoreScreenshotPresentation);
    if (restoreScreenshotPresentation)
        m_presentationServices->setSelectionMovementActive(false);
    if (m_overlayCoordinator) {
        if (auto* toolbar = m_overlayCoordinator->toolbar())
            toolbar->setScrollingScreenshotMode(false);
    }
    return true;
}

std::optional<quint64> ScreenshotController::Impl::beginImageExport() {
    const quint64 generation = ++m_imageExportGeneration;
    m_activeImageExports.insert(generation);
    m_imageExportCaptureEpochs.insert(generation, m_captureEpoch);
    return generation;
}

bool ScreenshotController::Impl::shouldPlayShutterSound(ShutterSoundTiming timing) const {
    const snow_shot::storage::ScreenshotSettings settings;
    return settings.shutterSoundTargets().contains(QStringLiteral("normal_screenshot")) &&
           settings.playShutterSoundOnExport() == (timing == ShutterSoundTiming::ExportStart);
}

void ScreenshotController::Impl::playExportShutterSound(bool userInitiated) {
    if (userInitiated && shouldPlayShutterSound(ShutterSoundTiming::ExportStart))
        m_playShutterSound();
}

bool ScreenshotController::Impl::finishImageExport(quint64 generation) {
    if (!m_activeImageExports.remove(generation)) {
        return false;
    }
    m_imageExportCaptureEpochs.remove(generation);
    return true;
}

bool ScreenshotController::Impl::imageExportCurrent(quint64 generation) const {
    return m_activeImageExports.contains(generation);
}

bool ScreenshotController::Impl::imageExportNotificationCurrent(quint64 generation) const {
    const auto epoch = m_imageExportCaptureEpochs.constFind(generation);
    return epoch != m_imageExportCaptureEpochs.cend() && epoch.value() == m_captureEpoch;
}

void ScreenshotController::Impl::detachCaptureForExport(ScreenshotCaptureFocusDisposition focus,
                                                        std::optional<quint64> deferredGeneration) {
    SNOW_SHOT_PIN_PERF_SCOPE("controller.detach_capture");
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.detach_capture.enter");
    // Presentation may complete synchronously, even before the workflow sees this export.
    if (deferredGeneration && !imageExportCurrent(*deferredGeneration))
        deferredGeneration.reset();
    m_captureWorkflow->finishCaptureForExport(focus, deferredGeneration);
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.detach_capture.exit");
}

void ScreenshotController::Impl::scheduleDeferredExportCleanup(quint64 generation) {
    SNOW_SHOT_PIN_PERF_MILESTONE("cleanup.schedule_deferred");
    const QPointer<ScreenshotController> receiver(&owner);
    QTimer::singleShot(0, &owner, [receiver, generation]() {
        if (!receiver.isNull() && receiver->m_impl != nullptr &&
            receiver->m_impl->m_captureWorkflow != nullptr) {
            SNOW_SHOT_PIN_PERF_MILESTONE("cleanup.deferred_started");
            receiver->m_impl->m_captureWorkflow->completeDeferredExportCleanup(generation);
            SNOW_SHOT_PIN_PERF_MILESTONE("cleanup.deferred_finished");
        }
    });
}

void ScreenshotController::Impl::completeScrollingResultExport(quint64 generation) {
    if (!finishImageExport(generation)) {
        return;
    }
    m_exportJob = {};
}

void ScreenshotController::Impl::restoreToolUiAfterScrollingCapture() {
    m_presentationServices->showToolbar();
    m_presentationServices->showSelectionToolbar();
}

void ScreenshotController::Impl::startScrollingScreenshot() {
    static_cast<void>(requestScrollingScreenshot(ScreenshotScrollingRecognitionMode::Vertical));
}

bool ScreenshotController::Impl::canStartScrollingScreenshot() const {
    return !m_pendingScrollingStart && !m_interaction.inactive() && !activeScrollingViewport() &&
           m_selection.hasPixelSelection() && !m_overlayInputHandler->selectionTransactionActive();
}

bool ScreenshotController::Impl::requestScrollingScreenshot(ScreenshotScrollingRecognitionMode mode) {
    if (!canStartScrollingScreenshot() || !ensureScrollingFeature()) {
        return false;
    }

    if (!m_captureState.presentationSuppressed) {
        if (auto* toolbar = m_overlayCoordinator->ensureToolbar()) {
            toolbar->setScrollingScreenshotMode(true);
            toolbar->palette()->setScrollingRecognitionMode(mode);
            if (!toolbar->isVisible())
                m_presentationServices->showToolbar();
        }
        m_toolbarPresenter->hideSelectionToolbar();
        const snow_shot::storage::ScreenshotSettings settings;
        if (settings.captureUiInScrollingScreenshot() && !m_scrollingInterfaceAcknowledged &&
            !settings.scrollingInterfacePromptAcknowledged() &&
            m_scrollingCaptureController->initialUiOverlapsSelection(m_selection.pixelSelection(),
                                                                     mode)) {
            auto* dialogOwner = screenshotSelectionDialogOwner(m_displaySession, m_geometry,
                                                               m_selection.normalizedSelection(),
                                                               keyboardOwnerOverlay());
            if (dialogOwner && dialogOwner->isVisible()) {
                showScrollingInterfacePrompt(dialogOwner, mode);
                return true;
            }
        }
    }

    if (beginScrollingScreenshot(mode, false))
        return true;
    restoreScrollingStartPresentation();
    return false;
}

bool ScreenshotController::Impl::beginScrollingScreenshot(ScreenshotScrollingRecognitionMode mode,
                                                          bool presentationJustHidden) {
    if (!canStartScrollingScreenshot())
        return false;
    const auto current = deactivateRecognition();
    if (!current())
        return false;
    hideColorPicker();
    if (!current())
        return false;
    if (!m_scrollingCaptureController->start(m_selection.pixelSelection(), mode,
                                             presentationJustHidden)) {
        // A retired recognition surface can no longer be restored as the active tool.
        if (current() && isScreenshotRecognitionTool(m_interaction.activeTool()))
            m_toolCommandWorkflow->setMoveTool();
        return false;
    }
    if (!current())
        return false;
    static_cast<void>(resetCanvasEditingState());
    if (!current())
        return false;
    m_interaction.enterScrollingCapture();
    m_captureState.sessionState = ScreenshotSessionState::Editing;
    m_presentationServices->updateOverlayState();
    m_toolbarPresenter->hideSelectionToolbar();
    return true;
}

void ScreenshotController::Impl::showScrollingInterfacePrompt(
    ScreenshotOverlayWindow* dialogOwner, ScreenshotScrollingRecognitionMode mode) {
    using adqt::widgets::AdModal;
    auto* modal = snow_shot::presentation::modal_window::createConfirmation(
        &owner, dialogOwner,
        {.closeButtonVisible = false,
         .closeOnEscape = false,
         .preferredWidth = 540,
         .windowModality = Qt::ApplicationModal});
    modal->setObjectName(QStringLiteral("screenshotScrollingInterfacePrompt"));
    modal->setClosePolicy(AdModal::ClosePolicy::Manual);
    const auto translate = [modal] {
        modal->setWindowTitle(QCoreApplication::translate(
            "ScreenshotController", "Capture UI during scrolling screenshots"));
        modal->setText(QCoreApplication::translate(
            "ScreenshotController",
            "The current selection may capture the screenshot toolbar or the scrolling screenshot "
            "thumbnail preview. Exclude these elements from the scrolling screenshot? If you’re "
            "using Remote Desktop, excluding them may make them disappear from your view and "
            "prevent you from using them."));
        modal->setAcceptText(QCoreApplication::translate("ScreenshotController", "Hide interface"));
        modal->setRejectText(
            QCoreApplication::translate("ScreenshotController", "I’m using Remote Desktop"));
    };
    translate();
    QObject::connect(&snow_shot::presentation::LanguageManager::instance(),
                     &snow_shot::presentation::LanguageManager::languageChanged, modal, translate);
    rememberKeyboardOwner(QApplication::focusWidget());
    m_pendingScrollingStart = PendingScrollingStart{modal,
                                                    keyboardOwnerOverlay(),
                                                    m_captureState.sessionId,
                                                    m_selection.changeRevision(),
                                                    m_windowShortcutManager->suspendInput()};
    QObject::connect(
        modal, &AdModal::closeRequested, &owner, [this, modal](AdModal::CloseReason reason) {
            if (!m_pendingScrollingStart || m_pendingScrollingStart->modal != modal ||
                (reason != AdModal::CloseReason::OkAction &&
                 reason != AdModal::CloseReason::CancelAction)) {
                return;
            }
            const auto& pending = *m_pendingScrollingStart;
            if (pending.sessionId != m_captureState.sessionId ||
                pending.selectionRevision != m_selection.changeRevision()) {
                cancelPendingScrollingStart(true);
                return;
            }
            const bool captureInterface = reason == AdModal::CloseReason::CancelAction;
            const snow_shot::storage::ScreenshotSettings settings;
            if (settings.captureUiInScrollingScreenshot() != captureInterface &&
                !settings.setCaptureUiInScrollingScreenshot(captureInterface)) {
                m_messages->error(
                    QStringLiteral("scrolling-interface-settings"),
                    QCoreApplication::translate("ScreenshotController",
                                                "Unable to save scrolling screenshot settings"));
                return;
            }
            if (!m_pendingScrollingStart || m_pendingScrollingStart->modal != modal)
                return;
            m_scrollingInterfaceAcknowledged = true;
            if (!settings.acknowledgeScrollingInterfacePrompt())
                qWarning("Could not persist the scrolling interface prompt acknowledgment");
            // done() hides the one-shot dialog and emits closed synchronously. A native
            // fade can otherwise outlive that signal and appear in the first captured frame.
            if (auto* button = modal->acceptButton()) {
                auto* surface = button->window();
                if (!snow_shot::platform::disableWindowTransitionsForCapture(surface))
                    surface->setWindowOpacity(0.0);
            }
            modal->done(captureInterface ? AdModal::DialogCode::Rejected
                                         : AdModal::DialogCode::Accepted);
        });
    QObject::connect(
        modal, &AdModal::closed, &owner, [this, modal, mode](AdModal::CloseReason reason) {
            if (!m_pendingScrollingStart || m_pendingScrollingStart->modal != modal)
                return;
            const auto pending = *std::exchange(m_pendingScrollingStart, std::nullopt);
#ifdef Q_OS_MACOS
            if (auto* button = modal->acceptButton())
                snow_shot::platform::flushScreenshotPresentationTransactions(*button->window());
#endif
            m_windowShortcutManager->resumeInput(pending.suspension);
            if (pending.sessionId != m_captureState.sessionId || m_interaction.inactive())
                return;
            const bool chose = reason == AdModal::CloseReason::OkAction ||
                               reason == AdModal::CloseReason::CancelAction;
            if (!chose || pending.selectionRevision != m_selection.changeRevision() ||
                !beginScrollingScreenshot(mode, true))
                restoreScrollingStartPresentation();
            restoreKeyboardOwnerQueued(pending.keyboardOwner);
            });
    modal->open();
}

void ScreenshotController::Impl::cancelPendingScrollingStart(bool restorePresentation) {
    const auto pending = std::exchange(m_pendingScrollingStart, std::nullopt);
    if (!pending)
        return;
    if (pending->modal)
        pending->modal->reject();
    m_windowShortcutManager->resumeInput(pending->suspension);
    if (restorePresentation && pending->sessionId == m_captureState.sessionId &&
        !m_interaction.inactive()) {
        restoreScrollingStartPresentation();
        restoreKeyboardOwnerQueued(pending->keyboardOwner);
    }
}

void ScreenshotController::Impl::restoreScrollingStartPresentation() {
    if (m_interaction.inactive() || m_interaction.scrollingCapture())
        return;
    if (auto* toolbar = m_overlayCoordinator->toolbar()) {
        toolbar->setScrollingScreenshotMode(false);
        syncActiveTool();
    }
    m_presentationServices->showSelectionToolbar();
}

void ScreenshotController::Impl::cancelLivePinInitialization() {
    if (auto source = std::exchange(m_livePinInitializing, {}))
        source->shutdown();
}

void ScreenshotController::Impl::pinWindowSelectionToScreen() {
    using namespace snow_shot::presentation;
    if (!ensureExportFeature() || m_captureState.sessionState != ScreenshotSessionState::Editing)
        return;
    cancelLivePinInitialization();
    const auto excludedHandles = m_overlayCoordinator->excludedHwnds(m_displaySession);
    QVector<quintptr> excluded;
    excluded.reserve(excludedHandles.size());
    for (const auto handle : excludedHandles)
        excluded.push_back(static_cast<quintptr>(handle));
    const QRect selection = captureBounds();
    const auto request = screenshotLiveWindowRequest(selection, m_displaySession, m_geometry,
                                                     excluded, liveWindowTargetAtPoint);
    if (!request || request->screen.isNull()) {
        m_messages->error(
            QStringLiteral("screenshot-pin-window"),
            QCoreApplication::translate("ScreenshotController",
                                        "No capturable window was found in the selection"));
        return;
    }
    auto source = createLiveWindowSource(request->target, request->nativeSelection);
    if (!source) {
        m_messages->error(
            QStringLiteral("screenshot-pin-window"),
            QCoreApplication::translate("ScreenshotController",
                                        "Live window display could not be initialized"));
        return;
    }
    m_livePinInitializing = source;
    const QPointer<ScreenshotController> receiver(&owner);
    const auto current = [selection = captureSelectionRevision()](const Impl& impl) {
        return impl.captureSelectionRevision() == selection &&
               impl.m_captureState.sessionState == ScreenshotSessionState::Editing;
    };
    const std::weak_ptr<LiveWindowSource> weakSource(source);
    source->initialize([receiver, weakSource, current, screen = request->screen](
                           bool initialized, const snow_shot::CaptureFailure& error) {
        const auto source = weakSource.lock();
        if (!source)
            return;
        if (!receiver || !receiver->m_impl || receiver->m_impl->m_livePinInitializing != source) {
            source->shutdown();
            return;
        }
        auto& impl = *receiver->m_impl;
        if (!current(impl)) {
            impl.cancelLivePinInitialization();
            return;
        }
        if (!initialized || screen.isNull() || source->initialDesktopRegion().isEmpty()) {
            impl.cancelLivePinInitialization();
            if (!initialized && error.silent())
                return;
            impl.m_messages->error(
                QStringLiteral("screenshot-pin-window"),
                error.detail.isEmpty()
                    ? QCoreApplication::translate("ScreenshotController",
                                                  "Live window display could not be initialized")
                    : error.detail);
            return;
        }
        const auto completed = std::make_shared<bool>(false);
        const auto complete = [receiver, source, current, completed](bool presented, QImage) {
            if (std::exchange(*completed, true))
                return;
            if (!receiver || !receiver->m_impl) {
                source->shutdown();
                return;
            }
            auto& impl = *receiver->m_impl;
            if (impl.m_livePinInitializing != source || !current(impl)) {
                if (impl.m_livePinInitializing == source)
                    impl.m_livePinInitializing.reset();
                source->shutdown();
                return;
            }
            impl.m_livePinInitializing.reset();
            if (presented) {
                impl.detachCaptureForExport();
            } else {
                source->shutdown();
                impl.m_messages->error(
                    QStringLiteral("screenshot-pin-window"),
                    QCoreApplication::translate("ScreenshotController",
                                                "Live window display could not be initialized"));
            }
        };
        const QRect nativeRegion = source->initialDesktopRegion();
        if (!impl.m_selectionExportUiServices->presentLiveWindow(source, screen, nativeRegion,
                                                                 nativeRegion.size(), complete))
            complete(false, {});
    });
}

ScreenshotExportSource::ImagePinPlacement
ScreenshotController::Impl::scrollingPinPlacement(const QRect& viewport) const {
    const auto* display = m_geometry.displayForCanvasRect(m_displaySession, viewport);
    const QSize size = m_scrollingCaptureController->trimmedSize();
    if (!display || !display->screen || size.isEmpty())
        return {};

    const qreal scale = snow_shot::presentation::kPinnedGeometryUnits ==
                                snow_shot::presentation::PinnedGeometryUnits::LogicalPixels
                            ? m_scrollingCaptureController->sourceScale()
                            : 1.;
    const QSize windowSize(std::max(1, qRound(size.width() / scale)),
                           std::max(1, qRound(size.height() / scale)));
    return {display->screen, snow_shot::presentation::fitPinnedImageOnScreen(
                                 *display->screen, windowSize,
                                 snow_shot::storage::PinToScreenSettings().autoResizeWindow())};
}

CaptureActionStart ScreenshotController::Impl::pinSelection(bool userInitiated,
                                                            ActionFeedback feedback) {
    const bool desktop = feedback == ActionFeedback::Desktop;
    const auto focus = desktop ? ScreenshotCaptureFocusDisposition::RestorePrevious
                               : ScreenshotCaptureFocusDisposition::KeepCurrent;
    if (scrollingFileOnly() || !ensureExportFeature()) {
        return {};
    }
    ScreenshotImageOutputOptions output{userInitiated ? tasksFor(ExportTrigger::ScreenshotPin)
                                                      : ScreenshotExportTasks{},
                                        imageExportScale(), 0, feedback};
    if (const auto viewport = activeScrollingViewport()) {
        const auto [targetScreen, fit] = scrollingPinPlacement(*viewport);
        if (!targetScreen)
            return {};
        [[maybe_unused]] const QSize sourceSize = m_scrollingCaptureController->trimmedSize();
        SNOW_SHOT_PIN_PERF_BEGIN("scrolling-selection", sourceSize.width(), sourceSize.height());
        SNOW_SHOT_PIN_PERF_MILESTONE("controller.enter");
        const QPointer<ScreenshotController> receiver(&owner);
        const std::optional<quint64> exportGeneration = beginImageExport();
        if (!exportGeneration.has_value()) {
            SNOW_SHOT_PIN_PERF_FINISH(false);
            return {};
        }
        SNOW_SHOT_PIN_PERF_MILESTONE("controller.export_scheduled");
        if (!fit.valid || targetScreen == nullptr || m_selectionExportUiServices == nullptr) {
            SNOW_SHOT_PIN_PERF_FINISH(false);
            if (!desktop && imageExportNotificationCurrent(*exportGeneration)) {
                m_messages->error(
                    QString::fromLatin1(kCopyMessageKey),
                    QCoreApplication::translate("ScreenshotController",
                                                "The scrolling screenshot could not be pinned"));
            }
            completeScrollingResultExport(*exportGeneration);
            return {};
        }
        const bool scheduled = m_scrollingCaptureController->requestTrimmedSnapshot(
            [receiver, targetScreen, fit, output,
             generation = *exportGeneration](ScreenshotScrollingSnapshot snapshot) mutable {
                if (receiver.isNull() || receiver->m_impl == nullptr ||
                    !receiver->m_impl->imageExportCurrent(generation)) {
                    return;
                }
                if (!snapshot.isValid() || targetScreen == nullptr) {
                    SNOW_SHOT_PIN_PERF_FINISH(false);
                    auto error = QCoreApplication::translate(
                        "ScreenshotController", "The scrolling screenshot could not be prepared");
                    if (output.feedback == ActionFeedback::Desktop)
                        receiver->m_impl->showDesktopActionResult(
                            CaptureAction::Pin, {ActionOutcome::Failed, std::move(error)});
                    else if (receiver->m_impl->imageExportNotificationCurrent(generation))
                        receiver->m_impl->m_messages->error(QString::fromLatin1(kCopyMessageKey),
                                                            error);
                    receiver->m_impl->completeScrollingResultExport(generation);
                    receiver->m_impl->scheduleDeferredExportCleanup(generation);
                    return;
                }
                SNOW_SHOT_PIN_PERF_MILESTONE("controller.snapshot_ready");
                auto artifact = std::make_shared<ScreenshotExportArtifact>(
                    ScreenshotExportSource::fromScrollingSnapshot(std::move(snapshot)));
                const bool presented =
                    receiver->m_impl->m_selectionExportUiServices != nullptr &&
                    receiver->m_impl->m_selectionExportUiServices->presentPinnedImageArtifact(
                        artifact, targetScreen, fit.nativeGeometry, fit.initialWindowSize,
                        [receiver, artifact, generation, output](bool success, QImage) mutable {
                            SNOW_SHOT_PIN_PERF_MILESTONE("controller.presentation_complete");
                            SNOW_SHOT_PIN_PERF_FINISH(success);
                            if (receiver.isNull() || receiver->m_impl == nullptr ||
                                !receiver->m_impl->imageExportCurrent(generation)) {
                                return;
                            }
                            if (output.feedback == ActionFeedback::Desktop)
                                receiver->m_impl->showDesktopActionResult(
                                    CaptureAction::Pin,
                                    {success ? ActionOutcome::Succeeded : ActionOutcome::Failed});
                            else if (!success &&
                                     receiver->m_impl->imageExportNotificationCurrent(generation)) {
                                receiver->m_impl->m_messages->error(
                                    QString::fromLatin1(kCopyMessageKey),
                                    QCoreApplication::translate(
                                        "ScreenshotController",
                                        "The scrolling screenshot could not be pinned"));
                            }
                            receiver->m_impl->completePinExport(success, generation, artifact,
                                                                std::move(output), true);
                        });
                SNOW_SHOT_PIN_PERF_MILESTONE("controller.presented");
                if (!presented) {
                    artifact->cancel();
                    SNOW_SHOT_PIN_PERF_FINISH(false);
                    if (output.feedback == ActionFeedback::Desktop)
                        receiver->m_impl->showDesktopActionResult(CaptureAction::Pin,
                                                                  {ActionOutcome::Failed});
                    else if (receiver->m_impl->imageExportNotificationCurrent(generation)) {
                        receiver->m_impl->m_messages->error(
                            QString::fromLatin1(kCopyMessageKey),
                            QCoreApplication::translate(
                                "ScreenshotController",
                                "The scrolling screenshot could not be pinned"));
                    }
                    receiver->m_impl->completeScrollingResultExport(generation);
                    receiver->m_impl->scheduleDeferredExportCleanup(generation);
                }
            });
        if (!scheduled) {
            SNOW_SHOT_PIN_PERF_FINISH(false);
            auto error = QCoreApplication::translate(
                "ScreenshotController", "The scrolling screenshot could not be prepared");
            if (!desktop)
                m_messages->error(QString::fromLatin1(kCopyMessageKey), error);
            completeScrollingResultExport(*exportGeneration);
            return {false, std::move(error)};
        }
        SNOW_SHOT_PIN_PERF_MILESTONE("controller.snapshot_requested");
        playExportShutterSound(userInitiated);
        detachCaptureForExport(focus, *exportGeneration);
        return {true};
    }
    [[maybe_unused]] const QRect perfSelection = m_selection.pixelSelection();
    SNOW_SHOT_PIN_PERF_BEGIN("normal-selection", perfSelection.width(), perfSelection.height());
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.enter");
    SNOW_SHOT_PIN_PERF_SCOPE("controller.pin_selection");
    const bool keepEditable =
        snow_shot::storage::ScreenshotSettings().keepAnnotationsEditableAfterPinningToScreen();
    const ScreenshotLayoutCompaction compaction =
        keepEditable ? ScreenshotLayoutCompaction{} : m_selection.exportLayoutCompaction();
    // Recognition sees the entire rectangle. Never carry text from excluded pixels
    // into the pin, even when the user switched back to Move before pinning.
    const ScreenshotRecognitionResults recognitionResults =
        m_ocrController && m_selection.cornerRadius() == 0 && m_selection.rectangular()
            ? m_ocrController->recognitionResultsSnapshot()
            : ScreenshotRecognitionResults{};
    const bool recognitionVisible =
        m_ocrController && recognitionResults.text.has_value() && m_ocrController->active() &&
        m_ocrController->mode() == ScreenshotOcrController::Mode::Text &&
        !m_ocrController->editing();
    deactivateRecognition();
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.ocr_deactivated");
    const std::optional<quint64> exportGeneration = beginImageExport();
    if (!exportGeneration.has_value()) {
        SNOW_SHOT_PIN_PERF_FINISH(false);
        return {};
    }
    const bool editingReady = !keepEditable || resetCanvasEditingState();
    if (!editingReady) {
        SNOW_SHOT_PIN_PERF_FINISH(false);
        static_cast<void>(finishImageExport(*exportGeneration));
        return {};
    }

    const ScreenshotResultStyle style = m_selection.resultStyle();
    std::optional<ScreenshotPinnedSelectionRequest> request =
        keepEditable
            ? m_exportService->prepareEditablePinnedSelection(m_selection.pixelSelection(), style)
            : m_exportService->preparePinnedSelection(m_selection.pixelSelection(), style,
                                                      compaction);
    if (!request.has_value()) {
        SNOW_SHOT_PIN_PERF_FINISH(false);
        static_cast<void>(finishImageExport(*exportGeneration));
        if (!desktop)
            m_captureWorkflow->cancelCapture(ScreenshotCaptureFocusDisposition::KeepCurrent);
        return {false, QCoreApplication::translate("ScreenshotOcrController",
                                                   "Unable to read the selected screenshot")};
    }
    request->recognitionResults = recognitionResults;
    request->recognitionVisible = recognitionVisible;
    ScreenshotPinnedSelectionResultHandle resultHandle;
    const bool renderScheduled = m_exportService->schedulePinnedSelection(
        *request, &owner,
        [&resultHandle](ScreenshotPinnedSelectionRequest,
                        ScreenshotPinnedSelectionResultHandle result) {
            resultHandle = std::move(result);
        });
    if (!renderScheduled || !resultHandle.isValid()) {
        SNOW_SHOT_PIN_PERF_FINISH(false);
        static_cast<void>(finishImageExport(*exportGeneration));
        qWarning("Failed to schedule screenshot pin rendering");
        if (!desktop)
            m_captureWorkflow->cancelCapture(ScreenshotCaptureFocusDisposition::KeepCurrent);
        return {};
    }

    playExportShutterSound(userInitiated);
    auto artifact =
        std::make_shared<ScreenshotExportArtifact>(ScreenshotExportSource::fromImageLoader(
            [resultHandle](QObject* receiver, std::function<void(QImage)> callback) {
                return subscribePinnedImage(resultHandle, receiver, std::move(callback));
            },
            output.tasks.selected.testFlag(ExportTask::CopyImage)
                ? m_exportService->prepareClipboardPlacement(m_selection.pixelSelection(), style,
                                                             compaction)
                : std::nullopt,
            output.tasks.selected.testFlag(ExportTask::CopyImage)
                ? std::optional(screenshotSelectionClipboardAppearance(
                      m_selection.pixelSelection().size(), style, compaction))
                : std::nullopt));
    const QPointer<ScreenshotController> receiver(&owner);
    std::function<void(bool)> firstFrame;
    if (desktop) {
        firstFrame = [receiver](bool success) {
            if (receiver)
                receiver->m_impl->showDesktopActionResult(
                    CaptureAction::Pin,
                    {success ? ActionOutcome::Succeeded : ActionOutcome::Failed});
        };
    }
    const bool presented = m_selectionExportUiServices->presentPinnedArtifact(
        *request, artifact,
        [receiver, output, generation = *exportGeneration](
            bool success, std::shared_ptr<ScreenshotExportArtifact> pinnedArtifact) mutable {
            SNOW_SHOT_PIN_PERF_SCOPE("controller.pin_result_callback");
            SNOW_SHOT_PIN_PERF_FINISH(success);
            if (receiver.isNull() || receiver->m_impl == nullptr ||
                !receiver->m_impl->imageExportCurrent(generation)) {
                return;
            }
            if (!success) {
                qWarning("Screenshot pin export failed");
            }
            receiver->m_impl->completePinExport(success, generation, std::move(pinnedArtifact),
                                                std::move(output), false);
        },
        std::move(firstFrame));
    if (!presented) {
        artifact->cancel();
        resultHandle.cancel();
        SNOW_SHOT_PIN_PERF_FINISH(false);
        static_cast<void>(finishImageExport(*exportGeneration));
        qWarning("Failed to present screenshot pin export");
        if (!desktop)
            m_captureWorkflow->cancelCapture(ScreenshotCaptureFocusDisposition::KeepCurrent);
        return {false, QCoreApplication::translate("ScreenshotController",
                                                   "The pin window could not be opened")};
    }
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.export_scheduled");
    detachCaptureForExport(focus, *exportGeneration);
    return {true};
}

void ScreenshotController::Impl::completePinExport(
    bool success, quint64 generation, std::shared_ptr<ScreenshotExportArtifact> artifact,
    ScreenshotImageOutputOptions output, bool scrolling) {
    if (!imageExportCurrent(generation))
        return;
    if (success && output.tasks.selected) {
        auto exported = output.imageScale == 1.0
                            ? artifact
                            : std::make_shared<ScreenshotExportArtifact>(
                                  ScreenshotExportSource::fromArtifact(artifact).withOutputScale(
                                      output.imageScale));
        const QPointer<ScreenshotController> receiver(&owner);
        output.tasks.run(receiver, std::move(exported));
        if (!receiver)
            return;
    }
    if (scrolling)
        completeScrollingResultExport(generation);
    else
        static_cast<void>(finishImageExport(generation));
    scheduleDeferredExportCleanup(generation);
}

void ScreenshotController::Impl::beginScrollingSelectionMove(
    ScreenshotScrollingRecognitionMode axis, QPointF position) {
    if (m_scrollingCaptureController &&
        m_scrollingCaptureController->beginSelectionMove(
            axis, m_geometry.canvasPositionForLogicalPoint(m_displaySession, position))) {
        const auto* toolbar = m_overlayCoordinator->toolbar();
        m_scrollingDragToolbarId = toolbar ? toolbar->internalWinId() : 0;
        m_scrollingToolbarMoved = false;
        m_presentationServices->setSelectionMovementActive(true);
    }
}

void ScreenshotController::Impl::updateScrollingSelectionMove(QPointF position) {
    if (!m_scrollingCaptureController || !m_scrollingCaptureController->movingSelection())
        return;
    if (m_scrollingCaptureController->updateSelectionMove(
            m_geometry.canvasPositionForLogicalPoint(m_displaySession, position)))
        m_scrollingToolbarMoved = true;
}

void ScreenshotController::Impl::placeScrollingToolbar(WId previousId) {
    const QPointer<ScreenshotToolbarWindow> toolbar(m_overlayCoordinator->toolbar());
    const auto* previousOwner = toolbar ? toolbar->parentWidget() : nullptr;
    m_presentationServices->moveToolbarForScrollingSelection();
    if (toolbar &&
        (toolbar->internalWinId() != previousId || toolbar->parentWidget() != previousOwner))
        m_scrollingCaptureController->refreshToolbarExclusion();
}

void ScreenshotController::Impl::endScrollingSelectionMove() {
    const bool toolbarMoved = std::exchange(m_scrollingToolbarMoved, false);
    m_presentationServices->setSelectionMovementActive(false);
    if (!m_scrollingCaptureController || !m_scrollingCaptureController->movingSelection())
        return;
    if (toolbarMoved)
        placeScrollingToolbar(m_scrollingDragToolbarId);
    m_scrollingCaptureController->endSelectionMove();
    m_presentationServices->updateOverlayState();
}

void ScreenshotController::Impl::setScrollingScreenshotAutoScrollReversed(bool reversed) {
    if (m_scrollingCaptureController) {
        m_scrollingCaptureController->setAutoScrollReversed(reversed);
    }
}

void ScreenshotController::Impl::setScrollingScreenshotAutoScrollIntervalMs(int milliseconds) {
    if (m_scrollingCaptureController != nullptr) {
        m_scrollingCaptureController->setAutoScrollIntervalMs(milliseconds);
    }
}

void ScreenshotController::Impl::setScrollingScreenshotAutoScroll(bool enabled) {
    if (enabled && !snow_shot::platform::screenshotScrollPermission()) {
        emit owner.accessibilityPermissionRequested();
        return;
    }
    if (m_scrollingCaptureController != nullptr) {
        m_scrollingCaptureController->setAutoScroll(enabled);
    }
}

void ScreenshotController::Impl::setScrollingScreenshotRecognitionMode(
    ScreenshotScrollingRecognitionMode mode) {
    if (m_scrollingCaptureController == nullptr || !m_scrollingCaptureController->active()) {
        return;
    }
    static_cast<void>(m_scrollingCaptureController->setRecognitionMode(mode));
}

bool ScreenshotController::Impl::clipboardPinPending() const {
    return m_clipboardPinJob.isValid();
}

void ScreenshotController::Impl::cancelPendingClipboardReservation() {
    if (m_selectionExportUiServices && !m_pendingClipboardReservation.isEmpty()) {
        m_selectionExportUiServices->cancelPendingImagePin(
            std::exchange(m_pendingClipboardReservation, {}));
    }
}

void ScreenshotController::Impl::cancelContentPin() {
    m_filePinBatch.cancel();
    m_clipboardPinJob.cancel();
    m_clipboardPinJob = {};
    cancelPendingClipboardReservation();
    ++m_clipboardPinGeneration;
    m_pendingClipboardIdentity = {};
    m_pendingClipboardGroup.clear();
    m_pendingClipboardShake = false;
    m_clipboardDecodeBeforePresentation = false;
}

ScreenshotFilePinBatch::Present ScreenshotController::Impl::filePinPresenter(
    QScreen* screen, snow_shot::storage::PinnedWindowCreationSource source,
    ScreenshotFilePinBatch::DuplicateFilter filter, bool initialAnnotationMode,
    ScreenshotSelectionExportUiServices::PinnedCompletion completion) {
    const QPointer<ScreenshotController> receiver(&owner);
    const QPointer<QScreen> guardedScreen(screen);
    const bool autoResizeWindow = snow_shot::storage::PinToScreenSettings().autoResizeWindow();
    return [receiver, guardedScreen, autoResizeWindow, source, initialAnnotationMode,
            filter = std::move(filter),
            completion = std::move(completion)](ScreenshotClipboardContent decoded) {
        if (!receiver || !receiver->m_impl || !guardedScreen ||
            !receiver->m_impl->m_selectionExportUiServices) {
            return false;
        }
        if (filter.consume && filter.consume(decoded.sourceIdentity))
            return true;
        return receiver->m_impl->m_selectionExportUiServices->presentDecodedContentOnScreen(
            std::move(decoded), guardedScreen, autoResizeWindow, source, initialAnnotationMode,
            completion);
    };
}

ScreenshotFilePinBatch::DuplicateFilter
ScreenshotController::Impl::filePinDuplicateFilter(const QString& action) {
    ScreenshotFilePinBatch::DuplicateFilter filter;
    if (!m_selectionExportUiServices || action == QStringLiteral("repeat_action"))
        return filter;
    filter.identities = m_selectionExportUiServices->duplicateSourceKeys();
    const QPointer<ScreenshotController> receiver(&owner);
    const auto restored = std::make_shared<bool>(false);
    filter.consume = [receiver, action, restored](const auto& identity) {
        return receiver && receiver->m_impl->m_selectionExportUiServices &&
               receiver->m_impl->m_selectionExportUiServices->handleDuplicatePin(identity, action,
                                                                                 *restored);
    };
    return filter;
}

void ScreenshotController::Impl::pinSelectedFilesToScreen(
    snow_shot::platform::SelectedFileTarget target) {
    cancelContentPin();
    QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    const auto backend = snow_shot::platform::createSelectedFileBackend();
    if (screen == nullptr || !ensureExportFeature()) {
        return;
    }
    const auto failure = [this](snow_shot::platform::SelectedFileError error) {
        using Error = snow_shot::platform::SelectedFileError;
        QString message;
        switch (error) {
        case Error::None:
            return;
        case Error::PermissionDenied:
            message = owner.tr("Allow Snow Shot to access Finder in System Settings > Privacy & "
                               "Security > Automation, then try again");
            break;
        case Error::Timeout:
            message =
                owner.tr("Finder took too long to return the selected files. Please try again");
            break;
        case Error::Unavailable:
            message = owner.tr("Finder is unavailable. Open Finder and try again");
            break;
        case Error::QueryFailed:
            message = owner.tr("Could not read the selected files from Finder. Please try again");
            break;
        }
        emit owner.selectedFilePinFailed(message);
    };
    if (!backend->isValidTarget(target)) {
#ifdef Q_OS_MACOS
        failure(snow_shot::platform::SelectedFileError::Unavailable);
#endif
        return;
    }
    auto filter =
        filePinDuplicateFilter(snow_shot::storage::PinToScreenSettings().duplicateContentAction());
    m_filePinBatch.startSelection(
        backend, target,
        filePinPresenter(screen, snow_shot::storage::PinnedWindowCreationSource::SelectedFiles,
                         filter),
        failure, filter);
    if (m_selectionExportUiServices != nullptr) {
        // Built after submitting so shell construction overlaps the batch's
        // worker-side snapshot and first decode instead of delaying the first
        // pin.
        m_selectionExportUiServices->prewarmPinnedWindow(screen);
    }
}

void ScreenshotController::Impl::pinClipboardContentToScreen() {
    const auto sourceIdentity = m_pinSources.clipboardIdentity();
    const QString action = snow_shot::storage::PinToScreenSettings().duplicateContentAction();
    bool restored = false;
    if (m_selectionExportUiServices &&
        m_selectionExportUiServices->handleDuplicatePin(sourceIdentity, action, restored))
        return;
    const QString group =
        m_groupManager ? m_groupManager->activeGroupId() : QStringLiteral("default");
    if (action != QStringLiteral("repeat_action") && m_clipboardDecodeBeforePresentation &&
        clipboardPinPending() && m_pendingClipboardIdentity == sourceIdentity &&
        m_pendingClipboardGroup == group) {
        if (action == QStringLiteral("restore_last_closed_window"))
            m_selectionExportUiServices->restoreLastClosedWindow();
        else if (action == QStringLiteral("shake_window"))
            m_pendingClipboardShake = true;
        return;
    }
    cancelContentPin();
    QStringList paths;
    std::optional<ScreenshotClipboardPlacement> filePlacement;
    std::optional<ScreenshotClipboardAppearance> fileAppearance;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto revision = screenshotClipboardRevision();
        const auto* mime = QApplication::clipboard()->mimeData();
        paths = ScreenshotClipboardContentReader::filePathsForImport(mime);
        filePlacement = snapshotScreenshotClipboardPlacement(QApplication::clipboard());
        fileAppearance = snapshotScreenshotClipboardAppearance(QApplication::clipboard());
        if (revision == screenshotClipboardRevision())
            break;
        paths.clear();
        filePlacement.reset();
        fileAppearance.reset();
    }
    if (!ensureExportFeature()) {
        return;
    }
    QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen == nullptr) {
        qWarning("No screen is available for clipboard pinning");
        return;
    }

    if (!paths.isEmpty()) {
        QScreen* prewarmScreen = screen;
        if (filePlacement) {
            const auto resolved = resolveScreenshotClipboardPlacement(
                *filePlacement, screenshotClipboardDisplays(),
                snow_shot::storage::PinToScreenSettings().autoResizeWindow());
            if (resolved.isValid())
                prewarmScreen = screenshotClipboardScreens()[resolved.displayIndex];
        }
        auto filter = filePinDuplicateFilter(action);
        auto presenter = filePinPresenter(
            screen, snow_shot::storage::PinnedWindowCreationSource::Clipboard, filter);
        const QPointer<ScreenshotController> receiver(&owner);
        const QPointer<QScreen> fallback(screen);
        const bool autoResize = snow_shot::storage::PinToScreenSettings().autoResizeWindow();
        m_filePinBatch.start(
            paths,
            [presenter, receiver, fallback, autoResize, filePlacement, fileAppearance,
             filter](ScreenshotClipboardContent decoded) {
                const QFileInfo info(decoded.originalContent.localFilePath);
                const auto matches = [&decoded, &info](const auto& metadata) {
                    return metadata && decoded.image.size() == metadata->rasterSize &&
                           metadata->matchesFile(info.absoluteFilePath(), info.size(),
                                                 info.lastModified().toUTC().toMSecsSinceEpoch());
                };
                const auto placement = matches(filePlacement) ? filePlacement : std::nullopt;
                const auto appearance = matches(fileAppearance) ? fileAppearance : std::nullopt;
                if ((!placement && !appearance) || !receiver)
                    return presenter(std::move(decoded));
                if (filter.consume && filter.consume(decoded.sourceIdentity))
                    return true;
                const auto geometry = screenshotClipboardPinGeometry(
                    placement, decoded.image.size(),
                    snow_shot::presentation::pinnedImageWindowSize(
                        decoded.image, fallback ? fallback->devicePixelRatio() : 1.0),
                    fallback, autoResize);
                return geometry.fit.valid && receiver->m_impl->m_selectionExportUiServices &&
                       receiver->m_impl->m_selectionExportUiServices->presentPinnedImage(
                           decoded.image, geometry.screen, geometry.fit.nativeGeometry,
                           geometry.fit.initialWindowSize, {}, {}, 1.0,
                           std::move(decoded.originalContent), {}, {},
                           appearance ? appearance->borderAppearance : std::nullopt,
                           appearance ? std::optional(appearance->checkerboardEnabled)
                                      : std::nullopt,
                           snow_shot::storage::PinnedWindowCreationSource::Clipboard,
                           std::move(decoded.sourceIdentity),
                           appearance ? appearance->showBorder : std::nullopt,
                           appearance ? appearance->showShadow : std::nullopt,
                           std::move(decoded.animationSource));
            },
            filter);
        if (m_selectionExportUiServices != nullptr) {
            // Same submit-then-prewarm overlap as the selected-files path;
            // later presents rely on the pool's automatic replenishment.
            m_selectionExportUiServices->prewarmPinnedWindow(prewarmScreen);
        }
        return;
    }

    SNOW_SHOT_PIN_PERF_BEGIN("clipboard-input", 0, 0);
    SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.input_started");
    const auto perfReaderStarted = std::chrono::steady_clock::now();
    SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.snapshot_started");
    auto snapshot = ScreenshotClipboardContentReader::snapshot(QApplication::clipboard(),
                                                               screen->devicePixelRatio());
    const qint64 perfReaderNanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                             std::chrono::steady_clock::now() - perfReaderStarted)
                                             .count();
    SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.snapshot_finished");
    if (!snapshot.has_value()) {
        SNOW_SHOT_PIN_PERF_FINISH(false);
        qWarning("Clipboard content could not be pinned");
        m_messages->error(QString::fromLatin1(kPinClipboardMessageKey),
                          QCoreApplication::translate(
                              "ScreenshotController",
                              "The clipboard does not contain content that can be pinned"));
        return;
    }

    snapshot->textStyle = ScreenshotClipboardContentReader::capturePinnedTextStyle();
    snapshot->colorSwatchStyle = capturePinnedColorSwatchStyle();
    QScreen* prewarmScreen = screen;
    if (snapshot->placement && snapshot->placement->filePath.isEmpty()) {
        const auto resolved = resolveScreenshotClipboardPlacement(
            *snapshot->placement, screenshotClipboardDisplays(),
            snow_shot::storage::PinToScreenSettings().autoResizeWindow());
        if (resolved.isValid())
            prewarmScreen = screenshotClipboardScreens()[resolved.displayIndex];
    }
    if (m_selectionExportUiServices)
        m_selectionExportUiServices->prewarmPinnedWindow(prewarmScreen);
    SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.prewarmed");

    const bool nativeOrDetachedImage =
        snapshot->encodedImages.isEmpty() && !snapshot->localImage.has_value() &&
        ((snapshot->nativeDib.has_value() && snapshot->nativeDib->isValid()) ||
         (!snapshot->detachedImage.isNull() && !snapshot->detachedImage.size().isEmpty()));
    const bool encodedImage = !snapshot->encodedImages.isEmpty() || !snapshot->nativeTiff.isEmpty();
    const char* perfScenario = encodedImage                       ? "clipboard-image-encoded"
                               : nativeOrDetachedImage            ? "clipboard-image-detached"
                               : snapshot->localImage.has_value() ? "clipboard-file-image"
                               : !snapshot->html.isEmpty()        ? "clipboard-html"
                                                                  : "clipboard-text";
    [[maybe_unused]] const QSize nativeSize = snapshot->nativeDib.has_value()
                                                  ? snapshot->nativeDib->size
                                                  : snapshot->detachedImage.size();
    SNOW_SHOT_PIN_PERF_DESCRIPTOR(perfScenario, nativeSize.width(), nativeSize.height());
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.enter");
    SNOW_SHOT_PIN_PERF_COUNTER("clipboard.reader_snapshot_ns", perfReaderNanoseconds);

    const bool autoResizeWindow = snow_shot::storage::PinToScreenSettings().autoResizeWindow();
    const quint64 generation = m_clipboardPinGeneration;
    m_pendingClipboardIdentity = sourceIdentity;
    m_pendingClipboardGroup = group;

    if (nativeOrDetachedImage && m_selectionExportUiServices) {
        m_pendingClipboardReservation =
            m_selectionExportUiServices->reservePendingImagePin(sourceIdentity);
    }

    m_clipboardDecodeBeforePresentation = true;
    auto content = std::make_shared<std::optional<ScreenshotClipboardContent>>();
    const QPointer<ScreenshotController> receiver(&owner);
    const QPointer<QScreen> guardedScreen(screen);
    m_clipboardPinJob = ScreenshotExportCoordinator::shared().submit(
        &owner, ScreenshotExportCoordinator::Priority::Foreground,
        [snapshot = std::move(*snapshot),
         content](const ScreenshotExportCancellation& cancellation) mutable {
            SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.decode_started");
            *content =
                ScreenshotClipboardContentReader::decode(std::move(snapshot), [&cancellation]() {
                    return cancellation.isCancellationRequested();
                });
            if (!content->has_value()) {
                return ScreenshotExportTaskResult::failure(
                    cancellation.isCancellationRequested() ? ScreenshotExportFailureStage::Cancelled
                                                           : ScreenshotExportFailureStage::Source,
                    cancellation.isCancellationRequested()
                        ? QStringLiteral("The clipboard pin was cancelled")
                        : QStringLiteral("The clipboard content could not be decoded"));
            }
            return ScreenshotExportTaskResult{};
        },
        [receiver, guardedScreen, generation, autoResizeWindow, sourceIdentity,
         content](ScreenshotExportTaskResult result) mutable {
            if (receiver.isNull() || receiver->m_impl == nullptr ||
                generation != receiver->m_impl->m_clipboardPinGeneration) {
                return;
            }
            receiver->m_impl->m_clipboardPinJob = {};
            if (!result.succeeded() || !content->has_value()) {
                SNOW_SHOT_PIN_PERF_FINISH(false);
                receiver->m_impl->m_clipboardDecodeBeforePresentation = false;
                receiver->m_impl->cancelPendingClipboardReservation();
                if (result.failureStage != ScreenshotExportFailureStage::Cancelled) {
                    receiver->m_impl->m_messages->error(
                        QString::fromLatin1(kPinClipboardMessageKey),
                        QCoreApplication::translate("ScreenshotController",
                                                    "The clipboard content could not be pinned: %1")
                            .arg(result.error));
                }
                return;
            }

            SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.decode_finished");
            auto present = [receiver, guardedScreen, generation, autoResizeWindow,
                            sourceIdentity](std::optional<ScreenshotClipboardContent> ready) {
                if (!receiver || generation != receiver->m_impl->m_clipboardPinGeneration)
                    return;
                receiver->m_impl->m_clipboardDecodeBeforePresentation = false;
                if (!ready) {
                    SNOW_SHOT_PIN_PERF_FINISH(false);
                    receiver->m_impl->cancelPendingClipboardReservation();
                    receiver->m_impl->m_messages->error(
                        QString::fromLatin1(kPinClipboardMessageKey),
                        QCoreApplication::translate("ScreenshotController",
                                                    "The clipboard content could not be pinned"));
                    return;
                }
                ScreenshotClipboardContent decoded = std::move(*ready);
                QScreen* fallback =
                    guardedScreen ? guardedScreen.data() : QGuiApplication::primaryScreen();
                const qreal rasterScale = decoded.isFormattedText()
                                              ? decoded.formattedTextDevicePixelRatio
                                              : (fallback ? fallback->devicePixelRatio() : 1.0);
                const auto pinGeometry = screenshotClipboardPinGeometry(
                    decoded.placement, decoded.image.size(),
                    snow_shot::presentation::pinnedImageWindowSize(decoded.image, rasterScale),
                    fallback, autoResizeWindow);
                const auto fit = pinGeometry.fit;
                SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.fit_computed");
                auto* services = receiver->m_impl->m_selectionExportUiServices.get();
                const QString pendingPinId =
                    std::exchange(receiver->m_impl->m_pendingClipboardReservation, {});
                if (!fit.valid || services == nullptr ||
                    !services->presentPinnedImage(
                        decoded.image, pinGeometry.screen, fit.nativeGeometry,
                        fit.initialWindowSize, std::move(decoded.formattedDocument),
                        decoded.plainText, decoded.formattedTextDevicePixelRatio,
                        std::move(decoded.originalContent), {},
                        [receiver, generation, sourceIdentity, pendingPinId](bool success, QImage) {
                            if (success && receiver &&
                                generation == receiver->m_impl->m_clipboardPinGeneration &&
                                std::exchange(receiver->m_impl->m_pendingClipboardShake, false)) {
                                auto& ui = *receiver->m_impl->m_selectionExportUiServices;
                                if (pendingPinId.isEmpty()) {
                                    bool restored = false;
                                    ui.handleDuplicatePin(sourceIdentity,
                                                          QStringLiteral("shake_window"), restored);
                                } else if (auto* window = ui.findDuplicatePin(sourceIdentity);
                                           window && window->persistenceId() == pendingPinId) {
                                    window->shakeForAttention();
                                }
                            }
                            SNOW_SHOT_PIN_PERF_MILESTONE("controller.presentation_complete");
                            SNOW_SHOT_PIN_PERF_FINISH(success);
                        },
                        decoded.appearance ? decoded.appearance->borderAppearance : std::nullopt,
                        decoded.appearance ? std::optional(decoded.appearance->checkerboardEnabled)
                                           : std::nullopt,
                        snow_shot::storage::PinnedWindowCreationSource::Clipboard, sourceIdentity,
                        decoded.appearance ? decoded.appearance->showBorder : std::nullopt,
                        decoded.appearance ? decoded.appearance->showShadow : std::nullopt,
                        std::move(decoded.animationSource), false, {}, pendingPinId)) {
                    if (services)
                        services->cancelPendingImagePin(pendingPinId);
                    SNOW_SHOT_PIN_PERF_FINISH(false);
                    receiver->m_impl->m_messages->error(
                        QString::fromLatin1(kPinClipboardMessageKey),
                        QCoreApplication::translate("ScreenshotController",
                                                    "The clipboard pin could not be presented"));
                }
            };
            present(std::move(content->value()));
        });
    SNOW_SHOT_PIN_PERF_MILESTONE("clipboard.decode_scheduled");
    if (!m_clipboardPinJob.isValid()) {
        m_clipboardDecodeBeforePresentation = false;
        cancelPendingClipboardReservation();
        SNOW_SHOT_PIN_PERF_FINISH(false);
        m_messages->error(
            QString::fromLatin1(kPinClipboardMessageKey),
            QCoreApplication::translate("ScreenshotController", "The clipboard pin queue is full"));
    }
}

ScreenshotSelectionImageOutput
ScreenshotController::Impl::selectionImageOutput(ScreenshotExportTasks& tasks) {
    if (auto snapshot = m_ocrController ? m_ocrController->imageSnapshot() : std::nullopt) {
        prepareFollowUpPin(tasks, snapshot->canvasRect.toRect());
        return {ScreenshotExportSource::fromRecognitionImage(std::move(*snapshot))};
    }
    prepareFollowUpPin(tasks);
    auto load = m_exportService->freezeSelectionResult(m_selection.pixelSelection(),
                                                       m_selection.resultStyle(),
                                                       m_selection.exportLayoutCompaction());
    return {ScreenshotExportSource::fromImageLoader(std::move(load)), imageExportScale()};
}

std::shared_ptr<ScreenshotExportArtifact>
ScreenshotController::Impl::nativeImageOutputArtifact(ScreenshotExportTasks& tasks) {
    if (activeScrollingViewport()) {
        const qreal scale = imageExportScale();
        auto source = owner.exportArtifact(1.0);
        if (scale == 1.0 || !source)
            return source;
        return scaledExport(ScreenshotExportSource::fromArtifact(std::move(source)), scale, tasks);
    }
    auto output = selectionImageOutput(tasks);
    return output.source.isValid() ? scaledExport(std::move(output.source), output.scale, tasks)
                                   : nullptr;
}

CaptureActionStart ScreenshotController::Impl::quickSaveSelection(ActionFeedback feedback) {
    const snow_shot::storage::ScreenshotSettings namingSettings;
    const auto names = captureExportContext(namingSettings.imageSaveDirectory(),
                                            namingSettings.autoSaveFilenameFormat());
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    const QPointer<ScreenshotController> snapshotLifetime(&owner);
    const quint64 sessionId = m_captureState.sessionId;
    auto fileSnapshot =
        m_ocrController != nullptr ? m_ocrController->fileExportSnapshot() : std::nullopt;
    if (!snapshotLifetime || sessionId != m_captureState.sessionId)
        return {true};
    if (fileSnapshot) {
        const bool desktop = feedback == ActionFeedback::Desktop;
        if (desktop ? !fileSnapshot->hasContent() : !fileSnapshot->hasContent()) {
            const auto error = ScreenshotRecognitionFileExport::noResultMessage();
            if (!desktop)
                m_messages->error(QString::fromLatin1(kSaveMessageKey), error);
            return {false, error};
        }
        if (!m_selection.hasPixelSelection() || !ensureExportFeature() ||
            !prepareCanvasForImageExport())
            return {};
        const QDateTime timestamp = QDateTime::currentDateTime();
        const auto directory = snow_shot::storage::expandScreenshotExportDirectory(
            namingSettings.imageSaveDirectory(), timestamp, names);
        const auto baseName = ScreenshotImageFileService::suggestedBaseName(
            namingSettings.autoSaveFilenameFormat(), timestamp, names);
        if (desktop) {
            const auto id = ++m_nextRecognitionSaveId;
            auto job = saveRecognitionFile(
                &owner, std::move(*fileSnapshot), directory, std::optional{baseName},
                [snapshotLifetime, id](const ScreenshotExportTaskResult& result) {
                    if (!snapshotLifetime)
                        return;
                    auto& impl = *snapshotLifetime->m_impl;
                    impl.m_recognitionSaveJobs.remove(id);
                    impl.showDesktopActionResult(CaptureAction::QuickSave,
                                                 fileActionResult(result));
                });
            if (!job.isValid())
                return {false, exportQueueFullMessage()};
            m_recognitionSaveJobs.insert(id, std::move(job));
            detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
            return {true};
        }
        const auto result =
            ScreenshotRecognitionFileExport::quickSave(*fileSnapshot, directory, baseName);
        if (!result.succeeded()) {
            m_messages->error(
                QString::fromLatin1(kSaveMessageKey),
                QCoreApplication::translate("ScreenshotController",
                                            "The recognition result could not be saved: %1")
                    .arg(result.error));
            return {};
        }
        detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
        return {true};
    }
#endif
    const bool scrolling = activeScrollingViewport().has_value();
    if ((!scrolling && !m_selection.hasPixelSelection()) || !ensureExportFeature() ||
        !prepareCanvasForImageExport()) {
        return {};
    }
    const auto generation = beginImageExport();
    if (!generation) {
        return {};
    }
    const QPointer<ScreenshotController> receiver(&owner);
    const auto save = [receiver, generation = *generation, names,
                       feedback](std::shared_ptr<ScreenshotExportArtifact> artifact,
                                 ScreenshotExportTasks tasks, bool detached) {
        if (!receiver || !receiver->m_impl->imageExportCurrent(generation))
            return false;
        artifact->setExportContext(names);
        auto& impl = *receiver->m_impl;
        std::erase_if(impl.m_saveArtifacts, [](const auto& weak) { return weak.expired(); });
        impl.m_saveArtifacts.push_back(artifact);
        const auto complete = [receiver, artifact, generation, tasks,
                               feedback](ScreenshotExportTaskResult result) {
            if (!receiver || !receiver->m_impl->imageExportCurrent(generation))
                return;
            if (feedback == ActionFeedback::Desktop)
                receiver->m_impl->showDesktopActionResult(CaptureAction::QuickSave,
                                                          fileActionResult(result));
            if (receiver && result.succeeded())
                tasks.run(receiver, artifact,
                          ScreenshotEncodedExport::fromSave(
                              result, ScreenshotImageFileService::formatForPath(result.savedPath)
                                          .value_or(tasks.options.format)));
            if (receiver)
                receiver->m_impl->completeFileSave(std::move(result), generation, artifact,
                                                    false, feedback);
        };
        if (artifact->requestQuickSave(receiver, complete, {}, false))
            return true;
        if (detached)
            complete(ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Queue,
                                                         exportQueueFullMessage()));
        return false;
    };
    auto tasks = tasksFor(ExportTrigger::ScreenshotSave);
    auto saveSource = [save](ScreenshotSelectionImageOutput output, ScreenshotExportTasks tasks,
                             bool detached) {
        auto artifact = scaledExport(std::move(output.source), output.scale, tasks);
        return save(std::move(artifact), std::move(tasks), detached);
    };
    bool scheduled = false;
    if (scrolling) {
        scheduled = m_scrollingCaptureController->requestTrimmedSnapshot(
            [saveSource, scale = imageExportScale(),
             tasks = std::move(tasks)](ScreenshotScrollingSnapshot snapshot) mutable {
                saveSource(
                    {ScreenshotExportSource::fromScrollingSnapshot(std::move(snapshot)), scale},
                    std::move(tasks), true);
            });
        if (scheduled)
            playExportShutterSound();
    } else {
        auto output = selectionImageOutput(tasks);
        if (output.source.isValid()) {
            playExportShutterSound();
            scheduled = saveSource(std::move(output), std::move(tasks), false);
        }
    }
    if (!scheduled) {
        const auto failure = ScreenshotExportTaskResult::failure(
            ScreenshotExportFailureStage::Queue, exportQueueFullMessage());
        completeFileSave(failure, *generation, {}, false, feedback);
        return {false, failure.error};
    }
    detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
    return {true};
}

void ScreenshotController::Impl::printSelection() {
    auto& service = m_printService ? *m_printService : ScreenshotPrintService::shared();
    if (m_printPending || !m_activeImageExports.isEmpty() ||
        owner.property("saveDialogOpen").toBool() || service.busy() ||
        !m_selection.hasPixelSelection())
        return;
    rememberKeyboardOwner(QApplication::focusWidget());
    const QPointer<ScreenshotOverlayWindow> keyboardOwner(keyboardOwnerOverlay());
    const QRectF dialogSelection = dialogSelectionBounds();
    const QPointer<ScreenshotOverlayWindow> dialogOwner(screenshotSelectionDialogOwner(
        m_displaySession, m_geometry, dialogSelection, keyboardOwner));
    if (!dialogOwner || adqt::widgets::detail::blockingModalWindow(dialogOwner->windowHandle()) ||
        !ensureExportFeature() || !prepareCanvasForImageExport())
        return;
    QList<QWidget*> printWindows;
    for (qsizetype i = 0; i < m_displaySession.size(); ++i)
        printWindows.append(m_displaySession.overlayAt(i));
    printWindows.append(m_overlayCoordinator->toolbar());
    const auto interactionGuard = std::make_shared<ScreenshotPrintInteractionGuard>(printWindows);
    const quint64 epoch = m_captureEpoch;
    snow_shot::diagnostics::logEvent(QStringLiteral("snow_shot.print"),
                                     QStringLiteral("print.snapshot_requested"),
                                     {{QStringLiteral("request_kind"), QStringLiteral("capture")},
                                      {QStringLiteral("operation"), QString::number(epoch)}});
    const auto suspension = m_windowShortcutManager ? m_windowShortcutManager->suspendInput() : 0;
    m_printPending = true;
    owner.setProperty("saveDialogOpen", true);
    const QPointer<ScreenshotController> receiver(&owner);
    const QPointer<ScreenshotPrintService> printer(&service);
    const auto completed = std::make_shared<bool>(false);
    auto tasks = tasksFor(ExportTrigger::ScreenshotPrint);
    m_printArtifact = nativeImageOutputArtifact(tasks);
    const auto finished = screenshotPrintCompletion(
        completed,
        [receiver, epoch, suspension, interactionGuard] {
            interactionGuard->release();
            if (!receiver || !receiver->m_impl)
                return false;
            auto& impl = *receiver->m_impl;
            const bool closingCapture = !impl.m_cancelNativeImageDialog;
            impl.m_cancelNativeImageDialog = {};
            impl.m_printPending = false;
            impl.m_printArtifact.reset();
            receiver->setProperty("saveDialogOpen", false);
            if (impl.m_windowShortcutManager && suspension)
                impl.m_windowShortcutManager->resumeInput(suspension);
            if (closingCapture || impl.m_captureEpoch != epoch)
                return false;
            if (impl.m_scrollingCaptureController)
                impl.m_scrollingCaptureController->setExportPaused(false);
            return true;
        },
        [receiver, source = m_printArtifact, tasks = std::move(tasks)](ScreenshotPrintService::Result) {
            tasks.run(receiver, source);
            if (receiver)
                receiver->m_impl->cancelCaptureWithFocus(
                    ScreenshotCaptureFocusDisposition::KeepCurrent);
        },
        [receiver, keyboardOwner](ScreenshotPrintService::Result result) {
            if (result.status == ScreenshotPrintService::Status::Failed)
                snow_shot::diagnostics::logEvent(
                    QStringLiteral("snow_shot.print"), QStringLiteral("print.capture_failed"),
                    {{QStringLiteral("request_kind"), QStringLiteral("capture")}}, QtWarningMsg);
            auto& impl = *receiver->m_impl;
            impl.restoreKeyboardOwnerQueued(keyboardOwner);
            if (result.status == ScreenshotPrintService::Status::Failed)
                impl.m_messages->error(
                    QStringLiteral("screenshot-print"),
                    QCoreApplication::translate("ScreenshotPrintService",
                                                "The image could not be printed: %1")
                        .arg(result.error));
        });
    m_cancelNativeImageDialog = [receiver, printer, finished] {
        if (!receiver || !receiver->m_impl)
            return;
        if (const auto artifact = receiver->m_impl->m_printArtifact)
            artifact->cancel();
        if (!printer || !printer->cancel(receiver))
            finished({ScreenshotPrintService::Status::Cancelled, {}});
    };
    const auto ready = [receiver, dialogOwner, epoch, printer, completed,
                        finished](ScreenshotExportImageResult result) {
        if (*completed || !receiver || !receiver->m_impl)
            return;
        auto& impl = *receiver->m_impl;
        if (impl.m_captureEpoch != epoch || !dialogOwner) {
            finished({ScreenshotPrintService::Status::Cancelled, {}});
            return;
        }
        if (impl.activeScrollingViewport())
            impl.m_scrollingCaptureController->setExportPaused(true);
        const bool snapshotSucceeded = result.succeeded();
        if (!snapshotSucceeded || !printer ||
            !printer->printImage(receiver, dialogOwner, std::move(result.image), finished)) {
            snow_shot::diagnostics::logEvent(
                QStringLiteral("snow_shot.print"), QStringLiteral("print.snapshot_failed"),
                {{QStringLiteral("request_kind"), QStringLiteral("capture")},
                 {QStringLiteral("operation"), QString::number(epoch)},
                 {QStringLiteral("stage"), !snapshotSucceeded ? QStringLiteral("export_image")
                                           : !printer         ? QStringLiteral("service_destroyed")
                                                      : QStringLiteral("service_rejected")}},
                QtWarningMsg);
            finished({ScreenshotPrintService::Status::Failed,
                      result.error.isEmpty() ? QCoreApplication::translate(
                                                   "ScreenshotPrintService",
                                                   "The image could not be prepared for printing")
                                             : result.error});
        }
    };
    if (!m_printArtifact || !m_printArtifact->requestImage(&owner, ready)) {
        snow_shot::diagnostics::logEvent(
            QStringLiteral("snow_shot.print"), QStringLiteral("print.snapshot_failed"),
            {{QStringLiteral("request_kind"), QStringLiteral("capture")},
             {QStringLiteral("operation"), QString::number(epoch)},
             {QStringLiteral("stage"), QStringLiteral("request_image")}},
            QtWarningMsg);
        finished({ScreenshotPrintService::Status::Failed,
                  QCoreApplication::translate("ScreenshotPrintService",
                                              "The image could not be prepared for printing")});
    }
}

void ScreenshotController::setPrintService(ScreenshotPrintService* service) {
    m_impl->m_printService = service;
}

void ScreenshotController::setAirDropService(ScreenshotAirDropService* service) {
    m_impl->m_airDropService = service;
}

void ScreenshotController::Impl::cancelNativeImageDialog() {
    if (auto cancel = std::exchange(m_cancelNativeImageDialog, {}))
        cancel();
}

void ScreenshotController::Impl::airDropSelection() {
    using Service = ScreenshotAirDropService;
    auto& service = m_airDropService ? *m_airDropService : Service::shared();
    if (m_airDropPending || !m_activeImageExports.isEmpty() ||
        owner.property("saveDialogOpen").toBool() || service.busy() ||
        !m_selection.hasPixelSelection())
        return;
    rememberKeyboardOwner(QApplication::focusWidget());
    const QPointer<ScreenshotOverlayWindow> keyboardOwner(keyboardOwnerOverlay());
    const QRectF selection = dialogSelectionBounds();
    const QPointer<ScreenshotOverlayWindow> dialogOwner(
        screenshotSelectionDialogOwner(m_displaySession, m_geometry, selection, keyboardOwner));
    if (!dialogOwner || adqt::widgets::detail::blockingModalWindow(dialogOwner->windowHandle()) ||
        !ensureExportFeature() || !prepareCanvasForImageExport())
        return;
    QList<QWidget*> windows;
    for (qsizetype i = 0; i < m_displaySession.size(); ++i)
        windows.append(m_displaySession.overlayAt(i));
    windows.append(m_overlayCoordinator->toolbar());
    const auto interaction = std::make_shared<ScreenshotPrintInteractionGuard>(windows);
    const auto suspension = m_windowShortcutManager ? m_windowShortcutManager->suspendInput() : 0;
    const quint64 epoch = m_captureEpoch;
    m_airDropPending = true;
    owner.setProperty("saveDialogOpen", true);
    const QPointer<ScreenshotController> receiver(&owner);
    const QPointer<Service> sharing(&service);
    const auto completed = std::make_shared<bool>(false);
    auto tasks = tasksFor(ExportTrigger::ScreenshotAirDrop);
    m_airDropArtifact = nativeImageOutputArtifact(tasks);
    const auto finished = screenshotAirDropCompletion(
        completed,
        [receiver, epoch, suspension, interaction] {
            interaction->release();
            if (!receiver || !receiver->m_impl)
                return false;
            auto& impl = *receiver->m_impl;
            const bool closingCapture = !impl.m_cancelNativeImageDialog;
            impl.m_cancelNativeImageDialog = {};
            impl.m_airDropPending = false;
            impl.m_airDropArtifact.reset();
            receiver->setProperty("saveDialogOpen", false);
            if (impl.m_windowShortcutManager && suspension)
                impl.m_windowShortcutManager->resumeInput(suspension);
            if (closingCapture || impl.m_captureEpoch != epoch)
                return false;
            if (impl.m_scrollingCaptureController)
                impl.m_scrollingCaptureController->setExportPaused(false);
            return true;
        },
        [receiver, source = m_airDropArtifact, tasks = std::move(tasks)](auto result) {
            tasks.run(
                receiver, source,
                {result.sharedPath, ScreenshotImageFileFormat::Png, {}, -1, result.fileLifetime});
            if (receiver)
                receiver->m_impl->cancelCaptureWithFocus(
                    ScreenshotCaptureFocusDisposition::KeepCurrent);
        },
        [receiver, keyboardOwner](Service::Result result) {
            auto& impl = *receiver->m_impl;
            impl.restoreKeyboardOwnerQueued(keyboardOwner);
            if (result.status == Service::Status::Failed ||
                result.status == Service::Status::Unavailable)
                impl.m_messages->error(
                    QStringLiteral("screenshot-airdrop"),
                    QCoreApplication::translate("ScreenshotAirDropService",
                                                "The image could not be shared with AirDrop: %1")
                        .arg(result.error));
        });
    m_cancelNativeImageDialog = [receiver, sharing, finished] {
        if (!receiver || !receiver->m_impl)
            return;
        if (const auto artifact = receiver->m_impl->m_airDropArtifact)
            artifact->cancel();
        if (!sharing || !sharing->cancel(receiver))
            finished({Service::Status::Cancelled, {}});
    };
    const auto ready = [receiver, dialogOwner, sharing, epoch, finished,
                        completed](ScreenshotExportImageResult result) {
        if (*completed || !receiver || !receiver->m_impl)
            return;
        auto& impl = *receiver->m_impl;
        if (impl.m_captureEpoch != epoch || !dialogOwner) {
            finished({Service::Status::Cancelled, {}});
            return;
        }
        if (impl.activeScrollingViewport())
            impl.m_scrollingCaptureController->setExportPaused(true);
        const auto format = snow_shot::storage::ScreenshotSettings().manualSaveFilenameFormat();
        snow_shot::storage::ScreenshotExportContext context;
        if (format.contains(u"{SCREEN}"))
            context.screen = impl.captureExportContext({}, QStringLiteral("{SCREEN}")).screen;
        const QString filename = ScreenshotImageFileService::suggestedBaseName(
                                     format, QDateTime::currentDateTime(), context) +
                                 QStringLiteral(".png");
        if (!result.succeeded() || !sharing ||
            !sharing->shareImage(receiver, dialogOwner, std::move(result.image), filename,
                                 finished))
            finished({Service::Status::Failed,
                      result.error.isEmpty() ? QCoreApplication::translate(
                                                   "ScreenshotAirDropService",
                                                   "The image could not be prepared for AirDrop")
                                             : result.error});
    };
    if (!m_airDropArtifact || !m_airDropArtifact->requestImage(&owner, ready))
        ready({});
}

qreal ScreenshotController::Impl::imageExportScale() const {
    const QString mode = snow_shot::storage::ScreenshotSettings().hiDpiImageScaling();
    if (mode != QStringLiteral("auto"))
        return screenshotHiDpiImageScale(mode, {}, {});
    QVector<ScreenshotHiDpiDisplay> displays;
    m_displaySession.forEachImageSource([&](qsizetype, const CapturedDisplayModel& display) {
        displays.append({QRectF(display.canvasRect), display.canvasUsesPoints
                                                         ? display.backingScale
                                                         : display.logicalToPhysicalScale});
    });
    const QRect selection = captureBounds();
    return screenshotHiDpiImageScale(mode, QRectF(selection), displays);
}

void ScreenshotController::Impl::saveSelectionToFile() {
    if (owner.property("saveDialogOpen").toBool())
        return;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    const QPointer<ScreenshotController> snapshotLifetime(&owner);
    const auto fileSnapshot =
        m_ocrController != nullptr ? m_ocrController->fileExportSnapshot() : std::nullopt;
    if (!snapshotLifetime)
        return;
    if (fileSnapshot) {
        saveRecognitionResultWithSystemDialog(*fileSnapshot);
        return;
    }
#endif
    if (snow_shot::storage::ScreenshotSettings().saveAsFileDialog() ==
        QStringLiteral("snow_shot")) {
        saveSelectionWithSnowDialog();
        return;
    }
    const bool scrolling = activeScrollingViewport().has_value();
    if ((!scrolling && !m_selection.hasPixelSelection()) || !ensureExportFeature() ||
        !prepareCanvasForImageExport())
        return;
    const bool fileOnly = scrollingFileOnly();
    auto tasks = fileOnly ? ScreenshotExportTasks{} : tasksFor(ExportTrigger::ScreenshotSave);
    if (!scrolling) {
        auto output = selectionImageOutput(tasks);
        saveSelectionWithSystemDialog(std::move(output), std::move(tasks));
        return;
    }
    const QPointer<ScreenshotController> receiver(&owner);
    const auto epoch = m_captureEpoch;
    if (!m_scrollingCaptureController->requestTrimmedSnapshot(
            [receiver, epoch, scale = imageExportScale(),
             tasks = std::move(tasks)](ScreenshotScrollingSnapshot snapshot) mutable {
                if (!receiver || !receiver->m_impl || receiver->m_impl->m_captureEpoch != epoch ||
                    !receiver->m_impl->m_scrollingCaptureController ||
                    !receiver->m_impl->m_scrollingCaptureController->active())
                    return;
                const QSize size = snapshot.pixelSize();
                receiver->m_impl->saveSelectionWithSystemDialog(
                    {ScreenshotExportSource::fromScrollingSnapshot(std::move(snapshot)), scale,
                     size},
                    std::move(tasks));
            })) {
        m_messages->error(
            QString::fromLatin1(kSaveMessageKey),
            QCoreApplication::translate("ScreenshotController",
                                        "The screenshot could not be prepared for saving"));
    }
}

void ScreenshotController::Impl::saveSelectionWithSystemDialog(
    ScreenshotSelectionImageOutput output, ScreenshotExportTasks tasks) {
    if (owner.property("saveDialogOpen").toBool())
        return;
    if (!output.source.isValid()) {
        m_messages->error(
            QString::fromLatin1(kSaveMessageKey),
            QCoreApplication::translate("ScreenshotController",
                                        "The screenshot could not be prepared for saving"));
        return;
    }
    const QPointer<ScreenshotController> receiver(&owner);
    const auto epoch = m_captureEpoch;
    const bool scrolling = activeScrollingViewport().has_value();
    if (scrolling)
        m_scrollingCaptureController->setExportPaused(true);
    rememberKeyboardOwner(QApplication::focusWidget());
    QPointer<ScreenshotOverlayWindow> dialogOwner(keyboardOwnerOverlay());
    const snow_shot::presentation::WindowShortcutManager::InputSuspensionHandle suspension =
        m_windowShortcutManager != nullptr ? m_windowShortcutManager->suspendInput() : 0;
    owner.setProperty("saveDialogOpen", true);
    [[maybe_unused]] const auto interactionGuard =
        makeScopeExit([this, receiver, dialogOwner, suspension, epoch, scrolling]() {
            if (!receiver)
                return;
            owner.setProperty("saveDialogOpen", false);
            if (m_windowShortcutManager != nullptr && suspension != 0) {
                m_windowShortcutManager->resumeInput(suspension);
            }
            if (scrolling && m_captureEpoch == epoch && m_scrollingCaptureController)
                m_scrollingCaptureController->setExportPaused(false);
            restoreKeyboardOwnerQueued(dialogOwner.data());
        });

    const snow_shot::storage::ScreenshotSettings outputSettings;
    const ScreenshotPdfOptions pdf{screenshot_pdf::pageSizeForKey(outputSettings.pdfPageSize())};
    const auto names = captureExportContext(outputSettings.imageSaveDirectory(),
                                            outputSettings.manualSaveFilenameFormat());
    const auto encoding = snow_shot::presentation::screenshotEncodingOptions(outputSettings);
    const QSize outputSize = screenshotHiDpiImageSize(output.sourceSize, output.scale);
    const auto supportsFormat = [&](ScreenshotImageFileFormat format) {
        return output.sourceSize.isEmpty() ||
               screenshot_save_export::preflight(
                   output.sourceSize,
                   {outputSize, format, encoding.quality, encoding.compressionLevel, pdf.pageSize})
                   .has_value();
    };
    std::optional<ScreenshotImageFileFormat> formatOverride;
    if (!supportsFormat(
            ScreenshotImageFileService::formatForKey(outputSettings.lastManualSaveFormat()))) {
        formatOverride = ScreenshotImageFileFormat::Png;
    }
    const auto defaults =
        screenshotManualSaveDefaults(QDateTime::currentDateTime(), names, formatOverride);
    QString selectedFilter = defaults.selectedFilter;
    const QString selectedPath = [&] {
#ifdef SNOW_SHOT_CONTROLLER_LIFETIME_TESTS
        if (m_manualSaveDialogForTest)
            return m_manualSaveDialogForTest(defaults.initialPath, &selectedFilter);
#endif
        return QFileDialog::getSaveFileName(
            dialogOwner.data(),
            QCoreApplication::translate("ScreenshotController", "Save screenshot"),
            defaults.initialPath, ScreenshotImageFileService::saveDialogFilter(), &selectedFilter);
    }();
    if (!receiver || m_captureEpoch != epoch || selectedPath.isEmpty()) {
        return;
    }
    const ScreenshotImageFileFormat format =
        ScreenshotImageFileService::formatForDialogSelection(selectedPath, selectedFilter);
    if (!supportsFormat(format)) {
        m_messages->error(QString::fromLatin1(kSaveMessageKey),
                          ScreenshotImageFileService::unsupportedSizeError());
        return;
    }
    static_cast<void>(
        outputSettings.setLastManualSaveFormat(ScreenshotImageFileService::formatKey(format)));
    if (!receiver || m_captureEpoch != epoch)
        return;
    const QString outputPath = ScreenshotImageFileService::normalizedPath(selectedPath, format);
    const std::optional<quint64> exportGeneration = beginImageExport();
    if (!exportGeneration.has_value()) {
        return;
    }
    tasks.deferClipboardPublication();
    playExportShutterSound();
    saveSourceToFile(std::move(output.source), outputPath, format, pdf, encoding, *exportGeneration,
                     output.scale, std::move(tasks));
    if (receiver && m_captureEpoch == epoch)
        detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
}

void ScreenshotController::Impl::saveRecognitionResultWithSystemDialog(
    const ScreenshotRecognitionFileSnapshot& snapshot) {
    Q_UNUSED(snapshot)
}


void ScreenshotController::Impl::saveSelectionWithSnowDialog() {
    const snow_shot::storage::ScreenshotSettings namingSettings;
    const auto names = captureExportContext(namingSettings.imageSaveDirectory(),
                                            namingSettings.manualSaveFilenameFormat());
    if (owner.property("saveDialogOpen").toBool() || !ensureExportFeature() ||
        !prepareCanvasForImageExport())
        return;
    rememberKeyboardOwner(QApplication::focusWidget());
    const QPointer<ScreenshotOverlayWindow> keyboardOwner(keyboardOwnerOverlay());
    const QRectF dialogSelection = dialogSelectionBounds();
    const QPointer<ScreenshotOverlayWindow> dialogOwner(screenshotSelectionDialogOwner(
        m_displaySession, m_geometry, dialogSelection, keyboardOwner));
    if (!dialogOwner)
        return;
    const bool fileOnly = scrollingFileOnly();
    const auto generation = beginImageExport();
    if (!generation)
        return;
    const auto suspension = m_windowShortcutManager ? m_windowShortcutManager->suspendInput() : 0;
    owner.setProperty("saveDialogOpen", true);
    const QPointer<ScreenshotController> receiver(&owner);
    const auto epoch = m_captureEpoch;
    const auto completed = std::make_shared<bool>(false);
    auto finished = [receiver, keyboardOwner, suspension, completed,
                     generation = *generation](bool saved) {
        if (std::exchange(*completed, true))
            return;
        if (!receiver || !receiver->m_impl)
            return;
        auto& impl = *receiver->m_impl;
        impl.m_cancelSaveDialog = {};
        receiver->setProperty("saveDialogOpen", false);
        if (!saved && impl.m_scrollingCaptureController)
            impl.m_scrollingCaptureController->setExportPaused(false);
        if (!saved)
            static_cast<void>(impl.finishImageExport(generation));
        if (impl.m_windowShortcutManager && suspension)
            impl.m_windowShortcutManager->resumeInput(suspension);
        if (!saved)
            impl.restoreKeyboardOwnerQueued(keyboardOwner);
    };
    m_cancelSaveDialog = [receiver, finished] {
        if (!receiver)
            return;
        if (auto* modal = receiver->findChild<adqt::widgets::AdModal*>(
                QStringLiteral("screenshotSaveAsFileModal")))
            modal->reject();
        finished(false);
    };
    auto open = [receiver, dialogOwner, generation = *generation, epoch, finished, completed,
                 names, fileOnly](std::shared_ptr<ScreenshotExportArtifact> artifact,
                                  ScreenshotExportTasks tasks) {
        if (*completed)
            return;
        if (!receiver || !receiver->m_impl || !dialogOwner ||
            receiver->m_impl->m_captureEpoch != epoch) {
            finished(false);
            return;
        }
        artifact->setExportContext(names);
        const bool opened = ScreenshotSaveAsFileDialog::open(
            receiver, dialogOwner, artifact,
            [receiver, generation, epoch, artifact](const QString& path) {
                if (!receiver || !receiver->m_impl)
                    return;
                auto& impl = *receiver->m_impl;
                if (impl.m_captureEpoch != epoch || !impl.imageExportCurrent(generation)) {
                    static_cast<void>(impl.finishImageExport(generation));
                    return;
                }
                impl.detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
                ScreenshotExportTaskResult result;
                result.savedPath = path;
                impl.completeFileSave(std::move(result), generation, artifact);
            },
            finished, receiver->m_impl->m_overlayCoordinator->toolbar(), Qt::ApplicationModal,
            [receiver, tasks, artifact, generation] {
                if (receiver && receiver->m_impl &&
                    receiver->m_impl->imageExportNotificationCurrent(generation)) {
                    receiver->m_impl->playExportShutterSound();
                }
                auto writeTasks = tasks;
                writeTasks.deferClipboardPublication();
                return [receiver, tasks = std::move(writeTasks),
                        artifact](const ScreenshotImageFileSaveResult& saved,
                                  ScreenshotImageFileFormat format) {
                    if (receiver)
                        tasks.run(receiver, artifact,
                                  ScreenshotEncodedExport::fromSave(saved, format));
                };
            },
            false,
            fileOnly ? ScreenshotSaveAsFileDialog::ResultActions::FileOnly
                     : ScreenshotSaveAsFileDialog::ResultActions::Standard);
        if (!opened)
            finished(false);
    };
    auto tasks = fileOnly ? ScreenshotExportTasks{} : tasksFor(ExportTrigger::ScreenshotSave);
    if (activeScrollingViewport()) {
        m_scrollingCaptureController->setExportPaused(true);
        if (!m_scrollingCaptureController->requestTrimmedSnapshot(
                [open, scale = imageExportScale(),
                 tasks](ScreenshotScrollingSnapshot snapshot) mutable {
                    auto artifact = scaledExport(
                        ScreenshotExportSource::fromScrollingSnapshot(std::move(snapshot)), scale,
                        tasks);
                    open(std::move(artifact), std::move(tasks));
                }))
            finished(false);
    } else if (m_selection.hasPixelSelection()) {
        auto output = selectionImageOutput(tasks);
        auto artifact = scaledExport(std::move(output.source), output.scale, tasks);
        open(std::move(artifact), std::move(tasks));
    } else
        finished(false);
}

void ScreenshotController::Impl::saveSourceToFile(
    ScreenshotExportSource source, const QString& outputPath, ScreenshotImageFileFormat format,
    ScreenshotPdfOptions pdf, ScreenshotImageEncodingOptions encoding, quint64 generation,
    qreal outputScale, ScreenshotExportTasks tasks) {
    auto artifact = scaledExport(std::move(source), outputScale, tasks);
    const QPointer<ScreenshotController> receiver(&owner);
    std::erase_if(m_saveArtifacts, [](const auto& weak) { return weak.expired(); });
    m_saveArtifacts.push_back(artifact);
    const auto complete = [receiver, generation, artifact, tasks,
                           format](ScreenshotExportTaskResult result) {
        if (!receiver || !receiver->m_impl || !receiver->m_impl->imageExportCurrent(generation))
            return;
        if (result.succeeded())
            tasks.run(receiver, artifact, ScreenshotEncodedExport::fromSave(result, format));
        if (receiver)
            receiver->m_impl->completeFileSave(std::move(result), generation, artifact);
    };
    if (!artifact->requestSaveToPath(&owner, outputPath, format, encoding, complete, pdf, {},
                                     false))
        complete(ScreenshotExportTaskResult::failure(
            ScreenshotExportFailureStage::Queue,
            QCoreApplication::translate("ScreenshotController",
                                        "The screenshot export queue is full")));
}

void ScreenshotController::Impl::completeFileSave(
    ScreenshotExportTaskResult result, quint64 generation,
    std::shared_ptr<ScreenshotExportArtifact> artifact, bool manualSave, ActionFeedback feedback) {
    Q_UNUSED(artifact);
    const bool notify = imageExportNotificationCurrent(generation);
    if (!finishImageExport(generation)) {
        return;
    }
    m_exportJob = {};
    if (!result.succeeded() && feedback == ActionFeedback::Capture && notify) {
        m_messages->error(QString::fromLatin1(kSaveMessageKey),
                          QCoreApplication::translate("ScreenshotController",
                                                      "The screenshot could not be saved: %1")
                              .arg(result.error));
        return;
    }
    if (result.succeeded()) {
        const snow_shot::storage::ScreenshotSettings settings;
        const QString directory = QFileInfo(result.savedPath).absolutePath();
        if (manualSave && settings.lastManualSaveDirectory() != directory)
            static_cast<void>(settings.setLastManualSaveDirectory(directory));
    }
}

void ScreenshotController::Impl::cancelCapture() {
    cancelCaptureWithFocus(ScreenshotCaptureFocusDisposition::RestorePrevious);
}

void ScreenshotController::Impl::cancelCaptureWithFocus(ScreenshotCaptureFocusDisposition focus) {
    m_captureWorkflow->cancelCapture(focus);
}

void ScreenshotController::Impl::terminateCapture(ScreenshotCaptureEndReason reason) {
    // Detached exports keep their notification epoch and own their scrolling snapshot.
    if (reason == ScreenshotCaptureEndReason::Cancel)
        ++m_captureEpoch;
    ++m_toolActivationGeneration;
    if (reason == ScreenshotCaptureEndReason::Export && m_scrollingCaptureController)
        m_scrollingCaptureController->detachPendingResultRequest();
    if (m_scrollingCaptureController && m_scrollingCaptureController->active())
        m_scrollingCaptureController->stop(false);
    if (m_overlayInputHandler)
        m_overlayInputHandler->endCaptureSession();
    if (m_autoFilterController)
        m_autoFilterController->resetSession();

    if (reason != ScreenshotCaptureEndReason::Shutdown) {
        cancelLivePinInitialization();
        }
    if (m_shortcutExitConfirmation)
        m_shortcutExitConfirmation->dismiss();
    if (m_copyAfterRecognitionPrompt)
        m_copyAfterRecognitionPrompt->reject();
    // An accepted save owns its completion until the dialog finishes.
    if (reason == ScreenshotCaptureEndReason::Cancel ||
        reason == ScreenshotCaptureEndReason::Restart) {
        if (auto cancel = std::exchange(m_cancelSaveDialog, {}))
            cancel();
    }

    resetPendingCaptureRequest();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrController)
        m_qrController->endSession();
#endif
    if (m_ocrController)
        m_ocrController->invalidateSession();

    if (reason != ScreenshotCaptureEndReason::Shutdown) {
        emit owner.captureActivityChanged(QStringLiteral("selection"), false);
            scheduleCaptureAvailabilityUpdate();
    }
}

void ScreenshotController::Impl::copySelectionToClipboard() {
    copySelection(true);
}

snow_shot::storage::ScreenshotExportContext
ScreenshotController::Impl::captureExportContext(const QString& directory,
                                                 const QString& filename) const {
    if (!directory.contains(u'{') && !filename.contains(u'{'))
        return {};
    const bool screen = directory.contains(u"{SCREEN}") || filename.contains(u"{SCREEN}");
    const auto fields = snow_shot::storage::screenshotWindowNameFields(directory, filename);
    if (!screen && !fields.any())
        return {};
    const QRect selection = captureBounds();
    snow_shot::storage::ScreenshotExportContext context;
    if (fields.any() && !m_displaySession.hasImageSources()) {
        const auto excluded = m_overlayCoordinator->excludedHwnds(m_displaySession);
        context = screenshotWindowNamesForExport(
            directory, filename, selection, m_displaySession, m_geometry,
            {excluded.constData(), static_cast<size_t>(excluded.size())},
            snow_shot::platform::screenshotWindowNamesAtPoint);
    }
    if (screen) {
        QList<QRect> bounds;
        const auto screens =
            m_displaySession.hasImageSources() ? QList<QScreen*>{} : QGuiApplication::screens();
        m_displaySession.forEachImageSource([&](qsizetype slot, const auto& source) {
            const auto index = screens.indexOf(source.screen);
            const auto number = index < 0 ? slot : index;
            if (number >= bounds.size())
                bounds.resize(number + 1);
            bounds[number] =
                ScreenshotGeometryMapper::displayImageSourceCanvasRect(source).toRect();
        });
        context.screen = screenshotScreenNameForRegion(selection, bounds);
    }
    return context;
}

ScreenshotExportTasks ScreenshotController::Impl::tasksFor(ExportTrigger trigger,
                                                           bool userInitiated) {
    const auto excluded = userInitiated ? snow_shot::storage::ExportTasks{}
                                        : snow_shot::storage::exportTaskRow(trigger).allowed;
    using snow_shot::storage::ScreenshotType;
    const auto viewport = activeScrollingViewport();
    auto tasks = ScreenshotExportTasks::capture(
        trigger, excluded, viewport ? ScreenshotType::Scrolling : ScreenshotType::Normal);
    if (!tasks.selected && !tasks.clipboardFile)
        return tasks;
    tasks.exportContext = captureExportContext(
        tasks.selected.testFlag(ExportTask::AutoSave) ? tasks.directory : QString{},
        tasks.options.filenameFormat);
    const QPointer<ScreenshotController> receiver(&owner);
    tasks.reportError = [receiver](QString error) {
        if (receiver && receiver->m_impl && !receiver->m_impl->m_shuttingDown)
            emit receiver->exportTaskFailed(error);
    };
    if (viewport && tasks.selected.testFlag(ExportTask::Pin)) {
        const auto [screen, fit] = scrollingPinPlacement(*viewport);
        if (screen && fit.valid) {
            tasks.pin = [receiver, screen, fit](auto artifact) {
                if (receiver && screen)
                    static_cast<void>(
                        receiver->m_impl->m_selectionExportUiServices->presentPinnedImageArtifact(
                            std::make_shared<ScreenshotExportArtifact>(
                                ScreenshotExportSource::fromArtifact(std::move(artifact))),
                            screen, fit.nativeGeometry, fit.initialWindowSize));
            };
        }
    }
    return tasks;
}

void ScreenshotController::Impl::prepareFollowUpPin(ScreenshotExportTasks& tasks,
                                                    std::optional<QRect> recognitionBounds) {
    if (!tasks.selected.testFlag(ExportTask::Pin))
        return;
    const QPointer<ScreenshotController> receiver(&owner);
    const auto reportPinFailure = [report = tasks.reportError] {
        report(QCoreApplication::translate("ScreenshotController",
                                           "The screenshot could not be pinned"));
    };
    const bool editable =
        !recognitionBounds &&
        snow_shot::storage::ScreenshotSettings().keepAnnotationsEditableAfterPinningToScreen();
    std::optional<ScreenshotPinnedSelectionRequest> request;
    if (recognitionBounds) {
        // A recognition image already contains the displayed text and has no drawing layer.
        request = m_exportService->preparePinnedSelection(*recognitionBounds, {});
    } else if (editable && prepareCanvasForImageExport()) {
        request = m_exportService->prepareEditablePinnedSelection(m_selection.pixelSelection(),
                                                                  m_selection.resultStyle());
        if (request) {
            auto render = m_exportService->freezePinnedSelection(*request);
            if (render) {
                tasks.pinSource = std::make_shared<ScreenshotExportArtifact>(
                    ScreenshotExportSource::fromImageLoader(
                        [render = std::move(render)](QObject* target,
                                                     std::function<void(QImage)> ready) {
                            return subscribePinnedImage(render(), target, std::move(ready));
                        }));
            } else {
                request.reset();
            }
        }
    } else if (!editable) {
        request = m_exportService->preparePinnedSelection(m_selection.pixelSelection(),
                                                          m_selection.resultStyle(),
                                                          m_selection.exportLayoutCompaction());
    }
    if (!request) {
        tasks.pin = [reportPinFailure](auto) { reportPinFailure(); };
        return;
    }
    tasks.pin = [receiver, request = std::move(*request), reportPinFailure](auto artifact) {
        if (!receiver || !receiver->m_impl || receiver->m_impl->m_shuttingDown)
            return;
        if (!request.screen ||
            !receiver->m_impl->m_selectionExportUiServices->presentPinnedArtifact(
                request, std::make_shared<ScreenshotExportArtifact>(
                             ScreenshotExportSource::fromArtifact(std::move(artifact)))))
            reportPinFailure();
    };
}

void ScreenshotController::Impl::publishRecognitionPayload(std::unique_ptr<QMimeData> mime,
                                                           ScreenshotImageOutputOptions output,
                                                           bool userInitiated) {
    if (m_shuttingDown || !ScreenshotClipboardService::publicationCurrent(output.publication))
        return;
    if (mime->hasImage()) {
        if (const auto generation = beginImageExport()) {
            playExportShutterSound(userInitiated);
            saveImageForCopy(qvariant_cast<QImage>(mime->imageData()), *generation,
                             std::move(output));
        }
        return;
    }
    const QPointer<ScreenshotController> receiver(&owner);
    const auto publication = output.publication;
    const auto handle = m_clipboardScope.commitMimeData(
        QApplication::clipboard(), &owner, mime.release(),
        [receiver, success = std::move(output.successMessage)](
            const ScreenshotClipboardCommitResult& commit) {
            if (!receiver)
                return;
            // A failed native write can itself change the clipboard revision. The commit
            // result already distinguishes this from a superseding publication.
            auto result = ScreenshotActionResult::fromClipboard(commit);
            if (result.succeeded())
                result.detail = success;
            receiver->m_impl->showDesktopActionResult(CaptureAction::Copy, std::move(result));
        },
        publication);
    if (!handle.isValid() && receiver &&
        ScreenshotClipboardService::publicationCurrent(publication))
        showDesktopActionResult(
            CaptureAction::Copy,
            {ActionOutcome::Failed, ScreenshotClipboardCommitResult::writeFailureMessage()});
}

CaptureActionStart ScreenshotController::Impl::copySelection(bool userInitiated,
                                                             ActionFeedback feedback) {
    if (scrollingFileOnly())
        return {};
    if (m_ocrController && m_ocrController->active())
        return copyRecognitionInBackground(CaptureAction::Copy, userInitiated);
    const QPointer<ScreenshotController> exportLifetime(&owner);
    if (!ensureExportFeature() || !m_canvasRuntime.prepareForImageExport() || !exportLifetime)
        return {};
    const bool scrolling = activeScrollingViewport().has_value();
    ScreenshotImageOutputOptions output{
        tasksFor(ExportTrigger::ScreenshotCopy, userInitiated), imageExportScale(),
        ScreenshotClipboardService::reservePublication(QApplication::clipboard()), feedback};
    if (scrolling) {
        const std::optional<quint64> exportGeneration = beginImageExport();
        if (!exportGeneration.has_value()) {
            return {};
        }
        const QPointer<ScreenshotController> receiver(&owner);
        const bool scheduled = m_scrollingCaptureController->requestTrimmedSnapshot(
            [receiver, generation = *exportGeneration, output](
                ScreenshotScrollingSnapshot snapshot) mutable {
                if (receiver.isNull() || receiver->m_impl == nullptr ||
                    !receiver->m_impl->imageExportCurrent(generation)) {
                    return;
                }
                receiver->m_impl->saveScrollingSnapshotForCopy(
                    std::move(snapshot), generation, output);
            });
        if (!scheduled) {
            auto error = QCoreApplication::translate(
                "ScreenshotController", "The scrolling screenshot could not be prepared");
            if (feedback == ActionFeedback::Capture)
                m_messages->error(QString::fromLatin1(kCopyMessageKey), error);
            completeScrollingResultExport(*exportGeneration);
            ScreenshotClipboardService::cancelPublication(output.publication);
            return {false, std::move(error)};
        }
        playExportShutterSound(userInitiated);
        detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
        return {true};
    }
    prepareFollowUpPin(output.tasks);
    deactivateRecognition();
    const std::optional<quint64> exportGeneration = beginImageExport();
    if (!exportGeneration.has_value()) {
        return {};
    }
    const auto placement = m_exportService->prepareClipboardPlacement(
        m_selection.pixelSelection(), m_selection.resultStyle(),
        m_selection.exportLayoutCompaction());
    const auto appearance = screenshotSelectionClipboardAppearance(
        m_selection.pixelSelection().size(), m_selection.resultStyle(),
        m_selection.exportLayoutCompaction());
    const QPointer<ScreenshotController> receiver(&owner);
    const bool scheduled = m_exportService->requestSelectionResult(
        m_selection.pixelSelection(), m_selection.resultStyle(), &owner,
        [receiver, generation = *exportGeneration, output, placement,
         appearance](QImage image) mutable {
            if (receiver && receiver->m_impl && receiver->m_impl->imageExportCurrent(generation))
                receiver->m_impl->saveImageForCopy(std::move(image), generation, std::move(output),
                                                   placement, appearance);
        },
        m_selection.exportLayoutCompaction());
    if (!scheduled) {
        static_cast<void>(finishImageExport(*exportGeneration));
        qWarning("Failed to schedule screenshot clipboard export");
        ScreenshotClipboardService::cancelPublication(output.publication);
        if (feedback == ActionFeedback::Capture)
            m_captureWorkflow->cancelCapture();
        return {false, QCoreApplication::translate(
                           "ScreenshotController",
                           "The screenshot clipboard operation could not be started")};
    }
    playExportShutterSound(userInitiated);
    detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
    return {true};
}

void ScreenshotController::Impl::saveImageForCopy(
    QImage image, quint64 generation, ScreenshotImageOutputOptions output,
    std::optional<ScreenshotClipboardPlacement> placement,
    std::optional<ScreenshotClipboardAppearance> appearance) {
    auto artifact = scaledExport(ScreenshotExportSource::fromImage(
                                     std::move(image), std::move(placement), std::move(appearance)),
                                 output.imageScale, output.tasks);
    exportArtifact(std::move(artifact), generation, std::move(output));
}

void ScreenshotController::Impl::saveScrollingSnapshotForCopy(
    ScreenshotScrollingSnapshot snapshot, quint64 generation, ScreenshotImageOutputOptions output) {
    auto artifact = scaledExport(ScreenshotExportSource::fromScrollingSnapshot(std::move(snapshot)),
                                 output.imageScale, output.tasks);
    exportArtifact(std::move(artifact), generation, std::move(output));
}

void ScreenshotController::Impl::exportArtifact(
    std::shared_ptr<ScreenshotExportArtifact> artifact, quint64 generation,
    ScreenshotImageOutputOptions output) {
    artifact->setExportContext(output.tasks.exportContext);
    const QPointer<ScreenshotController> receiver(&owner);
    std::erase_if(m_saveArtifacts, [](const auto& weak) { return weak.expired(); });
    m_saveArtifacts.push_back(artifact);
    const auto complete = [receiver, generation, artifact,
                           tasks = output.tasks, feedback = output.feedback,
                           successMessage = output.successMessage](
                              ScreenshotActionResult result, ScreenshotEncodedExport file = {}) {
        if (!receiver || !receiver->m_impl || !receiver->m_impl->imageExportCurrent(generation))
            return;
        auto& impl = *receiver->m_impl;
        const bool success = result.succeeded();
        const bool reportInCapture =
            feedback == ActionFeedback::Capture && impl.imageExportNotificationCurrent(generation);
        if (feedback == ActionFeedback::Desktop) {
            if (success && !successMessage.isEmpty())
                result.detail = successMessage;
            impl.showDesktopActionResult(CaptureAction::Copy, result);
        }
        if (!receiver)
            return;
        impl.completeCopyExport(success, generation, artifact);
        if (!receiver)
            return;
        if (success)
            tasks.run(receiver, artifact, std::move(file));
        else if (reportInCapture && result.outcome == ActionOutcome::Failed &&
                 !result.detail.isEmpty())
            impl.m_messages->error(QString::fromLatin1(kCopyMessageKey), result.detail);
    };
    const auto prepared =
        [receiver, complete, generation, publication = output.publication,
         format = output.tasks.options.format,
         reusePng = output.tasks.selected.testFlag(ExportTask::AutoSave) &&
                    artifact->clipboardMatchesFileEncoding(output.tasks.options.format,
                                                           output.tasks.options.encoding)](
            ScreenshotExportClipboardResult result) {
            if (!receiver || !receiver->m_impl || !receiver->m_impl->imageExportCurrent(generation))
                return;
            if (!ScreenshotClipboardService::publicationCurrent(publication)) {
                complete({ActionOutcome::Superseded});
                return;
            }
            if (!result.succeeded()) {
                complete({ActionOutcome::Failed, std::move(result.error)});
                return;
            }
            const auto file = ScreenshotEncodedExport::fromClipboard(result, format, reusePng);
            const auto handle = receiver->m_impl->m_clipboardScope.commit(
                QApplication::clipboard(), receiver, std::move(result.payload),
                [complete, file](ScreenshotClipboardCommitResult commit) {
                    complete(ScreenshotActionResult::fromClipboard(commit), file);
                },
                publication);
            if (!handle.isValid())
                complete({ActionOutcome::Failed,
                          ScreenshotClipboardCommitResult::writeFailureMessage()});
        };
    const auto& tasks = output.tasks;
    const bool scheduled =
        tasks.clipboardFile
            ? artifact->requestClipboardFile(receiver, tasks.options.format,
                                             tasks.options.filenameFormat, tasks.options.encoding,
                                             prepared, tasks.options.pdf, tasks.requestedAt)
            : artifact->requestClipboard(receiver, prepared);
    if (!scheduled)
        complete({ActionOutcome::Failed,
                  QCoreApplication::translate(
                      "ScreenshotController",
                      "The screenshot clipboard operation could not be started")});
}

void ScreenshotController::Impl::completeCopyExport(
    bool success, quint64 generation, std::shared_ptr<ScreenshotExportArtifact> artifact) {
    Q_UNUSED(success);
    Q_UNUSED(artifact);
    if (!finishImageExport(generation)) {
        return;
    }
    m_exportJob = {};
}

bool ScreenshotController::Impl::prepareCanvasForImageExport(bool preserveTool) {
    const QPointer<ScreenshotController> lifetime(&owner);
    return m_canvasRuntime.prepareForImageExport() && lifetime &&
           resetCanvasEditingState(preserveTool);
}

bool ScreenshotController::Impl::resetCanvasEditingState(bool preserveTool) {
    SNOW_SHOT_PIN_PERF_SCOPE("controller.reset_canvas_editing_state");
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.reset_canvas_editing_state.enter");
    const bool reset = m_overlayCoordinator != nullptr &&
                       m_overlayCoordinator->resetEditingState(m_displaySession, preserveTool);
    SNOW_SHOT_PIN_PERF_MILESTONE("controller.reset_canvas_editing_state.exit");
    return reset;
}

void ScreenshotController::Impl::startScreenRecording() {
    snow_shot::presentation::recording::startScreenshotRecording(
        captureBounds(), m_geometry.canvasOrigin(),
        {owner, [this]() { return ensureRecordingFeature(); },
         [this]() {
             emit owner.captureActivityChanged(QStringLiteral("recording-transition"), true);
             m_captureWorkflow->cancelCapture(ScreenshotCaptureFocusDisposition::KeepCurrent);
         },
         [this](const QRect& recordingRegion) {
             m_screenRecordingController->open(recordingRegion);
             emit owner.captureActivityChanged(QStringLiteral("recording-transition"), false);
         }});
}

void ScreenshotController::Impl::setShapeStyleFromToolbar(const SnowCanvasShapeStyle& style,
                                                          quint32 properties,
                                                          SnowCanvasShapeKind kind) {
    m_toolCommandWorkflow->setShapeStyleFromToolbar(style, properties, kind);
}

void ScreenshotController::Impl::setWatermarkConfigFromToolbar(
    const SnowCanvasWatermarkConfig& config) {
    m_toolCommandWorkflow->setWatermarkConfigFromToolbar(config);
}

void ScreenshotController::Impl::setSpotlightConfigFromToolbar(
    const SnowCanvasSpotlightConfig& config) {
    m_toolCommandWorkflow->setSpotlightConfigFromToolbar(config);
}

void ScreenshotController::Impl::previewSpotlightFromToolbar(
    const SnowCanvasSpotlightConfig& config) {
    m_overlayCoordinator->previewSpotlightConfig(m_displaySession, config);
}

void ScreenshotController::Impl::previewWatermarkFromToolbar(
    const SnowCanvasWatermarkConfig& config) {
    m_overlayCoordinator->previewWatermarkConfig(m_displaySession, config);
}

void ScreenshotController::Impl::setFilterStyleFromToolbar(const SnowCanvasFilterStyle& style,
                                                           quint32 properties) {
    m_toolCommandWorkflow->setFilterStyleFromToolbar(style, properties);
}

void ScreenshotController::Impl::setTextStyleFromToolbar(const SnowCanvasTextStyle& style,
                                                         quint32 properties) {
    m_toolCommandWorkflow->setTextStyleFromToolbar(style, properties);
}

void ScreenshotController::Impl::setSequenceNumberStyleFromToolbar(
    const SnowCanvasSerialNumberStyle& style) {
    m_toolCommandWorkflow->setSequenceNumberStyleFromToolbar(style);
}

void ScreenshotController::Impl::setSequenceNumberStyleFromToolbar(
    const SnowCanvasSerialNumberStyle& style, quint32 properties) {
    m_toolCommandWorkflow->setSequenceNumberStyleFromToolbar(style, properties);
}

void ScreenshotController::Impl::decrementSelectedSequenceNumbers() {
    m_toolCommandWorkflow->decrementSelectedSequenceNumbers();
}

void ScreenshotController::Impl::incrementSelectedSequenceNumbers() {
    m_toolCommandWorkflow->incrementSelectedSequenceNumbers();
}

void ScreenshotController::Impl::createTextForSelectedSequenceNumber() {
    m_toolCommandWorkflow->createTextForSelectedSequenceNumber();
}

void ScreenshotController::Impl::repositionToolbarForContentChange() {
    m_selectionEditWorkflow->repositionToolbarForContentChange();
}

void ScreenshotController::Impl::repositionToolbarForPresentationChange() {
    m_presentationServices->moveToolbar();
}

void ScreenshotController::Impl::toggleSelectionAspectRatioLockFromToolbar() {
    m_selectionEditWorkflow->toggleSelectionAspectRatioLockFromToolbar();
}

void ScreenshotController::Impl::setSelectionAspectRatioPresetFromToolbar(
    ScreenshotSelectionAspectRatioPreset preset) {
    m_selectionEditWorkflow->setSelectionAspectRatioPresetFromToolbar(preset);
}

ScreenshotSelectionToolbarQuickSets
ScreenshotController::Impl::selectionQuickSetsForToolbar() const {
    ScreenshotSelectionToolbarQuickSets quickSets;
    if (m_selectionSettings == nullptr) {
        return quickSets;
    }
    const QRect bounds =
        ScreenshotHalfOpenRect::fromRectF(m_geometry.canvasBounds()).toAlignedQRect();
    if (bounds.isEmpty()) {
        return quickSets;
    }
    quickSets.presets = sanitizeScreenshotSelectionPresets(m_selectionSettings->presets(), bounds);
    return quickSets;
}

void ScreenshotController::Impl::applySelectionParamsFromToolbar(
    const ScreenshotSelectionParams& params) {
    m_selectionEditWorkflow->applySelectionParamsFromToolbar(params);
}

void ScreenshotController::Impl::setSelectionToolbarPopupVisible(bool visible) {
    if (m_windowShortcutManager == nullptr) {
        return;
    }
    if (visible) {
        if (m_selectionToolbarPopupInputSuspension == 0) {
            m_selectionToolbarPopupInputSuspension = m_windowShortcutManager->suspendInput();
        }
        return;
    }
    const auto suspension = std::exchange(m_selectionToolbarPopupInputSuspension, 0);
    if (suspension == 0) {
        return;
    }
    // Keep the closing key press inside the popup interaction. The shared popup
    // host closes tool windows before screenshot shortcuts see the same event.
    auto* manager = m_windowShortcutManager.get();
    QTimer::singleShot(0, manager, [manager, suspension]() { manager->resumeInput(suspension); });
}

void ScreenshotController::Impl::openSelectionResizeModalFromToolbar() {
    m_selectionEditWorkflow->openSelectionResizeModalFromToolbar();
}

void ScreenshotController::Impl::hideColorPickersForScreenshotUi() {
    m_selectionEditWorkflow->hideColorPickersForScreenshotUi();
}

void ScreenshotController::Impl::updateGuideLinesForScreenshotUi(const QPoint& globalPosition) {
    if (m_interaction.inactive()) {
        return;
    }
    auto* overlay = m_displaySession.overlayForDisplay(
        m_geometry.displayForLogicalPoint(m_displaySession, globalPosition));
    if (overlay)
        m_presentationServices->updatePointerPresentation(
            overlay, overlay->canvasLocalPosition(globalPosition));
}

QPoint
ScreenshotController::Impl::canvasColorPhysicalPositionAt(ScreenshotOverlayWindow* overlay,
                                                          const QPointF& localPosition) const {
    const QPointF canvasPosition =
        m_geometry.canvasPositionForOverlayLocalPoint(m_displaySession, overlay, localPosition);
    return m_geometry.physicalPositionForCanvasPoint(m_displaySession, canvasPosition);
}

QImage
ScreenshotController::Impl::canvasColorPreviewAtPhysicalPoint(ScreenshotOverlayWindow* overlay,
                                                              const QPoint& physicalPosition) {
    const CapturedDisplayModel* display = m_geometry.displayForOverlay(m_displaySession, overlay);
    SnowCanvasWidget* canvas = overlay != nullptr ? overlay->canvas() : nullptr;
    if (display == nullptr || canvas == nullptr ||
        !display->physicalRect.contains(physicalPosition) ||
        !m_canvasColorSampler.ensureContentSnapshot(*canvas, display->physicalRect)) {
        return {};
    }
    return m_canvasColorSampler.previewAtPhysicalPoint(physicalPosition);
}

void ScreenshotController::Impl::updateCanvasColorSamplingPreview(ScreenshotOverlayWindow* overlay,
                                                                  const QPointF& localPosition) {
    updateCanvasColorSamplingPreviewAtPhysicalPoint(
        overlay, canvasColorPhysicalPositionAt(overlay, localPosition));
}

void ScreenshotController::Impl::updateCanvasColorSamplingPreviewAtPhysicalPoint(
    ScreenshotOverlayWindow* overlay, const QPoint& physicalPosition) {
    if (m_canvasColorSampling == nullptr || !m_canvasColorSampling->active()) {
        return;
    }
    const CapturedDisplayModel* display = m_geometry.displayForOverlay(m_displaySession, overlay);
    const QImage preview = canvasColorPreviewAtPhysicalPoint(overlay, physicalPosition);
    if (preview.isNull()) {
        return;
    }
    const QPoint globalLogicalPosition =
        display != nullptr
            ? m_geometry.logicalPositionForPhysicalPoint(*display, physicalPosition).toPoint()
            : QCursor::pos();
    m_canvasColorSampling->updatePreview(preview, globalLogicalPosition);
}

void ScreenshotController::Impl::setCanvasColorSamplingActive(bool enabled) {
    if (m_presentationServices)
        m_presentationServices->setCanvasColorSamplingActive(enabled);
    setCanvasColorSamplingShortcutScope(enabled);
    if (enabled && !m_canvasColorSamplingCursorOverridden) {
        QApplication::setOverrideCursor(ScreenshotCanvasColorSamplerWindow::samplingCursor());
        m_canvasColorSamplingCursorOverridden = true;
        return;
    }
    if (!enabled && m_canvasColorSamplingCursorOverridden) {
        QApplication::restoreOverrideCursor();
        m_canvasColorSamplingCursorOverridden = false;
    }
    if (!enabled && m_presentationServices != nullptr) {
        m_presentationServices->updateOverlayCursors();
    }
}

void ScreenshotController::Impl::setCanvasColorSamplingShortcutScope(bool enabled) {
    if (m_windowShortcutManager == nullptr || m_overlayCoordinator == nullptr) {
        return;
    }
    ScreenshotToolbarWindow* toolbar = m_overlayCoordinator->toolbar();
    if (toolbar == nullptr) {
        return;
    }
    if (enabled) {
        m_windowShortcutManager->addScopeWindow(toolbar);
    } else {
        m_windowShortcutManager->removeScopeWindow(toolbar);
    }
}

void ScreenshotController::Impl::clearCanvasColorSampling() {
    m_canvasColorSampler.reset();
    if (m_overlayInputHandler != nullptr) {
        m_overlayInputHandler->cancelCanvasColorSampling();
    }
    if (m_canvasColorSampling != nullptr) {
        m_canvasColorSampling->end();
    }
    setCanvasColorSamplingActive(false);
}

void ScreenshotController::Impl::beginCanvasColorSampling(adqt::widgets::AdColorPicker* picker) {
    if (picker == nullptr || m_overlayInputHandler == nullptr || m_interaction.scrollingCapture()) {
        return;
    }
    if (!ensureCanvasSamplingUi()) {
        return;
    }

    clearCanvasColorSampling();
    setCanvasColorSamplingActive(true);
    m_canvasColorSampling->begin(picker, [this]() { clearCanvasColorSampling(); });
    m_overlayInputHandler->armCanvasColorSampling();
    const std::optional<QPoint> physicalPosition =
        m_physicalCursor != nullptr ? m_physicalCursor->position() : std::nullopt;
    if (physicalPosition.has_value()) {
        const CapturedDisplayModel* display =
            m_geometry.displayForPhysicalPoint(m_displaySession, *physicalPosition);
        if (ScreenshotOverlayWindow* overlay = m_displaySession.overlayForDisplay(display)) {
            updateCanvasColorSamplingPreviewAtPhysicalPoint(overlay, *physicalPosition);
        }
    } else if (ScreenshotOverlayWindow* overlay = overlayUnderCursor()) {
        updateCanvasColorSamplingPreview(overlay, overlay->canvasLocalPosition(QCursor::pos()));
    }
}

void ScreenshotController::Impl::adjustSelectionFromToolbar(int minDx, int minDy, int maxDx,
                                                            int maxDy) {
    m_selectionEditWorkflow->adjustSelectionFromToolbar(minDx, minDy, maxDx, maxDy);
}

void ScreenshotController::Impl::setSelectionCornerRadiusFromToolbar(int radius) {
    m_selectionEditWorkflow->setSelectionCornerRadiusFromToolbar(radius);
}

void ScreenshotController::Impl::setSelectionEffectWidthFromToolbar(int effectWidth) {
    m_selectionEditWorkflow->setSelectionEffectWidthFromToolbar(effectWidth);
}

void ScreenshotController::Impl::resetPendingCaptureRequest() {
    m_pendingCaptureCommand = {};
}

void ScreenshotController::Impl::scheduleCaptureAvailabilityUpdate() {
    // Publish live admission after callers finish unwinding. A captured idle snapshot could
    // reopen input after a newer session or suspension; inline observers could replace it
    // before the original caller has finished its failure cleanup.
    QTimer::singleShot(0, &owner,
                       [this] { emit owner.captureAvailabilityChanged(canBeginCapture()); });
}

bool ScreenshotController::Impl::canBeginCapture(bool includeCaptureSuspension,
                                                 bool includePreparation) const {
    if (m_shuttingDown || (includePreparation && m_capturePreparing) ||
        (includeCaptureSuspension && m_captureWorkflow && m_captureWorkflow->captureSuspended()) ||
        m_captureState.captureInProgress || !m_interaction.inactive() || !m_captureState.idle()) {
        return false;
    }
    return m_captureWorkflow != nullptr;
}

std::function<void()> ScreenshotController::Impl::beginSelectionCaptureActivity() {
    const QPointer<ScreenshotController> lifetime(&owner);
    const auto prepare = m_prepareCaptureAcquisition;
    auto beforeAcquisition = prepare ? prepare() : std::function<void()>{};
    if (lifetime)
        emit owner.captureActivityChanged(QStringLiteral("selection"), true);
    return beforeAcquisition;
}

void ScreenshotController::Impl::restoreSelectionPreferences() {
    m_selection.setLayoutCompaction(m_selectionSettings->layoutCompaction());
    m_selection.setBackgroundOpacityPercent(m_selectionSettings->backgroundOpacityPercent());
    m_selection.setBackgroundBlurPercent(m_selectionSettings->backgroundBlurPercent());
    m_selection.setRegionType(m_selectionSettings->regionType());
    static_cast<void>(m_selection.setCornerRadius(m_selectionSettings->cornerRadius()));
    static_cast<void>(m_selection.setShadowWidth(m_selectionSettings->shadowWidth()));
    m_selection.setShadowColor(m_selectionSettings->shadowColor());
    m_selection.setBorderType(m_selectionSettings->borderType());
    m_selection.setBorderWidth(m_selectionSettings->borderWidth());
    m_selection.setBorderColor(m_selectionSettings->borderColor());
    m_selection.setEffectOffsets(m_selectionSettings->shadowOffset(),
                                 m_selectionSettings->borderOffset());
    static_cast<void>(
        m_selection.setAspectRatioPreset(m_selectionSettings->aspectRatioPreset(), {},
                                         snow_shot::presentation::kScreenshotSelectionMinimumSize));
    static_cast<void>(m_selection.setAspectRatioLockEnabled(
        m_selectionSettings->aspectRatioLocked(),
        snow_shot::presentation::kScreenshotSelectionMinimumSize));
}

void ScreenshotController::Impl::setPendingSelectionAction(PendingSelectionAction action) {
    const auto* command = snow_shot::presentation::captureCommandForPendingAction(action);
    m_pendingCaptureCommand =
        command ? PendingCaptureCommand{command,
                                        commandInvocation(*command,
                                                          action == CaptureAction::RecognizeText)}
                : PendingCaptureCommand{};
}

CaptureCommandInvocation
ScreenshotController::Impl::commandInvocation(const ScreenshotCaptureCommand& command,
                                              bool quickOcr) const {
    CaptureCommandInvocation invocation;
    const bool recognize = command.pending == CaptureAction::RecognizeText;
    invocation.quickOcr = quickOcr && recognize;
    const auto followUp =
        recognize ? snow_shot::storage::ScreenshotSettings().autoExecuteAfterTextRecognition()
                  : QString{};
    invocation.directExport = snow_shot::presentation::captureCommandExportsSelection(
        command.pending, followUp, invocation.quickOcr);
    return invocation;
}

void ScreenshotController::Impl::showDesktopActionResult(CaptureAction action,
                                                         ScreenshotActionResult result) {
    if (m_shuttingDown ||
        (result.outcome != ActionOutcome::Succeeded && result.outcome != ActionOutcome::Failed))
        return;
    if (result.detail.isEmpty())
        result.detail = captureActionMessage(action, result.succeeded());
    showSilentResult(result.succeeded(), std::move(result.detail));
}

CaptureActionStart ScreenshotController::Impl::copyRecognitionInBackground(CaptureAction action,
                                                                           bool userInitiated) {
    if (m_interaction.inactive() || !ensureRecognitionFeature())
        return {};
    const auto publication =
        ScreenshotClipboardService::reservePublication(QApplication::clipboard());
    const bool manual = action == CaptureAction::Copy;
    const auto mode = manual ? m_ocrController->mode() : ScreenshotRecognitionMode::Text;
    const auto messages = recognitionCopyMessages(mode);
    const QPointer<ScreenshotController> lifetime(&owner);
    const auto sessionId = m_captureState.sessionId;
    ScreenshotImageOutputOptions output;
    output.publication = publication;
    output.feedback = ActionFeedback::Desktop;
    output.successMessage = messages.success;
    QString error;
    auto background = m_ocrController->takeCopySession(
        manual ? ScreenshotRecognitionCopy::Result : ScreenshotRecognitionCopy::SourceText,
        publication, error);
    if (!lifetime || sessionId != m_captureState.sessionId) {
        ScreenshotClipboardService::cancelPublication(publication);
        return {true};
    }
    // Own the job before teardown, which can synchronously start another screenshot.
    const QPointer<ScreenshotRecognitionSessionController> session(background.release());
    if (session) {
        session->setParent(&owner);
        m_backgroundCopies.insert(session);
        QObject::connect(session, &QObject::destroyed, &owner,
                         [this](QObject* job) { m_backgroundCopies.remove(job); });
    }
    detachCaptureForExport(ScreenshotCaptureFocusDisposition::RestorePrevious);
    if (!lifetime)
        return {true};
    if (!session) {
        if (ScreenshotClipboardService::publicationCurrent(publication))
            showDesktopActionResult(action, {ActionOutcome::Failed, std::move(error)});
        return {true};
    }
    session->prepareBackgroundCopy(
        [session, lifetime, output = std::move(output), empty = messages.empty,
         userInitiated](std::unique_ptr<QMimeData> mime, QString reason) mutable {
            if (session)
                session->deleteLater();
            if (!lifetime || !ScreenshotClipboardService::publicationCurrent(output.publication))
                return;
            auto& impl = *lifetime->m_impl;
            if (!mime) {
                impl.showDesktopActionResult(
                    CaptureAction::Copy,
                    {ActionOutcome::Failed, reason.isEmpty() ? empty : std::move(reason)});
                return;
            }
            impl.publishRecognitionPayload(std::move(mime), std::move(output), userInitiated);
        });
    return {true};
}

bool ScreenshotController::Impl::beginCapture(CaptureStartOptions options) {
    const auto& [action, mode, origin] = options;
    if (!canBeginCapture())
        return false;
    const QPointer<ScreenshotController> lifetime(&owner);
    // Closing a blocker and publishing activity can run arbitrary synchronous observers.
    // Reserve preparation so a nested request cannot dismiss the same blocker or start a
    // competing session. The reservation is also visible to transition/trim admission.
    m_capturePreparing = true;
    const auto preparation = makeScopeExit([this, lifetime] {
        if (!lifetime)
            return;
        m_capturePreparing = false;
        scheduleCaptureAvailabilityUpdate();
    });
#ifdef Q_OS_MACOS
    m_sessionFocus->prepare(mode == ScreenshotCaptureWorkflow::StartMode::ExternalDrag);
#endif
    if (!snow_shot::presentation::prepareCaptureInput() || !lifetime ||
        !canBeginCapture(true, false)) {
#ifdef Q_OS_MACOS
        if (lifetime)
            m_sessionFocus->abandonPrepared();
#endif
        return false;
    }

    ++m_captureEpoch;
    if (!lifetime)
        return false;
    setPendingSelectionAction(action);
    auto beforeAcquisition = beginSelectionCaptureActivity();
    if (!lifetime)
        return false;
    emit owner.captureAvailabilityChanged(false);
    if (!lifetime)
        return false;
    if (!canBeginCapture(true, false)) {
        m_pendingCaptureCommand = {};
#ifdef Q_OS_MACOS
        m_sessionFocus->abandonPrepared();
#endif
        emit owner.captureActivityChanged(QStringLiteral("selection"), false);
        return false;
    }
    using ToolbarPreparation = ScreenshotCaptureWorkflow::ToolbarPreparation;
    using ToolbarVisibility = ScreenshotCaptureWorkflow::ToolbarVisibility;
    const bool entersEditing = !m_pendingCaptureCommand.invocation.directExport &&
                               action != PendingSelectionAction::StartVideo;
    m_captureWorkflow->startCapture(
        mode, entersEditing ? ToolbarPreparation::Prewarm : ToolbarPreparation::OnDemand,
        entersEditing ? ToolbarVisibility::ShowAfterSelection : ToolbarVisibility::Suppressed,
        ScreenshotCaptureWorkflow::PresentationMode::Visible, std::move(beforeAcquisition));
    return true;
}

void ScreenshotController::Impl::synchronizeQrToolbar() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    auto* toolbar = m_overlayCoordinator ? m_overlayCoordinator->toolbar() : nullptr;
    auto* palette = toolbar ? toolbar->palette() : nullptr;
    if (!palette)
        return;
    if (m_qrPalette != palette) {
        if (m_qrPalette)
            QObject::disconnect(m_qrPalette, &ScreenshotToolPalette::qrCodeVisibilityRequested,
                                &owner, nullptr);
        m_qrPalette = palette;
        QObject::connect(palette, &ScreenshotToolPalette::qrCodeVisibilityRequested, &owner,
                         [this](bool visible) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
                             if (m_qrController)
                                 m_qrController->setMarkersVisible(visible);
#endif
                         });
    }
    palette->setQrCodeState(snow_shot::storage::ScreenshotSettings().autoRecognizeQrCode() &&
                                !m_interaction.scrollingCapture() && m_qrController &&
                                m_qrController->available(),
                            !m_qrController || m_qrController->markersVisible(),
                            m_qrController ? m_qrController->error() : QString());
#endif
}

void ScreenshotController::Impl::synchronizeAutomaticQr() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_interaction.scrollingCapture()) {
        if (m_qrController)
            m_qrController->synchronize({}, false, false);
        synchronizeQrToolbar();
        return;
    }
    if (m_pendingQrConfirmation && !m_qrConfirmationTimer.isActive())
        tryStartScheduledAutomaticQrRecognition();
    if (m_qrController) {
        const bool editing = m_captureState.sessionState == ScreenshotSessionState::Editing &&
                             !m_interaction.inactive();
        m_qrController->synchronize(
            m_selection.selectionRegion().path(), editing,
            m_interaction.activeTool() == ScreenshotActiveTool::Move && !m_interaction.dragging() &&
                !m_selection.regionOperationActive() && !m_selection.constructionActive());
    }
    synchronizeQrToolbar();
#endif
}

void ScreenshotController::Impl::startAutomaticQrRecognition() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (!snow_shot::storage::ScreenshotSettings().autoRecognizeQrCode()) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        if (m_qrController)
            m_qrController->invalidate();
#endif
        synchronizeQrToolbar();
        return;
    }
    if (m_captureState.sessionState != ScreenshotSessionState::Editing ||
        m_interaction.scrollingCapture() || m_captureState.presentationSuppressed ||
        !m_selection.hasPixelSelection() || m_selection.regionOperationActive() ||
        m_selection.constructionActive() || m_recaptureBusy)
        return;
    cancelScheduledAutomaticQrRecognition();
    m_qrScannedSession = m_captureState.sessionId;
    if (!m_qrRecognition)
        m_qrRecognition = std::make_unique<ScreenshotQrRecognitionService>(&owner);
    if (!m_qrController) {
        m_qrController = std::make_unique<ScreenshotQrController>(
            *m_qrRecognition, ScreenshotQrController::Actions{{}, [this] { cancelCapture(); }},
            &owner);
        QObject::connect(m_qrController.get(), &ScreenshotQrController::stateChanged, &owner,
                         [this] { synchronizeQrToolbar(); });
    }
    m_displaySession.forEachActiveOverlay(
        [this](qsizetype, const CapturedDisplayModel&, ScreenshotOverlayWindow* overlay) {
            if (overlay)
                m_qrController->attachCanvas(overlay->canvas());
        });
    const auto spec = screenshotSelectionRenderSpec(m_displaySession, m_selection.pixelSelection());
    ScreenshotQrController::Snapshot snapshot;
    snapshot.bounds = spec.canvasRect;
    snapshot.pixelSize = spec.pixelSize;
    snapshot.selection = m_selection.selectionRegion().path();
    m_displaySession.forEachImageSource([&](qsizetype, const CapturedDisplayModel& display) {
        const QRectF source = ScreenshotGeometryMapper::displayImageSourceCanvasRect(display);
        const QRectF destination = source.intersected(snapshot.bounds);
        if (!display.image.isNull() && !destination.isEmpty())
            snapshot.layers.append({display.image, source, destination});
    });
    m_qrController->setEnabled(true);
    m_qrController->recognize(std::move(snapshot));
    synchronizeAutomaticQr();
#endif
}

void ScreenshotController::Impl::scheduleAutomaticQrRecognition() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrScannedSession == m_captureState.sessionId || m_captureState.presentationSuppressed ||
        !snow_shot::storage::ScreenshotSettings().autoRecognizeQrCode())
        return;
    m_pendingQrConfirmation = {m_captureState.sessionId, m_captureEpoch};
    m_qrConfirmationTimer.start(0);
#endif
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
void ScreenshotController::Impl::cancelScheduledAutomaticQrRecognition() {
    m_qrConfirmationTimer.stop();
    m_pendingQrConfirmation.reset();
}

void ScreenshotController::Impl::tryStartScheduledAutomaticQrRecognition() {
    if (!m_pendingQrConfirmation)
        return;
    if (m_pendingQrConfirmation->sessionId != m_captureState.sessionId ||
        m_pendingQrConfirmation->captureEpoch != m_captureEpoch || m_interaction.inactive()) {
        cancelScheduledAutomaticQrRecognition();
        return;
    }
    // An active selection transaction can settle without another confirmation, such
    // as when a region edit rolls back. Retry from synchronizeAutomaticQr in that case.
    if (m_captureState.sessionState != ScreenshotSessionState::Editing ||
        m_interaction.scrollingCapture() || m_overlayInputHandler->selectionTransactionActive() ||
        m_recaptureBusy)
        return;
    m_pendingQrConfirmation.reset();
    startAutomaticQrRecognition();
}
#endif

void ScreenshotController::Impl::handleSelectionConfirmed() {
    const auto [command, invocation] = std::exchange(m_pendingCaptureCommand, {});
    if (!invocation.directExport)
        scheduleAutomaticQrRecognition();
    auto* toolbar = invocation.directExport || m_captureWorkflow->suppressCaptureToolbar()
                        ? m_overlayCoordinator->toolbar()
                        : m_overlayCoordinator->ensureToolbar();
    if (!command) {
        if (toolbar && !m_captureWorkflow->suppressCaptureToolbar())
            toolbar->restoreRememberedDrawingTool();
        return;
    }

    if (toolbar && !invocation.directExport)
        toolbar->suppressRememberedDrawingTool();
    // Dispatch before a confirmed selection presents editing UI. If the command
    // cannot start, the selection remains editable.
    const QPointer<ScreenshotController> lifetime(&owner);
    const quint64 sessionId = m_captureState.sessionId;
    if (invokeCaptureCommand(*command, invocation) || !lifetime ||
        sessionId != m_captureState.sessionId || m_captureState.presentationSuppressed)
        return;
    if (invocation.directExport) {
        m_captureWorkflow->enableCaptureToolbar();
        if (auto* editingToolbar = m_overlayCoordinator->ensureToolbar())
            editingToolbar->suppressRememberedDrawingTool();
        scheduleAutomaticQrRecognition();
    }
    if (command->tool && isScreenshotRecognitionTool(*command->tool) &&
        recognitionSelectionTooLarge()) {
        m_messages->warning(QStringLiteral("screenshot-ocr-pixel-limit"),
                            QCoreApplication::translate(
                                "ScreenshotRecognitionSessionController",
                                "Text recognition is unavailable for screenshots larger than 4K"));
    }
}

void ScreenshotController::Impl::shutdown() {
    m_shuttingDown = true;
    m_deferredPresentation.stop();
#ifdef Q_OS_MACOS
    m_sessionFocus->discard();
    m_recaptureKeyboardOwner.clear();
#endif
    finishRecapture(false, false);
    if (auto cancel = std::exchange(m_cancelSaveDialog, {}))
        cancel();
    clearCanvasColorSampling();
    m_keyboardOwnerOverlay.clear();
    for (const auto& handle : std::exchange(m_recognitionSaveJobs, {}))
        handle.cancel();
    m_clipboardScope.cancelAll();
    m_exportJob.cancel();
    m_exportJob = {};
    for (const auto& weak : m_saveArtifacts) {
        if (auto artifact = weak.lock())
            artifact->cancel();
    }
    m_saveArtifacts.clear();
    if (m_selectionExportUiServices != nullptr) {
        m_selectionExportUiServices->cancelClipboardPublication();
    }
    cancelLivePinInitialization();
    cancelContentPin();
    m_filePinQueue.cancel();
    ++m_imageExportGeneration;
    m_activeImageExports.clear();
    m_imageExportCaptureEpochs.clear();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    m_qrController.reset();
#endif
    qDeleteAll(std::exchange(m_backgroundCopies, {}));
    m_ocrController.reset();
    if (m_captureWorkflow)
        m_captureWorkflow->shutdown();
    // Activity observers also need a final notification for an idle controller.
    emit owner.captureActivityChanged(QStringLiteral("selection"), false);
    if (m_selectorCoordinator != nullptr) {
        QObject::disconnect(m_selectorCoordinator, nullptr, &owner, nullptr);
    }
    if (m_overlayEventAdapter != nullptr) {
        m_overlayEventAdapter->clearEventTargets();
    }
    m_overlayInputHandler.reset();
    m_scrollingCaptureController.reset();
    m_displayConfigurationObserver.reset();
    m_captureWorkflow.reset();
    m_captureRuntime.reset();
    m_selectionEditWorkflow.reset();
    m_toolCommandWorkflow.reset();
    m_selectorWorkflow.reset();
    m_presentationServices.reset();
    m_colorPickerController.reset();
    m_toolbarPresenter.reset();
    m_selectionResizeWorkflow.reset();
    m_selectionExportUiServices.reset();
    m_exportService.reset();
    m_selectionSettings.reset();
    m_screenRecordingController.reset();
    emit owner.captureActivityChanged(QStringLiteral("recording-transition"), false);
    m_autoFilterController.reset();
    m_overlayCoordinator.reset();
    m_overlayEventAdapter.reset();
}

ScreenshotController::ScreenshotController(
    QObject* parent, snow_shot::presentation::PinnedWindowGroupManager* groupManager,
    ScreenshotOcrRecognitionPort* sharedOcrRecognition)
    : QObject(parent),
      m_impl(std::make_unique<Impl>(*this, groupManager, sharedOcrRecognition)) {}

ScreenshotController::~ScreenshotController() {
    // Shutdown publishes final capture activity and retires controllers with callbacks.
    // Their observers must still be able to query this controller through m_impl.
    m_impl->shutdown();
}

void ScreenshotController::prewarmResources() {
    m_impl->m_deferredPresentation.requestPrewarm();
}

void ScreenshotController::restoreLastClosedPinnedWindow() {
    if (m_impl->ensureExportFeature())
        m_impl->m_selectionExportUiServices->restoreLastClosedWindow();
}

void ScreenshotController::togglePinnedWindowsVisibility() {
    if (m_impl->ensureExportFeature())
        static_cast<void>(m_impl->m_selectionExportUiServices->toggleAllWindowsVisibility());
}
void ScreenshotController::showPinnedRecord(const QString& id) {
    if (m_impl->ensureExportFeature() && !m_impl->m_selectionExportUiServices->restoreRecord(id))
        m_impl->m_messages->error(QStringLiteral("restore-pinned"),
                                  tr("The pinned window could not be restored"));
}
void ScreenshotController::showPinnedRecords(const QStringList& ids) {
    if (m_impl->ensureExportFeature() && !m_impl->m_selectionExportUiServices->restoreRecords(ids))
        m_impl->m_messages->error(QStringLiteral("restore-pinned"),
                                  tr("The pinned window could not be restored"));
}
void ScreenshotController::destroyPinnedRecords(const QVector<QString>& ids) {
    if (m_impl->ensureExportFeature())
        m_impl->m_selectionExportUiServices->destroyRecords(ids);
}

void ScreenshotController::restorePinnedWindows() {
    m_impl->m_deferredPresentation.requestRestore();
}

void ScreenshotController::restoreActivePinnedGroupWindows() {
    m_impl->m_deferredPresentation.requestRestore();
}

bool ScreenshotController::captureAvailable() const {
    return m_impl->canBeginCapture();
}

#ifdef Q_OS_MACOS
void ScreenshotController::setCaptureBackgroundWindow(QWidget* window) {
    if (m_impl->m_captureBackgroundWindow == window)
        return;
    m_impl->m_sessionFocus->releaseBackgroundWindow();
    m_impl->m_captureBackgroundWindow = window;
}

void ScreenshotController::releaseCaptureBackgroundWindow() {
    m_impl->m_sessionFocus->releaseBackgroundWindow();
}
#endif

void ScreenshotController::setPrepareCaptureAcquisition(
    std::function<std::function<void()>()> prepare) {
    m_impl->m_prepareCaptureAcquisition = std::move(prepare);
}

void ScreenshotController::setCaptureSuspended(bool suspended) {
    if (!m_impl->m_captureWorkflow || m_impl->m_captureWorkflow->captureSuspended() == suspended)
        return;
    m_impl->m_deferredPresentation.setSuspended(suspended);
    if (m_impl->m_selectionExportUiServices)
        m_impl->m_selectionExportUiServices->setPresentationSuspended(suspended);
    m_impl->m_captureWorkflow->setCaptureSuspended(suspended);
    emit captureAvailabilityChanged(captureAvailable());
}

bool ScreenshotController::blocksApplicationUpdate(bool includeCaptureSuspension) const {
    return !m_impl->canBeginCapture(includeCaptureSuspension) || m_impl->m_filePinQueue.active() ||
           m_impl->clipboardPinPending() ||
           (m_impl->m_selectionExportUiServices &&
            m_impl->m_selectionExportUiServices->restoringWindows()) ||
           !m_impl->m_activeImageExports.isEmpty() || !m_impl->m_backgroundCopies.isEmpty() ||
           !m_impl->m_recognitionSaveJobs.isEmpty() ||
           m_impl->m_clipboardScope.pendingCount() > 0 ||
           static_cast<bool>(m_impl->m_cancelSaveDialog) ||
           ScreenshotExportCoordinator::shared().pendingJobCount() > 0 ||
           (m_impl->m_screenRecordingController != nullptr &&
            (m_impl->m_screenRecordingController->isOpen() ||
             m_impl->m_screenRecordingController->isRecording() ||
             m_impl->m_screenRecordingController->hasPendingExports()));
}

bool ScreenshotController::captureAcquisitionActive() const {
    return m_impl->m_captureState.captureInProgress ||
           (m_impl->m_captureWorkflow && m_impl->m_captureWorkflow->recaptureInProgress());
}

bool ScreenshotController::captureForAction(CaptureAction action, CaptureOrigin origin) {
    if (action == CaptureAction::RecognizeQr && !snow_shot::app::edition::qrRecognition)
        return false;
    return m_impl->beginCapture({.action = action, .origin = origin});
}

bool ScreenshotController::handleActiveScreenshotShortcut(
    snow_shot::presentation::GlobalShortcutAction action, CaptureOrigin origin) {
    return handleActiveScreenshotShortcut(action, false, origin);
}

bool ScreenshotController::handleActiveScreenshotShortcut(
    snow_shot::presentation::GlobalShortcutAction action, bool requireActivation,
    CaptureOrigin origin) {
    const auto state = m_impl->m_captureState.sessionState;
    if (!m_impl->m_captureState.active())
        return false;
    if (action == snow_shot::presentation::GlobalShortcutAction::ScreenRecordCopy &&
        m_impl->m_screenRecordingController != nullptr &&
        m_impl->m_screenRecordingController->isOpen())
        return false;
    const bool ready = (state == ScreenshotSessionState::OverlayVisible ||
                        state == ScreenshotSessionState::Editing) &&
                       !captureAcquisitionActive() &&
                       !m_impl->m_captureState.presentationSuppressed &&
                       m_impl->m_captureWorkflow && !m_impl->m_captureWorkflow->captureSuspended();
    if (!m_impl->m_overlayShortcutController)
        return false;
    return m_impl->m_overlayShortcutController->handleGlobalScreenshotShortcut(
        action, ready, requireActivation, [this, origin](const QString& id) {
            return m_impl->activateScreenshotShortcut(id, origin);
        });
}

void ScreenshotController::pinFilesToScreen(QStringList paths,
                                            std::function<void()> firstFileFinished,
                                            bool initialAnnotationMode) {
    const auto pending = std::make_shared<std::function<void()>>(std::move(firstFileFinished));
    const auto finish = [pending] {
        if (*pending)
            std::exchange(*pending, {})();
    };
    const auto failure = [finish](const QString&) { finish(); };
    const auto supported = ScreenshotClipboardContentReader::supportedFileExtensions();
    QStringList supportedPaths;
    for (const QString& path : paths) {
        if (supported.contains(QFileInfo(path).suffix().toLower()))
            supportedPaths.append(path);
        else
            failure(path);
    }
    if (supportedPaths.isEmpty()) {
        finish();
        return;
    }
    if (!m_impl->ensureExportFeature()) {
        for (const QString& path : supportedPaths)
            failure(path);
        return;
    }
    auto* screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QPointer<QScreen> requestedScreen(screen);
    m_impl->m_filePinQueue.enqueue(
        std::move(supportedPaths),
        [this, requestedScreen, initialAnnotationMode, finish] {
            QScreen* target =
                requestedScreen ? requestedScreen.data() : QGuiApplication::primaryScreen();
            auto filter = m_impl->filePinDuplicateFilter(
                snow_shot::storage::PinToScreenSettings().duplicateContentAction());
            if (filter.consume) {
                filter.consume = [consume = std::move(filter.consume),
                                  finish](const auto& identity) {
                    const bool consumed = consume(identity);
                    if (consumed)
                        finish();
                    return consumed;
                };
            }
            return ScreenshotFilePinQueue::Options{
                m_impl->filePinPresenter(
                    target, snow_shot::storage::PinnedWindowCreationSource::SelectedFiles, filter,
                    initialAnnotationMode, [finish](bool, QImage) { finish(); }),
                std::move(filter)};
        },
        failure);
    if (screen && m_impl->m_selectionExportUiServices)
        m_impl->m_selectionExportUiServices->prewarmPinnedWindow(screen);
}

void ScreenshotController::pinDroppedContent(ScreenshotClipboardContentSnapshot snapshot,
                                             QStringList paths) {
    if (!m_impl->ensureExportFeature())
        return;
    auto* screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    m_impl->cancelContentPin();
    const auto filter = m_impl->filePinDuplicateFilter(
        snow_shot::storage::PinToScreenSettings().duplicateContentAction());
    const auto present = m_impl->filePinPresenter(
        screen, snow_shot::storage::PinnedWindowCreationSource::Other, filter);
    if (!paths.isEmpty()) {
        m_impl->m_filePinBatch.start(paths, present, filter);
        return;
    }
    snapshot.textStyle = ScreenshotClipboardContentReader::capturePinnedTextStyle();
    snapshot.colorSwatchStyle = capturePinnedColorSwatchStyle();
    auto content = std::make_shared<std::optional<ScreenshotClipboardContent>>();
    m_impl->m_clipboardPinJob = ScreenshotExportCoordinator::shared().submit(
        this, ScreenshotExportCoordinator::Priority::Foreground,
        [snapshot = std::move(snapshot),
         content](const ScreenshotExportCancellation& cancellation) mutable {
            *content = decodeScreenshotDropContent(std::move(snapshot), [&cancellation] {
                return cancellation.isCancellationRequested();
            });
            return ScreenshotExportTaskResult{};
        },
        [this, content, present](ScreenshotExportTaskResult) {
            if (*content && (*content)->isValid()) {
                present(std::move(**content));
            } else {
                emit selectedFilePinFailed(tr("The dropped content could not be opened"));
            }
        });
    if (!m_impl->m_clipboardPinJob.isValid())
        emit selectedFilePinFailed(tr("The dropped content could not be queued"));
}

void ScreenshotController::startCapture() {
    static_cast<void>(m_impl->beginCapture());
}

void ScreenshotController::captureAndPinSelection() {
    static_cast<void>(m_impl->beginCapture({.action = CaptureAction::Pin}));
}

void ScreenshotController::captureAndRecognizeText() {
    static_cast<void>(m_impl->beginCapture({.action = CaptureAction::RecognizeText}));
}

void ScreenshotController::captureAndCopySelection() {
    static_cast<void>(m_impl->beginCapture({.action = CaptureAction::Copy}));
}

void ScreenshotController::setRecordingPermissionCheck(
    std::function<bool(bool, bool, bool, bool)> check) {
    m_impl->m_recordingPermissionCheck = std::move(check);
    if (m_impl->m_screenRecordingController)
        m_impl->m_screenRecordingController->setPermissionCheck(m_impl->m_recordingPermissionCheck);
}

#ifdef Q_OS_MACOS
void ScreenshotController::setRecordingPreviewPermissionSnapshot(
    const snow_shot::presentation::AppPermissionSnapshot& snapshot) {
    m_impl->m_recordingPreviewPermissions = snapshot;
    if (m_impl->m_screenRecordingController)
        m_impl->m_screenRecordingController->setPreviewPermissionSnapshot(snapshot);
}
#endif

void ScreenshotController::prepareForSessionEnd(int timeoutMs) {
    if (m_impl->m_screenRecordingController)
        m_impl->m_screenRecordingController->prepareForSessionEnd(timeoutMs);
}

void ScreenshotController::captureAndStartScreenRecording() {
    using namespace snow_shot::presentation;
    if (!m_impl->canBeginCapture())
        return;
    if (recordingMedia(snow_shot::storage::RecordingSettings().outputFormat()) ==
        RecordingMedia::AudioOnly) {
        if (m_impl->ensureRecordingFeature() && m_impl->canBeginCapture())
            m_impl->m_screenRecordingController->openAudioRecorder();
        return;
    }
    const QPointer<ScreenshotController> lifetime(this);
    if (m_impl->m_recordingPermissionCheck &&
        !m_impl->m_recordingPermissionCheck(true, false, false, true))
        return;
    if (!lifetime)
        return;
    static_cast<void>(m_impl->beginCapture({.action = CaptureAction::StartVideo}));
}

void ScreenshotController::startOrStopScreenRecordingAndCopy() {
    if (m_impl->m_screenRecordingController == nullptr) {
        captureAndStartScreenRecording();
        return;
    }
    if (!m_impl->m_screenRecordingController->isOpen()) {
        captureAndStartScreenRecording();
    } else if (!m_impl->m_screenRecordingController->isRecording()) {
        m_impl->m_screenRecordingController->startRecording();
    } else {
        m_impl->m_screenRecordingController->stopRecordingAndCopy();
    }
}

void ScreenshotController::openScreenRecordingFolder() {
    if (m_impl->m_screenRecordingController)
        m_impl->m_screenRecordingController->openRecordingFolder();
    else
        static_cast<void>(snow_shot::presentation::recording::openScreenRecordingFolder());
}

void ScreenshotController::pinDirectCapture(const QImage& image, const QRect& logicalBounds) {
    auto* screen = QGuiApplication::screenAt(logicalBounds.isEmpty() ? QCursor::pos()
                                                                     : logicalBounds.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen || image.isNull() || !m_impl->ensureExportFeature())
        return;
    const auto fit = snow_shot::presentation::fitPinnedImageOnScreen(
        *screen, snow_shot::presentation::pinnedImageWindowSize(image, screen->devicePixelRatio()),
        snow_shot::storage::PinToScreenSettings().autoResizeWindow());
    if (!fit.valid)
        return;
#if defined(Q_OS_WIN) || defined(_WIN32)
    // Direct capture already owns the raster. Use the ready-image path when its
    // physical dimensions also match the pin's canvas coordinate space.
    if (fit.initialWindowSize == image.size()) {
        static_cast<void>(m_impl->m_selectionExportUiServices->presentPinnedImage(
            image, screen, fit.nativeGeometry, fit.initialWindowSize, {}, {}, 1.0, {}, {}, {}, {},
            /*checkerboardEnabled=*/false,
            snow_shot::storage::PinnedWindowCreationSource::Screenshot));
        return;
    }
#endif
    static_cast<void>(m_impl->m_selectionExportUiServices->presentPinnedImageArtifact(
        std::make_shared<ScreenshotExportArtifact>(ScreenshotExportSource::fromImage(image)),
        screen, fit.nativeGeometry, fit.initialWindowSize));
}

void ScreenshotController::pinClipboardContentToScreen() {
    if (!handleActiveScreenshotShortcut(
            snow_shot::presentation::GlobalShortcutAction::ScreenshotPinToScreen,
            /*requireActivation=*/true, CaptureOrigin::Other))
        m_impl->pinClipboardContentToScreen();
}

void ScreenshotController::pinSelectedFilesToScreen() {
    pinSelectedFilesToScreen(snow_shot::platform::createSelectedFileBackend()->captureTarget());
}

void ScreenshotController::pinSelectedFilesToScreen(
    snow_shot::platform::SelectedFileTarget target) {
    m_impl->pinSelectedFilesToScreen(target);
}

#ifdef SNOW_SHOT_CONTROLLER_LIFETIME_TESTS
void ScreenshotControllerTestAccess::setManualSaveDialog(
    ScreenshotController& controller, std::function<QString(const QString&, QString*)> choose) {
    controller.m_impl->m_manualSaveDialogForTest = std::move(choose);
}

void ScreenshotControllerTestAccess::publishRecognitionPayload(ScreenshotController& controller,
                                                               std::unique_ptr<QMimeData> mime) {
    ScreenshotImageOutputOptions output;
    output.publication = ScreenshotClipboardService::reservePublication(QApplication::clipboard());
    controller.m_impl->publishRecognitionPayload(std::move(mime), std::move(output), true);
}

void ScreenshotControllerTestAccess::setShutterSoundPlayer(ScreenshotController& controller,
                                                           std::function<void()> play) {
    controller.m_impl->m_playShutterSound = std::move(play);
}

quint64
ScreenshotControllerTestAccess::clipboardPinGeneration(const ScreenshotController& controller) {
    return controller.m_impl->m_clipboardPinGeneration;
}

bool ScreenshotControllerTestAccess::clipboardFormulaPending(
    const ScreenshotController& controller) {
    Q_UNUSED(controller);
    return false;
}

void ScreenshotControllerTestAccess::prepareSelection(ScreenshotController& controller,
                                                      QImage image,
                                                      const ScreenshotSelectionParams& selection,
                                                      bool useFixtureGeometry) {
    auto& state = *controller.m_impl;
    state.m_captureWorkflow->destroyDisplayPool();
    CapturedDisplayModel display;
    display.stableId = QStringLiteral("pin-copy-fixture");
    display.screen = QGuiApplication::primaryScreen();
    display.physicalRect = QRect(QPoint(0, 0), image.size());
    display.canvasRect = display.physicalRect;
    display.logicalRect = display.physicalRect;
    display.imageSourceCanvasRect = display.physicalRect;
    display.geometryResolved = useFixtureGeometry;
    if (useFixtureGeometry)
        display.logicalToPhysicalScale = 1.0;
    display.image = std::move(image);
    display.active = true;
    state.m_displaySession.appendDisplay(std::move(display));
    state.m_geometry.rebuild(state.m_displaySession);
    if (selection.selection.isEmpty())
        state.m_selection.clearSelection();
    else
        static_cast<void>(state.m_selection.applyParams(
            selection, state.m_geometry.canvasBounds().toAlignedRect()));
    state.m_interaction.beginCapture();
    state.m_interaction.confirmSelection();
    state.m_captureState.sessionState = ScreenshotSessionState::Editing;
}

SnowCanvasRuntime& ScreenshotControllerTestAccess::runtime(ScreenshotController& controller) {
    return controller.m_impl->m_canvasRuntime;
}

ScreenshotOverlayInputHandler&
ScreenshotControllerTestAccess::overlayInput(ScreenshotController& controller) {
    return *controller.m_impl->m_overlayInputHandler;
}

ScreenshotSelectionModel&
ScreenshotControllerTestAccess::selection(ScreenshotController& controller) {
    return controller.m_impl->m_selection;
}

ScreenshotInteractionState&
ScreenshotControllerTestAccess::interaction(ScreenshotController& controller) {
    return controller.m_impl->m_interaction;
}

void ScreenshotControllerTestAccess::restoreSelectionPreferences(ScreenshotController& controller) {
    controller.m_impl->restoreSelectionPreferences();
}

ScreenshotIntelligentSelectionModel&
ScreenshotControllerTestAccess::intelligentSelection(ScreenshotController& controller) {
    return controller.m_impl->m_intelligentSelection;
}

bool ScreenshotControllerTestAccess::exportActive(const ScreenshotController& controller) {
    return !controller.m_impl->m_activeImageExports.isEmpty();
}

ScreenshotController::CaptureAction
ScreenshotControllerTestAccess::pendingCaptureAction(const ScreenshotController& controller) {
    const auto* command = controller.m_impl->m_pendingCaptureCommand.command;
    return command ? command->pending : ScreenshotController::CaptureAction::None;
}

void ScreenshotControllerTestAccess::changeDisplayDuringStartup(
    ScreenshotController& controller, ScreenshotController::CaptureAction action,
    ScreenshotController::CaptureOrigin origin) {
    auto& state = *controller.m_impl;
    state.setPendingSelectionAction(action);
    state.m_captureState.sessionState = ScreenshotSessionState::Capturing;
    state.m_captureState.captureInProgress = true;
    state.m_interaction.beginCapture();
    state.m_displaySession.startup->phase = ScreenshotStartupContext::Phase::Preparing;
    state.m_captureWorkflow->handleDisplayConfigurationChanged();
}

void ScreenshotControllerTestAccess::setDisplayScale(ScreenshotController& controller,
                                                     qreal scale) {
    controller.m_impl->m_displaySession.displayAt(0).logicalToPhysicalScale = scale;
}

void ScreenshotControllerTestAccess::setCursorPatch(ScreenshotController& controller, QImage patch,
                                                    QPoint position) {
    auto& displays = controller.m_impl->m_displaySession;
    auto& display = displays.displayAt(0);
    display.cursorPixelRect = QRect(position, patch.size());
    display.cursorPatch = std::move(patch);
    displays.cursorAvailable = true;
}

void ScreenshotControllerTestAccess::prepareRecaptureInput(ScreenshotController& controller,
                                                           QWidget& hiddenWindow,
                                                           bool& inputTransparent) {
    auto& state = *controller.m_impl;
    state.m_recaptureBusy = true;
    state.m_recaptureHiddenWindows.push_back(&hiddenWindow);
    state.m_recaptureInputTransparency =
        std::make_unique<snow_shot::presentation::WindowInputTransparency>(
            [&inputTransparent](QWidget*, bool enabled) {
                return std::exchange(inputTransparent, enabled);
            });
    if (!state.m_recaptureInputTransparency->enable(&hiddenWindow))
        qFatal("Recapture test could not install input transparency");
}

void ScreenshotControllerTestAccess::prepareScrollingSnapshot(
    ScreenshotController& controller, ScreenshotScrollingSnapshot snapshot,
    ScreenshotScrollingRecognitionMode mode) {
    if (!controller.m_impl->ensureScrollingFeature())
        qFatal("Scrolling export test could not initialize its controller");
    auto* overlay = presentSelection(controller);
    prepareScrollingSnapshot(*controller.m_impl->m_scrollingCaptureController, std::move(snapshot),
                             controller.m_impl->m_selection.pixelSelection(), overlay, mode);
}

bool ScreenshotControllerTestAccess::hasToolbar(const ScreenshotController& controller) {
    return controller.m_impl->m_overlayCoordinator->toolbar() != nullptr;
}

ScreenshotToolbarWindow* ScreenshotControllerTestAccess::toolbar(ScreenshotController& controller) {
    return controller.m_impl->m_overlayCoordinator->ensureToolbar();
}

void ScreenshotControllerTestAccess::setScrollingSource(ScreenshotController& controller,
                                                        ScrollingSource source) {
    auto& state = *controller.m_impl;
    if (!state.ensureScrollingFeature())
        qFatal("Scrolling interface test could not initialize its controller");
    setScrollingSource(*state.m_scrollingCaptureController, std::move(source));
}

void ScreenshotControllerTestAccess::addDisplay(ScreenshotController& controller,
                                                CapturedDisplayModel display) {
    auto& state = *controller.m_impl;
    state.m_displaySession.appendDisplay(std::move(display));
    state.m_geometry.rebuild(state.m_displaySession);
}

bool ScreenshotControllerTestAccess::scrollingCapturePausedForExport(
    const ScreenshotController& controller) {
    const auto* scrolling = controller.m_impl->m_scrollingCaptureController.get();
    return scrolling && scrollingCapturePausedForExport(*scrolling);
}

ScreenshotToolbarCommandSink&
ScreenshotControllerTestAccess::commands(ScreenshotController& controller) {
    return *controller.m_impl;
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
void ScreenshotControllerTestAccess::setQrRecognition(
    ScreenshotController& controller, std::unique_ptr<ScreenshotQrRecognitionPort> recognition) {
    Q_ASSERT(!controller.m_impl->m_qrController);
    controller.m_impl->m_qrRecognition = std::move(recognition);
}
#endif

void ScreenshotControllerTestAccess::confirmCaptureSelection(
    ScreenshotController& controller, ScreenshotController::CaptureAction action,
    ScreenshotController::CaptureOrigin origin) {
    auto& state = *controller.m_impl;
    state.m_overlayCoordinator->resetToolbarForNewCapture();
    state.m_interaction.enterOverlayVisible(false);
    state.m_captureState.sessionState = ScreenshotSessionState::OverlayVisible;
    state.setPendingSelectionAction(action);
    state.m_overlayInputHandler->confirmSelection();
}

ScreenshotOverlayWindow*
ScreenshotControllerTestAccess::presentSelection(ScreenshotController& controller) {
    auto& state = *controller.m_impl;
    state.m_intelligentSelection.beginCaptureSession(snow_shot::SmartSelectionMode::Disabled);
    state.m_overlayCoordinator->applyDisplayModels(state.m_displaySession);
    state.m_presentationServices->updateOverlayState();
    state.m_overlayCoordinator->showOverlayWindows(state.m_displaySession,
                                                   ScreenshotOverlayShowMode::CapturedImage);
    return state.m_displaySession.overlayAt(0);
}
#ifdef Q_OS_MACOS
void ScreenshotControllerTestAccess::installSessionFocus(
    ScreenshotController& controller,
    snow_shot::platform::macos::ScreenshotSessionFocus::Capture capture,
    std::unique_ptr<snow_shot::platform::macos::ScreenshotBackgroundWindowGuard> background) {
    controller.m_impl->m_sessionFocus =
        std::make_unique<snow_shot::platform::macos::ScreenshotSessionFocus>(std::move(capture),
                                                                             std::move(background));
    controller.m_impl->m_sessionFocus->begin(true);
}

#endif
#endif

void ScreenshotController::Impl::setSelectionToolbarHovered(bool hovered) {
    if (m_presentationServices != nullptr) {
        m_presentationServices->setSelectionToolbarHovered(hovered);
    }
}
void ScreenshotController::Impl::reorderSelectedElements(SnowCanvasSelectionOrder order) {
    m_overlayCoordinator->reorderSelectedElements(m_displaySession, order);
}

void ScreenshotController::Impl::alignSelectedElements(SnowCanvasSelectionAlignment alignment) {
    m_overlayCoordinator->alignSelectedElements(m_displaySession, alignment);
}

void ScreenshotController::Impl::setSelectedElementsOpacity(qreal opacity) {
    m_overlayCoordinator->setSelectedElementsOpacity(m_displaySession, opacity);
}

void ScreenshotController::Impl::duplicateSelectedElements() {
    m_overlayCoordinator->duplicateSelectedElements(m_displaySession);
}

QByteArray ScreenshotController::Impl::selectedDrawTemplatePayload() {
    return m_canvasRuntime.serializeSelectedDrawTemplate();
}

void ScreenshotController::Impl::insertDrawTemplate(const QByteArray& payload) {
    const QRectF selection = m_selection.normalizedSelection();
    const CapturedDisplayModel* display =
        m_geometry.displayForCanvasRect(m_displaySession, selection);
    ScreenshotOverlayWindow* overlay = m_displaySession.overlayForDisplay(display);
    if (!m_selection.hasPixelSelection() || overlay == nullptr || overlay->canvas() == nullptr ||
        !overlay->canvas()->insertDrawTemplate(payload, selection.center())) {
        if (m_messages != nullptr) {
            m_messages->error(
                QStringLiteral("draw-template"),
                QCoreApplication::translate("ScreenshotController",
                                            "Could not insert the annotation template"));
        }
    }
}

void ScreenshotController::Impl::deleteSelectedElements() {
    m_overlayCoordinator->deleteSelectedElements(m_displaySession);
}

void ScreenshotController::Impl::deleteAllElements() {
    m_overlayCoordinator->deleteAllElements(m_displaySession);
}

void ScreenshotController::Impl::prepareAutoFilter() {
    if (!m_autoFilterController) {
        m_autoFilterController = std::make_unique<ScreenshotAutoFilterController>(
            [this]() { return QRectF(m_selection.pixelSelection()); },
            [this](ScreenshotAutoFilterController::ImageCompletion completion) {
                completion(composeScreenshotSourceSelection(m_displaySession,
                                                            m_selection.pixelSelection()));
            },
            &owner);
        QObject::connect(m_autoFilterController.get(),
                         &ScreenshotAutoFilterController::detectionFailed, &owner,
                         [this](const QString& message) {
                             if (m_captureState.presentationSuppressed)
                                 return;
                             m_messages->error(QStringLiteral("auto-filter"), message);
                         });
        QObject::connect(m_autoFilterController.get(),
                         &ScreenshotAutoFilterController::availabilityChanged, &owner,
                         [this](bool available) {
                             if (auto* toolbar = m_overlayCoordinator->toolbar()) {
                                 if (auto* palette = toolbar->palette()) {
                                     palette->setAutoFilterAvailable(available);
                                 }
                             }
                         });
    }
    m_displaySession.forEachActiveOverlay(
        [this](qsizetype, const CapturedDisplayModel&, ScreenshotOverlayWindow* overlay) {
            if (overlay) {
                m_autoFilterController->attachCanvas(overlay->canvas());
            }
        });
}

std::shared_ptr<ScreenshotExportArtifact> ScreenshotController::exportArtifact(qreal scale) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (!m_impl->m_selection.hasPixelSelection() || !m_impl->ensureExportFeature())
        return {};
    const quint64 epoch = m_impl->m_captureEpoch;
    QPointer<ScreenshotController> guard(this);
    if (const auto viewport = m_impl->activeScrollingViewport()) {
        // The loader is lazy. Only acquire rows for the viewport and trim used for placement.
        const auto revision = m_impl->m_scrollingCaptureController->contentRevision();
        auto source = ScreenshotExportSource::fromRowSourceLoader(
            [guard, epoch, viewport, revision](QObject* receiver,
                                               ScreenshotExportSource::RowSourceCallback done) {
                if (!guard || guard->m_impl->m_captureEpoch != epoch ||
                    guard->m_impl->activeScrollingViewport() != viewport)
                    return false;
                auto* scrolling = guard->m_impl->m_scrollingCaptureController.get();
                if (scrolling->contentRevision() != revision)
                    return false;
                scrolling->setExportPaused(true);
                const QPointer<QObject> target(receiver);
                struct PendingRows {
                    ScreenshotExportSource::RowSourceCallback done;
                    bool snapshotAccepted = false;
                    bool snapshotCancelled = false;

                    void complete(ScreenshotImageRowSource rows) {
                        if (auto callback = std::exchange(done, {}))
                            callback(std::move(rows), {});
                    }
                    void cancelSnapshot() {
                        snapshotCancelled = true;
                        if (snapshotAccepted)
                            complete({});
                    }
                };
                auto pending = std::make_shared<PendingRows>();
                pending->done = std::move(done);
                const auto unpause = [guard, epoch] {
                    if (guard && guard->m_impl->m_captureEpoch == epoch &&
                        guard->m_impl->m_scrollingCaptureController)
                        guard->m_impl->m_scrollingCaptureController->setExportPaused(false);
                };
                const bool accepted = scrolling->requestTrimmedSnapshot(
                    [unpause, target, pending](ScreenshotScrollingSnapshot snapshot) {
                        unpause();
                        if (target)
                            pending->complete(snapshot.rowSource());
                    },
                    [unpause, target, pending] {
                        unpause();
                        if (target)
                            pending->cancelSnapshot();
                    });
                // Snapshot rejection can cancel synchronously before returning false. Only
                // an accepted request may terminalize through this cancellation callback.
                pending->snapshotAccepted = accepted;
                if (accepted && pending->snapshotCancelled)
                    pending->complete({});
                if (!accepted)
                    unpause();
                return accepted;
            },
            kScreenshotScrollingMaximumInteractivePixels, m_impl->scrollingPinPlacement(*viewport));
        return std::make_shared<ScreenshotExportArtifact>(std::move(source).withOutputScale(scale));
    }
    const QRect selection = m_impl->m_selection.pixelSelection();
    const auto style = m_impl->m_selection.resultStyle();
    const auto placement = m_impl->m_exportService->prepareClipboardPlacement(
        selection, style, m_impl->m_selection.exportLayoutCompaction());
    if (!m_impl->m_canvasRuntime.prepareForImageExport() || !guard ||
        m_impl->m_captureEpoch != epoch)
        return {};
    const auto compaction = m_impl->m_selection.exportLayoutCompaction();
    auto load = m_impl->m_exportService->freezeSelectionResult(selection, style, compaction, scale);
    if (!load)
        return {};
    return std::make_shared<ScreenshotExportArtifact>(ScreenshotExportSource::fromImageLoader(
        [guard, epoch, load = std::move(load)](QObject* receiver,
                                               std::function<void(QImage)> done) {
            return guard && guard->m_impl->m_captureEpoch == epoch &&
                   load(receiver, std::move(done));
        },
        placement, screenshotSelectionClipboardAppearance(selection.size(), style, compaction)));
}
ScreenRecordingController* ScreenshotController::automationRecordingController() {
    return m_impl->ensureRecordingFeature() ? m_impl->m_screenRecordingController.get() : nullptr;
}
