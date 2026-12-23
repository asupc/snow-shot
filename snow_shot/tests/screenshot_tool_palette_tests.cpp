#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/screenshotcanvastoolmapping.h"
#include "snow_shot/presentation/screenshotcanvastools.h"
#include "snow_shot/presentation/screenshotrecognitiontoolbarstate.h"
#include "snow_shot/presentation/screenshottoolpalette.h"
#include "snow_shot/storage/applicationstorage.h"
#include "test_require.h"

#include "widgets/button.h"
#include "widgets/checkbox.h"
#include "widgets/select.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>
#include <QLayout>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <algorithm>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {
using snow_shot::tests::require;

QWidget* widgetWithTooltip(ScreenshotToolPalette& palette, const QString& text) {
    const auto widgets = palette.findChildren<QWidget*>();
    const auto found = std::find_if(widgets.cbegin(), widgets.cend(), [&text](QWidget* widget) {
        return widget != nullptr && (widget->toolTip() == text || widget->accessibleName() == text);
    });
    return found != widgets.cend() ? *found : nullptr;
}

void canvasToolBindingsRespectCapabilitiesAndLifetime() {
    using namespace snow_shot::presentation;
    ScreenshotToolPalette palette(ScreenshotToolPalette::Options{});
    std::optional<SnowCanvasTool> requested;
    int requests = 0;
    {
        QObject owner;
        bindScreenshotCanvasToolRequests(palette, owner, [&](SnowCanvasTool tool) {
            requested = tool;
            ++requests;
        });
        for (const auto& descriptor : screenshotCanvasTools) {
            require(paletteToolForCanvasTool(descriptor.canvasTool) == descriptor.paletteTool &&
                        activeToolForCanvasTool(descriptor.canvasTool) == descriptor.activeTool &&
                        paletteToolForActiveTool(descriptor.activeTool) == descriptor.paletteTool,
                    "drawing commands share one round-trip tool mapping");
            const int before = requests;
            (palette.*descriptor.requested)();
            require(requested == descriptor.canvasTool && requests == before + 1,
                    "each palette request dispatches exactly one matching canvas tool");
        }
    }
    const int afterOwnerDestroyed = requests;
    for (const auto& descriptor : screenshotCanvasTools)
        (palette.*descriptor.requested)();
    require(requests == afterOwnerDestroyed, "destroyed hosts disconnect all drawing commands");
    QObject globalOwner;
    bindScreenshotCanvasToolRequests(
        palette, globalOwner, [&](SnowCanvasTool) { ++requests; },
        [](SnowCanvasTool tool) {
            return tool != SnowCanvasTool::AutoFilter && tool != SnowCanvasTool::Magnifier;
        });
    for (const auto& descriptor : screenshotCanvasTools) {
        const int before = requests;
        (palette.*descriptor.requested)();
        const bool enabled = descriptor.canvasTool != SnowCanvasTool::AutoFilter &&
                             descriptor.canvasTool != SnowCanvasTool::Magnifier;
        require(requests == before + int(enabled), "host capabilities exclude unsupported tools");
    }
}

