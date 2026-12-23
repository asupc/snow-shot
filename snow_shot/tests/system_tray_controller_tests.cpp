#include "snow_shot/presentation/languagemanager.h"
#include "image_orientation_fixture.h"
#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/pinnedwindowgroupmanager.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/systemtraycontroller.h"
#include "snow_shot/presentation/components/icons/iconrenderutils.h"
#include "snow_shot/presentation/components/icons/snowshoticons.h"
#include "../src/presentation/services/systemtraymenuposition.h"
#include "../src/presentation/capture/screenshotcaptureinputblockers.h"
#include "snow_shot/presentation/mainwindowskincontroller.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/shortcuts/shortcutdisplayservice.h"

#include "widgets/context_menu.h"
#include "widgets/modal.h"
#include "theme/theme_manager.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QDataStream>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QString>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QWidget>

#include <cstdlib>
#include <algorithm>
#include <iostream>
#include <functional>

#ifdef Q_OS_MACOS
#include "systemnotificationservice.h"
int runNativeSystemTrayMenuTests(snow_shot::presentation::SystemTrayController& controller);
#endif

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void clickNotification(snow_shot::presentation::SystemTrayController& controller,
                       QSystemTrayIcon* trayIcon,
                       snow_shot::platform::SystemNotificationAction action,
                       const QString& path = {}) {
#ifdef Q_OS_MACOS
    Q_UNUSED(trayIcon);
    auto* notifications =
        controller.findChild<snow_shot::platform::macos::SystemNotificationService*>();
    require(notifications != nullptr, "macOS must own its native notification service");
    notifications->activated(action, path);
#else
    Q_UNUSED(controller);
    Q_UNUSED(action);
    Q_UNUSED(path);
    trayIcon->messageClicked();
#endif
}

void requireActionText(const QAction* action, const QString& expected, const char* message) {
    require(action != nullptr && action->text() == expected, message);
}

void requireGroupAction(const adqt::widgets::AdContextMenu* menu, const QAction* action,
                        const QString& label, const QString& counts, const char* message) {
    require(action != nullptr && action->text() == label && menu->actionBadge(action) == counts &&
                action->shortcut().isEmpty(),
            message);
}

QString balloonTitle(const QSystemTrayIcon* trayIcon) {
    return trayIcon->property("lastBalloonTitle").toString();
}

QString balloonMessage(const QSystemTrayIcon* trayIcon) {
    return trayIcon->property("lastBalloonMessage").toString();
}

QSystemTrayIcon::MessageIcon balloonIcon(const QSystemTrayIcon* trayIcon) {
    return static_cast<QSystemTrayIcon::MessageIcon>(trayIcon->property("lastBalloonIcon").toInt());
}

void requireBalloon(const QSystemTrayIcon* trayIcon, const QString& title, const QString& message,
                    QSystemTrayIcon::MessageIcon icon, const char* reason) {
    require(balloonTitle(trayIcon) == title && balloonMessage(trayIcon) == message &&
                balloonIcon(trayIcon) == icon,
            reason);
}

void waitFor(const std::function<bool()>& predicate, const char* message) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!predicate() && elapsed.elapsed() < 5000) {
        QApplication::processEvents();
        QThread::msleep(1);
    }
    require(predicate(), message);
}

QAction* menuActionNamed(QMenu* menu, const QString& name) {
    for (auto* action : menu->actions())
        if (action->objectName() == name)
            return action;
    return nullptr;
}

void drainMenus() {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void verifyCaptureDismissesTrayMenus(snow_shot::presentation::SystemTrayController& controller) {
    for (const bool openSubmenu : {false, true}) {
        QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
        menu->setNativeMenuEnabled(false);
        menu->popupAt(QPoint(200, 200));
        QPointer<QMenu> submenu;
        if (openSubmenu) {
            auto* groupAction =
                menuActionNamed(menu, QStringLiteral("systemTrayWindowGroupAction"));
            require(groupAction && groupAction->menu(), "the tray should expose its group submenu");
            submenu = groupAction->menu();
            submenu->popup(QPoint(300, 200));
        }
        require(QApplication::activePopupWidget() == (submenu ? submenu.data() : menu.data()),
                "the open tray menu must own popup input before capture");
        require(snow_shot::presentation::prepareCaptureInput(),
                "capture preparation must dismiss the tray menu and any open submenu");
        require(QApplication::activePopupWidget() == nullptr && !menu->isPopupVisible() &&
                    menu->isRetiring(),
                "capture must release tray input through the normal menu retirement lifecycle");
        drainMenus();
        require(!menu && !submenu, "capture dismissal must release the transient tray menu tree");
    }
}

void verifyTrayMenuPosition() {
    using snow_shot::presentation::systemTrayMenuPosition;
    const QRect icon(1800, 1040, 24, 24);
    require(systemTrayMenuPosition(icon, QPoint(100, 100)) == icon.center(),
            "keyboard context requests must stay at the tray icon when the pointer is elsewhere");
    require(systemTrayMenuPosition(icon, QPoint(-1500, 500)) == icon.center(),
            "a pointer on another monitor must not move a keyboard tray menu to that monitor");
    const QRect secondaryIcon(-120, -40, 24, 24);
    require(systemTrayMenuPosition(secondaryIcon, QPoint(100, 100)) == secondaryIcon.center(),
            "tray menu anchors must preserve negative coordinates on secondary monitors");
    const QPoint mouseClick = icon.topLeft() + QPoint(3, 5);
    require(systemTrayMenuPosition(icon, mouseClick) == mouseClick,
            "mouse context requests inside the icon must retain their pointer position");
    require(systemTrayMenuPosition(QRect(), mouseClick) == mouseClick,
            "platforms without tray geometry must keep a usable pointer-based placement");
}

void verifyTraySkinDestruction(snow_shot::presentation::SystemTrayController& controller) {
    auto& configuration = snow_shot::storage::ApplicationStorage::instance().configuration();
    require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_path"), QString()),
            "use an unskinned tray for destruction callbacks");
    for (int state = 0; state < 3; ++state) {
        QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
        menu->setNativeMenuEnabled(false);
        if (state > 0)
            menu->popupAt(QPoint(20, 20));
        if (state == 2)
            menu->dismissPopup();
        bool settingsUpdated = false;
        QObject::connect(menu, &QObject::destroyed, &controller, [&] {
            // Qt emits destroyed after AdContextMenu's private state has been released,
            // but before deleting its child observers. Settings must be safe to change here.
            settingsUpdated =
                configuration.setValue(QStringLiteral("interface/skin_opacity"), 70 + state);
        });
        delete menu.data();
        require(!menu && settingsUpdated,
                "tray menu teardown must detach skin settings before destruction observers run");
        drainMenus();
    }
    require(configuration.setValue(QStringLiteral("interface/skin_opacity"), 100),
            "restore skin opacity");
}

