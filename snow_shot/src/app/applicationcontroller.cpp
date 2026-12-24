#include "snow_shot/app/edition.h"
#include "snow_shot/app/applicationcontroller.h"
#include "snow_shot/app/distribution.h"
#include "snow_shot/app/applicationrestart.h"
#include "snow_shot/app/applicationactiongate.h"
#include "snow_shot/app/applicationinputguard.h"
#include "snow_shot/presentation/apppermissionservice.h"
#ifdef Q_OS_MACOS
#include "snow_shot/platform/macos/applicationactivation.h"
#include "snow_shot/presentation/permissionguidecontroller.h"
#endif
#include "snow_shot/presentation/screenshotexportcoordinator.h"

#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/globalcanvascontroller.h"
#include "snow_shot/presentation/mainwindow.h"
#include "snow_shot/presentation/screenshotcontroller.h"
#include "snow_shot/presentation/directcapturecontroller.h"
#include "snow_shot/presentation/screenrecordingfolder.h"
#include "snow_shot/presentation/systemtraycontroller.h"
#include "snow_shot/presentation/globalactiontraits.h"
#include "snow_shot/app/operationadmission.h"
#include "snow_shot/app/quiescencesession.h"
#include "snow_shot/app/deferredstartup.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/diagnostics/diagnostics.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"
#include "widgets/message.h"

#include <QApplication>
#include <QJsonValue>
#include <QPointer>
#include <QScopeGuard>

#include <future>
#include <memory>
#include <thread>
#include <utility>
#ifdef Q_OS_WIN
#include "snow_shot/platform/windows/windowalwaysontop.h"
#endif

namespace snow_shot::app {
namespace {
const QString kTrayEnabledKey = QStringLiteral("tray/enabled");
const QString kTrayUseSystemIconColorKey = QStringLiteral("tray/use_system_icon_color");
const QString kTrayIconKey = QStringLiteral("tray/icon");
const QString kTrayCustomIconKey = QStringLiteral("tray/custom_icon");
const QString kTrayDarkIconKey = QStringLiteral("tray/dark_icon");
const QString kTrayDarkCustomIconKey = QStringLiteral("tray/dark_custom_icon");
const QString kFullscreenSuppressionKey =
    QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window");
} // namespace

class ApplicationController::Impl {
  public:
    using CaptureOrigin = ScreenshotController::CaptureOrigin;
    enum class QuickActionRouting { Default, TryActiveScreenshot };
    enum class OwnedPause { None, Relocation };

