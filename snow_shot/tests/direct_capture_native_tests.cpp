// SPDX-License-Identifier: GPL-3.0-or-later
#include "directcapturenative.h"
#include "directcapturepixels.h"
#include "captureframeimage.h"
#include "snow_capture.h"
#include "snowimageqtcodec.h"
#include "snow_shot/presentation/screenshotimagefileservice.h"

#include <QColorSpace>
#include <QTemporaryDir>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <memory>

struct SnowCaptureCursorSnapshotImpl {
    uint8_t red = 212;
};
struct SnowCaptureDesktopSessionImpl {};
struct SnowCaptureFrameLeaseImpl {
    std::shared_ptr<std::array<uint8_t, 16>> pixels =
        std::make_shared<std::array<uint8_t, 16>>();
};
struct SnowCaptureScreenshotResultImpl {
    std::array<SnowCaptureFrameLease, 3> frames;
    std::array<size_t, 2> displayIndices{0, 1};
    size_t displayCount = 1;
    bool hasWindow = false;
};

namespace {
struct OriginalTargetScreenshotRequest {
    uint32_t version;
    uint32_t struct_size;
    SnowCaptureScreenshotRequest screenshot;
    const char* monitor_utf8;
    uint8_t pixel_format;
    uint8_t reserved[7];
    void* admission_context;
    uint8_t (*admit_raster)(void*, uint32_t, uint32_t);
};
static_assert(SNOW_CAPTURE_TARGET_SCREENSHOT_REQUEST_VERSION == 1);
static_assert(sizeof(SnowCaptureTargetScreenshotRequest) ==
              sizeof(OriginalTargetScreenshotRequest));
static_assert(offsetof(SnowCaptureTargetScreenshotRequest, capture_backend) ==
              offsetof(OriginalTargetScreenshotRequest, reserved));
static_assert(offsetof(SnowCaptureTargetScreenshotRequest, admission_context) ==
              offsetof(OriginalTargetScreenshotRequest, admission_context));
static_assert(offsetof(SnowCaptureTargetScreenshotRequest, admit_raster) ==
              offsetof(OriginalTargetScreenshotRequest, admit_raster));

int leases = 0;
int snapshots = 0;
int targetCaptures = 0;
intptr_t capturedWindow = 0;
uint32_t capturedTargetFlags = 0;
uint8_t capturedBackend = SNOW_CAPTURE_BACKEND_AUTO;
bool failTarget = false;
bool failWindow = false;
bool failDisplayInfo = false;
bool failDisplayRetain = false;
bool failWindowInfo = false;
bool failWindowRetain = false;
bool failPatch = false;
bool invalidPatch = false;
int cursorCompositions = 0;
int patchQueries = 0;
SnowCaptureErrorStatus errorStatus = SNOW_CAPTURE_ERROR_OTHER;
bool growTarget = false;
bool fallbackAfterDenial = false;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

template <typename Info> void fillInfo(Info* info, const SnowCaptureFrameLease& frame) {
    info->width = 2;
    info->height = 2;
    info->stride_bytes = 8;
    info->rgba_len = 16;
    info->rgba_bytes = frame.pixels->data();
    info->pixel_format = SNOW_CAPTURE_PIXEL_FORMAT_BGRA8;
}

SnowCaptureScreenshotResult* makeSnapshot() {
    ++snapshots;
    auto* result = new SnowCaptureScreenshotResult;
    for (size_t i = 0; i < result->frames.size(); ++i)
        result->frames[i].pixels->fill(static_cast<uint8_t>(40 + i * 30));
    *result->frames[2].pixels = {10, 20, 30, 0,   40,  50,  100, 64,
                                 70, 80, 90, 128, 100, 110, 120, 255};
    return result;
}
} // namespace

