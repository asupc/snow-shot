#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTQROVERLAYCONTROLLER_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTQROVERLAYCONTROLLER_H

#include "snow_shot/presentation/screenshotinteractionstate.h"
#include "snow_shot/presentation/screenshotmessageservice.h"
#include "snow_shot/presentation/screenshotqrrecognitionservice.h"
#include "snow_shot/presentation/screenshotselectiongeometry.h"

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class ScreenshotDisplaySession;
class ScreenshotGeometryMapper;
class ScreenshotRecognitionWindow;
class ScreenshotOverlayCoordinator;
class ScreenshotSelectionModel;
class SnowCanvasWidget;
class QUrl;
struct ScreenshotCaptureState;

namespace snow_shot::presentation {
class WindowShortcutManager;
}

struct ScreenshotQrOverlayControllerContext {
    ScreenshotCaptureState& captureState;
    const ScreenshotInteractionState& interaction;
    ScreenshotSelectionModel& selection;
    ScreenshotDisplaySession& displaySession;
    ScreenshotGeometryMapper& geometry;
    ScreenshotOverlayCoordinator& overlayCoordinator;
    std::function<void(ScreenshotActiveTool)> commitTool;
    ScreenshotQrRecognitionPort* qrRecognition = nullptr;
    std::function<void()> hideColorPicker = []() {};
    std::function<void()> cancelCapture = []() {};
    std::function<ScreenshotSelectionDragMode(const QPointF&)> selectionResizeDragMode =
        [](const QPointF&) { return ScreenshotSelectionDragMode::None; };
    std::function<bool(const QPointF&)> beginSelectionResize = [](const QPointF&) { return false; };
    std::function<void(const QPointF&)> updateSelectionResize = [](const QPointF&) {};
    std::function<void(const QPointF&)> finishSelectionResize = [](const QPointF&) {};
    snow_shot::presentation::WindowShortcutManager* shortcutManager = nullptr;
    std::function<bool()> requestCancelViaShortcut{};
    std::function<bool()> copyResultAndEndCapture{};
};

class ScreenshotQrOverlayController final : public QObject {
    Q_OBJECT

  public:
    explicit ScreenshotQrOverlayController(ScreenshotQrOverlayControllerContext context,
                                     QObject* parent = nullptr);
    ~ScreenshotQrOverlayController() override;

    void activate(ScreenshotActiveTool tool = ScreenshotActiveTool::Qr);
    // Retires the recognition input surface while retaining completed results in the cache.
    void deactivate();
    // Keeps the window alive as the mouse event receiver until the resize gesture finishes.
    void deactivateForSelectionResize();
    // Invalidates the capture session and cancels all recognition work.
    void invalidateSession();
    [[nodiscard]] bool active() const;
    [[nodiscard]] bool qrModeActive() const;
    [[nodiscard]] bool copyRecognitionToClipboard();

  private:
    struct CanvasState {
        QPointer<SnowCanvasWidget> canvas;
        bool contentVisible = true;
        bool interactionEnabled = true;
    };

    void startQrRecognition(const QString& key, QImage image, quint64 activation);
    void handleQrLinkActivated(const QUrl& url);
    void updateOverlays() const;
    enum class Deactivation { Hide, PreserveWindow, Invalidate };
    void deactivateImpl(Deactivation mode);
    void restorePreviousToolAfterFailure();
    void showStatus(const QString& message, bool error) const;
    [[nodiscard]] bool ensureRecognitionWindow();
    [[nodiscard]] std::unique_ptr<ScreenshotRecognitionWindow> createRecognitionWindow();
    void updateRecognitionWindowGeometry();
    [[nodiscard]] QString currentCacheKey() const;

    ScreenshotQrOverlayControllerContext m_context;
    QVector<CanvasState> m_canvasStates;
    ScreenshotActiveTool m_previousTool = ScreenshotActiveTool::Move;
    std::unique_ptr<ScreenshotMessageService> m_messages;
    std::unique_ptr<ScreenshotRecognitionWindow> m_recognitionWindow;
    ScreenshotQrRecognitionPort::RequestToken m_requestToken = 0;
    QString m_cachedKey;
    QStringList m_cachedContents;
    bool m_hasCachedContents = false;
    bool m_active = false;
    quint64 m_activationId = 0;
};

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTQROVERLAYCONTROLLER_H
