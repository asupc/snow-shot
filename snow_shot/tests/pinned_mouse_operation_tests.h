// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace pinned_mouse_operation_tests {
using namespace snow_shot::mouse;
using Access = ScreenshotPinnedWindowTestAccess;

void pointer(QWidget& surface, QEvent::Type type, const QPointF& global, Qt::MouseButton button,
             Qt::MouseButtons held, Qt::KeyboardModifiers keys) {
    QMouseEvent event(type, surface.mapFromGlobal(global), global, button, held, keys);
    QApplication::sendEvent(&surface, &event);
}

void click(QWidget& surface, Qt::MouseButton button, Qt::KeyboardModifiers keys = {}) {
    const QPointF global = surface.mapToGlobal(surface.rect().center());
    pointer(surface, QEvent::MouseButtonPress, global, button, button, keys);
    pointer(surface, QEvent::MouseButtonRelease, global, button, {}, keys);
}

void doubleClick(QWidget& surface, Qt::MouseButton button) {
    const QPointF global = surface.mapToGlobal(surface.rect().center());
    click(surface, button);
    pointer(surface, QEvent::MouseButtonDblClick, global, button, button, {});
    pointer(surface, QEvent::MouseButtonRelease, global, button, {}, {});
}

void wheel(QWidget& surface, QPoint angleDelta, Qt::KeyboardModifiers keys,
           Qt::MouseButtons held = {}) {
    const QPointF local = surface.rect().center();
    QWheelEvent event(local, surface.mapToGlobal(local), {}, angleDelta, held, keys,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(&surface, &event);
}

void defaultDoubleClickClosesPin() {
    PinnedSelectionFixture fixture;
    auto& pin = fixture.add({60, 80});
    auto* canvas = pin.findChild<SnowCanvasWidget*>();
    require(pin.isVisible() && canvas, "a fresh pin has a visible window and a canvas");
    auto& peer = fixture.add({260, 80});
    fixture.selection.selectAll({&pin, &peer});
    doubleClick(*canvas, Qt::LeftButton);
    require(!pin.isVisible() && peer.isVisible() && fixture.closed == 1 &&
                fixture.selection.selectedCount() == 0,
            "the first left click clears selection before the double-click closes its pin");
}

void shortcutConfirmsWindowDrag() {
    QPoint cursor;
    PinnedSelectionFixture fixture;
    auto& pin = fixture.add({60, 80}, {240, 180});
    auto* canvas = pin.findChild<SnowCanvasWidget*>();
    require(canvas, "shortcut drag needs a pin canvas");
    pin.activateWindow();
    canvas->setFocus();
    Access::trackPhysicalCursor(pin, cursor);
    const QRect original = pin.currentNativeGeometry();
    const QPointF center = pin.mapToGlobal(pin.rect().center());
    const auto step = [&](const QPointF& origin) {
        const auto before = cursor;
        sendShortcut(*canvas, Qt::Key_Right);
        releaseShortcut(*canvas, Qt::Key_Right);
        require(cursor.x() > before.x(), "the configured shortcut moves the cursor");
        // Deliver the native sample after key release, as a queued mouse move would arrive.
        return origin + QPointF(cursor - before) / pin.devicePixelRatioF();
    };
    const auto press = [&](const QPointF& origin) {
        pointer(*canvas, QEvent::MouseButtonPress, origin, Qt::LeftButton, Qt::LeftButton, {});
    };
    const auto move = [&](const QPointF& position) {
        pointer(*canvas, QEvent::MouseMove, position, Qt::NoButton, Qt::LeftButton, {});
    };
    const auto release = [&](const QPointF& position) {
        pointer(*canvas, QEvent::MouseButtonRelease, position, Qt::LeftButton, {}, {});
    };

    press(center);
    const auto moved = step(center);
    require(!Access::interactionActive(pin), "the shortcut alone does not apply a second delta");
    move(moved);
    require(Access::interactionActive(pin) &&
                pin.currentNativeGeometry() == original.translated(1, 0),
            "one shortcut step starts moving the pin at the original press anchor");
    sendShortcut(*canvas, Qt::Key_Escape);
    releaseShortcut(*canvas, Qt::Key_Escape);
    release(moved);
    require(!Access::interactionActive(pin) && pin.currentNativeGeometry() == original,
            "Escape rolls back the shortcut drag");
    press(center);
    move(moved);
    release(moved);
    require(!Access::interactionActive(pin) && pin.currentNativeGeometry() == original,
            "the next mouse-only press still ignores one step of jitter");

    const auto viewport = Access::contentViewport(pin);
    const auto edge = pin.mapToGlobal(QPointF(viewport.right() - 1, viewport.center().y()));
    Access::setPhysicalCursor(pin,
                              {true, [&] { return cursor; }, [](const QPoint&) { return true; }});
    press(edge);
    sendShortcut(*canvas, Qt::Key_Right);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(Access::resizePressPending(pin), "a clamped shortcut leaves the resize press pending");
    release(edge + QPointF(1, 0));
    require(pin.currentNativeGeometry() == original,
            "jitter after a clamped shortcut is still a click");

    Access::trackPhysicalCursor(pin, cursor);
    press(edge);
    const auto resized = step(edge);
    move(resized);
    require(Access::interactionActive(pin) &&
                pin.currentNativeGeometry().width() == original.width() + 1,
            "one shortcut step starts resizing the pin");
    release(resized);
    require(!Access::interactionActive(pin) &&
                pin.currentNativeGeometry().width() == original.width() + 1,
            "the first resize step commits exactly once");

    const QRect beforeRelease = pin.currentNativeGeometry();
    press(center);
    release(step(center));
    require(pin.currentNativeGeometry() == beforeRelease.translated(1, 0),
            "a release carrying the first shortcut step still moves the pin");
    pointer(*canvas, QEvent::MouseButtonDblClick, center, Qt::LeftButton, Qt::LeftButton, {});
    release(center);
    require(pin.isVisible(), "a confirmed drag cannot count as the first click of a double-click");
}

void shortcutConfirmsCanvasDrag() {
    using canvas_quick_selection_test::mouse;
    QPoint cursor;
    PinnedSelectionFixture fixture;
    // The stroke fixture uses fixed widget coordinates, including its rightmost point.
    const auto scale = snow_shot::presentation::pinnedGeometryScale(
        QGuiApplication::primaryScreen()->devicePixelRatio());
    auto& pin = fixture.add({40, 40}, QSize(360, 220) * scale);
    Access::editSelectionOffscreen(pin, true);
    auto* edit = pin.findChild<ScreenshotPinnedEditController*>();
    auto* canvas = pin.findChild<SnowCanvasWidget*>();
    require(canvas && edit && edit->toolbarWindow(), "shortcut drag needs an editable annotation");
    edit->toolbarWindow()->palette()->brushRequested();
    canvas_quick_selection_test::drawStroke(*canvas);
    pin.activateWindow();
    canvas->setFocus();
    Access::trackPhysicalCursor(pin, cursor);
    auto& runtime = Access::drawingRuntime(pin);
    const auto original = runtime.documentCheckpoint();
    const auto frame = pin.currentNativeGeometry();
    const QPointF start(120, 100);
    mouse(*canvas, QEvent::MouseButtonPress, start, Qt::RightButton, Qt::RightButton);
    sendShortcut(*canvas, Qt::Key_Down);
    releaseShortcut(*canvas, Qt::Key_Down);
    require(cursor.y() > 0, "the shortcut remains available during annotation selection");
    const QPointF end = start + QPointF(cursor) / canvas->devicePixelRatioF();
    mouse(*canvas, QEvent::MouseMove, end, Qt::NoButton, Qt::RightButton);
    mouse(*canvas, QEvent::MouseButtonRelease, end, Qt::RightButton, {});
    require(pin.currentNativeGeometry() == frame && runtime.documentCheckpoint() != original &&
                canvas->undo() && runtime.documentCheckpoint() == original,
            "one shortcut step moves the annotation in one undoable edit and leaves its pin alone");
}

void nativeMoveKeepsPressAnchor() {
    ScreenshotPinnedWindow window;
    auto* platform = Access::installObservedPlatform(window);
    ScreenshotPinnedWindow::Config config;
    config.nativeGeometry = QRect(-350, 40, 160, 100);
    config.initialWindowSize = config.nativeGeometry.size();
    config.canvasSourceRect = QRectF(QPointF(), QSizeF(config.initialWindowSize));
    QImage image(config.initialWindowSize, QImage::Format_ARGB32);
    image.fill(Qt::white);
    config.imageSource = ScreenshotImageSource::fromImage(image, config.canvasSourceRect);
    Access::restoreOffscreen(window, config);
    const QRect original = platform->observed;
    const QPoint press = original.center();
    const QPoint delta(QApplication::startDragDistance() + 25, -9);
    Access::setPhysicalCursor(window, {true, [=] { return std::optional(press + delta); }, {}});
    require(!Access::startNativeMove(window, press) &&
                platform->systemMoveStart == original.translated(delta) &&
                platform->observed == original,
            "a rejected system move restores the press-time geometry for the drag fallback");
    platform->acceptSystemMove = true;
    require(Access::startNativeMove(window, press) &&
                platform->systemMoveStart == original.translated(delta),
            "the system takes over with the grabbed pixel still under the cursor");
    pointer(window, QEvent::MouseButtonRelease, window.mapToGlobal(window.rect().center()),
            Qt::LeftButton, {}, Qt::ControlModifier);
    require(!Access::nativeController(window).hasInteractiveTransaction() &&
                Access::authority(window) == original.translated(delta),
            "releasing without another move keeps the initial displacement");
    require(window.cursor().shape() == Qt::ArrowCursor,
            "a Qt release during a system move honors Ctrl without a separate key event");
}

#ifdef Q_OS_WIN
void shortcutDragWithNativeButtonHeld() {
    const CursorPositionRestorer restore;
    PinnedSelectionFixture fixture;
    auto& pin = fixture.add({180, 170}, {511, 351});
    const HWND hwnd = toNativeHwnd(pin.winId());
    pin.activateWindow();
    waitForUi(90);
    const LPARAM keyData =
        1LL | (static_cast<LPARAM>(MapVirtualKeyW(VK_RIGHT, MAPVK_VK_TO_VSC)) << 16) | (1LL << 24);
    for (const int delay : {20, 110}) {
        const QRect initial = pin.currentNativeGeometry();
        const QPoint start = initial.center() + QPoint(delay == 20 ? 20 : -20, 0);
        setSystemCursorPosition(start);
        waitForUi(30);
        require((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0 && systemCursorPosition() == start &&
                    WindowFromPoint(POINT{start.x(), start.y()}) == hwnd,
                "the left button must be free and the cursor over the test pin");
        INPUT button{};
        button.type = INPUT_MOUSE;
        button.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        require(SendInput(1, &button, sizeof(button)) == 1, "hold the left button on the pin");
        {
            const auto release = qScopeGuard([&] {
                PostMessageW(hwnd, WM_KEYUP, VK_RIGHT, keyData | (3LL << 30));
                button.mi.dwFlags = MOUSEEVENTF_LEFTUP;
                SendInput(1, &button, sizeof(button));
            });
            waitForUi(delay);
            for (int step = 1; step <= 6; ++step) {
                PostMessageW(hwnd, WM_KEYDOWN, VK_RIGHT, keyData | (step > 1 ? (1LL << 30) : 0LL));
                waitForUi(30);
                pin.repaint();
                waitForUi(10);
                require(systemCursorPosition() == start + QPoint(step, 0) &&
                            pin.currentNativeGeometry() == initial.translated(step, 0),
                        "the held pin must follow each physical cursor step through repaint");
            }
        }
        waitForUi(50);
        require(Access::geometrySettled(pin) &&
                    pin.currentNativeGeometry() == initial.translated(6, 0),
                "button release keeps the last physical step");
    }
}

void nativeMouse(QWindow* window, QEvent::Type type, const QPointF& global,
                 Qt::MouseButtons buttons, Qt::MouseButton button = Qt::LeftButton) {
    QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(
        window, QHighDpi::toNativeLocalPosition(window->mapFromGlobal(global), window),
        QHighDpi::toNativePixels(global, window), buttons,
        type == QEvent::MouseMove ? Qt::NoButton : button, type);
}

struct PhysicalDragFixture {
    QPoint cursor;
    PinnedSelectionFixture fixture;
    ScreenshotPinnedWindow& pin = fixture.add({60, 80}, {240, 180});
    FailingPinnedPlatform* offscreen = nullptr;
    SnowCanvasWidget* canvas = pin.findChild<SnowCanvasWidget*>();
    Qt::MouseButton button = Qt::LeftButton;

    PhysicalDragFixture() {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            offscreen = Access::installFailingPlatform(pin);
            offscreen->emulateSystemMove = true;
        }
        require(canvas, "shortcut drag needs a pin canvas");
        pin.activateWindow();
        canvas->setFocus();
        QCoreApplication::processEvents();
        Access::trackPhysicalCursor(pin, cursor);
    }

    void deliver(QEvent::Type type) {
        // Repeated warps can share a logical position. Keep the actual cursor in pixels.
        auto* window = pin.windowHandle();
        const QPointF desktop = QHighDpi::fromNativePixels(QPointF(cursor), window);
        nativeMouse(window, type, type == QEvent::MouseButtonPress ? desktop : desktop.toPoint(),
                    type == QEvent::MouseButtonRelease ? Qt::NoButton : button, button);
    }

    void buttonUp(UINT message, const QPoint& position) {
        MSG native{};
        native.hwnd = toNativeHwnd(pin.winId());
        native.message = message;
        native.pt = {position.x(), position.y()};
        qintptr result = 0;
        require(!PinnedWindowWindowsEvents::handle(pin, QByteArrayLiteral("windows_generic_MSG"),
                                                   &native, &result),
                "Qt still owns button-up delivery");
    }

    void moveRight(int step) {
        const QPoint target = cursor + QPoint(1, 0);
        sendShortcut(*canvas, Qt::Key_Right, Qt::NoModifier, step > 1);
        require(cursor == target, "each repeat moves the cursor one pixel");
        // The initial step and the second repeat can arrive without a new Qt position.
        if (step == 2)
            deliver(QEvent::MouseMove);
    }

    static void simulateRoundedPublication(ScreenshotPinnedWindow& window) {
        // Hold off reconciliation until the next UpdateRequest, even if the
        // offscreen platform delivers a synchronous move during publication.
        const auto shifted = window.currentNativeGeometry().translated(1, 0);
        require(Access::applyStablePlacement(
                    window, snow_shot::presentation::pinnedPlacement(shifted, *window.screen())),
                "simulate a rounded layered-window update");
    }

    void publish(ScreenshotPinnedWindow& window) {
        if (offscreen && &window == &pin)
            simulateRoundedPublication(window);
        window.update();
        QCoreApplication::sendPostedEvents(&window, QEvent::UpdateRequest);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }

    ScreenshotPinnedWindow& selectPeer() {
        auto& peer = fixture.add({350, 85}, {160, 110});
        fixture.selection.selectAll({&pin, &peer});
        pin.activateWindow();
        canvas->setFocus();
        QCoreApplication::processEvents();
        return peer;
    }

    void shortcutThenMouse();
    void mixedDpiMovement();
    void queuedMoveBeforeRelease();
    void repaintFailure(bool shared);
    void delayedRelease();
    void mouseThenShortcut();
    void sharedMovement();
};

void PhysicalDragFixture::mixedDpiMovement() {
    auto* other = QGuiApplication::screenAt(QPoint(1920, 0));
    require(pin.devicePixelRatioF() == 1 && other && other->devicePixelRatio() == 2,
            "the pin starts on a 1x screen next to a 2x screen");
    const QRect initial = pin.currentNativeGeometry();
    const QPoint origin = initial.center();
    cursor = origin;
    deliver(QEvent::MouseButtonPress);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);

    // The last row and column on the 2x display map to half-points that
    // round outside its logical bounds. Feed QPA the original native pixels.
    const auto sample = [&](QEvent::Type type) {
        const bool move = type == QEvent::MouseMove;
        QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::SynchronousDelivery>(
            pin.windowHandle(), cursor - pin.currentNativeGeometry().topLeft(), cursor,
            move ? button : Qt::NoButton, move ? Qt::NoButton : button, type);
    };
    for (const QPoint edge : {QPoint(2000, 2399), QPoint(2000, 2398), QPoint(5759, 120)}) {
        cursor = edge;
        sample(QEvent::MouseMove);
        require(pin.currentNativeGeometry() == initial.translated(cursor - origin),
                "an edge sample must use the scale of the display under the pointer");
    }
    sample(QEvent::MouseButtonRelease);
    require(Access::geometrySettled(pin) &&
                pin.currentNativeGeometry() == initial.translated(cursor - origin),
            "release at the last physical column retains the full displacement");
}

