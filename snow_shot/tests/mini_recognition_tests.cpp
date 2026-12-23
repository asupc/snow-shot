#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotpinnedwindow.h"
#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include "snow_shot/presentation/screenshottoolpalette.h"
#include "snow_shot/storage/applicationstorage.h"

#include <QApplication>
#include <QDataStream>
#include <QDir>
#include <QMimeData>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

class LocalTextRecognition final : public ScreenshotOcrRecognitionPort {
  public:
    int requests = 0;
    RequestToken recognize(ScreenshotOcrRequest request, QObject*, Completion completion) override {
        ++requests;
        auto presentation = std::make_shared<ScreenshotOcrPresentation>();
        presentation->selection = request.canvasRect.toAlignedRect();
        ScreenshotOcrLine line;
        line.text = QStringLiteral("Recognized locally");
        line.confidence = 0.99;
        line.quad = QPolygonF{QPointF(0, 0), QPointF(100, 0), QPointF(100, 20), QPointF(0, 20)};
        presentation->lines.append(line);
        presentation->prepareForRendering();
        completion(ScreenshotOcrRecognitionResult{presentation});
        return static_cast<RequestToken>(requests);
    }
    void cancel(RequestToken) override {}
    bool reprioritize(RequestToken, ScreenshotOcrRequestPriority) override {
        return true;
    }
};

class QrRecognitionProbe final : public ScreenshotQrRecognitionPort {
  public:
    int requests = 0;
    int cancellations = 0;

    RequestToken recognize(QImage, QObject*, Completion, ScreenshotQrRecognitionMode) override {
        return static_cast<RequestToken>(++requests);
    }
    void cancel(RequestToken) override {
        ++cancellations;
    }
};

void manualRecognitionWithoutRemoteProviders() {
    LocalTextRecognition recognition;
    ScreenshotRecognitionSessionActions actions;
    actions.ensureContent = []() -> ScreenshotRecognitionWindow* { return nullptr; };
    ScreenshotRecognitionSessionController session(&recognition, nullptr, actions);
    QImage image(120, 40, QImage::Format_ARGB32);
    image.fill(Qt::white);
    session.setTarget({QStringLiteral("mini-manual-text"), image, QRectF(0, 0, 120, 40)});
    require(recognition.requests == 0, "creating a text session must not start recognition");
    using Mode = ScreenshotRecognitionSessionController::Mode;
    session.activate(Mode::Qr);
    require(!session.active() && recognition.requests == 0,
            "Mini must reject QR activation without dispatching providers");
    session.activate(Mode::Text);
    require(session.hasTextResult() && recognition.requests == 1,
            "manual Mini text recognition must work without QR or API providers");
    require(session.workflowResult().value(QStringLiteral("text")).toString() ==
                QStringLiteral("Recognized locally"),
            "manual OCR must expose recognized text");
    const auto fileSnapshot = session.fileExportSnapshot();
    require(fileSnapshot && fileSnapshot->kind == ScreenshotRecognitionFileKind::Text &&
                fileSnapshot->source == QStringLiteral("Recognized locally"),
            "Mini text recognition must expose plain text file export");
    const auto copied = session.recognitionClipboardMimeData();
    require(copied && copied->text() == QStringLiteral("Recognized locally"),
            "Mini manual OCR must preserve plain text clipboard export");
    require(session.editWorkflow({{QStringLiteral("action"), QStringLiteral("set_text")},
                                  {QStringLiteral("text"), QStringLiteral("Edited locally")}}),
            "Mini recognized text must remain editable");
    require(session.workflowResult().value(QStringLiteral("text")).toString() ==
                QStringLiteral("Edited locally"),
            "edited Mini OCR text must remain exportable");
    const auto results = session.cachedRecognitionResults();
    require(results.text.has_value() && !results.qr,
            "Mini cached results must retain only local text recognition");
}

void removedProvidersAndCachesDoNotParticipateInTextSessions() {
    LocalTextRecognition recognition;
    QrRecognitionProbe qr;
    ScreenshotRecognitionSessionController session(&recognition, &qr, {});
    QImage image(120, 40, QImage::Format_ARGB32);
    image.fill(Qt::white);
    const QString key = QStringLiteral("mini-legacy-recognition");
    session.setTarget({key, image, QRectF(0, 0, 120, 40)});
    ScreenshotRecognitionResults legacy;
    legacy.key = key;
    legacy.qr.emplace().contents = {QStringLiteral("qr")};
    session.seedRecognitionResults(legacy);
    require(session.cachedRecognitionResults().isEmpty() && !session.fileExportSnapshot(),
            "Mini must discard imported QR results");
    using Mode = ScreenshotRecognitionSessionController::Mode;
    session.activate(Mode::Text);
    session.activate(Mode::Qr);
    require(session.active() && session.mode() == Mode::Text && !session.busy(Mode::Qr),
            "unavailable QR mode must preserve an active Mini text session");
    session.cancelWorkflow();
    session.invalidate();
    require(recognition.requests == 1 && qr.requests == 0 && qr.cancellations == 0,
            "Mini must never dispatch or cancel requests to an injected disabled QR provider");
}

