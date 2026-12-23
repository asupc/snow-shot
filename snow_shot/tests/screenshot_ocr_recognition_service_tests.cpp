#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotocrrecognitionservice.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QObject>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <vector>

namespace {
constexpr int kRecognitionTimeoutMs = 30'000;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool waitUntil(const std::function<bool()>& condition, int timeoutMs) {
    if (condition())
        return true;
    QEventLoop loop;
    QTimer poll;
    QTimer timeout;
    poll.setInterval(5);
    timeout.setSingleShot(true);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&]() {
        if (condition())
            loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start();
    timeout.start(timeoutMs);
    loop.exec();
    return condition();
}

QString workerExecutable() {
    QString executable = QStringLiteral(SNOW_TEST_OCR_EXECUTABLE);
    for (const QString& argument : QCoreApplication::arguments()) {
        if (argument.startsWith(QStringLiteral("--worker=")))
            executable = QFileInfo(argument.mid(9)).absoluteFilePath();
    }
    return executable;
}

QString stagedAssetRoot() {
    const QStringList candidates{
        QDir(QFileInfo(workerExecutable()).absolutePath()).filePath(QStringLiteral("assets/ocr")),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("assets/ocr")),
    };
    for (const QString& candidate : candidates) {
        if (QFileInfo::exists(QDir(candidate).filePath(QStringLiteral("asset-manifest.json"))))
            return candidate;
    }
    require(false, "the staged offline OCR assets were not found");
    return {};
}

QString stagedModelDirectory() {
    const QDir root(stagedAssetRoot());
    const QString small = root.filePath(QStringLiteral("models/ppocrv6-small-463ea9f"));
    const QString paragraph = root.filePath(QStringLiteral("models/line2para-1-2-956253e"));
    require(QFileInfo(
                QDir(paragraph).filePath(QStringLiteral("line2para_1_2-epoch12-signed-1.625.onnx")))
                .isFile(),
            "the staged paragraph model must exist");
    require(QFileInfo(QDir(small).filePath(QStringLiteral("PP-OCRv6_det_small.onnx"))).isFile(),
            "the staged Small detector must exist");
    return small;
}

ScreenshotOcrRecognitionService::Options explicitOptions(bool paragraph = false) {
    const QString runtime = workerExecutable();
    require(QFileInfo(runtime).isFile(), "the OCR worker executable must be staged");
    const QDir models(stagedModelDirectory());
    ScreenshotOcrRecognitionService::Options options;
    options.processPath = runtime;
    if (paragraph) {
        options.paragraphModelPath =
            QDir(stagedAssetRoot())
                .filePath(QStringLiteral("models/line2para-1-2-956253e/"
                                         "line2para_1_2-epoch12-signed-1.625.onnx"));
    } else {
        options.detectorModelPath = models.filePath(QStringLiteral("PP-OCRv6_det_small.onnx"));
        options.recognizerModelPath = models.filePath(QStringLiteral("PP-OCRv6_rec_small.onnx"));
        options.dictionaryPath = models.filePath(QStringLiteral("ppocrv6_dict.txt"));
    }
    return options;
}

QImage whiteImage(int width = 48, int height = 48) {
    QImage image(width, height, QImage::Format_RGBA8888);
    image.fill(Qt::white);
    return image;
}

ScreenshotOcrRecognitionResult
recognize(ScreenshotOcrRecognitionService& service, QObject* receiver, const QImage& image,
          ScreenshotOcrRequestPriority priority = ScreenshotOcrRequestPriority::Interactive) {
    ScreenshotOcrRequest request;
    request.image = image;
    request.canvasRect = QRectF(QPointF(), QSizeF(image.size()));
    request.priority = priority;
    ScreenshotOcrRecognitionResult output;
    bool completed = false;
    const auto token =
        service.recognize(std::move(request), receiver, [&](ScreenshotOcrRecognitionResult result) {
            output = std::move(result);
            completed = true;
        });
    require(token != 0, "a valid OCR request should be accepted");
    require(waitUntil([&] { return completed; }, kRecognitionTimeoutMs),
            "OCR recognition should complete");
    return output;
}

