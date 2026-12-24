#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTCONTROLLER_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTCONTROLLER_H

#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <functional>
#include <memory>

namespace snow_shot::presentation {
enum class GlobalShortcutAction;
struct AppPermissionSnapshot;
} // namespace snow_shot::presentation
class ScreenshotQrRecognitionPort;
class ScreenshotExportArtifact;
class ScreenshotPrintService;
class ScreenshotAirDropService;
class ScreenRecordingController;

class ScreenshotController : public QObject {
    Q_OBJECT

  public:
    enum class CaptureAction {
        None,
        Copy,
        Save,
        QuickSave,
        StartVideo,
        StartScrolling,
        RecognizeQr,
    };
    Q_ENUM(CaptureAction)
    enum class CaptureOrigin { Other, GlobalShortcut };
    [[nodiscard]] bool captureForAction(CaptureAction action,
                                        CaptureOrigin origin = CaptureOrigin::Other);
    // Consumes supported global tool shortcuts in an active capture, including rejected tools.
    [[nodiscard]] bool
    handleActiveScreenshotShortcut(snow_shot::presentation::GlobalShortcutAction action,
                                   CaptureOrigin origin = CaptureOrigin::GlobalShortcut);
    explicit ScreenshotController(QObject* parent = nullptr);
    ~ScreenshotController() override;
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
    void startCapture();
    void captureAndCopySelection();
    void captureAndStartScreenRecording();
    void startOrStopScreenRecordingAndCopy();
    void openScreenRecordingFolder();

  signals:
    void recordingExportNotificationRequested(const QString& path);
    void exportTaskFailed(const QString& message);
    void captureActivityChanged(const QString& source, bool active);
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