void paletteExposesRetainedToolsAndRemovedToolsAbsent() {
    using snow_shot::presentation::screenshotCanvasTools;
    ScreenshotToolPalette::Options options;
    options.showSelectTool = true;
    options.showShapeTool = true;
    options.showSpeechBubbleTool = true;
    options.showArrowTool = true;
    options.showDistanceTool = true;
    options.showAngleTool = true;
    options.showBracketTool = true;
    options.showLineTool = true;
    options.showBrushTool = true;
    options.showHighlightTool = true;
    options.showRectangleHighlightTool = true;
    options.showBrushHighlightTool = true;
    options.showSpotlightTool = true;
    options.showMagnifierTool = true;
    options.showEraserTool = true;
    options.showFilterTool = true;
    options.showWatermarkTool = true;
    options.showTextTool = true;
    options.showSequenceNumberTool = true;
    options.showOcrTool = true;
    options.showQrTool = true;
    options.showScrollingScreenshotTool = true;
    options.showSaveButton = true;
    options.showScreenRecordButton = true;
    options.showHistoryActions = true;
    options.actions = ScreenshotToolPalette::PinAction;
    options.enableStyleToolbar = false;

    ScreenshotToolPalette palette(options);
    palette.show();
    palette.prepareForDisplay();
    QCoreApplication::processEvents();

    for (const auto& descriptor : screenshotCanvasTools) {
        require(palette.drawingShortcutTool(QString::fromLatin1(descriptor.shortcut)) ==
                    (descriptor.shortcut.isEmpty()
                         ? std::optional<ScreenshotToolPalette::Tool>{}
                         : std::optional<ScreenshotToolPalette::Tool>{descriptor.paletteTool}),
                "every retained drawing tool keeps its stable shortcut");
        palette.setActiveTool(descriptor.paletteTool);
        require(palette.activeTool() == descriptor.paletteTool,
                "every retained drawing tool can be activated");
    }
    for (const char* removedId : {"text_translation", "table_recognition", "document_recognition",
                                  "markdown", "html", "latex", "cloud_upload"}) {
        require(!ScreenshotToolPalette::drawingShortcutTool(QString::fromLatin1(removedId)),
                "removed recognition and cloud tools must not expose shortcuts");
    }
    for (const char* removedObject :
         {"screenshotTextTranslationButton", "screenshotTableRecognitionButton",
          "screenshotTableRecognitionOptionButton", "screenshotTableQrButton",
          "screenshotMarkdownButton", "screenshotHtmlButton", "screenshotLatexButton",
          "screenshotCloudUploadButton"}) {
        require(palette.findChild<QWidget*>(QString::fromLatin1(removedObject)) == nullptr,
                "removed tools must not leave toolbar controls behind");
    }

    auto* ocr = qobject_cast<adqt::widgets::AdButton*>(
        widgetWithTooltip(palette, QStringLiteral("Text recognition")));
    auto* scrolling = palette.findChild<adqt::widgets::AdButton*>(
        QStringLiteral("screenshotScrollingScreenshotButton"));
    auto* save =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenshotSaveAsFileButton"));
    auto* pin =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenshotPinToScreenButton"));
    auto* undo =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenshotUndoButton"));
    require(ocr != nullptr && scrolling != nullptr && save != nullptr && pin != nullptr &&
                undo != nullptr,
            "retained OCR, scrolling, save, pin, and history tools must be present");
    if (snow_shot::app::edition::qrRecognition) {
        require(palette.findChild<adqt::widgets::AdButton*>(
                    QStringLiteral("screenshotQrRecognitionButton")) != nullptr,
                "QR recognition tool must remain available");
    }
    require(widgetWithTooltip(palette, QStringLiteral("Record screen")) != nullptr,
            "screen recording entry point must remain available");
}

void ocrToolbarStateAndActions() {
    ScreenshotToolPalette::Options options;
    options.showSelectTool = true;
    options.showOcrTool = true;
    options.showCopyAfterRecognition = true;
    options.showHistoryActions = true;
    ScreenshotToolPalette palette(options);
    palette.show();
    palette.prepareForDisplay();
    QCoreApplication::processEvents();

    auto* ocrButton = qobject_cast<adqt::widgets::AdButton*>(
        widgetWithTooltip(palette, QStringLiteral("Text recognition")));
    require(ocrButton != nullptr, "OCR toolbar control must be present");
    require(ocrButton->busyIndicatorPresentation() ==
                adqt::widgets::AdButton::BusyIndicatorPresentation::IsolatedSurface,
            "OCR animation must use an isolated presentation surface");
    int ocrRequests = 0;
    QObject::connect(&palette, &ScreenshotToolPalette::ocrRequested,
                     [&ocrRequests]() { ++ocrRequests; });
    ocrButton->click();
    require(ocrRequests == 1, "OCR toolbar control must remain callable");
    palette.setRecognitionProgress({.ocr = true});
    require(ocrButton->busy(), "OCR toolbar control must show recognition progress");
    palette.setRecognitionProgress({});
    require(!ocrButton->busy(), "OCR toolbar control must clear recognition progress");

    palette.setActiveTool(ScreenshotToolPalette::Tool::Ocr);
    QCoreApplication::processEvents();
    auto* edit =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenshotOcrTextEditButton"));
    auto* reset =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenshotOcrTextResetButton"));
    auto* formatting = palette.findChild<adqt::widgets::AdSelect*>(
        QStringLiteral("screenshotOcrTextFormattingSelect"));
    auto* punctuation = palette.findChild<adqt::widgets::AdSelect*>(
        QStringLiteral("screenshotOcrTextPunctuationSelect"));
    auto* copyAfter = palette.findChild<adqt::widgets::AdCheckbox*>(
        QStringLiteral("screenshotOcrCopyAfterRecognition"));
    require(edit != nullptr && reset != nullptr && formatting != nullptr &&
                punctuation != nullptr && copyAfter != nullptr,
            "OCR text toolbar controls must be materialized");

    int editRequests = 0;
    int resetRequests = 0;
    QObject::connect(&palette, &ScreenshotToolPalette::textEditRequested,
                     [&editRequests]() { ++editRequests; });
    QObject::connect(&palette, &ScreenshotToolPalette::textResetRequested,
                     [&resetRequests]() { ++resetRequests; });
    palette.setRecognitionTextState(
        {.available = true, .mode = ScreenshotRecognitionTextState::Mode::Editing});
    edit->click();
    reset->click();
    require(editRequests == 1 && resetRequests == 1,
            "OCR text toolbar actions must emit their host requests");

    palette.setRecognitionTextState({});
    require(!edit->isEnabled() && !reset->isEnabled() && !formatting->isEnabled() &&
                !punctuation->isEnabled(),
            "unavailable OCR results disable text editing controls");
    palette.setRecognitionTextState(
        {.available = true, .mode = ScreenshotRecognitionTextState::Mode::Preview});
    require(edit->isEnabled() && !reset->isEnabled() && formatting->isEnabled() &&
                punctuation->isEnabled(),
            "preview OCR results enable transform controls without reset");
    palette.setRecognitionTextState(
        {.available = true, .mode = ScreenshotRecognitionTextState::Mode::Editing});
    require(edit->isEnabled() && reset->isEnabled(), "editing OCR results enable reset");
    palette.setCopyAfterRecognitionState(Qt::Checked);
    require(copyAfter->isChecked() && !copyAfter->isTristate(),
            "copy-after-recognition state must reach the toolbar checkbox");
    palette.setCopyAfterRecognitionState(Qt::PartiallyChecked);
    require(copyAfter->checkState() == Qt::PartiallyChecked && copyAfter->isTristate(),
            "mixed copy-after-recognition state must render as tristate");
}

