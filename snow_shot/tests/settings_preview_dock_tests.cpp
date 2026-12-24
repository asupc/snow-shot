#include "snow_shot/presentation/components/settingspreviewdock.h"
#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/presentation/settings/settingscatalog.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/storage/applicationstorage.h"

#include <QAbstractButton>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFontDatabase>
#include <QFrame>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QPalette>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

namespace {
using namespace snow_shot::presentation::settings;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void drainEvents() {
    for (int i = 0; i < 4; ++i) {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::PolishRequest);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCoreApplication::processEvents();
    }
}

bool imageHasContrast(const QImage& image) {
    if (image.isNull() || image.width() < 20 || image.height() < 20) {
        return false;
    }
    const QColor first = image.pixelColor(image.width() / 2, image.height() / 2);
    for (int y = 2; y < image.height(); y += qMax(4, image.height() / 24)) {
        for (int x = 2; x < image.width(); x += qMax(4, image.width() / 16)) {
            if (image.pixelColor(x, y) != first) {
                return true;
            }
        }
    }
    return false;
}

void sendsKey(QWidget* target, int key, Qt::KeyboardModifiers modifiers,
              const QString& text = QString()) {
    QKeyEvent press(QEvent::KeyPress, key, modifiers, text);
    QCoreApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, modifiers, text);
    QCoreApplication::sendEvent(target, &release);
}

void runHotkeyChecks(SettingsPreviewDock& dock) {
    dock.setPageId(QStringLiteral("global-hotkeys"));
    drainEvents();

    auto* pad = dock.findChild<QFrame*>(QStringLiteral("previewHotkeyPad"));
    auto* live = dock.findChild<QLabel*>(QStringLiteral("previewHotkeyLiveKeys"));
    auto* match = dock.findChild<QLabel*>(QStringLiteral("previewHotkeyMatchLabel"));
    auto* history = dock.findChild<QLabel*>(QStringLiteral("previewHotkeyHistory"));
    auto* quick = dock.findChild<QAbstractButton*>(QStringLiteral("previewHotkeyQuick_0"));
    require(pad != nullptr && live != nullptr && match != nullptr && history != nullptr &&
                quick != nullptr,
            "hotkey preview exposes its interactive controls");

    const QString placeholder = live->text();
    require(!placeholder.isEmpty(), "hotkey pad starts with a placeholder prompt");
    sendsKey(pad, Qt::Key_P, Qt::ControlModifier | Qt::AltModifier, QStringLiteral("p"));
    drainEvents();
    require(live->text() != placeholder && !live->text().isEmpty(),
            "pressing a combination on the pad updates the live key readout");
    require(!history->text().isEmpty(), "pad events are recorded in the history readout");

    sendsKey(pad, Qt::Key_Escape, Qt::NoModifier);
    drainEvents();
    require(live->text() == placeholder, "Escape resets the live key readout placeholder");

    quick->click();
    drainEvents();
    require(!history->text().isEmpty(), "quick action buttons trigger simulated hotkey events");
}

void runViewfinderChecks(SettingsPreviewDock& dock, SettingsRuntimeSession& session) {
    dock.setPageId(QStringLiteral("screenshots"));
    drainEvents();

    auto* canvas = dock.findChild<QWidget*>(QStringLiteral("previewViewfinderCanvas"));
    auto* guidesBtn = dock.findChild<QAbstractButton*>(QStringLiteral("previewToggleGuidesButton"));
    auto* shutterBtn = dock.findChild<QAbstractButton*>(QStringLiteral("previewShutterButton"));
    auto* status = dock.findChild<QLabel*>(QStringLiteral("previewViewfinderStatus"));
    require(canvas != nullptr && guidesBtn != nullptr && shutterBtn != nullptr &&
                status != nullptr,
            "viewfinder preview exposes canvas and controls");

    const QColor originalBorder =
        session.colorValue(SettingsColorBinding::SelectionBorderColor);
    QColor vivid(QStringLiteral("#00E676"));
    vivid.setAlpha(originalBorder.alpha());
    const QImage before = canvas->grab().toImage();
    require(session.applyColorValue(SettingsColorBinding::SelectionBorderColor, vivid),
            "apply a vivid selection border color");
    drainEvents();
    canvas->update();
    drainEvents();
    require(canvas->grab().toImage() != before,
            "changing the border color setting repaints the live viewfinder canvas");
    require(session.applyColorValue(SettingsColorBinding::SelectionBorderColor, originalBorder),
            "restore the original selection border color");
    drainEvents();

    const QString guidesBefore = guidesBtn->text();
    guidesBtn->click();
    drainEvents();
    require(guidesBtn->text() != guidesBefore && !guidesBtn->text().isEmpty(),
            "guide toggle button flips its localized label");
    guidesBtn->click();
    drainEvents();

    const QString statusBefore = status->text();
    shutterBtn->click();
    drainEvents();
    require(status->text() != statusBefore, "shutter button increments preview capture status");
}