#ifdef Q_OS_MACOS
void requireScreenshotMenuPalette(QAction* action, const QPalette& palette) {
    const auto ref = snow_shot::presentation::icons::custom::twotone::ScreenshotFeature();
    for (const auto mode : {QIcon::Normal, QIcon::Selected, QIcon::Disabled}) {
        const QColor ink =
            mode == QIcon::Disabled   ? palette.color(QPalette::Disabled, QPalette::Text)
            : mode == QIcon::Selected ? palette.color(QPalette::Active, QPalette::HighlightedText)
                                      : palette.color(QPalette::Active, QPalette::Text);
        const QSize size(16, 16);
        const auto icon = action->icon().pixmap(size, 1.0, mode);
        const auto expected =
            snow_shot::presentation::icons::renderTintedIconPixmap(ref, size, 1.0, ink, mode);
        require(!expected.isNull() && icon.toImage() == expected.toImage(),
                "the screenshot frame should follow its menu state and retain its purple corner");
    }
}
#endif

void verifyConfiguredTrayMenuOptions(snow_shot::presentation::SystemTrayController& controller) {
    using Action = snow_shot::presentation::GlobalShortcutAction;
    const auto& manifest = snow_shot::presentation::settings::builtInTrayCommandManifest();
    QStringList optionIds;
    for (const auto& group : manifest.groups)
        for (const auto& option : group.options)
            optionIds.append(option.id);
    for (const auto& required :
         {QStringLiteral("quick.screenshot"), QStringLiteral("quick.screenshot-fixed"),
          QStringLiteral("quick.screenshot-ocr"), QStringLiteral("quick.screenshot-scrolling"),
          QStringLiteral("quick.screen-record"), QStringLiteral("quick.hide-show-all-windows"),
          QStringLiteral("quick.open-pin-to-screen-management"),
          QStringLiteral("tray.show-main-window"), QStringLiteral("tray.restart-app"),
          QStringLiteral("tray.exit")}) {
        require(optionIds.contains(required),
                "the fixed tray manifest must include every core action");
    }
    for (const auto& option : optionIds) {
        require(!option.contains(QStringLiteral("radial")) &&
                    !option.contains(QStringLiteral("stitch")) &&
                    !option.contains(QStringLiteral("split")) &&
                    !option.contains(QStringLiteral("edit-selected")) &&
                    !option.contains(QStringLiteral("compress")) &&
                    !option.contains(QStringLiteral("translation")) &&
                    !option.contains(QStringLiteral("history")) &&
                    !option.contains(QStringLiteral("delay")) &&
                    !option.contains(QStringLiteral("global-mouse")) &&
                    !option.contains(QStringLiteral("cloud")),
                "removed optional commands must not remain in the fixed tray manifest");
    }

    QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
    require(menu != nullptr, "the fixed tray manifest must create a context menu");
    QHash<QString, QAction*> actions;
    for (QAction* action : menu->actions()) {
        if (action == nullptr || action->isSeparator())
            continue;
        const QString id = action->data().toString();
        if (!id.isEmpty())
            actions.insert(id, action);
    }
    for (const auto& id : optionIds)
        require(actions.contains(id), "every fixed manifest option must appear in the tray menu");

    int showMainRequests = 0;
    int restartRequests = 0;
    int exitRequests = 0;
    QVector<Action> quickActions;
    const auto showConnection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::showMainWindowRequested,
        [&] { ++showMainRequests; });
    const auto restartConnection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::restartRequested,
        [&] { ++restartRequests; });
    const auto exitConnection =
        QObject::connect(&controller, &snow_shot::presentation::SystemTrayController::exitRequested,
                         [&] { ++exitRequests; });
    const auto quickConnection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::quickActionRequested,
        [&](Action action) { quickActions.append(action); });

    actions.value(QStringLiteral("quick.screenshot"))->trigger();
    actions.value(QStringLiteral("tray.show-main-window"))->trigger();
    actions.value(QStringLiteral("tray.restart-app"))->trigger();
    actions.value(QStringLiteral("tray.exit"))->trigger();
    actions.value(QStringLiteral("quick.screenshot-ocr"))->trigger();
    require(showMainRequests == 1 && restartRequests == 1 && exitRequests == 1 &&
                quickActions == QVector<Action>{Action::Screenshot, Action::ScreenshotOcr},
            "fixed tray actions must dispatch their dedicated requests exactly once");

    QAction* globalShortcuts = actions.value(QStringLiteral("quick.toggle-global-hotkeys"));
    require(globalShortcuts != nullptr && globalShortcuts->isCheckable(),
            "global shortcut suppression must remain a checkable tray action");
    controller.setQuickActionChecked(Action::ToggleGlobalShortcuts, true);
    require(globalShortcuts->isChecked(), "manual suppression state must mirror into the tray");
    controller.setQuickActionChecked(Action::ToggleGlobalShortcuts, false);
    require(!globalShortcuts->isChecked(), "clearing suppression must uncheck the tray entry");

    QObject::disconnect(showConnection);
    QObject::disconnect(restartConnection);
    QObject::disconnect(exitConnection);
    QObject::disconnect(quickConnection);
    menu->dismissPopup();
    drainMenus();
}

