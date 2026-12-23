#include "snow_shot/app/edition.h"
#include "snow_shot/app/applicationcontroller.h"
#include "snow_shot/app/distribution.h"
#include "snow_shot/app/storeupdatelifecycle.h"
#include "snow_shot/app/shellimagelaunch.h"
#include "snow_shot/app/shelllaunchcoordinator.h"
#include "snow_shot/app/applicationrestart.h"
#include "snow_shot/app/applicationactiongate.h"
#include "snow_shot/app/applicationinputguard.h"
#include "snow_shot/presentation/apppermissionservice.h"
#ifdef Q_OS_MACOS
#include "snow_shot/platform/macos/applicationactivation.h"
#include "snow_shot/presentation/permissionguidecontroller.h"
#endif
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "theme/theme_manager.h"
#include "snow_shot/update/updateservice.h"
#include "snow_shot/update/startupupdate.h"
#include "snow_shot/presentation/screenshotexportcoordinator.h"
#include "snow_shot/presentation/screenshotexportartifact.h"
#include "../presentation/services/pinnedwindowbatchexport_p.h"

#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/globalcanvascontroller.h"
#include "snow_shot/presentation/mainwindow.h"
#include "snow_shot/presentation/pinnedwindowgroupmanager.h"
#include "snow_shot/presentation/pinnedwindowstackingcoordinator.h"
#include "snow_shot/presentation/windowgroupswitchercontroller.h"
#include "snow_shot/presentation/screenshotcontroller.h"
#include "snow_shot/presentation/screenshotselectionexportworkflowports.h"
#include "snow_shot/presentation/screenshotautofiltercontroller.h"
#include "snow_shot/presentation/directcapturecontroller.h"
#include "snow_shot/presentation/screenshotocrrecognitionservice.h"
#include "snow_shot/presentation/screenshotpinnedwindow.h"
#include "snow_shot/presentation/screenrecordingfolder.h"
#include "snow_shot/presentation/systemtraycontroller.h"
#include "snow_shot/presentation/globalactiontraits.h"
#include "snow_shot/app/operationadmission.h"
#include "snow_shot/app/quiescencesession.h"
#include "snow_shot/app/deferredstartup.h"
#include "snow_shot/presentation/screenshotqrrecognitionservice.h"
#include "snow_shot/presentation/screenshotclipboardcontent.h"
#include "snow_shot/presentation/screenshotdocumentpresentation.h"
#include "snow_shot/storage/pinnedwindowrepository.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/platform/selectedfiles.h"
#include "snow_shot/platform/screenshotnative.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"
#include "widgets/message.h"

#include <QApplication>
#include <QEvent>
#include <QDir>
#include <QJsonArray>
#include <QJsonValue>
#include <QPointer>
#include <QScopeGuard>
#include <QScreen>
#include <QTimer>
#include <QtMath>
#include <QUuid>

#include <memory>
#include <utility>
#include <future>
#include <thread>
#include <vector>
#ifdef Q_OS_WIN
#include "snow_shot/platform/windows/windowalwaysontop.h"
#include <qt_windows.h>
#endif

namespace snow_shot::app {
namespace {
const QString kPinBorderWidthKey = QStringLiteral("pin_to_screen/border_width");
const QString kPinBorderColorKey = QStringLiteral("pin_to_screen/border_color");
const QString kPinBorderActiveColorKey = QStringLiteral("pin_to_screen/border_active_color");
const QString kPinLockedBorderColorKey = QStringLiteral("pin_to_screen/locked_border_color");
const QString kPinShadowColorKey = QStringLiteral("pin_to_screen/shadow_color");
const QString kPinShadowActiveColorKey = QStringLiteral("pin_to_screen/shadow_active_color");
const QString kPinLockedShadowColorKey = QStringLiteral("pin_to_screen/locked_shadow_color");
const QString kTrayEnabledKey = QStringLiteral("tray/enabled");
const QString kTrayUseSystemIconColorKey = QStringLiteral("tray/use_system_icon_color");
const QString kTrayIconKey = QStringLiteral("tray/icon");
const QString kTrayCustomIconKey = QStringLiteral("tray/custom_icon");
const QString kTrayDarkIconKey = QStringLiteral("tray/dark_icon");
const QString kTrayDarkCustomIconKey = QStringLiteral("tray/dark_custom_icon");
const QString kFullscreenSuppressionKey =
    QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window");

storage::PinnedWindowRepository* initializedPinnedWindowRepository() {
    auto& applicationStorage = storage::ApplicationStorage::instance();
    if (!applicationStorage.isInitialized()) {
        static_cast<void>(applicationStorage.initialize());
    }
    if (!applicationStorage.isInitialized())
        return nullptr;
    auto& pins = applicationStorage.pinnedWindows();
    pins.setLegacyTextRenderer(
        [](const storage::PinnedWindowRecord& pin, const std::function<bool(qint64)>& allocate,
           const std::function<bool()>& cancelled) {
            const ScreenshotClipboardOriginalContent original{
                pin.originalHtml, pin.originalText, {}, pin.textStyle, pin.textFormat};
            const auto content = ScreenshotClipboardContentReader::renderOriginalText(
                original, pin.firstCreationTextDpi, {.allocate = allocate, .cancelled = cancelled});
            return content ? content->image : QImage{};
        });
    return &pins;
}
} // namespace

class ApplicationController::Impl {
  public:
    using CaptureOrigin = ScreenshotController::CaptureOrigin;
    enum class QuickActionRouting { Default, TryActiveScreenshot };
    enum class OwnedPause { None, Relocation, UpdateHandoff };