void PhysicalDragFixture::queuedMoveBeforeRelease() {
    auto& peer = selectPeer();
    const QRect initial = pin.currentNativeGeometry();
    const QRect other = peer.currentNativeGeometry();
    cursor = initial.center();
    deliver(QEvent::MouseButtonPress);
    // Windows can report button-up before Qt drains the preceding moves.
    const auto away = cursor + QPoint(48, 0);
    QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::AsynchronousDelivery>(
        pin.windowHandle(), away - initial.topLeft(), away, button, Qt::NoButton,
        QEvent::MouseMove);
    buttonUp(WM_LBUTTONUP, cursor);
    QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::AsynchronousDelivery>(
        pin.windowHandle(), cursor - initial.topLeft(), cursor, Qt::NoButton, button,
        QEvent::MouseButtonRelease);
    QWindowSystemInterface::flushWindowSystemEvents();
    require(fixture.selection.selectedCount() == 2 && !fixture.selection.geometryActive() &&
                pin.currentNativeGeometry() == initial && peer.currentNativeGeometry() == other,
            "a queued drag returning to its origin must not clear the selection as a click");
}

void PhysicalDragFixture::repaintFailure(bool shared) {
    auto& target = shared ? selectPeer() : pin;
    auto* platform = shared ? Access::installFailingPlatform(target) : offscreen;
    platform->emulateSystemMove = true;
    const QRect initial = pin.currentNativeGeometry();
    const QRect targetStart = target.currentNativeGeometry();
    cursor = initial.center();
    deliver(QEvent::MouseButtonPress);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(target.currentNativeGeometry() == targetStart.translated(1, 0),
            "the participant moves before the repaint");
    simulateRoundedPublication(target);
    platform->failNextGeometry = true;
    QEvent update(QEvent::UpdateRequest);
    QCoreApplication::sendEvent(&target, &update);
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    require(!platform->failNextGeometry && pin.isVisible() && target.isVisible() &&
                !fixture.selection.geometryActive() && Access::geometrySettled(pin) &&
                Access::geometrySettled(target) && pin.currentNativeGeometry() == initial &&
                target.currentNativeGeometry() == targetStart,
            "a failed repaint correction rolls back the drag and keeps every pin open");
    deliver(QEvent::MouseButtonRelease);
    require(pin.currentNativeGeometry() == initial && target.currentNativeGeometry() == targetStart,
            "release cannot commit a canceled drag");
}