std::shared_ptr<ScreenshotOcrPresentation> renderPresentation(const QRectF& canvasRect) {
    auto presentation = std::make_shared<ScreenshotOcrPresentation>();
    presentation->selection = canvasRect.toAlignedRect();
    ScreenshotOcrLine line;
    line.text = QStringLiteral("OCR");
    line.quad = QPolygonF({
        QPointF(canvasRect.left() + 8.0, canvasRect.top() + 8.0),
        QPointF(canvasRect.right() - 8.0, canvasRect.top() + 8.0),
        QPointF(canvasRect.right() - 8.0, canvasRect.bottom() - 8.0),
        QPointF(canvasRect.left() + 8.0, canvasRect.bottom() - 8.0),
    });
    presentation->lines.push_back(std::move(line));
    presentation->prepareForRendering();
    return presentation;
}

void recognitionStartsOnDemandAndWorkerRetiresWhenIdle() {
    ScreenshotOcrRecognitionService service(explicitOptions());
    require(service.modelFilesReady(), "explicit local OCR assets should be ready");
    require(service.processId() == 0 && service.liveWorkerCount() == 0,
            "constructing the service should not start a worker");

    QObject receiver;
    const auto first = recognize(service, &receiver, whiteImage());
    require(first.error.isEmpty() && first.presentation != nullptr,
            "local OCR should return a presentation");
    require(
        waitUntil([&] { return service.processId() == 0 && service.liveWorkerCount() == 0; }, 5000),
        "the worker should exit after the queue becomes idle");

    const auto second = recognize(service, &receiver, whiteImage(40, 40));
    require(second.error.isEmpty() && second.presentation != nullptr,
            "a later request should start a fresh worker and succeed");
    require(waitUntil([&] { return service.processId() == 0; }, 5000),
            "the replacement worker should also retire when idle");
}

void queuedRequestsCompleteOnceAndInSubmissionOrder() {
    ScreenshotOcrRecognitionService service(explicitOptions());
    QObject receiver;
    QImage image = whiteImage();
    std::vector<int> order;
    int completions = 0;
    std::vector<ScreenshotOcrRecognitionPort::RequestToken> tokens;
    for (int index = 0; index < 3; ++index) {
        ScreenshotOcrRequest request;
        request.image = image;
        request.canvasRect = QRectF(QPointF(), QSizeF(image.size()));
        request.priority = index == 1 ? ScreenshotOcrRequestPriority::Prefetch
                                      : ScreenshotOcrRequestPriority::Interactive;
        tokens.push_back(service.recognize(
            std::move(request), &receiver, [&, index](ScreenshotOcrRecognitionResult result) {
                require(result.error.isEmpty() && result.presentation != nullptr,
                        "queued OCR request should succeed");
                order.push_back(index);
                ++completions;
            }));
    }
    require(std::all_of(tokens.cbegin(), tokens.cend(), [](auto token) { return token != 0; }),
            "queued OCR requests should be admitted");
    require(waitUntil([&] { return completions == 3; }, kRecognitionTimeoutMs),
            "all queued OCR requests should complete");
    require(order == std::vector<int>({0, 1, 2}),
            "OCR completion callbacks should preserve submission order");
    require(waitUntil([&] { return service.processId() == 0 && !service.storageBusy(); }, 5000),
            "the service should become idle after draining its queue");
}