    Impl(ApplicationController& owner, QApplication& application)
        : q(owner), app(application), restartCoordinator(application),
          groupManager(initializedPinnedWindowRepository()),
          systemTray(presentation::settings::builtInTrayCommandManifest(), &groupManager, &q) {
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
        QObject::connect(&systemTray, &presentation::SystemTrayController::openAboutRequested, &q,
                         [this]() { ensureMainWindow().showAbout(); });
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
        auto& pinnedStorage = storage::ApplicationStorage::instance();
        QObject::connect(&pinnedStorage, &storage::ApplicationStorage::pinnedWindowShowRequested,
                         &q, [this](const QString& id) {
                             static_cast<void>(actionGate.dispatch([this, id] {
                                 if (auto* controller = ensureScreenshotController())
                                     controller->showPinnedRecord(id);
                             }));
                         });
        QObject::connect(&pinnedStorage, &storage::ApplicationStorage::pinnedWindowsShowRequested,
                         &q, [this](const QStringList& ids) {
                             static_cast<void>(actionGate.dispatch([this, ids] {
                                 if (auto* controller = ensureScreenshotController())
                                     controller->showPinnedRecords(ids);
                             }));
                         });
        QObject::connect(&pinnedStorage, &storage::ApplicationStorage::pinnedWindowDeleteRequested,
                         &q, [this](const QVector<QString>& ids) {
                             static_cast<void>(actionGate.dispatch([this, ids] {
                                 if (auto* controller = ensureScreenshotController())
                                     controller->destroyPinnedRecords(ids);
                             }));
                         });
        QObject::connect(&pinnedStorage, &storage::ApplicationStorage::pinnedWindowsChanged,
                         &groupManager,
                         &presentation::PinnedWindowGroupManager::onPinnedRecordsChanged);
        QObject::connect(
            &groupManager,
            &presentation::PinnedWindowGroupManager::restoreActiveGroupWindowsRequested, &q,
            [this]() {
                static_cast<void>(actionGate.dispatch([this]() {
                    if (ScreenshotController* controller = ensureScreenshotController()) {
                        controller->restoreActivePinnedGroupWindows();
                    }
                }));
            });
        QObject::connect(&globalShortcutManager, &presentation::GlobalShortcutManager::activated,
                         &q, [this](presentation::GlobalShortcutAction action) {
                             if (action != presentation::GlobalShortcutAction::SwitchWindowGroup)
                                 dispatchQuickAction(action,
                                                     QuickActionRouting::TryActiveScreenshot,
                                                     CaptureOrigin::GlobalShortcut);
                         });
        QObject::connect(&globalShortcutManager,
                         &presentation::GlobalShortcutManager::bindingActivated, &q,
                         [this](presentation::GlobalShortcutAction action, int registrationId) {
                             if (action == presentation::GlobalShortcutAction::SwitchWindowGroup)
                                 ensureWindowGroupSwitcher().activateShortcut(registrationId);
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
        auto* stacking = groupManager.stackingCoordinator();
        QObject::connect(&applicationStorage, &storage::ApplicationStorage::checkpointRequested,
                         stacking, &presentation::PinnedWindowStackingCoordinator::checkpoint);
        QObject::connect(&app, &QCoreApplication::aboutToQuit, stacking,
                         &presentation::PinnedWindowStackingCoordinator::shutdown);
        if (!applicationStorage.isInitialized()) {
            static_cast<void>(applicationStorage.initialize());
        }
        // OCR process ownership is application-scoped. ScreenshotController
        // instances receive a consumer of this service instead of creating a
        // second child process for each controller.
        ScreenshotOcrRecognitionService::Options ocrOptions;
        ocrOptions.offlineRoot =
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("assets/ocr"));
        ocrRecognition = std::make_unique<ScreenshotOcrRecognitionService>(ocrOptions, &q);
        auto& configuration = applicationStorage.configuration();
        updates = new update::UpdateService(update::defaultUpdateServiceOptions(), &app);
        updates->setProgressAppearance(
            presentation::styles::ThemeManager::instance().updateProgressAppearance());
        QObject::connect(
            &adqt::theme::ThemeManager::instance(), &adqt::theme::ThemeManager::themeChanged,
            updates, [updateService = updates] {
                updateService->setProgressAppearance(
                    presentation::styles::ThemeManager::instance().updateProgressAppearance());
            });
        QObject::connect(&presentation::LanguageManager::instance(),
                         &presentation::LanguageManager::languageChanged, updates,
                         [updateService = updates] {
                             QEvent event(QEvent::LanguageChange);
                             QCoreApplication::sendEvent(updateService, &event);
                         });
#ifndef Q_OS_MACOS
        QObject::connect(updates, &update::UpdateService::updateReady, &q, [this] {
            systemTray.showUpdateMessage(
                (edition::isMini
                     ? ApplicationController::tr(
                           "An update for %1 has been downloaded. Restart to install it")
                           .arg(edition::productName())
                     : ApplicationController::tr(
                           "A Snow Shot update has been downloaded. Restart to install it")));
        });
#endif
#ifdef Q_OS_WIN
        migrationInput = new ApplicationInputGuard(&q);
        app.installEventFilter(migrationInput);
        applicationStorage.setDirectoryChangeHooks(
            [this] {
                if (!inspectAdmission(ApplicationOperation::Relocation).allowed())
                    return storage::StorageResult::failure(ApplicationController::tr(
                        "Finish capturing, recording, exporting, recognizing text, or updating "
                        "before changing storage"));
                auto pause = std::make_unique<DirectoryPause>();
                pause->sourceRoot =
                    storage::ApplicationStorage::instance().configurationDirectory();
                pause->restoredRoot = pause->sourceRoot;
                acquireApplicationPause(pause->resources, *migrationInput);
                auto* context = pause.get();
                // Restored root is assigned by storage after its durable transaction resolves.
                for (auto* window : QApplication::topLevelWidgets()) {
                    if (auto* pin = qobject_cast<ScreenshotPinnedWindow*>(window)) {
                        pin->suspendStorageWrites();
                        pause->resources.acquired(
                            [pin = QPointer<ScreenshotPinnedWindow>(pin), context] {
                                if (pin)
                                    pin->resumeStorageWrites(context->sourceRoot,
                                                             context->restoredRoot);
                            });
                    }
                }
                if (ocrRecognition) {
                    ocrRecognition->suspendStorage();
                    pause->resources.acquired([this] { ocrRecognition->resumeStorage(); });
                }
                // Suspension can publish checkpoints and retire listeners synchronously.
                // Exclude only our reservation after every participant has finished acquiring.
                if (!inspectAdmission(ApplicationOperation::Relocation, OwnedPause::Relocation)
                         .allowed())
                    return storage::StorageResult::failure(ApplicationController::tr(
                        "Finish capturing, recording, exporting, recognizing text, or updating "
                        "before changing storage"));
                migrationPause = std::move(pause);
                return storage::StorageResult::ok();
            },
            [this](const QString& root) {
                if (migrationPause) {
                    migrationPause->restoredRoot = root;
                    migrationPause.reset();
                }
            },
            [this] {
                if (ocrRecognition)
                    ocrRecognition->drainStorage();
            });
        QObject::connect(&applicationStorage, &storage::ApplicationStorage::directoryChangeFinished,
                         &q, [this] {
                             const auto intent = shellLaunches.takeStorage();
                             if (intent.fileArguments.isEmpty())
                                 return;
                             q.handleLaunchRequest(intent.replayArguments());
                         });
#endif
        QObject::connect(updates, &update::UpdateService::restartRequested, &q, [this] {
            if (!inspectAdmission(ApplicationOperation::UpdateRequest).allowed()) {
                updates->reportBlocked(ApplicationController::tr(
                    "Finish capturing, recording, or exporting before updating"));
                return;
            }
            if (!storage::ApplicationStorage::instance().flushNow().success) {
                updates->reportBlocked(ApplicationController::tr(
                    "Your settings could not be saved. Please retry before updating"));
                return;
            }
            updates->beginApply();
        });
        handoffInput = new ApplicationInputGuard(&q);
        app.installEventFilter(handoffInput);
        QObject::connect(updates, &update::UpdateService::handoffPendingChanged, &q,
                         [this](bool pending) { setUpdateHandoffPending(pending); });
        updates->setHandoffApproval(&q, [this] {
            const QPointer<ApplicationController> lifetime(&q);
            const auto prepare = [this, &lifetime] {
                if (!inspectAdmission(ApplicationOperation::UpdateHandoff).allowed())
                    return false;
                return lifetime && inspectAdmission(ApplicationOperation::UpdateHandoff).allowed();
            };
            const auto refuse = [this, &lifetime] {
                if (lifetime)
                    updates->reportBlocked(ApplicationController::tr(
                        "Finish capturing, recording, or exporting before updating"));
                return false;
            };
            if (!prepare())
                return refuse();
            const bool flushed = storage::ApplicationStorage::instance().flushNow().success;
            if (!lifetime)
                return false;
            // Checkpoint observers can admit work or create/change an editor. Reprepare pending
            // edits without prompting, then inspect immediately before the updater freezes input.
            if (!flushed || !prepare())
                return refuse();
            return true;
        });
        updates->setHandoffValidation(&q, [this] {
            const QPointer<ApplicationController> lifetime(&q);
            // Pause acquisition can synchronously publish checkpoints.
            // Ignore only this handoff's reservation, retaining every newly observed blocker.
            const auto prepare = [this, &lifetime] {
                if (!handoffPause || !inspectAdmission(ApplicationOperation::UpdateHandoff,
                                                       OwnedPause::UpdateHandoff)
                                          .allowed())
                    return false;
                return lifetime && handoffPause &&
                       inspectAdmission(ApplicationOperation::UpdateHandoff,
                                        OwnedPause::UpdateHandoff)
                           .allowed();
            };
            if (!prepare())
                return false;
            // Closing admission can checkpoint stacking/configuration after initial approval's
            // flush. Persist that state with the pause held, then recheck flush observers too.
            const bool flushed = storage::ApplicationStorage::instance().flushNow().success;
            if (!lifetime)
                return false;
            if (!flushed) {
                updates->reportBlocked(ApplicationController::tr(
                    "Your settings could not be saved. Please retry before updating"));
                return false;
            }
            return prepare();
        });
        QObject::connect(updates, &update::UpdateService::handoffCommitted, &q, [this] {
            if (handoffPause)
                handoffPause->commit();
            globalShortcutManager.setGlobalShortcutsEnabled(false);
            // Keep resources paused, but permit the terminal Quit event through the input filter.
            handoffInput->active = false;
            QApplication::quit();
        });
        applyRuntimeConfiguration(configuration.value(kPinBorderWidthKey), kPinBorderWidthKey);
        applyRuntimeConfiguration(configuration.value(kPinBorderColorKey), kPinBorderColorKey);
        applyRuntimeConfiguration(configuration.value(kPinBorderActiveColorKey),
                                  kPinBorderActiveColorKey);
        applyRuntimeConfiguration(configuration.value(kPinLockedBorderColorKey),
                                  kPinLockedBorderColorKey);
        applyRuntimeConfiguration(configuration.value(kPinShadowColorKey), kPinShadowColorKey);
        applyRuntimeConfiguration(configuration.value(kPinShadowActiveColorKey),
                                  kPinShadowActiveColorKey);
        applyRuntimeConfiguration(configuration.value(kPinLockedShadowColorKey),
                                  kPinLockedShadowColorKey);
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
            delete pinnedBatchExport.data();
            deferredStartup.stop();
        });
#ifdef Q_OS_MACOS
        reopenHandler = std::make_unique<platform::macos::ApplicationReopenHandler>(
            [this]() { showMainWindow(); });
#endif
        if (distribution::isStoreManaged()) {
            storeLifecycle = std::make_unique<StoreUpdateLifecycle>(StoreUpdateLifecycle::Hooks{
                [this] { return storeUpdateBusy(); },
                [this](bool pending) { setUpdateHandoffPending(pending); },
                [this] { return checkpointForStoreUpdate(); },
                [this](int timeoutMs) {
                    if (screenshotController)
                        screenshotController->prepareForSessionEnd(timeoutMs);
                },
                [this] {
                    shuttingDown = true;
                    deferredStartup.stop();
                    if (handoffPause)
                        handoffPause->commit();
                    handoffInput->active = true;
                    if (screenshotController)
                        screenshotController->setCaptureSuspended(true);
                    static_cast<void>(globalShortcutManager.suspendRegistrations());
                    systemTray.setEnabled(false);
                },
                [this] { return terminalCheckpointForStoreUpdate(); },
                [this] {
                    return handoffPause &&
                           inspectAdmission(ApplicationOperation::Store, OwnedPause::UpdateHandoff)
                               .allowed();
                },
            });
            storeLifecycle->install();
        }
    }