void runGeneralAndThemeChecks(SettingsPreviewDock& dock, SettingsRuntimeSession& session) {
    dock.setPageId(QStringLiteral("general"));
    drainEvents();
    const bool originalAutoStart =
        session.switchValue(SettingsSwitchBinding::AutoStartAtBoot);
    const QImage before = dock.grab().toImage();
    require(session.applySwitchValue(SettingsSwitchBinding::AutoStartAtBoot, !originalAutoStart),
            "toggle auto-start switch through the runtime session");
    drainEvents();
    require(dock.grab().toImage() != before,
            "general preview updates rendered telemetry when auto-start changes");
    require(session.applySwitchValue(SettingsSwitchBinding::AutoStartAtBoot, originalAutoStart),
            "restore auto-start setting");
    drainEvents();

    using snow_shot::presentation::styles::ThemeAppearance;
    auto& themeManager = snow_shot::presentation::styles::ThemeManager::instance();
    const ThemeAppearance originalAppearance = themeManager.themeColorScheme().appearance;
    themeManager.setThemeAppearance(ThemeAppearance::Dark);
    drainEvents();
    const QImage darkImage = dock.grab().toImage();
    themeManager.setThemeAppearance(ThemeAppearance::Light);
    drainEvents();
    const QImage lightImage = dock.grab().toImage();
    require(darkImage != lightImage, "preview dock repaints when switching between dark and light");
    themeManager.setThemeAppearance(originalAppearance);
    drainEvents();
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
#ifdef Q_OS_WIN
    const QDir fonts(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts"));
    require(QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("segoeui.ttf"))) >= 0 &&
                QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("msyh.ttc"))) >= 0,
            "load Windows UI fonts for offscreen preview checks");
    QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("consola.ttf")));
#endif
    auto& languageManager = snow_shot::presentation::LanguageManager::instance();
    languageManager.initialize();
    require(languageManager.setLanguage(QStringLiteral("en_US")), "start in English");
    snow_shot::presentation::styles::ThemeManager::instance().initialize(application);

    QTemporaryDir temporary;
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    require(temporary.isValid() &&
                storage.initialize({temporary.path(), temporary.path(), 60000}).success,
            "initialize isolated storage");
    snow_shot::presentation::GlobalShortcutManager shortcuts;
    BuiltInSettingsBackend backend(shortcuts);
    const auto registry = buildBuiltInSettingsRegistry();
    SettingsRuntimeSession session(registry, backend);

    SettingsPreviewDock dock(registry, session);
    dock.resize(380, 920);
    dock.show();

    const QStringList pages{
        QStringLiteral("global-hotkeys"), QStringLiteral("general"),
        QStringLiteral("general-appearance"), QStringLiteral("screenshots"),
        QStringLiteral("screen-recording"), QStringLiteral("shortcuts-mouse"),
        QStringLiteral("desktop-tools"), QStringLiteral("files-history")};
    const QString snapshotDir = qEnvironmentVariable("SNOW_SHOT_PREVIEW_SNAPSHOT_DIR");
    using snow_shot::presentation::styles::ThemeAppearance;
    for (int pass = 0; pass < (snapshotDir.isEmpty() ? 1 : 2); ++pass) {
        if (!snapshotDir.isEmpty()) {
            snow_shot::presentation::styles::ThemeManager::instance().setThemeAppearance(
                pass == 0 ? ThemeAppearance::Dark : ThemeAppearance::Light);
            drainEvents();
        }
        for (const QString& pageId : pages) {
            dock.setPageId(pageId);
            drainEvents();
            if (!snapshotDir.isEmpty()) {
                dock.grab().toImage().save(
                    snapshotDir + QStringLiteral("/preview_%1_%2.png")
                                      .arg(pageId)
                                      .arg(pass == 0 ? QStringLiteral("dark")
                                                     : QStringLiteral("light")));
            }
        }
    }
    if (!snapshotDir.isEmpty()) {
        snow_shot::presentation::styles::ThemeManager::instance().setThemeAppearance(
            snow_shot::presentation::styles::ThemeAppearance::Dark);
        drainEvents();
    }
    dock.setPageId(QStringLiteral("screenshots"));
    drainEvents();
    for (const QString& pageId : pages) {
        dock.setPageId(pageId);
        drainEvents();
        require(dock.pageId() == pageId, "preview dock records the active settings page id");
        auto* panel = dock.findChild<QWidget*>(QStringLiteral("previewPanel_") + pageId);
        require(panel != nullptr && panel->isVisible(),
                "each known page id exposes its own visible preview panel");
        for (auto* other : dock.findChildren<QWidget*>()) {
            const QString name = other->objectName();
            if (name.startsWith(QStringLiteral("previewPanel_")) && other != panel) {
                require(!other->isVisible(), "only one preview panel is visible at a time");
            }
        }
        require(imageHasContrast(dock.grab().toImage()),
                "preview dock renders visible content for every settings page");
    }

    dock.setPageId(QStringLiteral("app-permissions"));
    drainEvents();
    auto* fallback = dock.findChild<QWidget*>(QStringLiteral("previewPanel_general"));
    require(fallback != nullptr && fallback->isVisible(),
            "unknown page ids fall back to the general preview panel");

    runHotkeyChecks(dock);
    runViewfinderChecks(dock, session);
    runGeneralAndThemeChecks(dock, session);

    storage.shutdown();
    return 0;
}
