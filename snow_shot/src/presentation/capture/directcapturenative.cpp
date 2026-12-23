#include "directcapturenative.h"
#include "captureframeimage.h"
#include "capturecursor.h"
#include "captureframegeometry.h"
#include "snow_shot/presentation/capture/nativecapturefailure.h"
#include "snow_shot/presentation/capture/screenshotcapturepolicy.h"

#include <atomic>
#include <limits>
#include <memory>
#include <QCoreApplication>
#include <utility>

namespace snow_shot::presentation {

DirectCaptureFrame captureDirectTarget(const DirectCaptureRequest& request) {
    DirectCaptureFrame result;
    const bool focusedWindow = request.target == DirectCaptureTarget::FocusedWindow;
    const auto targetCursor = request.targetCursor();
    if (focusedWindow ? request.window == 0 : request.monitorName.isEmpty())
        return result;

    SnowCaptureScreenshotRequest nativeRequest{};
    nativeRequest.version = SNOW_CAPTURE_SCREENSHOT_REQUEST_VERSION;
    nativeRequest.struct_size = sizeof(nativeRequest);
    if (request.restoreOriginalScreenColors)
        nativeRequest.flags |= SNOW_CAPTURE_SCREENSHOT_REQUEST_RESTORE_ORIGINAL_COLORS;

    const QByteArray monitorIdentity = request.monitorName.toUtf8();
    SnowCaptureTargetScreenshotRequest targetRequest{};
    targetRequest.version = SNOW_CAPTURE_TARGET_SCREENSHOT_REQUEST_VERSION;
    targetRequest.struct_size = sizeof(targetRequest);
    targetRequest.screenshot = nativeRequest;
    if (focusedWindow)
        targetRequest.screenshot.focused_window = static_cast<intptr_t>(request.window);
    targetRequest.monitor_utf8 = focusedWindow ? nullptr : monitorIdentity.constData();
    targetRequest.pixel_format = SNOW_CAPTURE_PIXEL_FORMAT_BGRA8;
    if (!focusedWindow)
        targetRequest.capture_backend =
            capture::nativeBackendForNormalScreenshot(request.apiMode);

    struct Admission {
        const DirectCaptureRequest& request;
        std::atomic_bool rejected{false};
    } admission{request};
    if (request.admitRaster) {
        targetRequest.admission_context = &admission;
        targetRequest.admit_raster = [](void* context, uint32_t width,
                                        uint32_t height) noexcept -> uint8_t {
            auto& state = *static_cast<Admission*>(context);
            if (state.rejected.load(std::memory_order_acquire))
                return 0;
            bool accepted = false;
            try {
                if (width > 0 && height > 0 &&
                    width <= static_cast<uint32_t>(std::numeric_limits<int>::max()) &&
                    height <= static_cast<uint32_t>(std::numeric_limits<int>::max())) {
                    accepted = state.request.admitRaster(
                        QSize(static_cast<int>(width), static_cast<int>(height)));
                }
            } catch (...) {
                // Exceptions must never unwind through the native C ABI.
            }
            if (!accepted)
                state.rejected.store(true, std::memory_order_release);
            return accepted ? 1 : 0;
        };
    }

    using Snapshot = std::unique_ptr<SnowCaptureScreenshotResult,
                                     decltype(&snow_capture_screenshot_result_destroy)>;
    Snapshot snapshot(snow_capture_target_screenshot(&targetRequest),
                      snow_capture_screenshot_result_destroy);
    if (!snapshot || admission.rejected.load(std::memory_order_acquire)) {
        result.failure = admission.rejected.load(std::memory_order_acquire)
                             ? CaptureFailure(QStringLiteral("resource_limit"))
                             : lastCaptureFailure();
        return result;
    }
    if (targetCursor == CursorHandling::Composite && request.cursorSnapshot)
        snow_capture_screenshot_result_composite_cursor(snapshot.get(),
                                                        request.cursorSnapshot.get());

    if (focusedWindow) {
        SnowCaptureWindowFrameInfo info{};
        info.version = SNOW_CAPTURE_WINDOW_FRAME_INFO_VERSION;
        info.struct_size = sizeof(info);
        if (!snow_capture_screenshot_result_focused_window_info(snapshot.get(), &info)) {
            result.failure = lastCaptureFailure();
            return result;
        }
        const auto alpha = info.backend_kind == SNOW_CAPTURE_BACKEND_SCREEN_CAPTURE_KIT
                               ? capture::FrameAlphaMode::Premultiplied
                               : capture::FrameAlphaMode::Preserve;
        result.image = capture::imageFromFrameLease(
            snow_capture_screenshot_result_focused_window_retain(snapshot.get()),
            info.rgba_bytes, info.rgba_len, info.width, info.height, info.stride_bytes,
            info.pixel_format, alpha);
        if (targetCursor == CursorHandling::Retain) {
            result.cursor =
                capture::cursorPatch(snapshot.get(), request.cursorSnapshot.get(), result.image,
                                     SNOW_CAPTURE_CURSOR_FOCUSED_WINDOW, alpha);
        }
        result.physicalBounds =
            QRect(info.x, info.y, static_cast<int>(info.width), static_cast<int>(info.height));
#ifdef Q_OS_MACOS
        SnowCaptureFrameGeometry geometry{};
        geometry.version = SNOW_CAPTURE_FRAME_GEOMETRY_VERSION;
        geometry.struct_size = sizeof(geometry);
        if (!snow_capture_screenshot_result_focused_window_geometry(snapshot.get(), &geometry)) {
            result.failure = lastCaptureFailure();
            return result;
        }
        const auto logicalBounds = capture::logicalFrameRect(geometry);
        if (!logicalBounds) {
            result.failure = QCoreApplication::translate("DirectCaptureController",
                                                         "The captured window geometry is invalid");
            return result;
        }
        result.logicalBounds = *logicalBounds;
#endif
        result.identity = QStringLiteral("window:%1").arg(request.window);
        result.backend = info.backend_kind;
        return result;
    }

    const size_t count = snow_capture_screenshot_result_display_count(snapshot.get());
    for (size_t index = 0; index < count; ++index) {
        SnowCaptureFrameInfo info{};
        if (!snow_capture_screenshot_result_display_info(snapshot.get(), index, &info) ||
            !capture::validFrameInfo(info)) {
            result.failure = lastCaptureFailure();
            return result;
        }
        QImage image = capture::imageFromFrameLease(
            snow_capture_screenshot_result_display_retain(snapshot.get(), index), info.rgba_bytes,
            info.rgba_len, info.width, info.height, info.stride_bytes, info.pixel_format,
            capture::FrameAlphaMode::Opaque);
        if (image.isNull()) {
            result.failure = lastCaptureFailure();
            return result;
        }
        const QRect physicalBounds(
            info.x, info.y, static_cast<int>(info.width), static_cast<int>(info.height));
        const QString stableId = QString::fromUtf8(info.stable_id);
        const QString name = QString::fromUtf8(info.name);
        bool currentMonitor = name == request.monitorName || stableId == request.monitorName;
        [[maybe_unused]] quint32 nativeDisplayId = 0;
        QRect logicalBounds;
#ifdef Q_OS_MACOS
        SnowCaptureFrameGeometry geometry{};
        geometry.version = SNOW_CAPTURE_FRAME_GEOMETRY_VERSION;
        geometry.struct_size = sizeof(geometry);
        if (!snow_capture_screenshot_result_display_geometry(snapshot.get(), index, &geometry)) {
            result.failure = lastCaptureFailure();
            return result;
        }
        const auto candidate = capture::logicalFrameRect(geometry);
        if (!candidate) {
            result.failure = QCoreApplication::translate("DirectCaptureController",
                                                         "The captured display geometry is invalid");
            return result;
        }
        logicalBounds = *candidate;
        nativeDisplayId = geometry.display_id;
        currentMonitor =
            currentMonitor ||
            request.monitorName == QStringLiteral("display:%1").arg(nativeDisplayId);
#endif
        if (!currentMonitor)
            continue;
        result.image = std::move(image);
        result.physicalBounds = physicalBounds;
        result.logicalBounds = logicalBounds;
        result.identity = stableId;
        result.backend = info.backend_kind;
        if (targetCursor == CursorHandling::Retain) {
            result.cursor =
                capture::cursorPatch(snapshot.get(), request.cursorSnapshot.get(), result.image,
                                     index);
        }
        return result;
    }
    return result;
}
} // namespace snow_shot::presentation