void PhysicalDragFixture::shortcutThenMouse() {
    const QRect original = pin.currentNativeGeometry();
    const QPoint press = original.center();
    cursor = press;

    // Use spontaneous events. Direct QWidget delivery always skips the Windows move loop.
    deliver(QEvent::MouseButtonPress);
    for (int step = 1; step <= 3; ++step) {
        moveRight(step);
        require(pin.currentNativeGeometry() == original.translated(step, 0),
                "the pin follows each shortcut step while the mouse is held");
        publish(pin);
        require(pin.currentNativeGeometry() == original.translated(step, 0),
                "repainting must not undo a physical shortcut step while held");
    }
    releaseShortcut(*canvas, Qt::Key_Right);
    cursor += QPoint(4, -2);
    deliver(QEvent::MouseMove);
    require(pin.currentNativeGeometry() == original.translated(cursor - press),
            "physical movement continues from the original shortcut drag anchor");
    deliver(QEvent::MouseButtonRelease);
    require(Access::geometrySettled(pin) && !Access::lockInteractionActive(pin) &&
                pin.currentNativeGeometry() == original.translated(cursor - press),
            "releasing the mouse commits the entire drag once");

    const QRect moved = pin.currentNativeGeometry();
    cursor = QPoint(snow_shot::presentation::pinnedContentRect(moved).right(), moved.center().y());
    deliver(QEvent::MouseButtonPress);
    for (int step = 1; step <= 3; ++step) {
        moveRight(step);
        publish(pin);
        require(pin.currentNativeGeometry().width() == moved.width() + step,
                "each shortcut step resizes by one physical pixel");
    }
    releaseShortcut(*canvas, Qt::Key_Right);
    deliver(QEvent::MouseButtonRelease);
    require(Access::geometrySettled(pin) &&
                pin.currentNativeGeometry().width() == moved.width() + 3,
            "releasing the mouse commits the full shortcut resize");

    auto& peer = selectPeer();
    const QRect ownerStart = pin.currentNativeGeometry();
    const QRect peerStart = peer.currentNativeGeometry();
    cursor = ownerStart.center();
    deliver(QEvent::MouseButtonPress);
    for (int step = 1; step <= 3; ++step) {
        moveRight(step);
        publish(pin);
        publish(peer);
        require(pin.currentNativeGeometry() == ownerStart.translated(step, 0) &&
                    peer.currentNativeGeometry() == peerStart.translated(step, 0),
                "each selected pin follows every physical pixel even between mouse events");
    }
    releaseShortcut(*canvas, Qt::Key_Right);
    deliver(QEvent::MouseButtonRelease);
    require(!fixture.selection.geometryActive() &&
                pin.currentNativeGeometry() == ownerStart.translated(3, 0) &&
                peer.currentNativeGeometry() == peerStart.translated(3, 0),
            "a rounded release must preserve the physical displacement of every pin");

    const auto cancel = [&] {
        sendShortcut(*canvas, Qt::Key_Escape);
        releaseShortcut(*canvas, Qt::Key_Escape);
        deliver(QEvent::MouseButtonRelease);
    };
    cursor = pin.currentNativeGeometry().center();
    deliver(QEvent::MouseButtonPress);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(fixture.selection.geometryActive(), "a second shared drag starts on the first step");
    cancel();
    require(!fixture.selection.geometryActive() && pin.isVisible() && peer.isVisible() &&
                Access::geometrySettled(pin) && Access::geometrySettled(peer) &&
                pin.currentNativeGeometry() == ownerStart.translated(3, 0) &&
                peer.currentNativeGeometry() == peerStart.translated(3, 0),
            "Escape rolls back every selected pin when the owner releases capture");

    fixture.selection.clearSelection();
    const QRect beforeCancel = pin.currentNativeGeometry();
    cursor = beforeCancel.center();
    deliver(QEvent::MouseButtonPress);
    sendShortcut(*canvas, Qt::Key_Up);
    sendShortcut(*canvas, Qt::Key_Left);
    require(pin.currentNativeGeometry() == beforeCancel.translated(-1, -2),
            "combined directions move one physical pixel per active axis");
    releaseShortcut(*canvas, Qt::Key_Left);
    releaseShortcut(*canvas, Qt::Key_Up);
    cancel();
    require(Access::geometrySettled(pin) && pin.currentNativeGeometry() == beforeCancel,
            "Escape restores the exact press geometry before queued events arrive");

    cursor = beforeCancel.center();
    deliver(QEvent::MouseButtonPress);
    if (offscreen)
        offscreen->nextPositionDelta = QPointF(-1. / pin.devicePixelRatioF(), 0);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(pin.currentNativeGeometry() == beforeCancel.translated(1, 0),
            "synchronous rounding must not replace the requested physical target");
    // The user moves away after releasing, before Qt dispatches button-up.
    auto* window = pin.windowHandle();
    const auto released = QHighDpi::fromNativePixels(QPointF(cursor), window);
    const int applications = offscreen ? offscreen->geometryApplications : 0;
    cursor += QPoint(40, 10);
    nativeMouse(window, QEvent::MouseButtonRelease, released, Qt::NoButton);
    require(Access::geometrySettled(pin) &&
                pin.currentNativeGeometry() == beforeCancel.translated(1, 0) &&
                (!offscreen || offscreen->geometryApplications == applications),
            "post-release cursor travel must not move the pin even transiently");

    const auto beforeRelease = pin.currentNativeGeometry();
    cursor = beforeRelease.center();
    deliver(QEvent::MouseButtonPress);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    const auto finalPosition = cursor + QPoint(7, -6);
    cursor += QPoint(35, 20);
    nativeMouse(window, QEvent::MouseButtonRelease,
                QHighDpi::fromNativePixels(QPointF(finalPosition), window), Qt::NoButton);
    require(Access::geometrySettled(pin) &&
                pin.currentNativeGeometry() == beforeRelease.translated(8, -6),
            "a release carrying new movement supplies the last physical position");
}