void recordingToolbarStateAndControls() {
    using RecordingSession = ScreenshotToolPalette::RecordingSessionStatus;
    ScreenshotToolPalette::Options options;
    options.showDragHandle = true;
    options.showShapeTool = true;
    options.showFilterTool = true;
    options.showEraserTool = true;
    options.showRecordingControls = true;
    options.recordingDrawingMode = true;
    options.enableStyleToolbar = true;
    ScreenshotToolPalette palette(options);
    palette.show();
    palette.prepareForDisplay();
    QCoreApplication::processEvents();

    auto* exportButton = palette.findChild<adqt::widgets::AdButton*>(
        QStringLiteral("screenRecordingExportSettings"));
    auto* exportPanel =
        palette.findChild<QWidget*>(QStringLiteral("screenRecordingExportSettingsPanel"));
    auto* preferences =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingSettings"));
    require(exportButton != nullptr && exportPanel != nullptr && preferences != nullptr &&
                exportPanel->layout() != nullptr &&
                exportPanel->layout()->indexOf(preferences) == exportPanel->layout()->count() - 1,
            "recording settings must remain the far-right export toolbar button");
    int settingsRequests = 0;
    QObject::connect(&palette, &ScreenshotToolPalette::recordingSettingsRequested, &palette,
                     [&settingsRequests] { ++settingsRequests; });
    preferences->click();
    require(settingsRequests == 1, "recording settings must request its window");

    auto* format =
        palette.findChild<adqt::widgets::AdSelect*>(QStringLiteral("screenRecordingOutputFormat"));
    auto* cursor =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingShowCursor"));
    auto* keyboard =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingShowKeyboard"));
    require(format != nullptr && cursor != nullptr && keyboard != nullptr,
            "recording export toolbar controls must be present");
    require(format->variant() == adqt::widgets::AdSelect::Variant::Borderless,
            "recording output format must use the borderless toolbar variant");
    require(keyboard->isEnabled() && !palette.recordingKeyboardVisible(),
            "recording keyboard toggle starts off and available");
    int keyboardChanges = 0;
    QObject::connect(&palette, &ScreenshotToolPalette::recordingKeyboardVisibleChanged, &palette,
                     [&keyboardChanges](bool) { ++keyboardChanges; });
    keyboard->click();
    require(palette.recordingKeyboardVisible() && keyboardChanges == 1,
            "keyboard toggle must emit one change and become active");
    palette.setRecordingKeyboardVisible(false);
    require(!palette.recordingKeyboardVisible() && keyboardChanges == 1,
            "programmatic synchronization must not emit a user change");

    auto* start =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingStart"));
    auto* stop = palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingStop"));
    auto* pause =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingPause"));
    auto* resume =
        palette.findChild<adqt::widgets::AdButton*>(QStringLiteral("screenRecordingResume"));
    require(start != nullptr && stop != nullptr && pause != nullptr && resume != nullptr,
            "recording session controls must be present");
    palette.setRecordingSession(RecordingSession::idle());
    require(palette.recordingSession() == RecordingSession::idle() && !start->isHidden() &&
                stop->isHidden(),
            "idle recording session shows Start only");
    palette.setRecordingSession(RecordingSession::recording());
    require(palette.recordingSession() == RecordingSession::recording() && start->isHidden() &&
                !stop->isHidden() && !pause->isHidden() && resume->isHidden(),
            "recording session shows Stop and Pause");
    palette.setRecordingSession(RecordingSession::paused());
    require(start->isHidden() && !stop->isHidden() && pause->isHidden() && !resume->isHidden(),
            "paused recording session shows Stop and Resume");
    palette.setRecordingSession(RecordingSession::starting());
    require(!start->isHidden() && start->busy() && start->isEnabled() == false,
            "starting recording session keeps Start busy and disabled");
    palette.setRecordingSession(RecordingSession::idle());
}