    Impl(ApplicationController& owner, QApplication& application)
        : q(owner), app(application), restartCoordinator(application),
          systemTray(presentation::settings::builtInTrayCommandManifest(), &q) {
        QObject::connect(
            &systemTray, &presentation::SystemTrayController::screenshotRequested, &q,
            [this]() { dispatchQuickAction(presentation::GlobalShortcutAction::Screenshot); });
        QObject::connect(&systemTray, &presentation::SystemTrayController::showMainWindowRequested,
                         &q, [this]() { showMainWindow(); });
        QObject::connect(
            &systemTray, &presentation::SystemTrayController::restartRequested, &q, [this]() {
                const auto result = restartCoordinator.restart(
                    [this]() { return restartAllowed(); },
                    []() { return storage::ApplicationStorage::instance().flushNow().success; });
                if (!result.success) {
                    systemTray.showWarningMessage(ApplicationController::tr("Restart failed"),
                                                  result.error);
                }
            });
        QObject::connect(&systemTray,
                         &presentation::SystemTrayController::openFunctionSettingsRequested, &q,
                         [this]() { ensureMainWindow().showScreenshotSettings(); });
        QObject::connect(
            &systemTray, &presentation::SystemTrayController::openRecordingFileRequested, &q,
            [](const QString& path) {
                static_cast<void>(presentation::recording::revealScreenRecordingFile(path));
            });
        QObject::connect(&systemTray, &presentation::SystemTrayController::exitRequested, &q, []() {
            if (storage::ApplicationStorage::instance().directoryChanging())
                return;
            QApplication::quit();
        });
        QObject::connect(
            &systemTray, &presentation::SystemTrayController::quickActionRequested, &q,
            [this](presentation::GlobalShortcutAction action) { dispatchQuickAction(action); });
        QObject::connect(&globalShortcutManager, &presentation::GlobalShortcutManager::activated,
                         &q, [this](presentation::GlobalShortcutAction action) {
                             dispatchQuickAction(action, QuickActionRouting::TryActiveScreenshot,
                                                 CaptureOrigin::GlobalShortcut);
                         });
        QObject::connect(&globalShortcutManager, &presentation::GlobalShortcutManager::stateChanged,
                         &q,
                         [this](presentation::GlobalShortcutAction action,
                                const presentation::GlobalShortcutRegistrationState& state) {
                             systemTray.setGlobalShortcuts(action, state.shortcuts);
                         });
        QObject::connect(&globalShortcutManager,
                         &presentation::GlobalShortcutManager::globalShortcutsEnabledChanged, &q,
                         [this](bool enabled) {
                             systemTray.setQuickActionChecked(
                                 presentation::GlobalShortcutAction::ToggleGlobalShortcuts,
                                 !enabled);
                         });
        QObject::connect(
            &globalShortcutManager,
            &presentation::GlobalShortcutManager::focusedFullscreenSuppressionChanged, &systemTray,
            &presentation::SystemTrayController::setFocusedFullscreenSuppressionActive);
        auto& applicationStorage = storage::ApplicationStorage::instance();
        if (!applicationStorage.isInitialized()) {
            static_cast<void>(applicationStorage.initialize());
        }
        auto& configuration = applicationStorage.configuration();
#ifdef Q_OS_WIN
        migrationInput = new ApplicationInputGuard(&q);
        app.installEventFilter(migrationInput);
        applicationStorage.setDirectoryChangeHooks(
            [this] {
                if (!inspectAdmission(ApplicationOperation::Relocation).allowed())
                    return storage::StorageResult::failure(ApplicationController::tr(
                        "Finish capturing, recording, or exporting before changing storage"));
                auto pause = std::make_unique<DirectoryPause>();
                acquireApplicationPause(pause->resources, *migrationInput);
                if (!inspectAdmission(ApplicationOperation::Relocation, OwnedPause::Relocation)
                         .allowed())
                    return storage::StorageResult::failure(ApplicationController::tr(
                        "Finish capturing, recording, or exporting before changing storage"));
                migrationPause = std::move(pause);
                return storage::StorageResult::ok();
            },
            [this](const QString&) { migrationPause.reset(); });
#endif
        applyRuntimeConfiguration(configuration.value(kTrayEnabledKey), kTrayEnabledKey);
        applyRuntimeConfiguration(configuration.value(kTrayUseSystemIconColorKey),
                                  kTrayUseSystemIconColorKey);
        applyRuntimeConfiguration(configuration.value(kTrayIconKey), kTrayIconKey);
        applyRuntimeConfiguration(configuration.value(kTrayCustomIconKey), kTrayCustomIconKey);
        applyRuntimeConfiguration(configuration.value(kTrayDarkIconKey), kTrayDarkIconKey);
        applyRuntimeConfiguration(configuration.value(kTrayDarkCustomIconKey),
                                  kTrayDarkCustomIconKey);
        applyRuntimeConfiguration(configuration.value(kFullscreenSuppressionKey),
                                  kFullscreenSuppressionKey);
        QObject::connect(&configuration, &storage::ConfigurationStore::valueChanged, &q,
                         [this](const QString& key, const QJsonValue& value) {
                             applyRuntimeConfiguration(value, key);
                         });
        QObject::connect(&app, &QCoreApplication::aboutToQuit, &q, [this] {
            shuttingDown = true;
            deferredStartup.stop();
        });
#ifdef Q_OS_MACOS
        reopenHandler = std::make_unique<platform::macos::ApplicationReopenHandler>(
            [this]() { showMainWindow(); });
#endif
    }