    ~Impl() {
        shuttingDown = true;
        deferredStartup.stop();
        if (updates) {
            updates->setHandoffApproval(nullptr, {});
            updates->setHandoffValidation(nullptr, {});
        }
        storage::ApplicationStorage::instance().waitForDirectoryChange();
        if (handoffPause)
            handoffPause->commit();
        groupManager.stackingCoordinator()->shutdown();
        storeLifecycle.reset();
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
            (ownedPause != OwnedPause::Relocation && migrationInput && migrationInput->active) ||
            (ownedPause != OwnedPause::UpdateHandoff &&
             (handoffPauseRequested || (handoffInput && handoffInput->active) ||
              (handoffPause && handoffPause->committed())));
        facts.storageChanging = applicationStorage.directoryChanging();
        facts.updaterUnavailableOrApplying =
            !updates || updates->status().state == update::UpdateState::Applying;
        facts.captureBusy = screenshotController && screenshotController->blocksApplicationUpdate(
                                                        ownedPause == OwnedPause::None);
        facts.directCaptureBusy =
            directCaptureController && directCaptureController->blocksApplicationUpdate();
        facts.ocrBusy = ocrRecognition && ocrRecognition->storageBusy();
        facts.diagnosticsBusy = diagnostics::DiagnosticsService::instance().status().exporting;
        facts.exports =
            pinnedBatchExport || ScreenshotExportCoordinator::shared().pendingJobCount() != 0;
        if (operation == ApplicationOperation::Store) {
            facts.globalCanvas = globalCanvasController && globalCanvasController->active();
            for (const auto* window : QApplication::topLevelWidgets()) {
                if (const auto* pin = qobject_cast<const ScreenshotPinnedWindow*>(window);
                    pin && pin->blocksApplicationUpdate())
                    facts.pinOrToolbarInteraction = true;
            }
        }
        return inspectOperation(operation, facts);
    }