void PhysicalDragFixture::delayedRelease() {
    auto* window = pin.windowHandle();
    const auto initial = pin.currentNativeGeometry();
    // Start on an integral desktop point. At 200% the first and second physical
    // pixels to its right round to the same desktop point.
    const QPoint press =
        QHighDpi::toNativeGlobalPosition(pin.mapToGlobal(pin.rect().center()), window);
    cursor = press;
    deliver(QEvent::MouseButtonPress);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    const QPoint released = cursor + QPoint(1, 0);
    buttonUp(WM_RBUTTONUP, cursor);
    cursor += QPoint(40, 10);
    nativeMouse(window, QEvent::MouseButtonRelease,
                QHighDpi::fromNativeGlobalPosition(QPointF(released), window), Qt::NoButton);
    require(Access::geometrySettled(pin) && pin.currentNativeGeometry() == initial.translated(2, 0),
            "a delayed release keeps the final pixel even when it rounds to the last key step");

    // The same rounded Qt coordinate can represent either pixel. The native
    // button-up is authoritative even if the pointer has returned to the key step.
    for (int distance : {1, 2}) {
        const auto before = pin.currentNativeGeometry();
        cursor = press;
        deliver(QEvent::MouseButtonPress);
        moveRight(1);
        releaseShortcut(*canvas, Qt::Key_Right);
        const QPoint finalPosition = press + QPoint(distance, 0);
        buttonUp(WM_LBUTTONUP, finalPosition);
        const int applications = offscreen ? offscreen->geometryApplications : 0;
        if (distance == 1)
            cursor += QPoint(40, 10);
        nativeMouse(window, QEvent::MouseButtonRelease,
                    QHighDpi::fromNativeGlobalPosition(QPointF(finalPosition), window).toPoint(),
                    Qt::NoButton);
        require(Access::geometrySettled(pin) &&
                    pin.currentNativeGeometry() == before.translated(distance, 0) &&
                    (!offscreen || offscreen->geometryApplications == applications + distance - 1),
                "a rounded release applies only the remaining physical displacement");
    }
}