void cancellationAndReceiverDestructionSuppressCallbacks() {
    ScreenshotOcrRecognitionService service(explicitOptions());
    bool callback = false;

    QObject receiver;
    ScreenshotOcrRequest request;
    request.image = whiteImage();
    request.canvasRect = QRectF(QPointF(), QSizeF(request.image.size()));
    const auto cancelled = service.recognize(
        std::move(request), &receiver, [&](ScreenshotOcrRecognitionResult) { callback = true; });
    require(cancelled != 0, "the cancellable request should be accepted");
    service.cancel(cancelled);
    require(waitUntil([&] { return !service.storageBusy() && service.processId() == 0; }, 5000),
            "cancelling a queued request should return the service to idle");
    require(!callback, "a cancelled queued request must not publish a result");

    auto destroyedReceiver = std::make_unique<QObject>();
    ScreenshotOcrRequest destroyedRequest;
    destroyedRequest.image = whiteImage();
    destroyedRequest.canvasRect = QRectF(QPointF(), QSizeF(destroyedRequest.image.size()));
    const auto token = service.recognize(std::move(destroyedRequest), destroyedReceiver.get(),
                                         [&](ScreenshotOcrRecognitionResult) { callback = true; });
    require(token != 0, "the receiver-bound request should be accepted");
    destroyedReceiver.reset();
    require(waitUntil([&] { return !service.storageBusy(); }, 5000),
            "destroying a receiver should release its queued request");
    require(!callback, "a request with a destroyed receiver must not publish a result");
}

void invalidLocalModelsFailRequestsWithoutBreakingReadiness() {
    QTemporaryDir directory;
    require(directory.isValid(), "temporary invalid-model directory should exist");
    ScreenshotOcrRecognitionService::Options options;
    options.processPath = workerExecutable();
    options.detectorModelPath = QDir(directory.path()).filePath(QStringLiteral("det.onnx"));
    options.recognizerModelPath = QDir(directory.path()).filePath(QStringLiteral("rec.onnx"));
    options.dictionaryPath = QDir(directory.path()).filePath(QStringLiteral("dict.txt"));
    for (const QString& path :
         {options.detectorModelPath, options.recognizerModelPath, options.dictionaryPath}) {
        QFile file(path);
        require(file.open(QIODevice::WriteOnly), "invalid OCR model fixture should be writable");
        require(file.write("invalid model") > 0, "invalid OCR model fixture should be written");
    }

    ScreenshotOcrRecognitionService service(options);
    QObject receiver;
    const auto first = recognize(service, &receiver, whiteImage());
    require(!first.error.isEmpty(), "invalid local models should fail the recognition request");
    require(service.assetStatus().phase != ScreenshotOcrAssetPhase::Failed,
            "model initialization failures should not mark packaged assets corrupt");
    require(waitUntil([&] { return service.processId() == 0; }, 5000),
            "the failed worker should retire before retry");
    const auto second = recognize(service, &receiver, whiteImage());
    require(!second.error.isEmpty(), "a retry should report the same local model failure");
}

void renderOnlyWorkNeedsNoWorker() {
    ScreenshotOcrRecognitionService service;
    QObject receiver;
    const QImage image = whiteImage(96, 64);
    const QRectF canvasRect(QPointF(-32, 17), QSizeF(image.size()));
    ScreenshotOcrRequest request;
    request.image = image;
    request.canvasRect = canvasRect;
    request.presentation = renderPresentation(canvasRect);
    request.backgroundColor = QColor(30, 40, 50);

    ScreenshotOcrRecognitionResult output;
    bool completed = false;
    const auto token =
        service.render(std::move(request), &receiver, [&](ScreenshotOcrRecognitionResult result) {
            output = std::move(result);
            completed = true;
        });
    require(token != 0, "a render-only request should be accepted");
    require(waitUntil([&] { return completed; }, 5000),
            "render-only work should complete without a worker");
    require(output.error.isEmpty() && !output.filteredImage.isNull() &&
                output.filteredImageCanvasRect.isValid() && !service.processId(),
            "render-only work should return filtered local image data without starting OCR");
}

