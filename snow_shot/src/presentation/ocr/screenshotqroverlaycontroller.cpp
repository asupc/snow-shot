#include "snow_shot/presentation/screenshotqroverlaycontroller.h"

#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/screenshotcapturestate.h"
#include "snow_shot/presentation/screenshotdisplaysession.h"
#include "snow_shot/presentation/screenshotgeometry.h"
#include "snow_shot/presentation/screenshotoverlaycoordinator.h"
#include "snow_shot/presentation/screenshotoverlaywindow.h"
#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "snow_shot/presentation/screenshotselectionmodel.h"
#include "snow_shot/presentation/screenshotsourceimagecomposer.h"
#include "snow_shot/presentation/screenshottoolbarwindow.h"

#include "snow_draw_qt/snow_canvas_widget.h"

#include <QDesktopServices>
#include <QScreen>
#include <QTimer>
#include <QUrl>

#include <utility>

namespace {
constexpr auto kRecognitionMessageKey = "screenshot-qr-overlay-recognition";
constexpr auto kStatusMessageKey = "screenshot-qr-overlay-status";

QRect recognitionGeometryForDisplay(const ScreenshotGeometryMapper& geometry,
                                    const CapturedDisplayModel& display,
                                    const QRectF& canvasSelection) {
    const QRectF canvasRect = ScreenshotGeometryMapper::displayCanvasRect(display);
    if (!canvasRect.isValid() || canvasRect.isEmpty() || !display.logicalRect.isValid() ||
        display.logicalRect.isEmpty() || !canvasSelection.isValid() || canvasSelection.isEmpty()) {
        return {};
    }
    return QRectF(geometry.logicalPositionForCanvasPoint(display, canvasSelection.topLeft()),
                  geometry.logicalPositionForCanvasPoint(display, canvasSelection.bottomRight()))
        .normalized()
        .toAlignedRect();
}
} // namespace

ScreenshotQrOverlayController::ScreenshotQrOverlayController(ScreenshotQrOverlayControllerContext context,
                                                 QObject* parent)
    : QObject(parent), m_context(std::move(context)),
      m_messages(std::make_unique<ScreenshotMessageService>(
          m_context.displaySession, m_context.geometry, m_context.selection,
          [this]() { return m_context.overlayCoordinator.toolbar(); })) {}

ScreenshotQrOverlayController::~ScreenshotQrOverlayController() {
    invalidateSession();
}

bool ScreenshotQrOverlayController::active() const {
    return m_active;
}

bool ScreenshotQrOverlayController::qrModeActive() const {
    return m_active;
}

QString ScreenshotQrOverlayController::currentCacheKey() const {
    const QRect selection = m_context.selection.pixelSelection();
    return QStringLiteral("%1:%2,%3,%4,%5")
        .arg(m_context.captureState.sessionId)
        .arg(selection.x())
        .arg(selection.y())
        .arg(selection.width())
        .arg(selection.height());
}