extern "C" {
uint8_t snow_capture_screenshot_result_composite_cursor(SnowCaptureScreenshotResult* result,
                                                        const SnowCaptureCursorSnapshot* cursor) {
    ++cursorCompositions;
    auto& frame = result->frames[result->hasWindow ? 2 : result->displayIndices[0]];
    (*frame.pixels)[0] = 0;
    (*frame.pixels)[1] = 0;
    (*frame.pixels)[2] = cursor->red;
    (*frame.pixels)[3] = 255;
    return 1;
}

uint8_t snow_capture_screenshot_result_cursor_patch(const SnowCaptureScreenshotResult* result,
                                                    const SnowCaptureCursorSnapshot* cursor,
                                                    size_t index, SnowCaptureFrameInfo* info,
                                                    SnowCaptureFrameLease** lease) {
    ++patchQueries;
    *lease = nullptr;
    if (failPatch || !cursor->red)
        return failPatch ? 0 : 1;
    ++leases;
    *lease = new SnowCaptureFrameLease;
    if (index == SNOW_CAPTURE_CURSOR_FOCUSED_WINDOW) {
        require(result->hasWindow, "focused cursor must use the standalone window");
        *(*lease)->pixels = *result->frames[2].pixels;
        (*(*lease)->pixels)[0] = 0;
        (*(*lease)->pixels)[1] = 0;
        (*(*lease)->pixels)[2] = cursor->red;
        (*(*lease)->pixels)[3] = 255;
        fillInfo(info, **lease);
        return 1;
    }
    (*lease)->pixels->fill(255);
    (*(*lease)->pixels)[2] = cursor->red;
    fillInfo(info, **lease);
    info->width = 1;
    info->height = 1;
    info->stride_bytes = 4;
    info->x = invalidPatch ? 2 : 0;
    info->y = 0;
    return 1;
}

const char* snow_capture_last_error_message() {
    return "fixture capture failure";
}
SnowCaptureErrorStatus snow_capture_last_error_status() {
    return errorStatus;
}
SnowCaptureScreenshotResult*
snow_capture_target_screenshot(const SnowCaptureTargetScreenshotRequest* request) {
    require(request->version == SNOW_CAPTURE_TARGET_SCREENSHOT_REQUEST_VERSION &&
                request->struct_size == sizeof(*request) &&
                request->pixel_format == SNOW_CAPTURE_PIXEL_FORMAT_BGRA8,
            "invalid targeted capture contract");
    ++targetCaptures;
    capturedBackend = request->capture_backend;
    capturedWindow = request->screenshot.focused_window;
    capturedTargetFlags = request->screenshot.flags;
    if (request->admit_raster) {
        if (!request->admit_raster(request->admission_context, 2, 2))
            return nullptr;
        if (growTarget && !request->admit_raster(request->admission_context, 3, 2)) {
            if (fallbackAfterDenial)
                require(!request->admit_raster(request->admission_context, 1, 1),
                        "admission denial must remain sticky for smaller fallback");
            return nullptr;
        }
    }
    if (failTarget || (capturedWindow && failWindow))
        return nullptr;
    if (capturedWindow)
        require(request->monitor_utf8 == nullptr, "window capture must not open a monitor");
    else
        require(request->monitor_utf8 != nullptr, "monitor capture must select an identity");

    auto* result = makeSnapshot();
    if (capturedWindow) {
        result->hasWindow = true;
        result->displayCount = 0;
    } else {
        const QByteArray identity(request->monitor_utf8);
        if (identity != "device-B" && identity != "stable-B" && identity != "display:2") {
            snow_capture_screenshot_result_destroy(result);
            return nullptr;
        }
        result->displayIndices[0] = 1;
    }
    return result;
}
void snow_capture_screenshot_result_destroy(SnowCaptureScreenshotResult* result) {
    --snapshots;
    delete result;
}
size_t snow_capture_screenshot_result_display_count(const SnowCaptureScreenshotResult* result) {
    return result->displayCount;
}
uint8_t snow_capture_screenshot_result_display_info(const SnowCaptureScreenshotResult* result,
                                                    size_t index, SnowCaptureFrameInfo* info) {
    if (failDisplayInfo)
        return 0;
    index = result->displayIndices[index];
    fillInfo(info, result->frames[index]);
    info->x = 0;
    info->y = -1;
    info->stable_id = "stable-B";
    info->name = "device-B";
    info->backend_kind = SNOW_CAPTURE_BACKEND_DXGI;
    return 1;
}
uint8_t snow_capture_screenshot_result_display_geometry(const SnowCaptureScreenshotResult* result,
                                                        size_t index,
                                                        SnowCaptureFrameGeometry* geometry) {
    if (result)
        index = result->displayIndices[index];
    geometry->coordinate_space = 1;
    geometry->display_id = static_cast<uint32_t>(index + 1);
    geometry->x = 0;
    geometry->y = 0;
    geometry->width = 2;
    geometry->height = 2;
    geometry->backing_scale = 1;
    return 1;
}
uint8_t snow_capture_screenshot_result_focused_window_geometry(const SnowCaptureScreenshotResult*,
                                                               SnowCaptureFrameGeometry* geometry) {
    return snow_capture_screenshot_result_display_geometry(nullptr, 0, geometry);
}
SnowCaptureFrameLease*
snow_capture_screenshot_result_display_retain(const SnowCaptureScreenshotResult* result,
                                              size_t index) {
    if (failDisplayRetain)
        return nullptr;
    ++leases;
    return new SnowCaptureFrameLease(result->frames[result->displayIndices[index]]);
}
uint8_t
snow_capture_screenshot_result_focused_window_info(const SnowCaptureScreenshotResult* result,
                                                   SnowCaptureWindowFrameInfo* info) {
    if (failWindowInfo || !result->hasWindow)
        return 0;
    fillInfo(info, result->frames[2]);
    info->x = -1;
    info->backend_kind = SNOW_CAPTURE_BACKEND_WGC;
    return 1;
}
SnowCaptureFrameLease*
snow_capture_screenshot_result_focused_window_retain(const SnowCaptureScreenshotResult* result) {
    if (failWindowRetain)
        return nullptr;
    ++leases;
    return new SnowCaptureFrameLease(result->frames[2]);
}
void snow_capture_frame_lease_release(SnowCaptureFrameLease* lease) {
    --leases;
    delete lease;
}
}

