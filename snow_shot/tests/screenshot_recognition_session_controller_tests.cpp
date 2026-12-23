#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotrecognitionmode.h"
#include "snow_shot/presentation/screenshotrecognitionresults.h"
#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include "snow_shot/storage/applicationstorage.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using Mode = ScreenshotRecognitionSessionController::Mode;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool waitUntil(const std::function<bool()>& condition, int timeoutMs = 5000) {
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

QImage whiteImage(int width = 80, int height = 60) {
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    return image;
}

QStringList statusMessages(const std::vector<std::pair<QString, bool>>& messages, bool error) {
    QStringList result;
    for (const auto& [message, isError] : messages)
        if (isError == error)
            result.push_back(message);
    return result;
}

ScreenshotOcrRecognitionResult recognitionResult(const QRectF& canvasRect,
                                                 const QString& text = QStringLiteral("Local OCR")) {
    ScreenshotOcrRecognitionResult result;
    auto presentation = std::make_shared<ScreenshotOcrPresentation>();
    presentation->selection = canvasRect.toAlignedRect();
    ScreenshotOcrLine line;
    line.text = text;
    line.confidence = 0.98;
    line.quad = QPolygonF{
        QPointF(canvasRect.left() + 4.0, canvasRect.top() + 4.0),
        QPointF(canvasRect.right() - 4.0, canvasRect.top() + 4.0),
        QPointF(canvasRect.right() - 4.0, canvasRect.top() + 24.0),
        QPointF(canvasRect.left() + 4.0, canvasRect.top() + 24.0),
    };
    presentation->lines.push_back(std::move(line));
    presentation->prepareForRendering();
    result.presentation = std::move(presentation);
    return result;
}

class FakeOcrPort final : public ScreenshotOcrRecognitionPort {
  public:
    struct Request {
        RequestToken token = 0;
        ScreenshotOcrRequest request;
        QObject* receiver = nullptr;
        Completion completion;
    };

    RequestToken recognize(ScreenshotOcrRequest request, QObject* receiver,
                           Completion completion) override {
        const RequestToken token = ++nextToken;
        requests.push_back({token, request, receiver, completion});
        if (!hold)
            QTimer::singleShot(0, receiver,
                               [complete = std::move(completion), fail = failNext,
                                canvasRect = request.canvasRect]() mutable {
                                   complete(fail ? failedResult()
                                                 : recognitionResult(canvasRect));
                               });
        return token;
    }
    void cancel(RequestToken token) override { cancelled.push_back(token); }
    bool reprioritize(RequestToken, ScreenshotOcrRequestPriority) override { return true; }

    static ScreenshotOcrRecognitionResult failedResult() {
        ScreenshotOcrRecognitionResult result;
        result.error = QStringLiteral("Text recognition failed");
        return result;
    }

    int nextToken = 0;
    bool hold = false;
    bool failNext = false;
    std::vector<Request> requests;
    std::vector<RequestToken> cancelled;
};

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
class FakeQrPort final : public ScreenshotQrRecognitionPort {
  public:
    using Request = std::pair<RequestToken, QImage>;
    RequestToken recognize(QImage image, QObject* receiver, Completion completion,
                           ScreenshotQrRecognitionMode) override {
        const RequestToken token = ++nextToken;
        requests.emplace_back(token, image);
        QTimer::singleShot(0, receiver,
                           [complete = std::move(completion), contents = contentsToReturn]() mutable {
                               ScreenshotQrRecognitionResult result;
                               result.contents = contents;
                               complete(std::move(result));
                           });
        return token;
    }
    void cancel(RequestToken token) override { cancelled.push_back(token); }

    int nextToken = 0;
    QStringList contentsToReturn{QStringLiteral("https://example.test/qr")};
    std::vector<Request> requests;
    std::vector<RequestToken> cancelled;
};
#endif