    ~Impl() {
        shuttingDown = true;
        deferredStartup.stop();
        storage::ApplicationStorage::instance().waitForDirectoryChange();
        storage::ApplicationStorage::instance().setDirectoryChangeHooks({}, {});
        if (mainWindow != nullptr) {
            mainWindow->setAttribute(Qt::WA_DeleteOnClose, false);
            delete mainWindow;
        }
    }

    [[nodiscard]] OperationAdmission
    inspectAdmission(ApplicationOperation operation,
                     OwnedPause ownedPause = OwnedPause::None) const {
        const auto& applicationStorage = storage::ApplicationStorage::instance();
        OperationFacts facts;
        facts.suspended =
            ownedPause != OwnedPause::Relocation && migrationInput && migrationInput->active;
        facts.storageChanging = applicationStorage.directoryChanging();
        facts.captureBusy = screenshotController && screenshotController->blocksApplicationUpdate(
                                                        ownedPause == OwnedPause::None);
        facts.directCaptureBusy =
            directCaptureController && directCaptureController->blocksApplicationUpdate();
        facts.diagnosticsBusy = diagnostics::DiagnosticsService::instance().status().exporting;
        facts.exports = ScreenshotExportCoordinator::shared().pendingJobCount() != 0;
        return inspectOperation(operation, facts);
    }

    [[nodiscard]] bool restartAllowed() const {
        return inspectAdmission(ApplicationOperation::Restart).allowed();
    }

    void restoreApplicationInput(ApplicationInputGuard& input) {
        const QPointer<ApplicationController> lifetime(&q);
        input.active = false;
        reconcileSuspension();
        if (!lifetime)
            return;
        systemTray.setEnabled(!applicationSuspended() && storage::ApplicationStorage::instance()
                                                             .configuration()
                                                             .value(kTrayEnabledKey)
                                                             .toBool());
    }

    void acquireApplicationPause(QuiescenceSession& pause, ApplicationInputGuard& input) {
        const QPointer<ApplicationController> lifetime(&q);
        input.active = true;
        pause.acquired([this, lifetime, &input] {
            if (lifetime)
                restoreApplicationInput(input);
        });
        if (screenshotController)
            screenshotController->setCaptureSuspended(true);
        if (!lifetime)
            return;
        reconcileSuspension();
        if (!lifetime)
            return;
        systemTray.setEnabled(false);
        if (!lifetime)
            return;
        const auto token = globalShortcutManager.suspendRegistrations();
        pause.acquired([this, lifetime, token] {
            if (lifetime)
                globalShortcutManager.resumeRegistrations(token);
        });
    }

    bool applicationSuspended() const {
        return migrationInput && migrationInput->active;
    }

    bool actionsAvailable() const {
        return !shuttingDown && !applicationSuspended() &&
               !storage::ApplicationStorage::instance().directoryChanging();
    }

    void reconcileSuspension() {
        const bool suspended = applicationSuspended();
        if (screenshotController)
            screenshotController->setCaptureSuspended(suspended);
        if (!suspended && !shuttingDown) {
            deferredStartup.resume();
        }
    }

    void start(const QStringList&, std::function<void()> maintenance) {
        if (started) {
            return;
        }
        started = true;

#ifdef Q_OS_MACOS
        permissions.setMicrophoneEnabled(storage::RecordingSettings().microphoneEnabled());
        QObject::connect(&permissions, &presentation::AppPermissionService::refreshed, &q, [this] {
            const auto missing = permissions.takeStartupMissing();
            if (!missing.isEmpty())
                ensureMainWindow().showAppPermissions(
                    presentation::appPermissionId(missing.first()));
        });
        permissions.refresh();
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, &q,
                         [this](Qt::ApplicationState state) {
                             if (state == Qt::ApplicationActive)
                                 permissions.refresh();
                         });
#endif
        systemTray.show();
        globalShortcutManager.initialize();
        deferredStartup.start({std::move(maintenance), [this] {
                                   if (auto* controller = ensureScreenshotController())
                                       controller->prewarmResources();
                               }});
    }