void ScreenshotQrOverlayController::activate(ScreenshotActiveTool tool) {
    if (m_context.interaction.inactive() || tool != ScreenshotActiveTool::Qr ||
        !snow_shot::app::edition::qrRecognition) {
        return;
    }
    const QRect selection = m_context.selection.pixelSelection();
    if (selection.width() < 1 || selection.height() < 1) {
        showStatus(tr("Select an area to recognize"), false);
        return;
    }
    if (m_context.qrRecognition == nullptr) {
        showStatus(tr("Barcode recognition service is unavailable"), true);
        return;
    }

    const auto key = currentCacheKey();
    const auto activation = ++m_activationId;
    const auto current = [self = QPointer(this), activation] {
        return self && activation == self->m_activationId;
    };
    if (!current())
        return;
    if (m_requestToken != 0 && m_context.qrRecognition != nullptr) {
        m_context.qrRecognition->cancel(m_requestToken);
        m_requestToken = 0;
    }
    if (!m_active) {
        m_previousTool = m_context.interaction.activeTool();
        m_canvasStates.clear();
        m_context.displaySession.forEachOverlay(
            [this](qsizetype, ScreenshotOverlayWindow* overlay) {
                if (overlay == nullptr || overlay->canvas() == nullptr) {
                    return;
                }
                SnowCanvasWidget* canvas = overlay->canvas();
                m_canvasStates.push_back(
                    {canvas, canvas->canvasContentVisible(), canvas->interactionEnabled()});
                canvas->setInteractionEnabled(false);
                canvas->setCanvasContentVisible(false);
            });
        m_active = true;
        m_context.captureState.sessionState = ScreenshotSessionState::Editing;
        m_context.hideColorPicker();
        if (!current())
            return;
    }

    const bool ready = m_context.captureState.presentationSuppressed || ensureRecognitionWindow();
    if (!current())
        return;
    if (!ready || currentCacheKey() != key) {
        restorePreviousToolAfterFailure();
        return;
    }
    if (m_recognitionWindow) {
        m_recognitionWindow->clearRecognitionError();
        m_recognitionWindow->clearQrContents();
    }

    m_context.commitTool(tool);
    if (!current())
        return;

    if (m_hasCachedContents && m_cachedKey == key) {
        if (m_recognitionWindow) {
            m_recognitionWindow->showQrContents(m_cachedContents, true);
        }
        return;
    }

    QImage image = composeScreenshotSourceSelection(m_context.displaySession, selection);
    if (image.isNull()) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        if (current())
            restorePreviousToolAfterFailure();
        return;
    }

    startQrRecognition(key, std::move(image), activation);
}

void ScreenshotQrOverlayController::startQrRecognition(const QString& key, QImage image,
                                                 quint64 activation) {
    if (!m_context.captureState.presentationSuppressed) {
        m_messages->loading(QString::fromLatin1(kRecognitionMessageKey), tr("Recognizing barcode"),
                            {}, m_recognitionWindow.get());
    }
    auto completed = std::make_shared<bool>(false);
    const QPointer<ScreenshotQrOverlayController> self(this);
    const auto token = m_context.qrRecognition->recognizeForSession(
        std::move(image), this,
        [self, key, activation, completed](ScreenshotQrRecognitionResult result) {
            *completed = true;
            if (!self || activation != self->m_activationId || !self->m_active)
                return;
            self->m_requestToken = 0;
            self->m_messages->destroy(QString::fromLatin1(kRecognitionMessageKey));
            if (!result.error.isEmpty()) {
                if (self->m_recognitionWindow) {
                    self->m_recognitionWindow->showRecognitionError(result.error);
                } else {
                    self->showStatus(result.error, true);
                }
                return;
            }
            if (result.contents.isEmpty()) {
                self->showStatus(tr("No barcode was recognized"), false);
                self->restorePreviousToolAfterFailure();
                return;
            }
            self->m_cachedKey = key;
            self->m_cachedContents = result.contents;
            self->m_hasCachedContents = true;
            if (self->m_recognitionWindow) {
                self->m_recognitionWindow->showQrContents(result.contents, true);
            }
        });
    if (!*completed && self && activation == self->m_activationId) {
        m_requestToken = token;
        if (token == 0) {
            m_messages->destroy(QString::fromLatin1(kRecognitionMessageKey));
            showStatus(tr("Barcode recognition failed"), true);
            restorePreviousToolAfterFailure();
        }
    }
}

bool ScreenshotQrOverlayController::copyRecognitionToClipboard() {
    return m_active && m_recognitionWindow &&
           m_recognitionWindow->copyVisibleContentToClipboard();
}