void languageChangeRetranslatesToolbar() {
    using snow_shot::presentation::LanguageManager;
    auto& language = LanguageManager::instance();
    require(language.setLanguage(QStringLiteral("en_US")),
            "English must be active before retranslation checks");
    ScreenshotToolPalette::Options options;
    options.showDragHandle = true;
    options.showOcrTool = true;
    ScreenshotToolPalette palette(options);
    palette.show();
    palette.prepareForDisplay();
    QCoreApplication::processEvents();
    auto* ocrButton = qobject_cast<adqt::widgets::AdButton*>(
        widgetWithTooltip(palette, QStringLiteral("Text recognition")));
    auto* dragHandle = palette.findChild<QWidget*>(QStringLiteral("screenshotToolbarDragHandle"));
    require(ocrButton != nullptr && dragHandle != nullptr,
            "translation fixture controls must be present");
    const QString englishOcr = ocrButton->accessibleName();
    const QString englishDrag = dragHandle->toolTip();
    require(!englishOcr.isEmpty() && !englishDrag.isEmpty(),
            "toolbar controls must expose accessible labels");

    require(language.setLanguage(QStringLiteral("zh_CN")), "Chinese toolbar language must load");
    QCoreApplication::processEvents();
    require(ocrButton->accessibleName() != englishOcr && ocrButton->toolTip() != englishOcr &&
                dragHandle->toolTip() != englishDrag && !ocrButton->accessibleName().isEmpty(),
            "language change must retranslate toolbar controls in place");

    require(language.setLanguage(QStringLiteral("en_US")), "restore English toolbar language");
    QCoreApplication::processEvents();
    require(ocrButton->accessibleName() == englishOcr && dragHandle->toolTip() == englishDrag,
            "restoring English must restore original toolbar labels");
}

} // namespace

void runScreenshotStyleBindingTests();
void runSyncToolColorTests();
void runScreenshotTextAlignmentTests();
void runAngleStyleBindingTests();
void runBracketStyleBindingTests();
void runScreenshotSequenceNumberRestartTests();
void runScreenshotStylePersistenceFailureTest();
void runWatermarkPersistenceTests();
void runScreenshotQuickTextAnnotationToolbarTests();

int main(int argc, char** argv) try {
    QApplication application(argc, argv);
    QTemporaryDir storageDirectory;
    require(storageDirectory.isValid(), "failed to create toolbar test storage directory");
    const auto storageLifetime =
        qScopeGuard([] { snow_shot::storage::ApplicationStorage::instance().shutdown(); });
    const int fixtureFont = QFontDatabase::addApplicationFont(
        QStringLiteral(":/recording-test-fonts/SnowRecordingTestSans-Regular.ttf"));
    require(fixtureFont >= 0, "toolbar tests require the repository's registered font fixture");
    const QString executableDirectory =
        QDir(storageDirectory.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executableDirectory),
            "failed to create toolbar test executable directory");
    require(snow_shot::storage::ApplicationStorage::instance()
                .initialize({executableDirectory, storageDirectory.path(), 60000})
                .success,
            "failed to initialize isolated toolbar test storage");

    if (application.arguments().contains(QStringLiteral("--quick-text-annotation-only"))) {
        runScreenshotQuickTextAnnotationToolbarTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--sync-tool-colors-only"))) {
        runSyncToolColorTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--text-alignment-only"))) {
        runScreenshotTextAlignmentTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--angle-only"))) {
        runAngleStyleBindingTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--bracket-only"))) {
        runBracketStyleBindingTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--serial-number-only"))) {
        runScreenshotSequenceNumberRestartTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--style-commit-only"))) {
        runScreenshotStyleBindingTests();
        runScreenshotStylePersistenceFailureTest();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--watermark-persistence-only"))) {
        runWatermarkPersistenceTests();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--canvas-tool-bindings-only"))) {
        canvasToolBindingsRespectCapabilitiesAndLifetime();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--ocr-toolbar-only"))) {
        ocrToolbarStateAndActions();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--recording-controls-only"))) {
        recordingToolbarStateAndControls();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--dynamic-i18n-only"))) {
        languageChangeRetranslatesToolbar();
        return 0;
    }

    canvasToolBindingsRespectCapabilitiesAndLifetime();
    paletteExposesRetainedToolsAndRemovedToolsAbsent();
    ocrToolbarStateAndActions();
    recordingToolbarStateAndControls();
    languageChangeRetranslatesToolbar();
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
}