    ScreenshotController* ensureScreenshotController() {
        if (screenshotController == nullptr) {
            screenshotController = std::make_unique<ScreenshotController>(&q);
            screenshotController->setCaptureSuspended(applicationSuspended());
#ifdef Q_OS_MACOS
            screenshotController->setCaptureBackgroundWindow(mainWindow);
#endif
            QObject::connect(screenshotController.get(),
                             &ScreenshotController::recordingExportNotificationRequested,
                             &systemTray,
                             &presentation::SystemTrayController::showRecordingExportMessage);
            QObject::connect(
                screenshotController.get(), &ScreenshotController::exportTaskFailed, &systemTray,
                [this](const QString& message) { systemTray.showCaptureMessage(message, true); });
            screenshotController->setRecordingPermissionCheck(
                [](bool, bool, bool, bool) { return true; });
            QObject::connect(
                screenshotController.get(), &ScreenshotController::accessibilityPermissionRequested,
                &q, [this] {
                    permissions.refresh();
                    ensureMainWindow().showAppPermissions(
                        presentation::appPermissionId(presentation::AppPermission::Accessibility));
                });
            QObject::connect(screenshotController.get(),
                             &ScreenshotController::showMainWindowRequested, &q,
                             [this]() { showMainWindow(); });
        }
        return screenshotController.get();
    }

    void applyRuntimeConfiguration(const QJsonValue& value, const QString& key) {
        if (key == QStringLiteral("screen_recording/enable_microphone"))
            permissions.setMicrophoneEnabled(value.toBool());
        else if (key == kTrayEnabledKey) {
            const bool enabled = value.isBool() ? value.toBool() : true;
            systemTray.setEnabled(enabled && !applicationSuspended());
        } else if (key == kTrayUseSystemIconColorKey) {
            systemTray.setUseSystemIconColor(value.toBool(false));
        } else if (key == kTrayIconKey) {
            systemTray.setIconSelection(value.toString(QStringLiteral("default")));
        } else if (key == kTrayCustomIconKey) {
            systemTray.setCustomIconPath(value.toString());
        } else if (key == kTrayDarkIconKey) {
            systemTray.setDarkIconSelection(value.toString(QStringLiteral("inherit")));
        } else if (key == kTrayDarkCustomIconKey) {
            systemTray.setDarkCustomIconPath(value.toString());
        } else if (key == kFullscreenSuppressionKey) {
            systemTray.setQuickActionChecked(
                presentation::GlobalShortcutAction::ToggleDisableOnFocusedFullscreenWindow,
                value.toBool());
        }
    }

    MainWindow& ensureMainWindow() {
        if (mainWindow == nullptr) {
            ensureSettingsRuntime();
            mainWindow = new MainWindow(*settingsRegistry, *runtimeSession, nullptr);
#ifdef Q_OS_MACOS
            if (screenshotController)
                screenshotController->setCaptureBackgroundWindow(mainWindow);
            QObject::connect(mainWindow, &MainWindow::aboutToShowAndActivate, &q, [this] {
                if (screenshotController)
                    screenshotController->releaseCaptureBackgroundWindow();
            });
#endif
            QObject::connect(mainWindow, &QObject::destroyed, &q,
                             [this]() { mainWindow = nullptr; });
            QObject::connect(mainWindow, &MainWindow::screenshotRequested, &q, [this]() {
                dispatchQuickAction(presentation::GlobalShortcutAction::Screenshot);
            });
            QObject::connect(mainWindow, &MainWindow::quickActionRequested, &q,
                             [this](presentation::GlobalShortcutAction action) {
                                 dispatchQuickAction(action, QuickActionRouting::Default,
                                                     CaptureOrigin::GlobalShortcut);
                             });
        }
        return *mainWindow;
    }