void PhysicalDragFixture::mouseThenShortcut() {
    const auto original = pin.currentNativeGeometry();
    cursor =
        QPoint(snow_shot::presentation::pinnedContentRect(original).right(), original.center().y());
    deliver(QEvent::MouseButtonPress);
    cursor += QPoint(42, 0);
    deliver(QEvent::MouseMove);
    require(Access::interactionActive(pin) &&
                pin.currentNativeGeometry().width() == original.width() + 42,
            "mouse starts a physical resize");
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(pin.currentNativeGeometry().width() == original.width() + 43,
            "a shortcut during a mouse resize updates immediately without a move event");
    deliver(QEvent::MouseButtonRelease);
    require(Access::geometrySettled(pin) &&
                pin.currentNativeGeometry().width() == original.width() + 43,
            "a rounded release keeps the last resize step");
}

void PhysicalDragFixture::sharedMovement() {
    auto& peer = selectPeer();
    const QRect initial = pin.currentNativeGeometry();
    const QRect other = peer.currentNativeGeometry();
    const auto translated = [&](int pixels) {
        return pin.currentNativeGeometry() == initial.translated(pixels, 0) &&
               peer.currentNativeGeometry() == other.translated(pixels, 0);
    };
    cursor = initial.center();
    deliver(QEvent::MouseButtonPress);
    cursor += QPoint(42, 0);
    deliver(QEvent::MouseMove);
    require(fixture.selection.geometryActive() && translated(42), "mouse starts a shared move");
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(translated(43), "both pins follow a key immediately after a mouse drag");
    deliver(QEvent::MouseButtonRelease);
    require(!fixture.selection.geometryActive() && translated(43),
            "rounding the release must neither add nor lose a pixel");

    cursor = pin.currentNativeGeometry().center();
    deliver(QEvent::MouseButtonPress);
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    const int applied = offscreen ? offscreen->geometryApplications : 0;
    for (int i = 0; i < 8; ++i) {
        cursor += QPoint(4, 0);
        deliver(QEvent::MouseMove);
    }
    require(translated(44) && (!offscreen || offscreen->geometryApplications == applied),
            "a mouse burst after a key queues one shared update");
    moveRight(1);
    releaseShortcut(*canvas, Qt::Key_Right);
    require(translated(77), "the key immediately includes the pending mouse displacement");
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    require(translated(77) && (!offscreen || offscreen->geometryApplications == applied + 1),
            "an obsolete queued update cannot rewind or repeat a key step");
    cursor += QPoint(4, 0);
    deliver(QEvent::MouseMove);
    deliver(QEvent::MouseButtonRelease);
    require(!fixture.selection.geometryActive() && translated(81) &&
                (!offscreen || offscreen->geometryApplications == applied + 2),
            "release flushes the final queued physical position exactly once");

    if (offscreen) {
        auto* follower = Access::installFailingPlatform(peer);
        cursor = pin.currentNativeGeometry().center();
        deliver(QEvent::MouseButtonPress);
        moveRight(1);
        releaseShortcut(*canvas, Qt::Key_Right);
        cursor += QPoint(8, 0);
        deliver(QEvent::MouseMove);
        follower->failNextGeometry = true;
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        deliver(QEvent::MouseButtonRelease);
        require(!fixture.selection.geometryActive() && translated(81) &&
                    Access::geometrySettled(pin) && Access::geometrySettled(peer),
                "a failed queued translation restores every member and abandons the press");
    }
}

