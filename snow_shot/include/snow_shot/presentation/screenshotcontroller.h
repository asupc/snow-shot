#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTCONTROLLER_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTCONTROLLER_H

#include <QObject>
#include <QImage>
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QString>
Q_MOC_INCLUDE("snow_shot/presentation/screenshotpinnedimagesnapshot.h")

#include <memory>
#include <functional>

namespace snow_shot::platform {
struct SelectedFileTarget;
}
namespace snow_shot::presentation {
class PinnedWindowGroupManager;
enum class GlobalShortcutAction;
struct AppPermissionSnapshot;
} // namespace snow_shot::presentation
class ScreenshotOcrRecognitionPort;
class ScreenshotQrRecognitionPort;
class ScreenshotExportArtifact;
class ScreenshotPrintService;
class ScreenshotAirDropService;
class ScreenRecordingController;
struct ScreenshotClipboardContent;
struct ScreenshotClipboardContentSnapshot;
struct ScreenshotDocumentPresentation;
struct ScreenshotPinnedSelectionRequest;

class ScreenshotController : public QObject {
    Q_OBJECT

  public:
    enum class CaptureAction {
        None,
        Pin,
        RecognizeText,
        Copy,
        Save,
        QuickSave,
        StartVideo,
        StartScrolling,
        RecognizeQr,
        RecognizeTextAndCopy,
        PinWindow,
    };
    Q_ENUM(CaptureAction)
    enum class CaptureOrigin { Other, GlobalShortcut };
    [[nodiscard]] bool captureForAction(CaptureAction action,
                                        CaptureOrigin origin = CaptureOrigin::Other);
    // Consumes supported global tool shortcuts in an active capture, including rejected tools.
    [[nodiscard]] bool
    handleActiveScreenshotShortcut(snow_shot::presentation::GlobalShortcutAction action,
                                   CaptureOrigin origin = CaptureOrigin::GlobalShortcut);
    void pinDroppedContent(ScreenshotClipboardContentSnapshot snapshot, QStringList paths);
    // Finishes once the first file is presented, consumed as a duplicate, or fails.
    void pinFilesToScreen(QStringList paths, std::function<void()> firstFileFinished = {},
                          bool initialAnnotationMode = false);
    explicit ScreenshotController(
        QObject* parent = nullptr,
        snow_shot::presentation::PinnedWindowGroupManager* groupManager = nullptr,
        ScreenshotOcrRecognitionPort* sharedOcrRecognition = nullptr);
    ~ScreenshotController() override;
    void pinSelectedFilesToScreen(snow_shot::platform::SelectedFileTarget target);
    [[nodiscard]] bool captureAvailable() const;
    // Runs on the GUI thread and returns an optional wait for this capture's worker.
    void setPrepareCaptureAcquisition(std::function<std::function<void()>()> prepare);
    void setCaptureSuspended(bool suspended);
#ifdef Q_OS_MACOS
    void setCaptureBackgroundWindow(QWidget* window);
    void releaseCaptureBackgroundWindow();
#endif
    [[nodiscard]] bool captureAcquisitionActive() const;
    // Final handoff revalidation already owns capture suspension; it must still observe actual
    // work without treating its own closed admission as newly admitted work.
    [[nodiscard]] bool blocksApplicationUpdate(bool includeCaptureSuspension = true) const;
    void setPrintService(ScreenshotPrintService* service);
    void setAirDropService(ScreenshotAirDropService* service);
    void setRecordingPermissionCheck(std::function<bool(bool, bool, bool, bool)> check);
#ifdef Q_OS_MACOS
    void setRecordingPreviewPermissionSnapshot(
        const snow_shot::presentation::AppPermissionSnapshot& snapshot);
#endif
    void prepareForSessionEnd(int timeoutMs);

    [[nodiscard]] ScreenRecordingController* automationRecordingController();

  public slots:
    void prewarmResources();
    void restorePinnedWindows();
    void restoreLastClosedPinnedWindow();
    void togglePinnedWindowsVisibility();
    void showPinnedRecord(const QString& id);
    void showPinnedRecords(const QStringList& ids);
    void destroyPinnedRecords(const QVector<QString>& ids);
    void restoreActivePinnedGroupWindows();
    void startCapture();
    void captureAndPinSelection();
    void captureAndRecognizeText();
    void captureAndCopySelection();
    void captureAndStartScreenRecording();
    void startOrStopScreenRecordingAndCopy();
    void openScreenRecordingFolder();
    void pinDirectCapture(const QImage& image, const QRect& logicalBounds);
    void pinClipboardContentToScreen();
    void pinSelectedFilesToScreen();

  signals:
    void recordingExportNotificationRequested(const QString& path);
    void exportTaskFailed(const QString& message);
    void captureActivityChanged(const QString& source, bool active);
    void selectedFilePinFailed(const QString& message);
    void showMainWindowRequested();
    void accessibilityPermissionRequested();
    void captureAvailabilityChanged(bool available);

  private:
    friend class ScreenshotControllerTestAccess;
    struct Impl;
    [[nodiscard]] std::shared_ptr<ScreenshotExportArtifact> exportArtifact(qreal scale);

    std::unique_ptr<Impl> m_impl;

    [[nodiscard]] bool
    handleActiveScreenshotShortcut(snow_shot::presentation::GlobalShortcutAction action,
                                   bool requireActivation, CaptureOrigin origin);
};

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTCONTROLLER_H