    void ensureSettingsRuntime() {
        if (settingsRegistry == nullptr) {
            settingsRegistry = std::make_unique<presentation::settings::SettingsRegistry>(
                presentation::settings::buildBuiltInSettingsRegistry());
        }
        if (settingsBackend == nullptr) {
            settingsBackend = std::make_unique<presentation::settings::BuiltInSettingsBackend>(
                globalShortcutManager, nullptr, &permissions);
        }
        if (runtimeSession == nullptr) {
            runtimeSession = std::make_unique<presentation::settings::SettingsRuntimeSession>(
                *settingsRegistry, *settingsBackend);
        }
    }

    bool allowPermissions(const presentation::AppPermissions& requirements,
                          presentation::AppPermissionService::Admission admission =
                              presentation::AppPermissionService::Admission::Fresh) {
        Q_UNUSED(admission);
        Q_UNUSED(requirements);
        return true;
    }

    void dispatchQuickAction(presentation::GlobalShortcutAction action,
                             QuickActionRouting routing = QuickActionRouting::Default,
                             CaptureOrigin origin = CaptureOrigin::Other) {
        runtime::RuntimeActivityTracker::shared().markActivity();
        static_cast<void>(
            actionGate.dispatch([this, action, routing,
                                 origin] { dispatchAvailableQuickAction(action, routing, origin); },
                                [this, action] {
                                    return allowPermissions(presentation::requiredPermissions(
                                        action, permissions.microphoneEnabled()));
                                }));
    }

    void dispatchAvailableQuickAction(presentation::GlobalShortcutAction action,
                                      QuickActionRouting routing, CaptureOrigin origin) {
        if (routing == QuickActionRouting::TryActiveScreenshot && screenshotController &&
            screenshotController->handleActiveScreenshotShortcut(action, origin))
            return;
        switch (action) {
        case presentation::GlobalShortcutAction::Screenshot:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                controller->startCapture();
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotScrolling:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(controller->captureForAction(
                    ScreenshotController::CaptureAction::StartScrolling));
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotCopy:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(controller->captureForAction(
                    ScreenshotController::CaptureAction::Copy, origin));
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotSave:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(
                    controller->captureForAction(ScreenshotController::CaptureAction::Save));
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotQuickSave:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(controller->captureForAction(
                    ScreenshotController::CaptureAction::QuickSave, origin));
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotFullScreen:
            ensureDirectCaptureController().captureCurrentMonitor();
            break;
        case presentation::GlobalShortcutAction::ScreenshotFocusedWindow:
            ensureDirectCaptureController().captureFocusedWindow();
            break;
        case presentation::GlobalShortcutAction::ScreenRecord:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                controller->captureAndStartScreenRecording();
            }
            break;
        case presentation::GlobalShortcutAction::ScreenRecordCopy:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                controller->startOrStopScreenRecordingAndCopy();
            }
            break;
        case presentation::GlobalShortcutAction::OpenScreenRecordingFolder:
            if (screenshotController)
                screenshotController->openScreenRecordingFolder();
            else
                static_cast<void>(presentation::recording::openScreenRecordingFolder());
            break;
        case presentation::GlobalShortcutAction::GlobalCanvas:
            if (!globalCanvasController) {
                globalCanvasController = std::make_unique<presentation::GlobalCanvasController>();
                QObject::connect(globalCanvasController.get(),
                                 &presentation::GlobalCanvasController::activeChanged,
                                 &globalShortcutManager,
                                 &presentation::GlobalShortcutManager::setGlobalCanvasActive);
                QObject::connect(globalCanvasController.get(),
                                 &presentation::GlobalCanvasController::errorOccurred, &q,
                                 [](const QString& message) {
                                     adqt::widgets::AdMessageService::error(message);
                                 });
            }
            globalCanvasController->activate();
            break;
        case presentation::GlobalShortcutAction::OpenSettings:
            showGeneralSettings();
            break;
        case presentation::GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop:
#ifdef Q_OS_WIN
            static_cast<void>(platform::windows::toggleWindowUnderCursorAlwaysOnTop());
#endif
            break;
        case presentation::GlobalShortcutAction::ToggleGlobalShortcuts:
            globalShortcutManager.setGlobalShortcutsEnabled(
                !globalShortcutManager.globalShortcutsEnabled());
            break;
        case presentation::GlobalShortcutAction::ToggleDisableOnFocusedFullscreenWindow: {
            storage::GlobalShortcutSettings shortcutSettings;
            shortcutSettings.setDisableOnFocusedFullscreenWindow(
                !shortcutSettings.disableOnFocusedFullscreenWindow());
            break;
        }
        }
    }

    presentation::DirectCaptureController& ensureDirectCaptureController() {
        if (!directCaptureController) {
            directCaptureController = std::make_unique<presentation::DirectCaptureController>(&q);
            QObject::connect(directCaptureController.get(),
                             &presentation::DirectCaptureController::operationFailed, &q,
                             [this](const QString& message, bool warning) {
                                 systemTray.showCaptureMessage(message, warning);
                             });
            QObject::connect(&app, &QCoreApplication::aboutToQuit, directCaptureController.get(),
                             &presentation::DirectCaptureController::shutdown);
        }
        return *directCaptureController;
    }

    void showMainWindow() {
        if (storage::ApplicationStorage::instance().directoryChanging())
            return;
        ensureMainWindow().showAndActivate();
    }

    void showGeneralSettings() {
        ensureMainWindow().showGeneralSettings();
    }

    ApplicationController& q;
    QApplication& app;
    ApplicationRestartCoordinator restartCoordinator;
    ApplicationInputGuard* migrationInput = nullptr;
    struct DirectoryPause {
        QuiescenceSession resources;
    };
    std::unique_ptr<DirectoryPause> migrationPause;
    // These services outlive the disposable configuration window.
    presentation::SystemTrayController systemTray;
    ApplicationActionGate actionGate{[this, lifetime = QPointer<ApplicationController>(&q)] {
        return lifetime && actionsAvailable();
    }};
    presentation::GlobalShortcutManager globalShortcutManager;
    presentation::AppPermissionService permissions;