void verifyFullscreenSuppressionBadge(snow_shot::presentation::SystemTrayController& controller,
                                      const QTemporaryDir& storageDirectory) {
    using Action = snow_shot::presentation::GlobalShortcutAction;
    auto* trayIcon =
        controller.findChild<QSystemTrayIcon*>(QStringLiteral("snowShotSystemTrayIcon"));
    require(trayIcon != nullptr, "fullscreen suppression requires a tray icon");
    QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
    require(menu != nullptr, "fullscreen suppression requires a tray menu");
    QAction* manualToggle = nullptr;
    for (auto* action : menu->actions()) {
        if (action && action->data().toString() == QStringLiteral("quick.toggle-global-hotkeys")) {
            manualToggle = action;
        }
    }
    require(manualToggle != nullptr, "the manual toggle must be available for state checks");
    int quickActions = 0;
    const auto connection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::quickActionRequested,
        &controller, [&](Action) { ++quickActions; });
    const auto artwork = [&]() { return trayIcon->icon().pixmap(QSize(32, 32), 1.0).toImage(); };
    const auto verify = [&]() {
        const QImage original = artwork();
        controller.setQuickActionChecked(Action::ToggleDisableOnFocusedFullscreenWindow, true);
        require(artwork() == original,
                "enabling the fullscreen setting alone must not add a badge");
        controller.setQuickActionChecked(Action::ToggleGlobalShortcuts, true);
        const QImage disabled = artwork();
        require(disabled != original, "manual disablement must provide the reference badge");
        controller.setQuickActionChecked(Action::ToggleGlobalShortcuts, false);
        controller.setFocusedFullscreenSuppressionActive(true);
        require(
            artwork() == disabled && !manualToggle->isChecked(),
            "fullscreen suppression uses the disabled badge without checking the manual toggle");
        controller.show();
        require(artwork() == disabled, "tray refresh must retain the fullscreen suppression badge");
        controller.setQuickActionChecked(Action::ToggleGlobalShortcuts, true);
        controller.setFocusedFullscreenSuppressionActive(false);
        require(artwork() == disabled && manualToggle->isChecked(),
                "leaving fullscreen must preserve the badge when shortcuts are manually disabled");
        controller.setFocusedFullscreenSuppressionActive(true);
        controller.setQuickActionChecked(Action::ToggleGlobalShortcuts, false);
        require(artwork() == disabled && !manualToggle->isChecked(),
                "re-enabling manual shortcuts must retain the badge while fullscreen is focused");
        controller.setFocusedFullscreenSuppressionActive(false);
        require(artwork() == original, "clearing both disablement reasons restores tray artwork");
    };
    for (const auto& selection : {QStringLiteral("default"), QStringLiteral("light"),
                                  QStringLiteral("dark"), QStringLiteral("snow-default"),
                                  QStringLiteral("snow-light"), QStringLiteral("snow-dark")}) {
        controller.setIconSelection(selection);
        verify();
    }
    const QString customPath = storageDirectory.filePath(QStringLiteral("fullscreen-tray.png"));
    QImage custom(32, 32, QImage::Format_ARGB32_Premultiplied);
    custom.fill(Qt::blue);
    require(custom.save(customPath), "save the fullscreen suppression custom icon fixture");
    controller.setCustomIconPath(customPath);
    verify();
    controller.setCustomIconPath(storageDirectory.filePath(QStringLiteral("missing.png")));
    verify();
    require(quickActions == 0,
            "suppression and manual state synchronization never dispatch commands");
    QObject::disconnect(connection);
    menu->dismissPopup();
    drainMenus();
}