void shortcutDragKeepsReceivingInput() {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        PhysicalDragFixture().repaintFailure(false);
        PhysicalDragFixture().repaintFailure(true);
    }
    PhysicalDragFixture().shortcutThenMouse();
    PhysicalDragFixture().delayedRelease();
    PhysicalDragFixture().mouseThenShortcut();
    PhysicalDragFixture().sharedMovement();
}

void penDragFollowsTabletPosition() {
    // Match the Windows Qt plugin. The offscreen plugin defaults to external mouse synthesis.
    const QScopedValueRollback<bool> synthesize(
        QWindowSystemInterfacePrivate::TabletEvent::platformSynthesizesMouse, false);
    PinnedSelectionFixture fixture;
    auto& pin = fixture.add({60, 80}, {240, 180});
    Access::installFailingPlatform(pin)->emulateSystemMove = true;
    const QRect original = pin.currentNativeGeometry();
    // Ink can deliver pen movement before the system mouse cursor catches up.
    Access::setPhysicalCursor(pin,
                              {true, [original] { return std::optional(original.center()); }, {}});
    auto* window = pin.windowHandle();
    QPointingDevice pen(QStringLiteral("test pen"), 93, QInputDevice::DeviceType::Stylus,
                        QPointingDevice::PointerType::Pen,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1,
                        3);
    const auto tablet = [&](QPointF global, Qt::MouseButtons buttons) {
        QWindowSystemInterface::handleTabletEvent(
            window, &pen, QHighDpi::toNativeLocalPosition(window->mapFromGlobal(global), window),
            QHighDpi::toNativePixels(global, window), buttons, buttons ? 0.5 : 0., 0, 0, 0, 0, 0);
        QWindowSystemInterface::flushWindowSystemEvents();
    };
    const QPointF origin = pin.mapToGlobal(pin.rect().center());
    const QPointF delta(QApplication::startDragDistance() + 4, 0);
    tablet(origin, Qt::LeftButton);
    tablet(origin + QPointF(1, 0), Qt::LeftButton);
    require(!Access::interactionActive(pin) && pin.currentNativeGeometry() == original,
            "pen jitter below the drag threshold leaves the pin in place");
    tablet(origin + delta, Qt::LeftButton);
    require(Access::interactionActive(pin), "the pin retains control of a pen drag");
    require(pin.currentNativeGeometry() ==
                original.translated((delta * pin.devicePixelRatioF()).toPoint()),
            "the first pen drag update moves the pin from its press anchor");
    const QPointF end = delta + QPointF(8, 12);
    tablet(origin + end, Qt::NoButton);
    require(!Access::lockInteractionActive(pin) &&
                pin.currentNativeGeometry() ==
                    original.translated((end * pin.devicePixelRatioF()).toPoint()),
            "lifting the pen commits its final position and ends the drag");

    const QRectF viewport = Access::contentViewport(pin);
    const QPointF right = pin.mapToGlobal(QPointF(viewport.right() - 1, viewport.center().y()));
    tablet(right, Qt::LeftButton);
    tablet(right + delta, Qt::LeftButton);
    tablet(right + delta, Qt::NoButton);
    require(pin.currentNativeGeometry().width() ==
                original.width() + qRound(delta.x() * pin.devicePixelRatioF()),
            "a pen drag on the resize band follows the pen while the mouse stays still");

    const QPointF center = pin.mapToGlobal(pin.rect().center());
    nativeMouse(window, QEvent::MouseButtonPress, center, Qt::LeftButton);
    nativeMouse(window, QEvent::MouseMove, center + delta, Qt::LeftButton);
    require(Access::previewNativeMoveActive(pin) && !Access::interactionActive(pin),
            "an ordinary mouse drag still hands off to the Windows move loop");
    nativeMouse(window, QEvent::MouseButtonRelease, center + delta, Qt::NoButton);
}
#endif