    [[nodiscard]] bool storeUpdateBusy() const {
        return !inspectAdmission(ApplicationOperation::Store).allowed();
    }

    bool checkpointForStoreUpdate() {
        for (auto* window : QApplication::topLevelWidgets()) {
            if (auto* pin = qobject_cast<ScreenshotPinnedWindow*>(window))
                pin->checkpointStorage();
        }
        return storage::ApplicationStorage::instance().flushNow().success;
    }

    std::shared_future<void> terminalCheckpointForStoreUpdate() {
        groupManager.stackingCoordinator()->shutdown();
        auto& storage = storage::ApplicationStorage::instance();
        auto* configuration = &storage.configuration();
        auto* pins = &storage.pinnedWindows();
        auto completion = std::make_shared<std::promise<void>>();
        auto result = completion->get_future().share();
        // The terminal native callback exits the process directly after its deadline.
        // Keep these existing repositories alive and avoid a destructor-driven worker join.
        // Cooperative queries checkpoint complete live documents. Forced termination finishes
        // already queued pin writes; serializing a large live canvas here could delay capture stop.
        try {
            std::thread([configuration, pins, completion] {
                try {
                    static_cast<void>(configuration->flushNow());
                    static_cast<void>(pins->flush());
                } catch (...) {
                    qWarning("Store update terminal checkpoint failed");
                }
                completion->set_value();
            }).detach();
        } catch (...) {
            qWarning("Could not start Store update terminal checkpoint");
            completion->set_value();
        }
        return result;
    }