void verifyTraySkins(snow_shot::presentation::SystemTrayController& controller,
                     const QTemporaryDir& directory) {
    using snow_shot::presentation::MainWindowSkinController;
    auto& configuration = snow_shot::storage::ApplicationStorage::instance().configuration();
    QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
    if (menu->nativeMenuEnabled()) {
        auto* previous = MainWindowSkinController::existingInstance();
        QStyle* previousStyle = menu->style();
        require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_path"),
                                       directory.filePath(QStringLiteral("native-skin.png"))),
                "the native skin fixture accepts a configured path");
        require(menu->style() == previousStyle && menu->backgroundFrame().image.isNull() &&
                    MainWindowSkinController::existingInstance() == previous,
                "native tray menus ignore skins without allocating a renderer");
        require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_path"), QString()),
                "restore the empty native skin path");
    }
    menu->setNativeMenuEnabled(false);
    auto* previousController = MainWindowSkinController::existingInstance();
    menu->popupAt(QPoint(20, 20));
    require(menu->backgroundFrame().image.isNull() &&
                MainWindowSkinController::existingInstance() == previousController,
            "an unskinned popup allocates no skin service");
    menu->dismissPopup();
    drainMenus();
    require(!menu, "an unskinned tray popup retires completely after hiding");

    const QString skinPath = directory.filePath(QStringLiteral("tray-skin.png"));
    QImage skin(64, 64, QImage::Format_ARGB32_Premultiplied);
    skin.fill(QColor(213, 43, 79));
    require(skin.save(skinPath), "the tray skin fixture is writable");
    require(configuration.setValues({{QStringLiteral("interface/skin_opacity"), 0},
                                     {QStringLiteral("interface/tray_menu_skin_path"), skinPath}}),
            "configure a skin without opacity");
    for (int depth = 0; depth < 3; ++depth) {
        menu = controller.createContextMenu();
        menu->setNativeMenuEnabled(false);
        menu->popupAt(QPoint(20, 20));
        auto* popup = menu.data();
        if (depth >= 1) {
            popup = qobject_cast<adqt::widgets::AdContextMenu*>(
                menuActionNamed(popup, QStringLiteral("systemTrayWindowGroupAction"))->menu());
            popup->popupAt(QPoint(330, 20));
        }
        if (depth >= 2) {
            popup = qobject_cast<adqt::widgets::AdContextMenu*>(
                menuActionNamed(popup, QStringLiteral("systemTrayDeleteSpecifiedGroupAction"))
                    ->menu());
            popup->popupAt(QPoint(640, 20));
        }
        require(popup->backgroundFrame().image.isNull() &&
                    MainWindowSkinController::existingInstance() == previousController,
                "zero-opacity menus at every depth allocate no renderer");
        menu->dismissPopup();
        drainMenus();
        require(!menu, "each zero-opacity popup tree retires after hiding");
    }
    require(
        configuration.setValues(
            {{QStringLiteral("interface/skin_display_mode"), QStringLiteral("contain")},
             {QStringLiteral("interface/skin_blur_level"), 0},
             {QStringLiteral("interface/skin_mask_opacity"), 20},
             {QStringLiteral("interface/skin_opacity"), 73},
             {QStringLiteral("interface/tray_menu_skin_position"), QStringLiteral("top_left")}}),
        "configure shared skin effects and independent tray placement");
    menu = controller.createContextMenu();
    menu->setNativeMenuEnabled(false);
    menu->popupAt(QPoint(20, 20));
    QPointer<adqt::widgets::AdContextMenu> group = qobject_cast<adqt::widgets::AdContextMenu*>(
        menuActionNamed(menu, QStringLiteral("systemTrayWindowGroupAction"))->menu());
    group->popupAt(QPoint(330, 20));
    QPointer<adqt::widgets::AdContextMenu> deletion = qobject_cast<adqt::widgets::AdContextMenu*>(
        menuActionNamed(group, QStringLiteral("systemTrayDeleteSpecifiedGroupAction"))->menu());
    deletion->popupAt(QPoint(640, 20));
    waitFor(
        [&] {
            return !menu->backgroundFrame().image.isNull() &&
                   !group->backgroundFrame().image.isNull() &&
                   !deletion->backgroundFrame().image.isNull();
        },
        "each visible popup prepares its own frame");
    auto* skinController = MainWindowSkinController::existingInstance();
    require(skinController && skinController->diagnostics().decodeJobs == 1,
            "one popup tree shares a single decoded skin source");
    for (auto* popup : {menu.data(), group.data(), deletion.data()}) {
        const auto frame = popup->backgroundFrame();
        require(qAbs(frame.normalizedPlacement.x()) < 0.001 &&
                    qAbs(frame.normalizedPlacement.y()) < 0.001 &&
                    qAbs(frame.imageOpacity - 0.73) < 0.001 &&
                    qAbs(frame.maskOpacity - 0.20) < 0.001,
                "every menu uses independent placement with common effects");
    }
    require(configuration.setValue(QStringLiteral("interface/skin_opacity"), 0),
            "disable loaded skins");
    waitFor([&] { return !skinController->diagnostics().busy; },
            "retire invisible render resources");
    require(skinController->diagnostics().retainedBytes == 0 &&
                skinController->diagnostics().executorCount == 0 &&
                skinController->diagnostics().scratchRetainedBytes == 0,
            "zero opacity releases decoded images, workers and scratch buffers");
    require(configuration.setValue(QStringLiteral("interface/skin_opacity"), 73),
            "reactivate visible skins");
    waitFor([&] { return !deletion->backgroundFrame().image.isNull(); },
            "reattach visible submenu frames");
    const auto decoded = skinController->diagnostics().decodeJobs;
    require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_position"),
                                   QStringLiteral("bottom_right")),
            "change tray placement live");
    waitFor(
        [&] {
            const auto frame = deletion->backgroundFrame();
            return !frame.image.isNull() &&
                   qAbs(frame.normalizedPlacement.x() + frame.normalizedPlacement.width() - 1.0) <
                       0.001 &&
                   qAbs(frame.normalizedPlacement.y() + frame.normalizedPlacement.height() - 1.0) <
                       0.001;
        },
        "a visible nested submenu follows live placement changes");
    require(skinController->diagnostics().decodeJobs == decoded,
            "placement changes reuse decoded source");
    deletion->dismissPopup();
    drainMenus();
    require(!deletion && group && menu, "a hidden nested submenu releases its frame and object");
    group->dismissPopup();
    drainMenus();
    require(!group && menu, "a hidden group submenu releases its frame and object");
    menu->resize(menu->width() + 37, menu->height() + 11);
    const int extent = qRound(std::min(menu->width(), menu->height()) * menu->devicePixelRatioF());
    waitFor([&] { return menu->backgroundFrame().image.size() == QSize(extent, extent); },
            "viewport changes prepare a new frame without decoding the source");
    require(skinController->diagnostics().decodeJobs == decoded,
            "resizing reuses the shared source");
    require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_path"),
                                   directory.filePath(QStringLiteral("missing-tray-skin.png"))),
            "replace the skin with a failing source");
    waitFor(
        [&] {
            return skinController->hasError(snow_shot::presentation::SkinSurface::TrayMenu) &&
                   menu->backgroundFrame().image.isNull();
        },
        "a failed replacement releases stale frames and restores the themed menu");
    require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_path"), QString()),
            "clear the failed skin");
    QPointer<MainWindowSkinController> retiring = skinController;
    waitFor([] { return MainWindowSkinController::existingInstance() == nullptr; },
            "retire the last skin controller");
    require(configuration.setValue(QStringLiteral("interface/tray_menu_skin_path"), skinPath),
            "reenable while the previous controller is retiring");
    auto* reenabled = MainWindowSkinController::existingInstance();
    require(reenabled && reenabled != retiring,
            "a visible popup attaches to the new active controller");
    drainMenus();
    require(!retiring, "release the retired skin controller");
    waitFor([&] { return !menu->backgroundFrame().image.isNull(); },
            "restore the visible popup skin");
    menu->dismissPopup();
    drainMenus();
    require(!menu, "hiding a skinned root releases its entire popup session");
    menu = controller.createContextMenu();
    menu->setNativeMenuEnabled(false);
    menu->popupAt(QPoint(20, 20));
    waitFor([&] { return !menu->backgroundFrame().image.isNull(); },
            "a fresh popup restores its configured skin");
    menu->dismissPopup();
    drainMenus();
    require(configuration.setValues(
                {{QStringLiteral("interface/tray_menu_skin_path"), QString()},
                 {QStringLiteral("interface/skin_display_mode"), QStringLiteral("overlay")},
                 {QStringLiteral("interface/skin_mask_opacity"), 80},
                 {QStringLiteral("interface/skin_opacity"), 100},
                 {QStringLiteral("interface/tray_menu_skin_position"), QStringLiteral("center")}}),
            "restore skin settings");
}