void removedRecognitionViewsRemainUnavailable() {
    ScreenshotRecognitionWindow window(
        {}, nullptr, ScreenshotRecognitionWindow::PresentationMode::EmbeddedChild);
    window.showQrContents({QStringLiteral("https://example.invalid")});
    window.showQrContents({QStringLiteral("x^2")}, false);
    require(window.findChild<QWidget*>(QStringLiteral("snowShotRecognizedTable")) == nullptr &&
                window.findChild<QWidget*>(QStringLiteral("screenshotImageConversionView")) ==
                    nullptr &&
                window.findChild<QWidget*>(QStringLiteral("screenshotQrContents")) == nullptr,
            "Mini shared recognition window must not construct removed recognition views");
}

void legacyPinPayloadsRetainOnlySupportedRecognition() {
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_11);
    const QString text = QStringLiteral("Legacy local text");
    const QPolygonF quad{QPointF(0, 0), QPointF(100, 0), QPointF(100, 20), QPointF(0, 20)};
    const QRect selection(0, 0, 120, 40);
    stream << QStringLiteral("legacy-pin") << quint8(1) << quint8(1);
    stream << QString() << selection << qint64(1);
    stream << text << qreal(0.99) << quad << quint8(0);
    stream << QStringList{QStringLiteral("Unavailable QR")} << QString();
    require(stream.status() == QDataStream::Ok, "prepare a legacy pin recognition payload");
    const auto results = ScreenshotPinnedWindow::decodeRecognitionSnapshot(bytes);
    require(results.key == QStringLiteral("legacy-pin") && results.text &&
                results.text->presentation && !results.text->presentation->lines.isEmpty() &&
                results.text->presentation->lines.front().text == text && !results.qr,
            "Mini pin restore must skip QR payloads while retaining local text");
}

void removedPaletteToolsCannotMaterializeControls() {
    ScreenshotToolPalette::Options options;
    options.showOcrTool = true;
    options.showQrTool = true;
    ScreenshotToolPalette palette(options);
    using Tool = ScreenshotToolPalette::Tool;
    palette.setActiveTool(Tool::Ocr);
    palette.setRecognitionTextState({.available = true,
                                     .mode = ScreenshotRecognitionTextState::Mode::Editing,
                                     .canUndo = true,
                                     .canRedo = true});
    require(palette.activeTool() == Tool::Ocr &&
                palette.findChild<QWidget*>(QStringLiteral("screenshotOcrTextEditButton")) &&
                palette.findChild<QWidget*>(QStringLiteral("screenshotOcrTextFormattingSelect")),
            "Mini manual OCR must retain editing and formatting controls");
    palette.setActiveTool(Tool::Qr);
    require(palette.activeTool() == Tool::Ocr, "Mini must ignore unavailable QR tool activation");
    palette.setRecognitionProgress({.ocr = true, .qr = true});
    require(palette.ensureActionFamily(ScreenshotToolPalette::ActionFamily::TextRecognition) &&
                palette.findChild<QWidget*>(QStringLiteral("screenshotOcrTextTranslateButton")) ==
                    nullptr &&
                palette.findChild<QWidget*>(QStringLiteral("screenshotTableMergeButton")) ==
                    nullptr &&
                palette.findChild<QWidget*>(
                    QStringLiteral("screenshotImageConversionSettingsButton")) == nullptr,
            "Mini must not materialize removed recognition controls");
}
} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    require(snow_shot::app::edition::isMini, "this test must be compiled as Mini");
    require(!ScreenshotPinnedWindow::Config{}.automaticTextRecognition,
            "Mini pinned windows do not request text recognition automatically");
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated Mini recognition storage");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "create Mini test executable directory");
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    require(storage.initialize({executable, temporary.path(), 60000}).success,
            "initialize Mini recognition storage");
    manualRecognitionWithoutRemoteProviders();
    removedProvidersAndCachesDoNotParticipateInTextSessions();
    removedRecognitionViewsRemainUnavailable();
    legacyPinPayloadsRetainOnlySupportedRecognition();
    removedPaletteToolsCannotMaterializeControls();
    storage.shutdown();
    return 0;
}