namespace {
void verifyExportRows(const snow_shot::presentation::DirectCaptureRequest& base,
                      const QImage& expected) {
    using namespace snow_shot::presentation;
    auto request = base;
    request.output = DirectCaptureOutput::Export;
    const int before = cursorCompositions;
    const auto frame = captureDirectTarget(request);
    require(frame.isValid(), "direct export must acquire the requested target");
    require(cursorCompositions == before &&
                frame.cursor.fits(frame.image) == request.cursorVisible,
            "exports must keep snapshots clean and retain visible cursors");
    const auto rows = directCaptureRows(
        frame.image, request.cursorVisible ? frame.cursor : ScreenshotCursorPatch{});
    QImage pixels(expected.size(), QImage::Format_RGBA8888);
    pixels.setColorSpace(QColorSpace::SRgb);
    require(rows.isValid() &&
                rows.readRows(0, pixels.height(), pixels.bytesPerLine(), pixels.bits(),
                              pixels.sizeInBytes()) &&
                pixels == expected.convertToFormat(pixels.format()),
            "exported rows must match the flat cursor and preserve window alpha");
}

void cursorRowsMatchFlatPixels() {
    using namespace snow_shot::presentation;
    for (auto format : {QImage::Format_ARGB32, QImage::Format_ARGB32_Premultiplied,
                        QImage::Format_RGBA8888, QImage::Format_RGBA8888_Premultiplied}) {
        QImage clean(15, 7, format);
        clean.fill(QColor(43, 82, 132, 169));
        const auto* original = clean.constBits();
        const QRect rect(12, 5, 3, 2);
        ScreenshotCursorPatch cursor{clean.copy(rect), rect};
        cursor.image.setPixelColor(2, 1, QColor(180, 16, 83, 184));
        const auto rows = directCaptureRows(clean, cursor);
        QImage result(clean.size(), QImage::Format_RGBA8888);
        const auto flat = cursor.composited(clean);
        require(rows.isValid() &&
                    rows.readRows(0, result.height(), result.bytesPerLine(), result.bits(),
                                  result.sizeInBytes()) &&
                    result == flat.convertToFormat(result.format()) &&
                    result.pixelColor(14, 6).alpha() == 184 &&
                    result.pixelColor(12, 5).alpha() == 169 && clean.constBits() == original,
                "row reads must preserve final alpha, including transparent cursor holes");
    }
    QImage base(100, 100, QImage::Format_RGB32);
    for (int y = 0; y < base.height(); ++y)
        for (int x = 0; x < base.width(); ++x)
            base.setPixel(x, y, x % 2 ? qRgb(255, 255, 255) : qRgb(0, 0, 0));
    const QRect rect(21, 21, 32, 32);
    ScreenshotCursorPatch cursor{base.copy(rect), rect};
    cursor.image.setPixelColor(0, 0, Qt::red);
    cursor.image.setPixelColor(1, 1, QColor(0, 0, 128));
    const auto rows = directCaptureRows(base, cursor);
    require(rows.isValid() && rows.backingImage.isNull() && !rows.readRegion,
            "row consumers must not bypass the cursor");
    constexpr qsizetype stride = 408;
    std::array<uchar, stride * 2> bytes{};
    bytes.fill(77);
    require(rows.readRows(22, 2, stride, bytes.data(), bytes.size()) && bytes[22 * 4 + 2] == 128 &&
                bytes[400] == 77 && rows.readRows(20, 2, stride, bytes.data(), bytes.size()) &&
                bytes[stride + 21 * 4 + 1] == 0 && bytes[stride + 400] == 77,
            "out-of-order row reads must copy clipped cursor rows and preserve padding");
    const auto decoded = snow_shot::image_codec::decode(snow_shot::image_codec::encodePng(rows),
                                                        snow::image::Format::png, "cursor.png");
    const auto rendered = cursor.composited(base);
    require(decoded.size() == rendered.size() && base.pixelColor(21, 21) == QColor(Qt::white),
            "row export must preserve the capture dimensions and leave base pixels clean");
    for (int y = 0; y < decoded.height(); ++y)
        for (int x = 0; x < decoded.width(); ++x)
            require(decoded.pixel(x, y) == rendered.pixel(x, y),
                    "row export must match the rendered image");
}

void premultipliedWindowPixelsSurviveSave() {
    using namespace snow_shot::presentation;
    {
        auto* lease = new SnowCaptureFrameLease;
        ++leases;
        *lease->pixels = {25, 50, 100, 128, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 255};
        const auto image = capture::imageFromFrameLease(lease, lease->pixels->data(), 16, 2, 2, 8,
                                                        SNOW_CAPTURE_PIXEL_FORMAT_BGRA8,
                                                        capture::FrameAlphaMode::Premultiplied);
        require(image.pixelColor(0, 0).red() >= 199 && image.pixelColor(0, 0).alpha() == 128,
                "ScreenCaptureKit colors must be decoded from premultiplied alpha");
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("alpha.png"));
        require(image.save(path) &&
                    QImage(path).pixelColor(0, 0).rgba() == image.pixelColor(0, 0).rgba(),
                "window PNG must preserve straight colors and alpha");
    }
    require(leases == 0, "premultiplied image lease leaked");
}
} // namespace