void displayedTextDragBindings() {
    IsolatedPinnedStorage storage;
    const snow_shot::storage::PinToScreenSettings settings;
    auto config = cachedOcrPinConfig(nullptr);
    ScreenshotPinnedWindow window;
    auto* session = Access::hiddenSelectionOffscreen(window, config);
    session->activate(ScreenshotRecognitionSessionController::Mode::Text);
    Access::installFailingPlatform(window);
    auto* content = window.findChild<ScreenshotRecognitionWindow*>();
    require(content && content->boxSelectionEnabled(), "start with default box selection");
    const auto point = [&](int x, int y) {
        return Access::recognitionPoint(window, *content, x, y);
    };
    const auto gesture = [&](QPoint start, QPoint delta, Qt::KeyboardModifiers keys = {}) {
        const QPointF origin = content->mapToGlobal(start);
        pointer(*content, QEvent::MouseButtonPress, origin, Qt::LeftButton, Qt::LeftButton, keys);
        pointer(*content, QEvent::MouseMove, origin + delta, Qt::NoButton, Qt::LeftButton, keys);
        pointer(*content, QEvent::MouseButtonRelease, origin + delta, Qt::LeftButton, {}, keys);
    };
    const auto blank = point(24, 28);
    const auto text = point(100, 60);
    const auto block = content->mapTo(&window, text);
    const auto background = content->mapTo(&window, blank);
    require(!Access::cropAllowed(window) && !Access::exportEligible(window, background) &&
                !content->isOcrBackgroundAt(text),
            "visible box selection reserves blank drags");
    pointer(*content, QEvent::MouseButtonPress, content->mapToGlobal(blank), Qt::LeftButton,
            Qt::LeftButton, {});
    require(content->lineBoxSelectionActive() &&
                settings.setRectangularTextSelectionWhenDisplayed(false) &&
                !content->lineBoxSelectionActive() && !content->boxSelectionEnabled(),
            "a live switch change releases an in-progress rectangle");
    pointer(*content, QEvent::MouseButtonRelease, content->mapToGlobal(blank), Qt::LeftButton, {},
            {});
    require(Access::cropAllowed(window) && Access::exportEligible(window, background) &&
                !Access::exportEligible(window, block),
            "blank space accepts crop and drag image while text stays selectable");
    Access::setLock(window, true);
    const auto locked = window.currentNativeGeometry();
    gesture(blank, {26, 14});
    require(window.currentNativeGeometry() == locked && !Access::cropAllowed(window),
            "disabled rectangles still respect the independent lock");
    Access::setLock(window, false);
    gesture(content->rect().topLeft(), {26, 14});
    const auto moved = window.currentNativeGeometry();
    require(moved.topLeft() != locked.topLeft() && moved.size() == locked.size(),
            "an ordinary corner drag moves the pin without resizing");
    gesture(text, {24, 13}, Qt::AltModifier);
    require(window.currentNativeGeometry().topLeft() != moved.topLeft(),
            "force move still works over text with rectangles disabled");
    const auto exportOrigin = content->mapToGlobal(blank);
    pointer(*content, QEvent::MouseButtonPress, exportOrigin, Qt::LeftButton, Qt::LeftButton,
            Qt::ControlModifier);
    require(!content->lineBoxSelectionActive() && Access::exportEligible(window, background),
            "Ctrl drag on blank space reserves image export");
    pointer(*content, QEvent::MouseButtonRelease, exportOrigin, Qt::LeftButton, {},
            Qt::ControlModifier);
    session->deactivate();
    require(
        Access::hiddenSelection(window) && !content->boxSelectionEnabled() &&
            settings.setTextSelectionOnRecognitionResults(QStringLiteral("only_when_displayed")) &&
            !Access::hiddenSelection(window) &&
            settings.setTextSelectionOnRecognitionResults(QStringLiteral("always")) &&
            Access::hiddenSelection(window),
        "hidden text selection follows its own policy while rectangles are disabled");
    require(settings.setRectangularTextSelectionWhenDisplayed(true),
            "restore rectangular selection");

    ScreenshotPinnedWindow editing;
    auto* editingSession = Access::hiddenSelectionOffscreen(editing, config);
    require(settings.setRectangularTextSelectionWhenDisplayed(false),
            "disable rectangular selection");
    Access::editSelectionOffscreen(editing, true);
    editingSession->activate(ScreenshotRecognitionSessionController::Mode::Text);
    auto* editingContent = editing.findChild<ScreenshotRecognitionWindow*>();
    require(
        editingContent && editingContent->boxSelectionEnabled() &&
            !Access::decorationResizeHandle(editing, Access::contentViewport(editing).topLeft()),
        "annotation retains rectangular selection and blocks edge resizing");
}

