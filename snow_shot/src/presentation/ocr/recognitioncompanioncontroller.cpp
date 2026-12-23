#include "recognitioncompanioncontroller.h"
#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <QTextDocument>
#include <algorithm>
#include <utility>


RecognitionCompanionController::RecognitionCompanionController(ScreenshotRecognitionWindow& owner)
    : m_owner(owner), m_host(&owner) {
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    if (storage.isInitialized()) {
        connect(&storage.configuration(), &snow_shot::storage::ConfigurationStore::valueChanged,
                this, [this](const QString& key) {
                    if (m_preview && key == QStringLiteral("pin_to_screen/image_scaling_effect"))
                        refresh();
                });
    }
}

RecognitionCompanionController::~RecognitionCompanionController() = default;

void RecognitionCompanionController::setEnabled(bool enabled, bool preferLeft) {
    if (m_enabled == enabled && m_preferLeft == preferLeft)
        return;
    m_enabled = enabled;
    m_preferLeft = preferLeft;
    refresh();
}

void RecognitionCompanionController::setSource(QImage image, const QRectF& canvasRect) {
    if (m_source.cacheKey() == image.cacheKey() && m_canvasRect == canvasRect)
        return;
    m_source = std::move(image);
    m_canvasRect = canvasRect;
    refresh();
}

void RecognitionCompanionController::setSuppressed(bool suppressed) {
    if (std::exchange(m_suppressed, suppressed) != suppressed)
        refresh();
}

void RecognitionCompanionController::setStaysOnTop(bool staysOnTop) {
    if (std::exchange(m_staysOnTop, staysOnTop) != staysOnTop)
        refresh();
}

void RecognitionCompanionController::setAboveSibling(std::function<QWidget*()> provider) {
    m_aboveSibling = std::move(provider);
    refresh();
}

void RecognitionCompanionController::setProvider(Provider provider, QWidget* host) {
    m_provider = std::move(provider);
    if (m_host && m_host != &m_owner)
        m_host->removeEventFilter(&m_owner);
    m_host = host ? host : &m_owner;
    m_host->installEventFilter(&m_owner);
    if (m_handle)
        m_handle->removeEventFilter(&m_owner);
    disconnect(m_screenChanged);
    m_handle = nullptr;
    refresh();
}

void RecognitionCompanionController::observeHost() {
    auto* handle = m_host->window()->windowHandle();
    if (m_handle == handle)
        return;
    disconnect(m_screenChanged);
    if (m_handle)
        m_handle->removeEventFilter(&m_owner);
    m_handle = handle;
    if (handle) {
        handle->installEventFilter(&m_owner);
        m_screenChanged = connect(handle, &QWindow::screenChanged, this, [this] { refresh(); });
    }
}

bool RecognitionCompanionController::watches(QObject* object) const {
    return object == m_host || object == m_handle;
}

bool RecognitionCompanionController::isPreview(QObject* object) const {
    return object == m_preview;
}

void RecognitionCompanionController::handleHostEvent(QEvent::Type type) {
    switch (type) {
    case QEvent::Hide:
    case QEvent::Close:
        dismiss();
        refresh();
        break;
    case QEvent::Show:
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::WindowStateChange:
    case QEvent::ScreenChangeInternal:
    case QEvent::DevicePixelRatioChange:
    case QEvent::WinIdChange:
    case QEvent::PlatformSurface:
        refresh();
        break;
    default:
        break;
    }
}

bool RecognitionCompanionController::reconcileVisibility() {
    if (!m_owner.companionPreviewEnabled() || !m_owner.isVisible() || !m_host ||
        !m_host->isVisible() || m_host->isMinimized()) {
        dismiss();
        return false;
    }
    if (!m_suppressed)
        return true;
    if (m_preview && !m_preview->isHidden())
        m_preview->suspend();
    return false;
}

void RecognitionCompanionController::refresh() {
    // Hide immediately, even when a presentation is already queued.
    if (!reconcileVisibility() || m_pending)
        return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        if (reconcileVisibility())
            present();
    });
}

void RecognitionCompanionController::dismiss() {
    if (!m_preview)
        return;
    auto* preview = m_preview.data();
    m_preview = nullptr;
    preview->removeEventFilter(&m_owner);
    preview->hide();
    preview->deleteLater();
}

void RecognitionCompanionController::present() {
    observeHost();
    std::optional<ScreenshotOriginalImagePreviewState> state;
    if (m_provider) {
        state = m_provider();
    } else {
        state.emplace();
        const snow_shot::storage::PinToScreenSettings settings;
        state->mouseWheelZoomMode = settings.mouseWheelZoomMode();
        state->image = m_source;
        if (!m_source.isNull() && !state->setSourceRegion(m_canvasRect, m_owner.m_canvasSelection,
                                                          settings.imageUpscalingMode()))
            state->image = {};
        state->resultRect = ScreenshotOriginalImagePreviewWindow::nativeClientRect(&m_owner);
        state->transientOwner = m_transientOwner ? m_transientOwner.data() : &m_owner;
    }
    if (!state || state->resultRect.isEmpty()) {
        dismiss();
        return;
    }
    state->staysOnTop = m_staysOnTop;
    state->preferLeft = m_preferLeft;
    if (m_aboveSibling)
        state->aboveSibling = m_aboveSibling();
    if (!m_preview) {
        m_preview = new ScreenshotOriginalImagePreviewWindow(&m_owner);
        auto* preview = m_preview.data();
        connect(preview, &ScreenshotOriginalImagePreviewWindow::hidden, this, [this, preview] {
            if (m_preview == preview)
                dismiss();
        });
    }
    m_preview->setAccessibleName(
        ScreenshotRecognitionWindow::tr("Original image preview"));
    if (!m_preview->present(*state))
        dismiss();
}