bool hasTrayMenu() {
    for (auto* widget : QApplication::topLevelWidgets())
        if (widget->objectName() == QStringLiteral("systemTrayMenu"))
            return true;
    return false;
}

void verifyLazyGroupMenuRefresh() {
    snow_shot::presentation::PinnedWindowGroupManager groups;
    snow_shot::presentation::SystemTrayController controller(
        snow_shot::presentation::settings::builtInTrayCommandManifest(), &groups);
    require(!hasTrayMenu(), "constructing a tray allocates no menus");
    for (int index = 0; index < 20; ++index)
        groups.registerPendingPin(QStringLiteral("lazy-tray-%1").arg(index),
                                  QStringLiteral("default"));
    require(!hasTrayMenu(), "background state changes allocate no hidden menus");
    QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
    menu->setNativeMenuEnabled(false);
    menu->popupAt(QPoint(20, 20));
    auto* header = menuActionNamed(menu, QStringLiteral("systemTrayWindowGroupAction"));
    require(header && header->menu()->actions().isEmpty(),
            "root opening leaves group content unallocated");
    QPointer<adqt::widgets::AdContextMenu> group =
        qobject_cast<adqt::widgets::AdContextMenu*>(header->menu());
    group->popupAt(QPoint(330, 20));
    requireGroupAction(group,
                       menuActionNamed(group, QStringLiteral("systemTrayGroupAction-default")),
                       QStringLiteral("Default"), QStringLiteral("20/20"),
                       "submenu opening snapshots the latest pending counts");
    const auto groupActions = group->actions();
    require(groupActions.size() == 5 && groupActions.at(1)->isSeparator() &&
                groupActions.at(2)->objectName() == QStringLiteral("systemTrayNewGroupAction") &&
                groupActions.at(3)->objectName() ==
                    QStringLiteral("systemTrayDeleteEmptyGroupsAction") &&
                groupActions.at(4)->objectName() ==
                    QStringLiteral("systemTrayDeleteSpecifiedGroupAction"),
            "the tray group list is followed by a single separator and its group commands");
    groups.completePendingPin(QStringLiteral("lazy-tray-0"));
    QCoreApplication::processEvents();
    requireGroupAction(
        group, menuActionNamed(group, QStringLiteral("systemTrayGroupAction-default")),
        QStringLiteral("Default"), QStringLiteral("19/19"), "visible groups follow owner updates");
    QPointer<QAction> previous =
        menuActionNamed(group, QStringLiteral("systemTrayGroupAction-default"));
    group->dismissPopup();
    drainMenus();
    require(!group && !previous && menu && header->menu()->actions().isEmpty(),
            "hiding groups retires their actions and leaves an empty shell");
    groups.completePendingPin(QStringLiteral("lazy-tray-1"));
    group = qobject_cast<adqt::widgets::AdContextMenu*>(header->menu());
    group->popupAt(QPoint(330, 20));
    requireGroupAction(group,
                       menuActionNamed(group, QStringLiteral("systemTrayGroupAction-default")),
                       QStringLiteral("Default"), QStringLiteral("18/18"),
                       "reopening groups creates a fresh snapshot");
    menu->dismissPopup();
    drainMenus();
    require(!menu && !group && !hasTrayMenu(), "hiding the tray root releases every menu resource");
    for (int index = 2; index < 20; ++index)
        groups.completePendingPin(QStringLiteral("lazy-tray-%1").arg(index));
}