void recognitionResizeEdges() {
    using Mode = ScreenshotRecognitionSessionController::Mode;
    IsolatedPinnedStorage storage;
    snow_shot::presentation::PinnedWindowSelectionController selection;
    ScreenshotPinnedWindow window;
    ScreenshotPinnedWindow peer;
    auto config = cachedOcrPinConfig(nullptr);
    config.recognitionResults.qr = ScreenshotQrRecognitionResult{{QStringLiteral("QR")}, {}, {}};
    auto* session = Access::hiddenSelectionOffscreen(window, config);
    Access::hiddenSelectionOffscreen(peer, cachedOcrPinConfig(nullptr));
    Access::attachSelection(window, selection);
    Access::attachSelection(peer, selection);
    const auto corner = [](const ScreenshotPinnedWindow& pin) {
        return Access::decorationResizeHandle(pin, Access::contentViewport(pin).topLeft());
    };
    const auto checkEdges = [](ScreenshotPinnedWindow& pin) {
        const auto bounds = Access::contentViewport(pin).toAlignedRect();
        for (const QPoint p : {bounds.topLeft(), bounds.topRight(), bounds.bottomLeft(),
                               bounds.bottomRight(), QPoint(bounds.left(), bounds.center().y()),
                               QPoint(bounds.right(), bounds.center().y()),
                               QPoint(bounds.center().x(), bounds.top()),
                               QPoint(bounds.center().x(), bounds.bottom())}) {
            pointer(pin, QEvent::MouseMove, pin.mapToGlobal(p), Qt::NoButton, {}, {});
            const auto shape = pin.cursor().shape();
            require(!Access::decorationResizeHandle(pin, p) && shape != Qt::SizeHorCursor &&
                        shape != Qt::SizeVerCursor && shape != Qt::SizeFDiagCursor &&
                        shape != Qt::SizeBDiagCursor,
                    "recognition suppresses edge and corner resize cursors");
        }
    };
    selection.selectAll({&window, &peer});
    for (auto mode : {Mode::Text, Mode::Qr}) {
        const auto handle = corner(peer);
        require(handle && corner(window), "hidden OCR retains normal resize handles");
        session->activate(mode);
        require(session->active() && session->mode() == mode,
                "the selected recognition tool is active");
        checkEdges(window);
        checkEdges(peer);
        require(!selection.beginGeometry(&peer, peer.mapToGlobal(QPoint()), handle) &&
                    !selection.beginGeometry(&window, window.mapToGlobal(QPoint()), handle),
                "a selected peer cannot start a shared edge resize");
        require(selection.beginGeometry(&peer, peer.mapToGlobal(peer.rect().center())),
                "the selection can still move");
        selection.endGeometry(true);
        require(!selection.scaleBy(&peer, 110.0), "plain recognition keeps its zoom restriction");
        selection.clearSelection();
        require(corner(peer) && !corner(window), "the unselected peer regains its resize handles");
        selection.selectAll({&window, &peer});
        require(!corner(peer), "joining an active recognition pin disables resizing");
        session->deactivate();
        require(corner(window) && corner(peer), "closing recognition restores group resizing");
    }
    selection.clearSelection();
}

void wheelCancelsCropGestures() {
    PinnedSelectionFixture fixture;
    auto& window = fixture.add({60, 80}, {240, 180});
    auto* canvas = window.findChild<SnowCanvasWidget*>();
    require(canvas, "pin canvas exists for crop gesture testing");
    const QPointF origin = canvas->mapToGlobal(canvas->rect().center());
    const QPointF end = origin + QPointF(QApplication::startDragDistance() + 15, 25);
    const double initialScale = Access::scale(window);
    pointer(*canvas, QEvent::MouseButtonPress, origin, Qt::RightButton, Qt::RightButton, {});
    pointer(*canvas, QEvent::MouseMove, end, Qt::NoButton, Qt::RightButton, {});
    require(Access::cropSelecting(window), "right drag starts a crop");
    wheel(*canvas, {0, 120}, {}, Qt::RightButton);
    require(!Access::cropSelecting(window) && Access::scale(window) > initialScale,
            "wheel zoom cancels the crop before applying the new scale");
    pointer(*canvas, QEvent::MouseButtonRelease, end, Qt::RightButton, {}, {});
    require(!window.persistenceSnapshot().cropRect,
            "releasing a canceled crop does not commit its rectangle");

    const QPointF nextOrigin = canvas->mapToGlobal(canvas->rect().center());
    const QPointF nextEnd = nextOrigin + (end - origin);
    pointer(*canvas, QEvent::MouseButtonPress, nextOrigin, Qt::RightButton, Qt::RightButton, {});
    wheel(*canvas, {0, 120}, {}, Qt::RightButton);
    pointer(*canvas, QEvent::MouseMove, nextEnd, Qt::NoButton, Qt::RightButton, {});
    require(!Access::cropSelecting(window), "wheel also discards the pending crop origin");
    pointer(*canvas, QEvent::MouseButtonRelease, nextEnd, Qt::RightButton, {}, {});

    require(Access::crop(window, {55, 40, 110, 90}), "set an interior crop before panning");
    const auto crop = window.persistenceSnapshot().cropRect;
    const double croppedScale = Access::scale(window);
    const QPointF center = canvas->mapToGlobal(canvas->rect().center());
    const QPointF panned = center + QPointF(QApplication::startDragDistance() + 8, 4);
    pointer(*canvas, QEvent::MouseButtonPress, center, Qt::LeftButton, Qt::LeftButton,
            Qt::ShiftModifier);
    pointer(*canvas, QEvent::MouseMove, panned, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
    require(window.persistenceSnapshot().cropRect != crop, "the drag pans the cropped image");
    wheel(*canvas, {0, 120}, {}, Qt::LeftButton);
    pointer(*canvas, QEvent::MouseButtonRelease, panned, Qt::LeftButton, {}, {});
    require(window.persistenceSnapshot().cropRect == crop && Access::scale(window) > croppedScale,
            "wheel zoom cancels the pan and keeps the original crop");
}

void run() {
#ifdef Q_OS_WIN
    PhysicalDragFixture().queuedMoveBeforeRelease();
    PhysicalDragFixture().shortcutThenMouse();
    PhysicalDragFixture().delayedRelease();
    PhysicalDragFixture().mouseThenShortcut();
    PhysicalDragFixture().sharedMovement();
    penDragFollowsTabletPosition();
#endif
    defaultDoubleClickClosesPin();
    shortcutConfirmsWindowDrag();
    shortcutConfirmsCanvasDrag();
    nativeMoveKeepsPressAnchor();
    wheelCancelsCropGestures();
}
} // namespace pinned_mouse_operation_tests