int main() {
    cursorRowsMatchFlatPixels();
    premultipliedWindowPixelsSurviveSave();
    using namespace snow_shot::presentation;
    using snow_shot::presentation::capture::ScreenshotApiMode;

    {
        for (const auto target :
             {DirectCaptureTarget::CurrentMonitor, DirectCaptureTarget::FocusedWindow}) {
            const bool window = target == DirectCaptureTarget::FocusedWindow;
            for (const auto apiMode : {ScreenshotApiMode::Auto, ScreenshotApiMode::Gdi,
                                       ScreenshotApiMode::Wgc, ScreenshotApiMode::Dxgi}) {
                DirectCaptureRequest request;
                request.target = target;
                request.window = 123;
                request.monitorName = QStringLiteral("device-B");
                request.apiMode = apiMode;
                const int beforeTargets = targetCaptures;
                const int beforeSnapshots = snapshots;
                const auto result = captureDirectTarget(request);
                require(result.isValid() && targetCaptures == beforeTargets + 1 &&
                            snapshots == beforeSnapshots,
                        "direct capture must acquire only the explicit native target");
                require(capturedBackend ==
                            (window ? SNOW_CAPTURE_BACKEND_AUTO
                                    : capture::nativeBackendForNormalScreenshot(apiMode)),
                        "monitor capture must forward its preference and windows must keep Auto");
                require(capturedWindow == (window ? 123 : 0),
                        "targeted capture forwarded the wrong window identity");
                require(result.identity ==
                            (window ? QStringLiteral("window:123") : QStringLiteral("stable-B")),
                        "targeted capture lost its stable identity");
                require(result.physicalBounds == (window ? QRect(-1, 0, 2, 2) : QRect(0, -1, 2, 2)),
                        "targeted capture lost its physical geometry");
                require(result.backend == (window ? SNOW_CAPTURE_BACKEND_WGC
                                                  : SNOW_CAPTURE_BACKEND_DXGI),
                        "targeted capture lost its backend kind");
                require((capturedTargetFlags & SNOW_CAPTURE_SCREENSHOT_REQUEST_INCLUDE_CURSOR) == 0,
                        "direct capture must not ask the native backend to include the cursor");
            }
        }
        require(leases == 0 && snapshots == 0, "targeted captures leaked native resources");
    }

    for (const auto target :
         {DirectCaptureTarget::CurrentMonitor, DirectCaptureTarget::FocusedWindow}) {
        const bool window = target == DirectCaptureTarget::FocusedWindow;
        const QColor cleanColor = window ? QColor(30, 20, 10, 0) : QColor(70, 70, 70, 255);
        for (const auto output : {DirectCaptureOutput::Export, DirectCaptureOutput::Image,
                                  DirectCaptureOutput::EditableDocument}) {
            for (const bool visible : {false, true}) {
                DirectCaptureRequest request;
                request.target = target;
                request.window = 123;
                request.monitorName = QStringLiteral("device-B");
                request.output = output;
                request.cursorVisible = visible;
                request.cursorSnapshot = std::make_shared<SnowCaptureCursorSnapshot>();
                request.restoreOriginalScreenColors = true;
                const int before = cursorCompositions;
                const int queries = patchQueries;
                const auto frame = captureDirectTarget(request);
                require(frame.isValid(), "cursor-policy capture failed");
                require((capturedTargetFlags &
                         SNOW_CAPTURE_SCREENSHOT_REQUEST_RESTORE_ORIGINAL_COLORS) != 0,
                        "direct capture lost the color restoration policy");
                if (output == DirectCaptureOutput::Image) {
                    const bool composite = visible;
                    require(cursorCompositions == before + int(composite) &&
                                patchQueries == queries,
                            "image output must composite natively and skip patch retention");
                    require(frame.image.pixelColor(0, 0).red() == (composite ? 212 : cleanColor.red()),
                            "image output produced the wrong cursor pixels");
                    require(frame.cursor.image.isNull(),
                            "image output must not retain a separate cursor patch");
                } else {
                    const bool retainPatch =
                        output == DirectCaptureOutput::EditableDocument || visible;
                    require(cursorCompositions == before,
                            "export/editable output must keep native frames clean");
                    require(patchQueries == queries + int(retainPatch),
                            "export/editable output must query only retained cursor patches");
                    require(frame.image.pixelColor(0, 0).red() == cleanColor.red(),
                            "export/editable output must retain a clean image");
                    require(frame.cursor.fits(frame.image) == retainPatch,
                            "cursor retention did not follow the output policy");
                    if (retainPatch) {
                        require(frame.cursor.image.pixelColor(0, 0).red() == 212,
                                "retained cursor patch lost its final pixels");
                        require(frame.cursor.canvasRect(frame.image, QRectF(0, 0, 5, 3)) ==
                                    (window ? QRectF(0, 0, 5, 3) : QRectF(0, 0, 2.5, 1.5)),
                                "cursor mapping must use the actual image dimensions");
                    }
                    if (visible) {
                        const QImage shown = frame.cursor.composited(frame.image);
                        verifyExportRows(request, shown);
                    }
                }
            }
        }
    }
    require(leases == 0 && snapshots == 0, "cursor-policy captures leaked native resources");

    {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::FocusedWindow;
        request.window = 123;
        request.output = DirectCaptureOutput::Image;
        request.cursorVisible = true;
        const auto frame = captureDirectTarget(request);
        require(frame.isValid() && frame.image.pixelColor(0, 0).alpha() == 0 &&
                    frame.image.pixelColor(1, 0).alpha() == 64 &&
                    frame.image.pixelColor(0, 1).alpha() == 128 &&
                    frame.cursor.image.isNull(),
                "focused-window transparency must survive when no cursor snapshot exists");
        const QImage decoded = snow_shot::image_codec::decode(
            snow_shot::image_codec::encodePng(frame.image), snow::image::Format::png,
            "focused-window.png");
        require(!decoded.isNull(), "focused-window PNG encoding failed");
        const std::array<int, 4> expectedAlpha{0, 64, 128, 255};
        for (int pixel = 0; pixel < 4; ++pixel)
            require(decoded.pixelColor(pixel % 2, pixel / 2).alpha() ==
                        expectedAlpha[static_cast<size_t>(pixel)],
                    "focused-window PNG lost native transparency");
        QTemporaryDir directory;
        require(directory.isValid(), "automatic-save directory could not be created");
        for (const auto format : {ScreenshotImageFileFormat::Png, ScreenshotImageFileFormat::Webp}) {
            const auto file = ScreenshotImageFileService::saveAutomatically(
                frame.image, {directory.path()}, format, QStringLiteral("window"));
            require(file.succeeded(), "focused-window automatic save failed");
            const QImage saved = snow_shot::image_codec::decodeFile(
                file.path, ScreenshotImageFileService::snowImageFormat(format));
            require(!saved.isNull(), "focused-window saved image could not be decoded");
            for (int pixel = 0; pixel < 4; ++pixel)
                require(saved.pixelColor(pixel % 2, pixel / 2).alpha() ==
                            expectedAlpha[static_cast<size_t>(pixel)],
                        "focused-window automatic save lost native transparency");
        }
    }
    require(leases == 0 && snapshots == 0, "focused-window save leaked native resources");

    for (int failure = 0; failure < 4; ++failure) {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::CurrentMonitor;
        request.monitorName = QStringLiteral("device-B");
        request.output = DirectCaptureOutput::EditableDocument;
        request.cursorVisible = true;
        if (failure != 0)
            request.cursorSnapshot = std::make_shared<SnowCaptureCursorSnapshot>();
        if (failure == 1)
            request.cursorSnapshot->red = 0;
        failPatch = failure == 2;
        invalidPatch = failure == 3;
        const auto frame = captureDirectTarget(request);
        require(frame.isValid() && frame.image.pixelColor(0, 0).red() == 70 &&
                    frame.cursor.image.isNull(),
                "absent, hidden, failed and invalid cursors must preserve a clean capture");
    }
    failPatch = invalidPatch = false;
    require(leases == 0 && snapshots == 0, "cursor failure captures leaked native resources");

    {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::CurrentMonitor;
        const int before = targetCaptures;
        require(!captureDirectTarget(request).isValid() && targetCaptures == before,
                "a monitor capture without an identity must fail before native acquisition");
        DirectCaptureRequest missingMonitor;
        missingMonitor.monitorName = QStringLiteral("disconnected-device");
        const auto missing = captureDirectTarget(missingMonitor);
        require(!missing.isValid() && missing.failure.detail == QStringLiteral("fixture capture failure"),
                "missing target monitor must surface the native failure");
        require(leases == 0 && snapshots == 0, "missing monitor leaked native resources");
    }

    for (bool* failure : {&failTarget, &failDisplayInfo, &failDisplayRetain}) {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::CurrentMonitor;
        request.monitorName = QStringLiteral("device-B");
        *failure = true;
        const auto frame = captureDirectTarget(request);
        *failure = false;
        require(!frame.isValid(), "failed monitor acquisition was accepted");
        require(leases == 0 && snapshots == 0, "failed monitor capture leaked native resources");
    }
    for (bool* failure : {&failWindow, &failWindowInfo, &failWindowRetain}) {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::FocusedWindow;
        request.window = 123;
        *failure = true;
        const auto frame = captureDirectTarget(request);
        *failure = false;
        require(!frame.isValid(), "failed window acquisition was accepted");
        require(leases == 0 && snapshots == 0, "failed window capture leaked native resources");
    }
    {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::FocusedWindow;
        request.window = 123;
        failWindow = true;
        errorStatus = SNOW_CAPTURE_ERROR_BLOCKING_FIRST_FRAME_TIMEOUT;
        const auto timedOut = captureDirectTarget(request);
        require(!timedOut.isValid() && timedOut.failure.silent(),
                "blocking timeout status must survive native focused-window acquisition");
        errorStatus = SNOW_CAPTURE_ERROR_FIRST_FRAME_TIMEOUT;
        require(!captureDirectTarget(request).failure.silent(),
                "ordinary timeout must preserve normal direct-capture error reporting");
        errorStatus = SNOW_CAPTURE_ERROR_OTHER;
        failWindow = false;
    }

    {
        DirectCaptureRequest budgeted;
        budgeted.target = DirectCaptureTarget::FocusedWindow;
        budgeted.window = 123;
        int admissionCalls = 0;
        budgeted.admitRaster = [&](QSize size) {
            require(snapshots == 0 && leases == 0,
                    "raster budget must precede pixel allocation");
            ++admissionCalls;
            return size == QSize(2, 2);
        };
        require(captureDirectTarget(budgeted).isValid() && admissionCalls == 1,
                "exact native target dimensions must be admitted before capture");
        growTarget = fallbackAfterDenial = true;
        admissionCalls = 0;
        const auto rejected = captureDirectTarget(budgeted);
        require(!rejected.isValid() &&
                    rejected.failure.detail == QStringLiteral("resource_limit") &&
                    admissionCalls == 2 && leases == 0 && snapshots == 0,
                "native size drift must reject before allocation and remain sticky for fallback");
        growTarget = fallbackAfterDenial = false;
        budgeted.admitRaster = [](QSize) -> bool { throw 1; };
        const auto exception = captureDirectTarget(budgeted);
        require(!exception.isValid() &&
                    exception.failure.detail == QStringLiteral("resource_limit"),
                "admission exceptions must reject capture without crossing the C ABI");
        budgeted.admitRaster = [](QSize) { return false; };
        require(captureDirectTarget(budgeted).failure.detail == QStringLiteral("resource_limit") &&
                    leases == 0 && snapshots == 0,
                "initial admission rejection must release all native resources");
    }

#ifdef Q_OS_MACOS
    {
        DirectCaptureRequest request;
        request.target = DirectCaptureTarget::CurrentMonitor;
        request.monitorName = QStringLiteral("display:2");
        const auto frame = captureDirectTarget(request);
        require(frame.isValid() && frame.logicalBounds == QRect(0, 0, 2, 2),
                "macOS display identity and logical geometry must come from capture metadata");
    }
#endif
    require(leases == 0 && snapshots == 0,
            "direct capture tests leaked native resources at exit");
    return 0;
}
