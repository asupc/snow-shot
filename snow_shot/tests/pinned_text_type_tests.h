#ifndef SNOW_SHOT_TESTS_PINNED_TEXT_TYPE_TESTS_H
#define SNOW_SHOT_TESTS_PINNED_TEXT_TYPE_TESTS_H

namespace {

void pinnedSelectionPromptWaitsForCharacterSelection() {
    using Access = ScreenshotPinnedWindowTestAccess;
    IsolatedPinnedStorage storage;
    ScreenshotPinnedWindow window;
    Access::hiddenSelectionOffscreen(window, cachedOcrPinConfig(nullptr));
    Access::toggleTextResults(window);
    auto* content = window.findChild<ScreenshotRecognitionWindow*>();
    require(content, "displaying cached OCR creates the text layer");
    const auto start = Access::recognitionPoint(window, *content, 48, 60);
    pinnedSelectionMouse(*content, QEvent::MouseButtonPress, start, Qt::NoModifier, Qt::LeftButton);
    QApplication::processEvents();
    require(content->textSelectionActive() && !content->lineBoxSelectionActive() &&
                !pinnedSelectionPrompt(window),
            "a character selection blocks an already queued prompt");
    QEvent cancel(QEvent::UngrabMouse);
    QApplication::sendEvent(content, &cancel);
    QApplication::processEvents();
    const auto* modal = pinnedSelectionPrompt(window);
    require(!content->textSelectionActive() && modal && modal->isOpen(),
            "canceling character selection retries the pending prompt");
}

} // namespace

#endif