void ScreenshotQrOverlayController::handleQrLinkActivated(const QUrl& url) {
    const QString scheme = url.scheme().toLower();
    if (!qrModeActive() || !url.isValid() || url.isRelative() || url.host().isEmpty() ||
        (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))) {
        return;
    }
    if (!QDesktopServices::openUrl(url)) {
        showStatus(tr("Unable to open the recognized link"), true);
        return;
    }
    QTimer::singleShot(0, this, [this]() {
        if (qrModeActive()) {
            m_context.cancelCapture();
        }
    });
}

void ScreenshotQrOverlayController::deactivate() {
    deactivateImpl(Deactivation::Hide);
}

void ScreenshotQrOverlayController::deactivateForSelectionResize() {
    deactivateImpl(Deactivation::PreserveWindow);
}

void ScreenshotQrOverlayController::deactivateImpl(Deactivation mode) {
    const auto activation = ++m_activationId;
    const QPointer<ScreenshotQrOverlayController> self(this);
    if (m_requestToken != 0 && m_context.qrRecognition != nullptr) {
        m_context.qrRecognition->cancel(m_requestToken);
        m_requestToken = 0;
    }
    m_messages->destroy(QString::fromLatin1(kRecognitionMessageKey));
    if (mode == Deactivation::Invalidate) {
        m_cachedKey.clear();
        m_cachedContents.clear();
        m_hasCachedContents = false;
        if (m_context.qrRecognition != nullptr) {
            m_context.qrRecognition->endRecognitionSession(this);
        }
    }
    if (!self || activation != m_activationId)
        return;
    if (!m_active && m_canvasStates.isEmpty() && !m_recognitionWindow) {
        return;
    }
    m_active = false;
    if (mode != Deactivation::PreserveWindow) {
        m_recognitionWindow.reset();
        if (!self || activation != m_activationId)
            return;
    }
    m_context.displaySession.forEachOverlay([](qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr && overlay->canvas() != nullptr) {
            overlay->canvas()->clearCursorForLayer(SnowCanvasCursorLayer::Host);
        }
    });
    for (const CanvasState& state : std::as_const(m_canvasStates)) {
        if (state.canvas != nullptr) {
            state.canvas->setCanvasContentVisible(state.contentVisible);
            state.canvas->setInteractionEnabled(state.interactionEnabled);
        }
    }
    m_canvasStates.clear();
}

void ScreenshotQrOverlayController::invalidateSession() {
    deactivateImpl(Deactivation::Invalidate);
}

void ScreenshotQrOverlayController::restorePreviousToolAfterFailure() {
    const ScreenshotActiveTool previousTool = m_previousTool;
    const QPointer<ScreenshotQrOverlayController> self(this);
    deactivate();
    if (!self || m_active || m_context.interaction.inactive())
        return;
    if (isScreenshotRecognitionTool(m_context.interaction.activeTool()))
        m_context.commitTool(previousTool);
    if (self)
        updateOverlays();
}

void ScreenshotQrOverlayController::updateOverlays() const {
    m_context.displaySession.forEachOverlay([](qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr && overlay->canvas() != nullptr) {
            overlay->canvas()->update();
        }
    });
}

bool ScreenshotQrOverlayController::ensureRecognitionWindow() {
    if (m_context.captureState.presentationSuppressed)
        return false;
    const QRect selection = m_context.selection.pixelSelection();
    const QString key = currentCacheKey();
    const QPointF center = QRectF(selection).center();
    const CapturedDisplayModel* display =
        m_context.geometry.displayForCanvasPoint(m_context.displaySession, center);
    if (display == nullptr) {
        display =
            m_context.geometry.displayForCanvasRect(m_context.displaySession, QRectF(selection));
    }
    if (display == nullptr) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }

    ScreenshotOverlayWindow* overlay = m_context.displaySession.overlayForDisplay(display);
    if (overlay == nullptr) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }
    QScreen* screen =
        ScreenshotGeometryMapper::screenForCaptureDisplay(display->name, display->physicalRect);
    if (screen == nullptr) {
        screen = overlay->screen();
    }
    if (screen == nullptr) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }

    const ScreenshotRecognitionWindow::Config config{
        .screen = screen,
        .transientOwner = overlay,
        .geometry = recognitionGeometryForDisplay(m_context.geometry, *display, QRectF(selection)),
        .canvasSelection = QRectF(selection),
        .screenshotToolbar = m_context.overlayCoordinator.toolbar(),
    };
    const QPointer<ScreenshotQrOverlayController> self(this);
    const auto activation = m_activationId;
    if (m_recognitionWindow && m_cachedKey != key)
        m_recognitionWindow.reset();
    if (!self || activation != m_activationId)
        return false;
    auto window = std::move(m_recognitionWindow);
    if (!window)
        window = createRecognitionWindow();
    const bool presented = window->present(config);
    if (!self || activation != m_activationId)
        return false;
    if (!presented) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }

    m_recognitionWindow = std::move(window);
    if (ScreenshotToolbarWindow* toolbar = m_context.overlayCoordinator.toolbar()) {
        toolbar->raise();
    }
    return true;
}