void textRecognitionCompletesCachesAndRetiresTheRequest() {
    FakeOcrPort ocr;
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    ScreenshotRecognitionSessionController session(&ocr, nullptr, actions);
    const QImage image = whiteImage();
    session.setTarget({QStringLiteral("text-cache"), image, QRectF(0, 0, 80, 60)});
    session.activate(Mode::Text);
    require(ocr.requests.size() == 1, "activating text mode should enqueue local OCR");
    require(waitUntil([&] { return !session.busy() && session.hasTextResult(); }),
            "local OCR should complete without a content window");
    require(session.workflowResult().value(QStringLiteral("text")) ==
                QStringLiteral("Local OCR"),
            "the text session should publish the recognized text");
    require(session.workflowResult().value(QStringLiteral("lines")).toArray().size() == 1,
            "the text session should publish recognized line layout");

    session.deactivate();
    session.setTarget({QStringLiteral("text-cache"), image, QRectF(0, 0, 80, 60)});
    session.activate(Mode::Text);
    require(waitUntil([&] { return !session.busy() && session.hasTextResult(); }),
            "cached OCR activation should complete immediately");
    require(ocr.requests.size() == 1,
            "reactivating the same target should reuse its cached text result");
}

void recognitionFailureReportsStatusAndRetrySucceeds() {
    FakeOcrPort ocr;
    ocr.failNext = true;
    std::vector<std::pair<QString, bool>> statuses;
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    actions.showStatus = [&](const QString& message, bool error) {
        statuses.emplace_back(message, error);
    };
    ScreenshotRecognitionSessionController session(&ocr, nullptr, actions);
    const QImage image = whiteImage();
    session.setTarget({QStringLiteral("text-retry"), image, QRectF(0, 0, 80, 60)});
    session.activate(Mode::Text);
    require(waitUntil([&] { return !session.busy(); }),
            "a failed OCR request should settle the busy state");
    require(!statusMessages(statuses, true).isEmpty(),
            "a failed OCR request should display an error");
    require(!session.hasTextResult(), "a failed OCR request should not publish a result");

    ocr.failNext = false;
    session.retryRecognition();
    require(waitUntil([&] { return !session.busy() && session.hasTextResult(); }),
            "retrying a failed OCR request should succeed");
    require(ocr.requests.size() == 2, "retry should submit a fresh OCR request");
}

void deactivationCancelsPendingRecognition() {
    FakeOcrPort ocr;
    ocr.hold = true;
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    ScreenshotRecognitionSessionController session(&ocr, nullptr, actions);
    session.setTarget(
        {QStringLiteral("text-cancel"), whiteImage(), QRectF(0, 0, 80, 60)});
    session.activate(Mode::Text);
    require(ocr.requests.size() == 1, "the pending OCR request should be tracked");
    session.deactivate();
    require(!session.busy() && !session.active(),
            "deactivation should drop the pending OCR request");
    require(ocr.cancelled == std::vector<ScreenshotOcrRecognitionPort::RequestToken>{
                                ocr.requests.front().token},
            "deactivation should cancel the active OCR token");
}

void deactivationNotifiesOnlyOnStateTransitions() {
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    int visualExits = 0;
    int modeExits = 0;
    actions.setRecognitionVisualState = [&](bool active) { visualExits += !active; };
    actions.setActiveMode = [&](int mode) { modeExits += mode == -1; };
    ScreenshotRecognitionSessionController session(nullptr, nullptr, actions);
    const QImage image = whiteImage(32, 32);
    session.setTarget({QStringLiteral("deactivation"), image, QRectF(0, 0, 32, 32)});
    ScreenshotRecognitionResults results;
    results.key = QStringLiteral("deactivation");
    results.qr = ScreenshotQrRecognitionResult{{QStringLiteral("Cached QR")}, {}, {}};
    session.seedRecognitionResults(results);

    for (int cycle = 1; cycle <= 2; ++cycle) {
        session.activate(Mode::Qr);
        session.deactivate();
        require(!session.active() && visualExits == cycle && modeExits == cycle,
                "leaving an active session should notify the host exactly once");
        session.deactivate();
        session.deactivate();
        require(visualExits == cycle && modeExits == cycle,
                "repeated deactivation should not repeat host notifications");
    }
}