void verifyHideShowTrayAction(snow_shot::presentation::SystemTrayController& controller) {
    using Action = snow_shot::presentation::GlobalShortcutAction;
    QPointer<adqt::widgets::AdContextMenu> menu = controller.createContextMenu();
    require(menu != nullptr, "hide/show tray action requires a context menu");
    QAction* hideShow = nullptr;
    for (auto* action : menu->actions())
        if (action && action->data().toString() == QStringLiteral("quick.hide-show-all-windows"))
            hideShow = action;
    require(hideShow != nullptr && hideShow->isVisible() &&
                hideShow->text() == QStringLiteral("Hide/show all windows"),
            "hide/show must remain a fixed, visible tray action with the canonical title");
    QVector<Action> actions;
    const auto connection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::quickActionRequested,
        &controller, [&](Action action) { actions.append(action); });
    hideShow->trigger();
    require(actions == QVector<Action>{Action::HideShowAllWindows},
            "hide/show tray action must dispatch the shared global action exactly once");
    QObject::disconnect(connection);
    menu->dismissPopup();
    drainMenus();
}

void verifyThemeIcons(const QTemporaryDir& directory) {
    using adqt::theme::ThemeScheme;
    using snow_shot::presentation::GlobalShortcutAction;
    using snow_shot::presentation::SystemTrayController;
    auto& theme = adqt::theme::ThemeManager::instance();
    const auto originalConfig = theme.config();
    theme.setColorScheme(ThemeScheme::Light);
    SystemTrayController controller;
    auto* tray = controller.findChild<QSystemTrayIcon*>();
    require(tray != nullptr, "theme icon checks require a tray icon");
    const auto source = [&]() { return tray->property("resolvedIconSource").toString(); };
    const QString lightResource = QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-dark.png");
    const QString darkResource =
        QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-light.png");
    controller.setIconSelection(QStringLiteral("dark"));
    controller.setDarkIconSelection(QStringLiteral("snow-light"));
    require(source() == lightResource &&
                controller.darkIconSelection() == QStringLiteral("snow-light"),
            "editing dark icon settings must preserve the active light icon");
    theme.setColorScheme(ThemeScheme::Dark);
    require(source() == darkResource,
            "entering dark theme must immediately select its bundled icon");
    controller.setIconSelection(QStringLiteral("snow-dark"));
    require(source() == darkResource, "regular icon edits must preserve the dedicated dark icon");
    theme.setColorScheme(ThemeScheme::Light);
    require(source() == QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-dark.png"),
            "returning to light theme must restore its independent icon selection");

    const QString regularPath = directory.filePath(QStringLiteral("regular-theme-icon.png"));
    const QString darkPath = directory.filePath(QStringLiteral("dark-theme-icon.png"));
    QImage regularImage(32, 32, QImage::Format_ARGB32_Premultiplied);
    regularImage.fill(QColor(31, 107, 53));
    QImage darkImage(32, 32, QImage::Format_ARGB32_Premultiplied);
    darkImage.fill(QColor(53, 71, 211));
    require(regularImage.save(regularPath) && darkImage.save(darkPath),
            "custom theme icon fixtures must be writable");
    controller.setCustomIconPath(regularPath);
    controller.setDarkCustomIconPath(darkPath);
    require(source() == regularPath && controller.darkCustomIconPath() == darkPath,
            "editing the dark custom path must preserve the regular custom icon");
    theme.setColorScheme(ThemeScheme::Dark);
    require(source() == darkPath &&
                tray->icon().pixmap(QSize(32, 32), 1.0).toImage().pixelColor(16, 16) ==
                    darkImage.pixelColor(16, 16),
            "a valid dark custom icon must override the dark bundled choice");
    const auto decodeCount = tray->property("customIconDecodeCount").toULongLong();
    theme.setDensity(adqt::theme::ThemeDensity::Compact);
    controller.show();
    controller.show();
    require(tray->property("customIconDecodeCount").toULongLong() == decodeCount,
            "unrelated theme updates and tray refreshes must reuse the active custom icon");
    theme.setDensity(adqt::theme::ThemeDensity::Comfortable);
    controller.setDarkCustomIconPath(directory.filePath(QStringLiteral("missing-dark.png")));
    require(source() == darkResource,
            "invalid dark custom files must fall back to the selected dark bundled icon");
    controller.setDarkCustomIconPath(QString());
    require(source() == darkResource,
            "a dedicated dark bundled choice must override the regular custom image");
    controller.setDarkIconSelection(QStringLiteral("inherit"));
    require(source() == regularPath,
            "inherited dark settings must preserve existing custom icon configurations");
    controller.setDarkCustomIconPath(darkPath);
    require(source() == darkPath, "a dark custom image must also override inherited settings");
    controller.setDarkCustomIconPath(directory.filePath(QStringLiteral("missing-dark.png")));
    require(source() == QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-dark.png"),
            "an invalid dark override with inheritance must fall back to the regular bundled icon");
    controller.setDarkCustomIconPath(QString());
    controller.setCustomIconPath(QString());
    require(source() == QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-dark.png"),
            "inherited dark settings must preserve existing bundled icon configurations");
    controller.setDarkIconSelection(QStringLiteral("snow-light"));
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, true);
    const auto requireBadge = [&]() {
        const QColor badge = tray->icon().pixmap(QSize(32, 32), 1.0).toImage().pixelColor(12, 12);
        require(badge.red() > 180 && badge.green() < 100 && badge.blue() < 100 &&
                    !tray->icon().isMask(),
                "theme changes must preserve the disabled-shortcuts badge and icon colors");
    };
    theme.setColorScheme(ThemeScheme::Light);
    requireBadge();
    theme.setColorScheme(ThemeScheme::Dark);
    requireBadge();
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, false);
    SystemTrayController initiallyDark;
    initiallyDark.setDarkIconSelection(QStringLiteral("snow-light"));
    require(
        initiallyDark.findChild<QSystemTrayIcon*>()->property("resolvedIconSource").toString() ==
            darkResource,
        "controllers created in dark theme must resolve the dark icon before a theme transition");
    controller.setDarkIconSelection(QStringLiteral("unsupported"));
    require(controller.darkIconSelection() == QStringLiteral("inherit"),
            "unsupported dark selections must return to the compatible inherited default");
    theme.setConfig(originalConfig);
}