#ifdef Q_OS_MACOS
    presentation::PermissionGuideController permissionGuide{permissions};
#endif
    // Settings are intentionally constructed on first window access. The
    // tray and shortcut manager use only their compact bootstrap data.
    std::unique_ptr<presentation::settings::SettingsRegistry> settingsRegistry;
    std::unique_ptr<presentation::settings::BuiltInSettingsBackend> settingsBackend;
    std::unique_ptr<presentation::settings::SettingsRuntimeSession> runtimeSession;
    std::unique_ptr<ScreenshotController> screenshotController;
    std::unique_ptr<presentation::GlobalCanvasController> globalCanvasController;
    std::unique_ptr<presentation::DirectCaptureController> directCaptureController;
    QPointer<MainWindow> mainWindow;
#ifdef Q_OS_MACOS
    std::unique_ptr<platform::macos::ApplicationReopenHandler> reopenHandler;
#endif
    bool started = false;
    bool shuttingDown = false;
    DeferredStartup deferredStartup{q, [this] { return actionsAvailable(); }};
};

ApplicationController::ApplicationController(QApplication& application, QObject* parent)
    : QObject(parent), m_impl(std::make_unique<Impl>(*this, application)) {}

ApplicationController::~ApplicationController() = default;

void ApplicationController::start(const QStringList& initialArguments,
                                  std::function<void()> maintenance) {
    m_impl->start(initialArguments, std::move(maintenance));
}

void ApplicationController::showMainWindow() {
    m_impl->showMainWindow();
}

bool ApplicationController::acceptsLaunchRequest(const QStringList& arguments) const {
    static_cast<void>(arguments);
    return true;
}

void ApplicationController::handleLaunchRequest(const QStringList& arguments) {
    if (storage::ApplicationStorage::instance().directoryChanging() ||
        (m_impl->migrationInput && m_impl->migrationInput->active))
        return;
    if (arguments.contains(QStringLiteral("--autostart"))) {
        return;
    }
    m_impl->showMainWindow();
}
} // namespace snow_shot::app