void paragraphGroupingUsesOnlyTheParagraphModel() {
    ScreenshotOcrRecognitionService service(explicitOptions(true));
    require(!service.modelFilesReady() && service.processId() == 0,
            "paragraph assets should not report recognition readiness or start a worker");
    QObject receiver;
    QImage image(160, 100, QImage::Format_ARGB32);
    image.fill(Qt::white);
    ScreenshotOcrParagraphRequest request{image,
                                          QRectF(-50, -30, 80, 50),
                                          {{{-45, -25}, {20, -25}, {20, -20}, {-45, -20}},
                                           {{-45, -17}, {20, -17}, {20, -12}, {-45, -12}},
                                           {{-45, 5}, {20, 5}, {20, 10}, {-45, 10}}}};
    ScreenshotOcrParagraphResult output;
    bool completed = false;
    const auto token = service.groupParagraphs(std::move(request), &receiver,
                                               [&](ScreenshotOcrParagraphResult result) {
                                                   output = std::move(result);
                                                   completed = true;
                                               });
    require(token != 0, "a paragraph grouping request should be accepted");
    require(waitUntil([&] { return completed; }, kRecognitionTimeoutMs),
            "paragraph grouping should complete");
    require(output.error.isEmpty(), "paragraph grouping should use the verified local model");
    QVector<int> indices;
    for (const auto& group : output.groups)
        indices += group;
    std::sort(indices.begin(), indices.end());
    require(indices == QVector<int>({0, 1, 2}),
            "paragraph grouping should return a complete index partition");
    require(!service.modelFilesReady(), "grouping must not prepare recognition models");
    require(waitUntil([&] { return service.processId() == 0; }, 5000),
            "the paragraph worker should retire when idle");
}

void offlineAssetManagerDrivesRecognition() {
    ScreenshotOcrRecognitionService::Options options;
    options.offlineRoot = stagedAssetRoot();
    ScreenshotOcrRecognitionService service(options);
    QObject receiver;
    const auto output = recognize(service, &receiver, whiteImage());
    require(output.error.isEmpty() && output.presentation != nullptr,
            "offline resolved assets should drive local recognition");
    require(service.assetStatus().phase == ScreenshotOcrAssetPhase::ReadyOffline,
            "offline recognition should report ReadyOffline");
    require(waitUntil([&] { return service.processId() == 0; }, 5000),
            "offline recognition should retire its worker");
}

void storageRelocationPreservesServiceIdentity() {
    ScreenshotOcrRecognitionService service(explicitOptions());
    QObject receiver;
    require(recognize(service, &receiver, whiteImage()).error.isEmpty(),
            "recognition before relocation should succeed");
    service.suspendStorage();
    service.drainStorage();
    require(service.processId() == 0 && !service.storageBusy(),
            "suspending OCR should drain storage and workers");
    service.resumeStorage();
    require(service.modelFilesReady(), "resuming OCR should use the retained local options");
    const auto output = recognize(service, &receiver, whiteImage());
    require(output.error.isEmpty() && output.presentation != nullptr,
            "recognition after relocation should succeed");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    if (application.arguments().contains(QStringLiteral("--process-lifecycle"))) {
        recognitionStartsOnDemandAndWorkerRetiresWhenIdle();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--storage-relocation-only"))) {
        storageRelocationPreservesServiceIdentity();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--managed-runtime-only"))) {
        offlineAssetManagerDrivesRecognition();
        return 0;
    }

    recognitionStartsOnDemandAndWorkerRetiresWhenIdle();
    queuedRequestsCompleteOnceAndInSubmissionOrder();
    cancellationAndReceiverDestructionSuppressCallbacks();
    invalidLocalModelsFailRequestsWithoutBreakingReadiness();
    renderOnlyWorkNeedsNoWorker();
    paragraphGroupingUsesOnlyTheParagraphModel();
    offlineAssetManagerDrivesRecognition();
    storageRelocationPreservesServiceIdentity();
    return 0;
}