void headlessTextEditingAndQrResultsRemainAvailable() {
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    ScreenshotRecognitionSessionController session(nullptr, nullptr, actions);
    const QImage image = whiteImage();
    const QRectF canvasRect(0, 0, 80, 60);
    session.setTarget({QStringLiteral("headless"), image, canvasRect});
    ScreenshotRecognitionResults results;
    results.key = QStringLiteral("headless");
    results.text = recognitionResult(canvasRect);
    results.qr = ScreenshotQrRecognitionResult{{QStringLiteral("payload")}, {}, {}};
    session.seedRecognitionResults(results);

    session.activate(Mode::Text);
    require(session.workflowResult().value(QStringLiteral("text")) ==
                QStringLiteral("Local OCR") &&
                session.workflowResult().value(QStringLiteral("lines")).toArray().size() == 1,
            "headless text results should expose both text and layout");
    require(session.editWorkflow({{QStringLiteral("action"), QStringLiteral("set_text")},
                                  {QStringLiteral("text"), QStringLiteral("Edited OCR")}}),
            "headless text editing should be accepted");
    require(session.workflowResult().value(QStringLiteral("text")) ==
                QStringLiteral("Edited OCR"),
            "headless text edits should be reflected in workflow output");

    session.activate(Mode::Qr);
    require(session.workflowResult().value(QStringLiteral("kind")) == QStringLiteral("qr") &&
                session.workflowResult().value(QStringLiteral("contents")).toArray() ==
                    QJsonArray{QStringLiteral("payload")},
            "headless QR results should remain available without a widget");
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
void qrRecognitionCompletesAndCachesContents() {
    FakeQrPort qr;
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    ScreenshotRecognitionSessionController session(nullptr, &qr, actions);
    const QImage image = whiteImage();
    session.setTarget({QStringLiteral("qr-cache"), image, QRectF(0, 0, 80, 60)});
    session.activate(Mode::Qr);
    require(qr.requests.size() == 1, "activating QR mode should enqueue local recognition");
    require(waitUntil([&] { return !session.busy() && session.qrModeActive(); }),
            "local QR recognition should complete");
    require(session.workflowResult().value(QStringLiteral("contents")).toArray() ==
                QJsonArray{QStringLiteral("https://example.test/qr")},
            "QR recognition should publish decoded contents");

    session.deactivate();
    session.setTarget({QStringLiteral("qr-cache"), image, QRectF(0, 0, 80, 60)});
    session.activate(Mode::Qr);
    require(waitUntil([&] { return !session.busy(); }),
            "cached QR activation should settle");
    require(qr.requests.size() == 1, "reactivating the same QR target should use its cache");
}
#endif
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QTemporaryDir storageRoot;
    require(storageRoot.isValid(), "the recognition test storage should be isolated");
    snow_shot::storage::StorageInitializationOptions storageOptions{
        storageRoot.path(), storageRoot.path(), 60'000};
    storageOptions.isolateAuxiliaryStorage = true;
    require(snow_shot::storage::ApplicationStorage::instance().initialize(storageOptions).success,
            "the recognition test storage should initialize");
    const auto shutdownStorage = qScopeGuard(
        [] { snow_shot::storage::ApplicationStorage::instance().shutdown(); });
    if (application.arguments().contains(QStringLiteral("--ocr-defaults-only"))) {
        headlessTextEditingAndQrResultsRemainAvailable();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--content-attachment-only"))) {
        deactivationNotifiesOnlyOnStateTransitions();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--notification-lifetime-only"))) {
        deactivationCancelsPendingRecognition();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--original-image-only"))) {
        headlessTextEditingAndQrResultsRemainAvailable();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--asset-prompts-only"))) {
        textRecognitionCompletesCachesAndRetiresTheRequest();
        return 0;
    }

    textRecognitionCompletesCachesAndRetiresTheRequest();
    recognitionFailureReportsStatusAndRetrySucceeds();
    deactivationCancelsPendingRecognition();
    deactivationNotifiesOnlyOnStateTransitions();
    headlessTextEditingAndQrResultsRemainAvailable();
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    qrRecognitionCompletesAndCachesContents();
#endif
    return 0;
}