void verifySystemIconColor(const QTemporaryDir& directory) {
    using snow_shot::presentation::GlobalShortcutAction;
    using snow_shot::presentation::SystemTrayController;
    using ThemeScheme = adqt::theme::ThemeScheme;
    auto& theme = adqt::theme::ThemeManager::instance();
    const auto originalConfig = theme.config();
    theme.setColorScheme(ThemeScheme::Light);
    SystemTrayController controller;
    auto* tray = controller.findChild<QSystemTrayIcon*>();
    require(tray && !controller.useSystemIconColor() && !tray->icon().isMask(),
            "system icon coloring must default off and preserve the original artwork");
    const auto source = [&]() { return tray->property("resolvedIconSource").toString(); };
    const auto requireSystemColor = [&]() {
#ifdef Q_OS_MACOS
        require(tray->icon().isMask(), "macOS must receive a template icon when enabled");
#else
        require(!tray->icon().isMask(), "system icon coloring must have no effect outside macOS");
#endif
    };
    const QString originalSource = source();
    controller.setUseSystemIconColor(true);
    require(controller.useSystemIconColor() && source() == originalSource,
            "enabling system coloring must immediately update the existing icon");
    requireSystemColor();
    for (const auto& selection : {QStringLiteral("default"), QStringLiteral("light"),
                                  QStringLiteral("dark"), QStringLiteral("snow-default"),
                                  QStringLiteral("snow-light"), QStringLiteral("snow-dark")}) {
        controller.setIconSelection(selection);
        controller.show();
        requireSystemColor();
    }
    controller.setDarkIconSelection(QStringLiteral("snow-light"));
    theme.setColorScheme(ThemeScheme::Dark);
    require(source() == QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-light.png"),
            "system coloring must preserve the independent dark theme artwork selection");
    requireSystemColor();
    theme.setColorScheme(ThemeScheme::Light);
    requireSystemColor();

    const QString path = directory.filePath(QStringLiteral("system-color-icon.png"));
    QImage custom(32, 32, QImage::Format_ARGB32_Premultiplied);
    custom.fill(QColor(31, 107, 53));
    require(custom.save(path), "system icon coloring requires writable custom artwork");
    controller.setCustomIconPath(path);
    require(source() == path, "system coloring must retain custom artwork");
    requireSystemColor();
    const auto decodeCount = tray->property("customIconDecodeCount").toULongLong();
    const QImage originalImage = tray->icon().pixmap(QSize(32, 32), 1.0).toImage();
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, true);
    requireSystemColor();
#ifdef Q_OS_MACOS
    const auto requireTemplateBadge = [&]() {
        requireSystemColor();
        for (const int size : {16, 32, 64}) {
            const QImage image = tray->icon().pixmap(QSize(size, size), 1.0).toImage();
            require(image.pixelColor(size * 6 / 16, size * 6 / 16).alpha() > 200 &&
                        image.pixelColor(size / 2 - 1, size / 2).alpha() < 128,
                    "the template badge must have an opaque body and a transparent slash");
        }
    };
    requireTemplateBadge();
    controller.setFocusedFullscreenSuppressionActive(true);
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, false);
    controller.show();
    requireTemplateBadge();
    controller.setFocusedFullscreenSuppressionActive(false);
#else
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, false);
#endif
    require(tray->icon().pixmap(QSize(32, 32), 1.0).toImage() == originalImage,
            "clearing disabled state must restore the original custom artwork");
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, true);
    controller.setUseSystemIconColor(false);
    const QColor badge = tray->icon().pixmap(QSize(32, 32), 1.0).toImage().pixelColor(12, 12);
    require(!tray->icon().isMask() && badge.red() > 180 && badge.green() < 100 &&
                badge.blue() < 100,
            "disabling system coloring must immediately restore the red badge");
    controller.setQuickActionChecked(GlobalShortcutAction::ToggleGlobalShortcuts, false);
    require(tray->icon().pixmap(QSize(32, 32), 1.0).toImage() == originalImage &&
                tray->property("customIconDecodeCount").toULongLong() == decodeCount,
            "color toggles must preserve artwork and reuse the decoded custom image");
    controller.setUseSystemIconColor(true);
    controller.setCustomIconPath(directory.filePath(QStringLiteral("missing-system-icon.png")));
    requireSystemColor();
    require(source() == QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-dark.png"),
            "invalid custom artwork must retain system coloring on the bundled fallback");
    theme.setConfig(originalConfig);
}