std::unique_ptr<ScreenshotRecognitionWindow> ScreenshotQrOverlayController::createRecognitionWindow() {
    auto window = std::make_unique<ScreenshotRecognitionWindow>(
        ScreenshotRecognitionWindowActions{
            [this] {
                if (m_context.requestCancelViaShortcut)
                    m_context.requestCancelViaShortcut();
                else
                    m_context.cancelCapture();
            },
            [this](const QUrl& url) { handleQrLinkActivated(url); },
            [this](const QPointF& globalPosition) {
                return m_context.selectionResizeDragMode(
                    m_context.geometry.canvasPositionForLogicalPoint(m_context.displaySession,
                                                                     globalPosition));
            },
            [this](const QPointF& globalPosition) {
                return m_context.beginSelectionResize(
                    m_context.geometry.canvasPositionForLogicalPoint(m_context.displaySession,
                                                                     globalPosition));
            },
            [this](const QPointF& globalPosition) {
                m_context.updateSelectionResize(m_context.geometry.canvasPositionForLogicalPoint(
                    m_context.displaySession, globalPosition));
                updateRecognitionWindowGeometry();
            },
            [this](const QPointF& globalPosition) {
                m_context.finishSelectionResize(m_context.geometry.canvasPositionForLogicalPoint(
                    m_context.displaySession, globalPosition));
                updateRecognitionWindowGeometry();
            },
            []() {},
            [this]() {
                if (m_context.copyResultAndEndCapture)
                    static_cast<void>(m_context.copyResultAndEndCapture());
            },
        },
        nullptr, m_context.shortcutManager);
    connect(window.get(), &ScreenshotRecognitionWindow::recognitionRetryRequested, this,
            [this]() { activate(ScreenshotActiveTool::Qr); });
    return window;
}

void ScreenshotQrOverlayController::updateRecognitionWindowGeometry() {
    if (m_recognitionWindow == nullptr) {
        return;
    }
    const QRectF selection = m_context.selection.normalizedSelection();
    const CapturedDisplayModel* display =
        m_context.geometry.displayForCanvasPoint(m_context.displaySession, selection.center());
    if (display == nullptr) {
        display = m_context.geometry.displayForCanvasRect(m_context.displaySession, selection);
    }
    if (display == nullptr) {
        return;
    }
    static_cast<void>(m_recognitionWindow->updateSelectionGeometry(
        recognitionGeometryForDisplay(m_context.geometry, *display, selection), selection));
}

void ScreenshotQrOverlayController::showStatus(const QString& message, bool error) const {
    if (m_context.captureState.presentationSuppressed)
        return;
    if (message.isEmpty()) {
        return;
    }
    if (error) {
        m_messages->error(QString::fromLatin1(kStatusMessageKey), message, {},
                          m_recognitionWindow.get());
    } else {
        m_messages->warning(QString::fromLatin1(kStatusMessageKey), message, {},
                            m_recognitionWindow.get());
    }
}