    [[nodiscard]] bool restartAllowed() const {
        return inspectAdmission(ApplicationOperation::Restart).allowed();
    }

    void restoreApplicationInput(ApplicationInputGuard& input) {
        const QPointer<ApplicationController> lifetime(&q);
        input.active = &input == handoffInput && handoffPauseRequested;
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
        // Close admission before the stacking checkpoint can notify reentrant producers.
        if (screenshotController)
            screenshotController->setCaptureSuspended(true);
        if (!lifetime)
            return;
        groupManager.stackingCoordinator()->beginMutation();
        if (!lifetime)
            return;
        pause.acquired([this, lifetime] {
            if (lifetime)
                groupManager.stackingCoordinator()->endMutation();
        });
        reconcileSuspension(); // close delayed/programmatic admission before draining producers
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

    void setUpdateHandoffPending(bool pending) {
        // Retain the latest request, but let the current acquisition/restoration stack
        // finish before changing its resource ownership. In particular a listener-stop
        // observer may cancel the handoff before acquisition has returned.
        if (shuttingDown || (handoffPause && handoffPause->committed()))
            return;
        handoffPauseRequested = pending;
        if (handoffPauseReconciling) {
            // A restoration observer can enter a native event loop before reacquisition.
            // Its new request closes widget input immediately while the old owner is visible.
            if (pending)
                handoffInput->active = true;
            return;
        }
        const QPointer<ApplicationController> lifetime(&q);
        reconcileUpdateHandoffPause();
        // Replay can dispatch another native query. Its pause must acquire and restore
        // synchronously, outside the resource reconciliation stack that has just finished.
        // A failed acquisition may already have retired its owner before this cancellation.
        if (lifetime && !shuttingDown && !handoffPauseRequested && !handoffPause)
            resumeAfterUpdateHandoff();
    }

    void reconcileUpdateHandoffPause() {
        handoffPauseReconciling = true;
        const QPointer<ApplicationController> lifetime(&q);
        const auto reconciliation = qScopeGuard([this, lifetime] {
            if (lifetime)
                handoffPauseReconciling = false;
        });
        while (lifetime && !shuttingDown && !(handoffPause && handoffPause->committed()) &&
               (handoffPauseRequested != static_cast<bool>(handoffPause) ||
                (!handoffPauseRequested && handoffInput->active))) {
            if (!handoffPauseRequested) {
                if (const auto pause = handoffPause) {
                    // Terminal callbacks must still see and commit the restoring owner.
                    pause->restore();
                    if (!lifetime || pause->committed())
                        return;
                    handoffPause.reset();
                } else {
                    // A request cancelled inside restoration can leave input preclosed
                    // after its owner retires. Reconcile that state before replay too.
                    restoreApplicationInput(*handoffInput);
                }
                continue;
            }
            std::shared_ptr<QuiescenceSession> pause;
            try {
                pause = std::make_shared<QuiescenceSession>();
                // Publish before callbacks, keeping a local reference through acquisition.
                handoffPause = pause;
                acquireApplicationPause(*pause, *handoffInput);
            } catch (...) {
                if (lifetime && !shuttingDown) {
                    handoffPauseRequested = false;
                    if (pause)
                        pause->restore();
                    else
                        restoreApplicationInput(*handoffInput);
                    if (lifetime && (!pause || !pause->committed()))
                        handoffPause.reset();
                }
                throw;
            }
        }
    }

    void resumeAfterUpdateHandoff() {
        if (shuttingDown || handoffPauseRequested || (updates && updates->handoffPending()))
            return;
        const QPointer<ApplicationController> lifetime(&q);
        if (!lifetime || shuttingDown || handoffPauseRequested ||
            (handoffPause && handoffPause->committed()))
            return;
#ifdef Q_OS_WIN
        const auto intent = shellLaunches.takeUpdate();
        updates->clearRelaunchArguments();
        if (!intent.fileArguments.isEmpty())
            dispatchShellFiles(intent.fileArguments);
        if (intent.foreground)
            showMainWindow();
#endif
    }

    void reportSelectedFilePinFailure(const QString& message) {
        if (!mainWindow || !mainWindow->isVisible() || mainWindow->isMinimized()) {
            systemTray.showWarningMessage(
                ApplicationController::tr("Could not pin selected files to screen"), message);
            return;
        }
        MainWindow& window = ensureMainWindow();
        window.showAndActivate();
        adqt::widgets::AdMessage::Request request;
        request.key = QStringLiteral("pin-selected-files-error");
        request.content = message;
        adqt::widgets::AdMessageService::warning(std::move(request), &window);
    }

#ifdef Q_OS_WIN
    void dispatchShellFiles(const QStringList& arguments, std::function<void()> finished = {}) {
        ShellLaunchCoordinator::FirstFileCompletion completion(std::move(finished));
        QStringList paths;
        for (qsizetype index = 0; index + 1 < arguments.size(); index += 2) {
            if (arguments.at(index) == u"--edit-with-snow-shot")
                paths.append(arguments.at(index + 1));
        }
        auto ready = completion.take();
        if (paths.isEmpty() || !actionGate.dispatch(
                                    [this, paths = std::move(paths), ready]() mutable {
                                        if (auto* controller = ensureScreenshotController()) {
                                            controller->pinFilesToScreen(std::move(paths),
                                                                         std::move(ready), false);
                                            return;
                                        }
                                        if (ready)
                                            ready();
                                    })) {
            if (ready)
                ready();
        }
    }

    void preserveShellLaunchForUpdate(const ShellLaunchCoordinator::Request& request) {
        const auto intent = shellLaunches.retainUpdate(request);
        // Transport admission checked the cumulative intent before its receipt. Retain
        // accepted paths until helper acknowledgement or normal replay after failure.
        updates->setRelaunchArguments(
            update::startupUpdateShellArguments(intent.foreground, intent.fileArguments));
    }
#endif

    bool applicationSuspended() const {
        return (migrationInput && migrationInput->active) || handoffPauseRequested ||
               (handoffInput && handoffInput->active) ||
               (handoffPause && handoffPause->committed());
    }

    bool actionsAvailable() const {
        return !shuttingDown && !applicationSuspended() &&
               !storage::ApplicationStorage::instance().directoryChanging() &&
               (!updates || !updates->handoffPending());
    }

    void reconcileSuspension() {
        const bool suspended = applicationSuspended();
        if (screenshotController)
            screenshotController->setCaptureSuspended(suspended);
        if (!suspended && !shuttingDown) {
            deferredStartup.resume();
        }
    }

    void start(const QStringList& initialArguments, std::function<void()> maintenance) {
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
        QObject::connect(
            &app, &QGuiApplication::applicationStateChanged, &q,
            [this](Qt::ApplicationState state) {
                if (state == Qt::ApplicationActive)
                    permissions.refresh();
            });
#endif
        systemTray.show();
        globalShortcutManager.initialize();
        const QPointer<ApplicationController> guard(&q);
        auto resume = [guard, maintenance = std::move(maintenance)]() mutable {
            if (guard)
                guard->m_impl->finishStartup(std::move(maintenance));
        };
        if (parseShellImageLaunchRequest(initialArguments).requested)
            q.handleLaunchRequest(initialArguments, std::move(resume));
        else
            resume();
    }

    void finishStartup(std::function<void()> maintenance) {
        deferredStartup.start({[this] { updates->start(); }, std::move(maintenance),
                               [this] {
                                   if (auto* controller = ensureScreenshotController())
                                       controller->prewarmResources();
                               },
                               [this] { restorePinnedWindows(); }});
    }

    ScreenshotController* ensureScreenshotController() {
        if (screenshotController == nullptr) {
            screenshotController = std::make_unique<ScreenshotController>(
                &q, &groupManager, ocrRecognition.get());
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
            QObject::connect(
                screenshotController.get(), &ScreenshotController::selectedFilePinFailed, &q,
                [this](const QString& message) { reportSelectedFilePinFailure(message); });
            QObject::connect(screenshotController.get(),
                             &ScreenshotController::showMainWindowRequested, &q,
                             [this]() { showMainWindow(); });
        }
        return screenshotController.get();
    }

    void applyRuntimeConfiguration(const QJsonValue& value, const QString& key) {
        if (key == QStringLiteral("screen_recording/enable_microphone"))
            permissions.setMicrophoneEnabled(value.toBool());
        else if (key == kPinBorderWidthKey) {
            ScreenshotPinnedWindow::setRuntimeBorderWidth(value.toInt(1));
        } else if (key == kPinBorderColorKey) {
            QColor color = storage::colorFromRgbaString(value.toString());
            if (!color.isValid()) {
                color = QColor(219, 219, 219, 255);
            }
            ScreenshotPinnedWindow::setRuntimeBorderColor(color);
        } else if (key == kPinLockedBorderColorKey) {
            ScreenshotPinnedWindow::setRuntimeLockedBorderColor(
                storage::colorFromRgbaString(value.toString()));
        } else if (key == kPinBorderActiveColorKey) {
            QColor color = storage::colorFromRgbaString(value.toString());
            if (!color.isValid()) {
                color = QColor(105, 177, 255, 255);
            }
            ScreenshotPinnedWindow::setRuntimeBorderActiveColor(color);
        } else if (key == kPinShadowColorKey) {
            ScreenshotPinnedWindow::setRuntimeShadowColor(
                storage::colorFromRgbaString(value.toString()));
        } else if (key == kPinShadowActiveColorKey) {
            ScreenshotPinnedWindow::setRuntimeShadowActiveColor(
                storage::colorFromRgbaString(value.toString()));
        } else if (key == kPinLockedShadowColorKey) {
            ScreenshotPinnedWindow::setRuntimeLockedShadowColor(
                storage::colorFromRgbaString(value.toString()));
        } else if (key == kTrayEnabledKey) {
            const bool enabled = value.isBool() ? value.toBool() : true;
            systemTray.setEnabled(enabled && !applicationSuspended());
            ScreenshotPinnedWindow::setRuntimeTrayEnabled(enabled);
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
            auto* recordDrag = new ScreenshotPinnedDragExport(mainWindow);
            QObject::connect(mainWindow, &MainWindow::imageDragRequested, recordDrag,
                             [this, recordDrag](QObject* gesture, QStringList recordIds) {
                                 presentation::startPinnedWindowImageDrag(
                                     *recordDrag, std::move(recordIds), groupManager,
                                     [window = QPointer(mainWindow)](QString error) {
                                         if (error.isEmpty() || !window)
                                             return;
                                         adqt::widgets::AdMessage::Request message;
                                         message.content =
                                             QCoreApplication::translate(
                                                 "ScreenshotController",
                                                 "The screenshot could not be saved: %1")
                                                 .arg(error);
                                         adqt::widgets::AdMessageService::error(std::move(message),
                                                                                window);
                                     },
                                     [] {
                                         return QApplication::mouseButtons().testFlag(
                                             Qt::LeftButton);
                                     },
                                     gesture);
                             });
            QObject::connect(
                mainWindow, &MainWindow::pinnedWindowBatchExportRequested, &q,
                [this](presentation::PinnedWindowBatchExportRequest request) {
                    static_cast<void>(actionGate.dispatch([this, request]() mutable {
                        if (mainWindow && !pinnedBatchExport) {
                            pinnedBatchExport = presentation::startPinnedWindowBatchExport(
                                mainWindow, std::move(request),
                                pinnedImageSnapshotRequest(
                                    ScreenshotPinnedRenderMode::SourceResolution));
                            if (pinnedBatchExport)
                                mainWindow->trackPinnedBatchExport(*pinnedBatchExport);
                        }
                    }));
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

    presentation::WindowGroupSwitcherController& ensureWindowGroupSwitcher() {
        if (!windowGroupSwitcher) {
            windowGroupSwitcher = std::make_unique<presentation::WindowGroupSwitcherController>(
                globalShortcutManager, groupManager);
            QObject::connect(
                windowGroupSwitcher.get(),
                &presentation::WindowGroupSwitcherController::errorOccurred, &q,
                [](const QString& message) { adqt::widgets::AdMessageService::error(message); });
        }
        return *windowGroupSwitcher;
    }

    void dispatchQuickAction(presentation::GlobalShortcutAction action,
                             QuickActionRouting routing = QuickActionRouting::Default,
                             CaptureOrigin origin = CaptureOrigin::Other) {
        runtime::RuntimeActivityTracker::shared().markActivity();
        static_cast<void>(actionGate.dispatch(
            [this, action, routing, origin] {
                dispatchAvailableQuickAction(action, routing, origin);
            },
            [this, action] {
                return allowPermissions(
                    presentation::requiredPermissions(action, permissions.microphoneEnabled()));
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
        case presentation::GlobalShortcutAction::ScreenshotPinToScreen:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(
                    controller->captureForAction(ScreenshotController::CaptureAction::Pin, origin));
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotOcr:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(controller->captureForAction(
                    ScreenshotController::CaptureAction::RecognizeText, origin));
            }
            break;
        case presentation::GlobalShortcutAction::ScreenshotOcrCopy:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(controller->captureForAction(
                    ScreenshotController::CaptureAction::RecognizeTextAndCopy, origin));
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
        case presentation::GlobalShortcutAction::ScreenshotPinWindowToScreen:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                static_cast<void>(
                    controller->captureForAction(ScreenshotController::CaptureAction::PinWindow));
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
        case presentation::GlobalShortcutAction::SwitchWindowGroup:
            ensureWindowGroupSwitcher().openPicker();
            break;
        case presentation::GlobalShortcutAction::OpenPinToScreenManagement:
            ensureMainWindow().showPinToScreenManagement();
            break;
        case presentation::GlobalShortcutAction::OpenSettings:
            showGeneralSettings();
            break;
        case presentation::GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop:
#ifdef Q_OS_WIN
            static_cast<void>(platform::windows::toggleWindowUnderCursorAlwaysOnTop(
                &ScreenshotPinnedWindow::toggleAlwaysOnTopForSurface));
#endif
            break;
        case presentation::GlobalShortcutAction::PinSelectedFiles: {
            const auto target = platform::createSelectedFileBackend()->captureTarget();
            if (ScreenshotController* controller = ensureScreenshotController()) {
                controller->pinSelectedFilesToScreen(target);
            }
            break;
        }
        case presentation::GlobalShortcutAction::RestoreLastClosedWindows:
            if (ScreenshotController* controller = ensureScreenshotController())
                controller->restoreLastClosedPinnedWindow();
            break;
        case presentation::GlobalShortcutAction::HideShowAllWindows:
            if (ScreenshotController* controller = ensureScreenshotController())
                controller->togglePinnedWindowsVisibility();
            break;
        case presentation::GlobalShortcutAction::PinClipboardContent:
            if (ScreenshotController* controller = ensureScreenshotController()) {
                controller->pinClipboardContentToScreen();
            }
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

    ScreenshotPinnedImageSnapshotRequest pinnedImageSnapshotRequest(
        ScreenshotPinnedRenderMode mode = ScreenshotPinnedRenderMode::WindowAppearance) {
        return [this, mode](const QString& id, storage::PinnedImageExportOptions options,
                            auto complete) {
            if (auto* pin = groupManager.liveWindow(id)) {
                pin->requestRenderedImageSnapshot(
                    [complete = std::move(complete)](ScreenshotPinnedImageSnapshot snapshot) {
                        complete(std::move(snapshot));
                    },
                    mode, options);
            } else {
                complete(std::nullopt);
            }
        };
    }

    presentation::DirectCaptureController& ensureDirectCaptureController() {
        if (!directCaptureController) {
            directCaptureController = std::make_unique<presentation::DirectCaptureController>(&q);
            QObject::connect(directCaptureController.get(),
                             &presentation::DirectCaptureController::pinRequested, &q,
                             [this](const QImage& image, const QRect& bounds) {
                                 ensureScreenshotController()->pinDirectCapture(image, bounds);
                             });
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

    void restorePinnedWindows() {
        static_cast<void>(actionGate.dispatch([this]() {
            if (ScreenshotController* controller = ensureScreenshotController()) {
                controller->restorePinnedWindows();
            }
        }));
    }

    void showGeneralSettings() {
        ensureMainWindow().showGeneralSettings();
    }

    ApplicationController& q;
    QApplication& app;
    ApplicationRestartCoordinator restartCoordinator;
    ApplicationInputGuard* migrationInput = nullptr;
    ApplicationInputGuard* handoffInput = nullptr;
    struct DirectoryPause {
        QString sourceRoot;
        QString restoredRoot;
        QuiescenceSession resources;
    };
    std::unique_ptr<DirectoryPause> migrationPause;
    std::shared_ptr<QuiescenceSession> handoffPause;
    bool handoffPauseRequested = false;
    bool handoffPauseReconciling = false;
    // These services outlive the disposable configuration window.
    presentation::PinnedWindowGroupManager groupManager;
    presentation::SystemTrayController systemTray;
    ApplicationActionGate actionGate{[this, lifetime = QPointer<ApplicationController>(&q)] {
        return lifetime && actionsAvailable();
    }};
    presentation::GlobalShortcutManager globalShortcutManager;
    std::unique_ptr<presentation::WindowGroupSwitcherController> windowGroupSwitcher;
    presentation::AppPermissionService permissions;
#ifdef Q_OS_MACOS
    presentation::PermissionGuideController permissionGuide{permissions};
#endif
    // Settings are intentionally constructed on first window access.  The
    // tray and shortcut manager use only their compact bootstrap data.
    std::unique_ptr<presentation::settings::SettingsRegistry> settingsRegistry;
    std::unique_ptr<presentation::settings::BuiltInSettingsBackend> settingsBackend;
    std::unique_ptr<presentation::settings::SettingsRuntimeSession> runtimeSession;
    std::unique_ptr<ScreenshotOcrRecognitionService> ocrRecognition;
    std::unique_ptr<ScreenshotController> screenshotController;
    std::unique_ptr<presentation::GlobalCanvasController> globalCanvasController;
    std::unique_ptr<presentation::DirectCaptureController> directCaptureController;
    QPointer<MainWindow> mainWindow;
    QPointer<QObject> pinnedBatchExport;
#ifdef Q_OS_MACOS
    std::unique_ptr<platform::macos::ApplicationReopenHandler> reopenHandler;
#endif
    bool started = false;
    bool shuttingDown = false;
    DeferredStartup deferredStartup{q, [this] { return actionsAvailable(); }};
    std::unique_ptr<StoreUpdateLifecycle> storeLifecycle;
    update::UpdateService* updates = nullptr;
#ifdef Q_OS_WIN
    ShellLaunchCoordinator shellLaunches;
#endif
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

void ApplicationController::handleLaunchRequest(const QStringList& arguments,
                                                std::function<void()> firstFileFinished) {
    ShellLaunchCoordinator::FirstFileCompletion completion(std::move(firstFileFinished));
    if (!acceptsLaunchRequest(arguments)) {
        m_impl->reportSelectedFilePinFailure(QCoreApplication::translate(
            "UpdateErrors", "The selected files exceed the update restart limit"));
        return;
    }
#ifdef Q_OS_WIN
    const auto request = ShellLaunchCoordinator::parse(arguments);
    if (request.filesRequested) {
        if (!request.valid) {
            m_impl->reportSelectedFilePinFailure(tr("The selected file path is invalid"));
            return;
        }
        if (storage::ApplicationStorage::instance().directoryChanging() ||
            (m_impl->migrationInput && m_impl->migrationInput->active)) {
            m_impl->shellLaunches.retainStorage(request);
        } else if ((m_impl->updates && m_impl->updates->handoffPending()) ||
                   (m_impl->handoffInput && m_impl->handoffInput->active)) {
            m_impl->preserveShellLaunchForUpdate(request);
        } else {
            if (!request.fileArguments.isEmpty())
                m_impl->dispatchShellFiles(request.fileArguments, completion.take());
            if (request.foreground)
                m_impl->showMainWindow();
        }
        return;
    }
#endif
    if (storage::ApplicationStorage::instance().directoryChanging() ||
        (m_impl->migrationInput && m_impl->migrationInput->active))
        return;
    if (arguments.contains(QStringLiteral("--autostart"))) {
        return;
    }
#ifdef Q_OS_WIN
    if ((m_impl->updates && m_impl->updates->handoffPending()) ||
        (m_impl->handoffInput && m_impl->handoffInput->active)) {
        m_impl->preserveShellLaunchForUpdate(request);
        return;
    }
#endif
    m_impl->showMainWindow();
}

void ApplicationController::restorePinnedWindows() {
    m_impl->restorePinnedWindows();
}
} // namespace snow_shot::app