void verifyRecordingExportMessage(snow_shot::presentation::SystemTrayController& controller,
                                  const QTemporaryDir& storageDirectory) {
    using Action = snow_shot::platform::SystemNotificationAction;
    auto* trayIcon =
        controller.findChild<QSystemTrayIcon*>(QStringLiteral("snowShotSystemTrayIcon"));
    require(trayIcon != nullptr, "recording export notifications require a tray icon");
    QStringList openedPaths;
    int aboutRequests = 0;
    const auto recordingConnection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::openRecordingFileRequested,
        &controller, [&](const QString& path) { openedPaths.append(path); });
    const auto aboutConnection = QObject::connect(
        &controller, &snow_shot::presentation::SystemTrayController::openAboutRequested,
        &controller, [&] { ++aboutRequests; });
    const QString first = storageDirectory.filePath(QStringLiteral("Video exports/first clip.mp4"));
    const QString second =
        storageDirectory.filePath(QStringLiteral("Video exports/second clip.mp4"));
    controller.showRecordingExportMessage(first);
    QCoreApplication::processEvents();
    requireBalloon(trayIcon, QStringLiteral("Video export completed"),
                   QDir::toNativeSeparators(first), QSystemTrayIcon::Information,
                   "recording notification must display the exported file path");
    clickNotification(controller, trayIcon, Action::OpenRecording, first);
    QCoreApplication::processEvents();
    require(openedPaths == QStringList{first} && aboutRequests == 0,
            "clicking a recording notification must open exactly its exported file");
    controller.showRecordingExportMessage(second);
    clickNotification(controller, trayIcon, Action::OpenRecording, second);
    QCoreApplication::processEvents();
    require(openedPaths == QStringList{first, second},
            "recording notification clicks must retain their own exported file");
    controller.showWarningMessage(QStringLiteral("Warning"), QStringLiteral("Capture unavailable"));
    clickNotification(controller, trayIcon, Action::None);
    QCoreApplication::processEvents();
    require(openedPaths.size() == 2,
            "warning notifications must clear the previous recording action");
    controller.showUpdateMessage(QStringLiteral("Update ready"));
    clickNotification(controller, trayIcon, Action::OpenAbout);
    QCoreApplication::processEvents();
    require(openedPaths.size() == 2 && aboutRequests == 1,
            "update notifications must keep their About action");
    controller.showRecordingExportMessage({});
    QCoreApplication::processEvents();
    require(openedPaths.size() == 2 && aboutRequests == 1,
            "empty export paths must not create notifications");
    QObject::disconnect(recordingConnection);
    QObject::disconnect(aboutConnection);
}

} // namespace

int main(int argc, char* argv[]) {
    const QString applicationName =
        QStringLiteral("system-tray-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QCoreApplication::setOrganizationName(QStringLiteral("SnowShotTests"));
    QCoreApplication::setApplicationName(applicationName);

    QApplication application(argc, argv);
    verifyTrayMenuPosition();
    if (application.arguments().contains(QStringLiteral("--menu-position-only")))
        return 0;

    if (application.arguments().contains(QStringLiteral("--group-refresh-only"))) {
        verifyLazyGroupMenuRefresh();
        return 0;
    }

    if (application.arguments().contains(QStringLiteral("--skin-only"))) {
        snow_shot::presentation::SystemTrayController beforeStorage;
        require(!snow_shot::storage::ApplicationStorage::instance().isInitialized() &&
                    snow_shot::presentation::MainWindowSkinController::existingInstance() ==
                        nullptr,
                "constructing a tray before storage initialization must remain safe and lazy");
    }

    QTemporaryDir storageDirectory;
    require(storageDirectory.isValid(), "temporary storage directory should be available");
    static_cast<void>(snow_shot::storage::ApplicationStorage::instance().initialize(
        {storageDirectory.path(), storageDirectory.path(), 8000}));
    auto& languageManager = snow_shot::presentation::LanguageManager::instance();
    require(languageManager.setLanguage(QStringLiteral("en_US")),
            "English should be available from the English catalog");
    snow_shot::presentation::SystemTrayController controller;

    const auto finish = [&](int result) {
        snow_shot::storage::ApplicationStorage::instance().shutdown();
        return result;
    };

    if (application.arguments().contains(QStringLiteral("--capture-input-only"))) {
        verifyCaptureDismissesTrayMenus(controller);
        return finish(0);
    }
    if (application.arguments().contains(QStringLiteral("--theme-icons-only"))) {
        verifyThemeIcons(storageDirectory);
        verifySystemIconColor(storageDirectory);
        return finish(0);
    }
    if (application.arguments().contains(QStringLiteral("--fullscreen-suppression-only"))) {
        verifyFullscreenSuppressionBadge(controller, storageDirectory);
        return finish(0);
    }
    if (application.arguments().contains(QStringLiteral("--hide-show-tray-only"))) {
        verifyHideShowTrayAction(controller);
        return finish(0);
    }
    if (application.arguments().contains(QStringLiteral("--configured-menu-only"))) {
        verifyConfiguredTrayMenuOptions(controller);
        return finish(0);
    }
    if (application.arguments().contains(QStringLiteral("--recording-export-only"))) {
        verifyRecordingExportMessage(controller, storageDirectory);
        return finish(0);
    }
#ifdef Q_OS_MACOS
    if (application.arguments().contains(QStringLiteral("--native-menu"))) {
        int result = 1;
        QTimer::singleShot(0, &application, [&]() {
            result = runNativeSystemTrayMenuTests(controller);
            application.exit(result);
        });
        application.exec();
        return finish(result);
    }
#endif
    if (application.arguments().contains(QStringLiteral("--skin-only"))) {
        verifyTraySkinDestruction(controller);
        verifyTraySkins(controller, storageDirectory);
        return finish(0);
    }

    auto* trayIcon =
        controller.findChild<QSystemTrayIcon*>(QStringLiteral("snowShotSystemTrayIcon"));
    require(trayIcon != nullptr, "the controller should own a system tray icon");
    require(!trayIcon->icon().isNull(), "the bundled tray icon should load");
    verifyConfiguredTrayMenuOptions(controller);
    controller.show();
    require(trayIcon->isVisible(), "show should make the tray icon visible");
    controller.setEnabled(false);
    require(!controller.isEnabled() && !trayIcon->isVisible(),
            "disabling the tray should hide it immediately");
    controller.setEnabled(true);
    require(controller.isEnabled(), "enabling the tray should restore it");
    verifyRecordingExportMessage(controller, storageDirectory);
    return finish(0);
}
