#include "globalcanvasplatform.h"
#include <QGuiApplication>
#include <QWidget>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace snow_shot::presentation {
#ifdef Q_OS_MACOS
NSWindowCollectionBehavior globalCanvasCollectionBehavior(NSWindowCollectionBehavior current) {
    // Qt tool windows can move to the active Space. AppKit rejects combining that
    // policy with joining all Spaces, and fullscreen roles are mutually exclusive.
    return (current & ~(NSWindowCollectionBehaviorMoveToActiveSpace |
                        NSWindowCollectionBehaviorFullScreenPrimary |
                        NSWindowCollectionBehaviorFullScreenNone)) |
           NSWindowCollectionBehaviorCanJoinAllSpaces |
           NSWindowCollectionBehaviorFullScreenAuxiliary;
}
#endif

bool setGlobalCanvasInputTransparent(QWidget* window, bool transparent) {
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() != QStringLiteral("windows")) {
        return true;
    }
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (hwnd == nullptr) {
        return false;
    }
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR currentStyle = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    if (currentStyle == 0 && GetLastError() != ERROR_SUCCESS) {
        return false;
    }
    constexpr LONG_PTR passThroughStyles = WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    const LONG_PTR requestedStyle =
        transparent ? currentStyle | passThroughStyles : currentStyle & ~passThroughStyles;
    if (requestedStyle != currentStyle) {
        SetLastError(ERROR_SUCCESS);
        const LONG_PTR previousStyle = SetWindowLongPtr(hwnd, GWL_EXSTYLE, requestedStyle);
        if (previousStyle == 0 && GetLastError() != ERROR_SUCCESS) {
            return false;
        }
    }
    if (SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) ==
        FALSE) {
        return false;
    }
    return true;
#elif defined(Q_OS_MACOS)
    if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
        NSView* view = reinterpret_cast<NSView*>(window->winId());
        NSWindow* native = view.window;
        if (native == nil)
            return false;
        native.ignoresMouseEvents = transparent;
        native.hidesOnDeactivate = NO;
        native.collectionBehavior = globalCanvasCollectionBehavior(native.collectionBehavior);
        return native.ignoresMouseEvents == transparent;
    }
#else
    Q_UNUSED(window);
    Q_UNUSED(transparent);
#endif
    return true;
}
} // namespace snow_shot::presentation
