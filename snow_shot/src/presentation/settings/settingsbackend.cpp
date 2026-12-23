#include "snow_shot/app/distribution.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/fontfamilies.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/platform/windows/autostartregistration.h"
#ifdef Q_OS_WIN
#endif
#ifdef Q_OS_MACOS
#include "snow_shot/platform/macos/loginitemservice.h"
#include <QGuiApplication>
#endif
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/mainwindowskincontroller.h"
#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationarchive.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/shortcuts/menuaccesskey.h"
#include "snow_shot/shortcuts/shortcutresolver.h"
#include "snow_shot/presentation/screenshotclipboardservice.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QEvent>
#include <QDir>
#include <QDebug>
#include <QFileInfo>
#include <QMimeData>
#include <QPalette>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <optional>

namespace snow_shot::presentation::settings {
namespace {
// Poll only readiness on the GUI thread. Waiting in a pool worker would make shutdown wait
// for the same unbounded native call that we moved out of the GUI event loop.
template <typename Result, typename Completion>
void observeCompletion(QObject* context, std::shared_future<Result> future, Completion completion) {
    auto* timer = new QTimer(context);
    timer->setInterval(16);
    const auto check = [timer, future = std::move(future), completion = std::move(completion)] {
        if (!timer->isActive() ||
            future.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
            return;
        timer->stop();
        timer->deleteLater();
        completion(future.get());
    };
    QObject::connect(timer, &QTimer::timeout, timer, check);
    timer->start();
    QMetaObject::invokeMethod(timer, check, Qt::QueuedConnection);
}

std::shared_future<storage::StorageResult>
importCompletion(QObject* context, storage::StorageResult initialResult,
                 std::shared_future<platform::macos::LoginItemResult> login) {
    if (!login.valid()) {
        if (initialResult.error.isEmpty())
            return {};
        std::promise<storage::StorageResult> completion;
        completion.set_value(std::move(initialResult));
        return completion.get_future().share();
    }
    struct State {
        std::promise<storage::StorageResult> promise;
        bool finished = false;
        storage::StorageResult result = storage::StorageResult::ok();
        void complete(const storage::StorageResult& part) {
            if (finished)
                return;
            if (!part.success && result.error.isEmpty())
                result = part;
            finished = true;
            promise.set_value(result);
        }
    };
    auto state = std::make_shared<State>();
    state->result = std::move(initialResult);
    const auto future = state->promise.get_future().share();
    const auto lifetime = QObject::connect(context, &QObject::destroyed, [state] {
        if (!state->finished) {
            state->finished = true;
            state->promise.set_value(storage::StorageResult::failure({}));
        }
    });
    observeCompletion(context, std::move(login),
                      [state, lifetime](const platform::macos::LoginItemResult& result) {
                          state->complete({result.success, result.error});
                          if (state->finished)
                              QObject::disconnect(lifetime);
                      });
    return future;
}

std::optional<SkinSurface> skinSurfaceForFilePath(SettingsFilePathBinding binding) {
    switch (binding) {
    case SettingsFilePathBinding::SkinPath:
        return SkinSurface::MainWindow;
    case SettingsFilePathBinding::ToolbarSkinPath:
        return SkinSurface::Toolbar;
    case SettingsFilePathBinding::TrayMenuSkinPath:
        return SkinSurface::TrayMenu;
    case SettingsFilePathBinding::TrayCustomIcon:
    case SettingsFilePathBinding::TrayDarkCustomIcon:
        return std::nullopt;
    }
    return std::nullopt;
}

QString themeModeValue(styles::ThemeMode mode) {
    switch (mode) {
    case styles::ThemeMode::Light:
        return QStringLiteral("light");
    case styles::ThemeMode::Dark:
        return QStringLiteral("dark");
    case styles::ThemeMode::FollowSystem:
    default:
        return QStringLiteral("system");
    }
}

styles::ThemeMode themeModeForValue(const QVariant& value) {
    const QString key = value.toString();
    if (key == QStringLiteral("light")) {
        return styles::ThemeMode::Light;
    }
    if (key == QStringLiteral("dark")) {
        return styles::ThemeMode::Dark;
    }
    return styles::ThemeMode::FollowSystem;
}

QMap<QString, QJsonValue> sectionDefaults(SettingsSectionReset reset) {
    QMap<QString, QJsonValue> defaults;
    const auto& registry = builtInSettingsRegistry();
    for (int fieldIndex : registry.fieldsForReset(reset)) {
        const auto& field = registry.fields().at(fieldIndex);
        defaults.insert(field.configurationKey, field.defaultValue);
    }
    return defaults;
}

bool resetAvailableConfigurationValues(QMap<QString, QJsonValue> values) {
    for (auto it = values.begin(); it != values.end();) {
        if (!storage::ConfigurationSchema::contains(it.key()))
            it = values.erase(it);
        else
            ++it;
    }
    return storage::ApplicationStorage::instance().configuration().setValues(
        values, storage::ConfigurationWriteOrigin::Reset);
}

QString localShortcutKey(SettingsLocalShortcutScope scope, const QString& shortcutId) {
    const QString prefix =
        scope == SettingsLocalShortcutScope::Screenshot ? QStringLiteral("screenshot_shortcuts/")
        : scope == SettingsLocalShortcutScope::Drawing  ? QStringLiteral("drawing_shortcuts/")
        : scope == SettingsLocalShortcutScope::ScreenRecording
            ? QStringLiteral("screen_recording_shortcuts/")
            : QStringLiteral("pin_to_screen_shortcuts/");
    return prefix + shortcutId;
}

QString configurationExportDirectory() {
    return QDir(storage::ApplicationStorage::instance().configurationDirectory())
        .filePath(QStringLiteral("exports/configuration"));
}

// The clipboard keeps a reference to the newest export, so only older
// siblings are removed and a small history of archives is retained.
void pruneConfigurationExports(const QString& directory, const QString& currentArchive) {
    QFileInfoList archives =
        QDir(directory).entryInfoList({QStringLiteral("snow-shot-configuration-*.zip")},
                                      QDir::Files | QDir::Hidden | QDir::System);
    std::sort(archives.begin(), archives.end(),
              [](const QFileInfo& first, const QFileInfo& second) {
                  return first.lastModified() > second.lastModified();
              });
    constexpr int kKeptConfigurationExports = 8;
    for (int index = kKeptConfigurationExports; index < archives.size(); ++index) {
        const QString path = archives.at(index).absoluteFilePath();
        if (path != currentArchive) {
            QFile::remove(path);
        }
    }
}

bool applyNativeStartupSettings(bool enabled, platform::macos::LoginItemService* loginItems,
                                platform::macos::LoginItemService::Completion completion) {
#ifdef Q_OS_MACOS
    Q_UNUSED(completion);
    return loginItems->setEnabled(enabled, std::move(completion)).success;
#else
    Q_UNUSED(loginItems);
    Q_UNUSED(completion);
    const auto previous = platform::windows::AutoStartRegistration::snapshot();
    QString error;
    if (!platform::windows::AutoStartRegistration::setEnabled(enabled, &error)) {
        return false;
    }
    auto& applicationStorage = storage::ApplicationStorage::instance();
    auto& configuration = applicationStorage.configuration();
    if (!configuration.setValue(QStringLiteral("system/auto_start_at_boot"), enabled) ||
        !applicationStorage.flushNow().success) {
        QString restoreError;
        static_cast<void>(
            platform::windows::AutoStartRegistration::restore(previous, &restoreError));
        return false;
    }
    return true;
#endif
}

} // namespace

BuiltInSettingsBackend::BuiltInSettingsBackend(
    ::snow_shot::presentation::GlobalShortcutManager& shortcutManager, QObject* parent,
    AppPermissionService* permissions, platform::macos::LoginItemService* loginItems)
    : SettingsBackend(parent), m_shortcutManager(shortcutManager), m_permissions(permissions),
      m_loginItems(loginItems) {
#ifdef Q_OS_MACOS
    if (!m_loginItems)
        m_loginItems = &platform::macos::loginItemService();
    connect(m_loginItems, &platform::macos::LoginItemService::changed, this,
            &SettingsBackend::synchronized);
    connect(qApp, &QGuiApplication::applicationStateChanged, this,
            [this](Qt::ApplicationState state) {
                if (state == Qt::ApplicationActive)
                    refreshPlatformSettings();
            });
#endif
    if (app::distribution::isStoreManaged())
        connect(qApp, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) {
                    if (state == Qt::ApplicationActive)
                        emit synchronized();
                });
    observeAppearanceChanges();

    auto& languageManager = LanguageManager::instance();
    connect(&languageManager, &LanguageManager::languageChanged, this,
            [this](const QString&, const QLocale&) {
                refreshPlatformSettings();
                emit synchronized();
            });
    connect(&languageManager, &LanguageManager::languageChangeFailed, this,
            [this](const QString&) { emit synchronized(); });

    connect(&m_shortcutManager, &GlobalShortcutManager::stateChanged, this,
            [this](GlobalShortcutAction action, const GlobalShortcutRegistrationState& state) {
                emit shortcutStateChanged(action, state);
                emit synchronized();
            });

    auto& applicationStorage = storage::ApplicationStorage::instance();
    if (!applicationStorage.isInitialized()) {
        static_cast<void>(applicationStorage.initialize());
    }
    connect(&applicationStorage, &storage::ApplicationStorage::directoryChangeProgress, this,
            &SettingsBackend::directoryChangeProgress);
    connect(&applicationStorage, &storage::ApplicationStorage::directoryChangeFinished, this,
            &SettingsBackend::directoryChangeFinished);
    connect(&applicationStorage, &storage::ApplicationStorage::storageStatusChanged, this,
            [this](const storage::StorageStatus&) { emit synchronized(); });
    connect(&applicationStorage, &storage::ApplicationStorage::smartSelectionModeChanged, this,
            [this](snow_shot::SmartSelectionMode) { emit synchronized(); });
    connect(&applicationStorage.configuration(), &storage::ConfigurationStore::valueChanged, this,
            [this](const QString& key, const QJsonValue& value) {
                if ((key == QStringLiteral("interface/skin_path") ||
                     key == QStringLiteral("interface/toolbar_skin_path") ||
                     key == QStringLiteral("interface/tray_menu_skin_path")) &&
                    !value.toString().isEmpty())
                    connectSkinControllerIfNeeded();
                if (key == QStringLiteral("interface/skin_opacity") && value.toInt(100) > 0)
                    connectSkinControllerIfNeeded();
                emit synchronized();
            });
    connectSkinControllerIfNeeded();
}

void BuiltInSettingsBackend::observeAppearanceChanges() {
    auto& themeManager = styles::ThemeManager::instance();
    connect(&themeManager, &styles::ThemeManager::themeModeChanged, this,
            &SettingsBackend::synchronized);
    qApp->installEventFilter(this);
}

bool BuiltInSettingsBackend::eventFilter(QObject* watched, QEvent* event) {
    if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange) {
        // FollowSystem changes the resolved palette without changing the selected theme mode.
        // The runtime session coalesces notifications before reading the final palette.
        emit synchronized();
    }
    return SettingsBackend::eventFilter(watched, event);
}

bool BuiltInSettingsBackend::applyStartupSettings(bool enabled, bool reportError) {
    platform::macos::LoginItemService::Completion completion;
    if (reportError)
        completion = [guard = QPointer<BuiltInSettingsBackend>(this)](
                         const platform::macos::LoginItemResult& result) {
            if (guard && !result.success)
                emit guard->operationMessage(result.error, false);
        };
    return applyNativeStartupSettings(enabled, m_loginItems, std::move(completion));
}

void BuiltInSettingsBackend::connectSkinControllerIfNeeded() {
    auto* controller = MainWindowSkinController::existingInstance();
    const storage::InterfaceSettings interfaceSettings;
    if (controller == nullptr && interfaceSettings.skinOpacity() > 0 &&
        (!interfaceSettings.skinPath().isEmpty() ||
         !interfaceSettings.toolbarSkinPath().isEmpty() ||
         !interfaceSettings.trayMenuSkinPath().isEmpty()))
        controller = &MainWindowSkinController::instance();
    if (controller == nullptr || m_skinController == controller)
        return;
    disconnect(m_skinStatusConnection);
    m_skinController = controller;
    m_skinStatusConnection = connect(controller, &MainWindowSkinController::statusChanged, this,
                                     &SettingsBackend::synchronized);
}

void BuiltInSettingsBackend::requestSelectOptions(SettingsSelectBinding binding) {
    Q_UNUSED(binding);
}

bool BuiltInSettingsBackend::selectOptionsLoading(SettingsSelectBinding binding) const {
    Q_UNUSED(binding);
    return false;
}

QString BuiltInSettingsBackend::selectOptionsError(SettingsSelectBinding binding) const {
    Q_UNUSED(binding);
    return {};
}

bool BuiltInSettingsBackend::selectEnabled(SettingsSelectBinding binding) const {
    Q_UNUSED(binding);
    return true;
}

QVariant BuiltInSettingsBackend::selectValue(SettingsSelectBinding binding) const {
    switch (binding) {
    case SettingsSelectBinding::FullscreenWindowFilter:
        return storage::GlobalShortcutSettings().fullscreenWindowFilter();
    case SettingsSelectBinding::PinTextFont:
        return storage::PinToScreenSettings().textFontFamily();
    case SettingsSelectBinding::Theme:
        return themeModeValue(styles::ThemeManager::instance().themeMode());
    case SettingsSelectBinding::SkinDisplayMode:
        return storage::InterfaceSettings().skinDisplayMode();
    case SettingsSelectBinding::SkinPosition:
        return storage::InterfaceSettings().skinPosition();
    case SettingsSelectBinding::ToolbarSkinPosition:
        return storage::InterfaceSettings().toolbarSkinPosition();
    case SettingsSelectBinding::TrayMenuSkinPosition:
        return storage::InterfaceSettings().trayMenuSkinPosition();
    case SettingsSelectBinding::Language:
        return LanguageManager::instance().languagePreference();
    case SettingsSelectBinding::ScreenshotApiMode:
        return storage::ScreenshotSettings().apiMode();
    case SettingsSelectBinding::SmartSelection:
        return smartSelectionModeId(storage::ApplicationStorage::instance().smartSelectionMode());
    case SettingsSelectBinding::WindowElementApi:
        return storage::ScreenshotSettings().windowElementApi();
    case SettingsSelectBinding::SelectionTransitionAnimation:
        return static_cast<int>(storage::ScreenshotUiSettings().selectionTransitionAnimation());
    case SettingsSelectBinding::OcrFillStyle:
        return storage::ApplicationStorage::instance()
            .configuration()
            .value(QStringLiteral("text_recognition/fill_style"))
            .toString();
    case SettingsSelectBinding::OcrDefaultFormatting:
        return storage::TextRecognitionSettings().defaultFormatting();
    case SettingsSelectBinding::OcrDefaultPunctuation:
        return storage::TextRecognitionSettings().defaultPunctuation();
    case SettingsSelectBinding::ColorPickerDisplayMode:
        return storage::ScreenshotUiSettings().colorPickerDisplayMode();
    case SettingsSelectBinding::ScreenshotOcrAction:
        return storage::ScreenshotSettings().autoExecuteAfterTextRecognition();
    case SettingsSelectBinding::ScreenshotSelectionResizeMode:
        return storage::ScreenshotSettings().selectionResizeMode();
    case SettingsSelectBinding::ScreenshotHiDpiImageScaling:
        return storage::ScreenshotSettings().hiDpiImageScaling();
    case SettingsSelectBinding::PinDuplicateContentAction:
        return storage::PinToScreenSettings().duplicateContentAction();
    case SettingsSelectBinding::PinImageScalingEffect:
        return storage::PinToScreenSettings().imageScalingEffect();
    case SettingsSelectBinding::PinTextSelectionOnRecognitionResults:
        return storage::PinToScreenSettings().textSelectionOnRecognitionResults();
    case SettingsSelectBinding::PinMouseWheelZoomMode:
        return storage::PinToScreenSettings().mouseWheelZoomMode();

    case SettingsSelectBinding::ScreenshotPdfPageSize:
        return storage::ScreenshotSettings().pdfPageSize();
    case SettingsSelectBinding::ScreenshotImageFormat:
        return storage::ScreenshotSettings().imageFormat();
    case SettingsSelectBinding::ScreenshotCompressionLevel:
        return storage::ScreenshotSettings().compressionLevel();
    case SettingsSelectBinding::ScreenshotSaveAsFileDialog:
        return storage::ScreenshotSettings().saveAsFileDialog();
    }
    return {};
}

QVector<SettingsRuntimeOption>
BuiltInSettingsBackend::dynamicSelectOptions(SettingsSelectBinding binding) const {
    QVector<SettingsRuntimeOption> result;
    if (binding == SettingsSelectBinding::PinTextFont) {
        QStringList families = applicationFontFamilies();
        const QString saved = selectValue(binding).toString();
        if (!saved.isEmpty() && !families.contains(saved)) {
            families.append(saved);
            families.sort(Qt::CaseInsensitive);
        }
        result.reserve(families.size());
        for (const QString& family : families) {
            result.push_back({family, family});
        }
        return result;
    }
    if (binding != SettingsSelectBinding::Language) {
        return result;
    }
    const QList<LanguageCatalog> languages = LanguageManager::instance().availableLanguages();
    result.reserve(languages.size());
    for (const LanguageCatalog& language : languages) {
        result.push_back({language.localeName, language.nativeName});
    }
    return result;
}

bool BuiltInSettingsBackend::applySelectValue(SettingsSelectBinding binding,
                                              const QVariant& value) {
    switch (binding) {
    case SettingsSelectBinding::SkinDisplayMode:
        return storage::InterfaceSettings().setSkinDisplayMode(value.toString());
    case SettingsSelectBinding::SkinPosition:
        return storage::InterfaceSettings().setSkinPosition(value.toString());
    case SettingsSelectBinding::ToolbarSkinPosition:
        return storage::InterfaceSettings().setToolbarSkinPosition(value.toString());
    case SettingsSelectBinding::TrayMenuSkinPosition:
        return storage::InterfaceSettings().setTrayMenuSkinPosition(value.toString());
    case SettingsSelectBinding::PinTextFont:
        return storage::PinToScreenSettings().setTextFontFamily(value.toString());
    case SettingsSelectBinding::Theme: {
        const auto requested = themeModeForValue(value);
        styles::ThemeManager::instance().setThemeMode(requested);
        return styles::ThemeManager::instance().themeMode() == requested;
    }
    case SettingsSelectBinding::Language:
        return LanguageManager::instance().setLanguage(value.toString());
    case SettingsSelectBinding::ScreenshotApiMode:
        return storage::ScreenshotSettings().setApiMode(value.toString());
    case SettingsSelectBinding::SmartSelection: {
        const auto normalized = storage::ConfigurationSchema::normalize(
            QStringLiteral("screenshot_selection/smart_selection"), QJsonValue::fromVariant(value));
        return normalized.valid &&
               storage::ApplicationStorage::instance().requestSmartSelectionMode(
                   smartSelectionModeFromId(normalized.value.toString()));
    }
    case SettingsSelectBinding::WindowElementApi:
        return storage::ScreenshotSettings().setWindowElementApi(value.toString());
    case SettingsSelectBinding::SelectionTransitionAnimation: {
        const auto normalized = storage::ConfigurationSchema::normalize(
            QStringLiteral("screenshot_ui/selection_transition_animation"),
            QJsonValue::fromVariant(value));
        return normalized.valid &&
               storage::ScreenshotUiSettings().setSelectionTransitionAnimation(
                   static_cast<SelectionTransitionAnimation>(normalized.value.toInt()));
    }
    case SettingsSelectBinding::OcrFillStyle:
        return storage::ApplicationStorage::instance().configuration().setValue(
            QStringLiteral("text_recognition/fill_style"), value.toString());
    case SettingsSelectBinding::OcrDefaultFormatting:
        return storage::TextRecognitionSettings().setDefaultFormatting(value.toString());
    case SettingsSelectBinding::OcrDefaultPunctuation:
        return storage::TextRecognitionSettings().setDefaultPunctuation(value.toString());
    case SettingsSelectBinding::ColorPickerDisplayMode:
        return storage::ScreenshotUiSettings().setColorPickerDisplayMode(value.toString());
    case SettingsSelectBinding::ScreenshotOcrAction:
        return storage::ScreenshotSettings().setAutoExecuteAfterTextRecognition(value.toString());
    case SettingsSelectBinding::ScreenshotSelectionResizeMode:
        return storage::ScreenshotSettings().setSelectionResizeMode(value.toString());
    case SettingsSelectBinding::ScreenshotHiDpiImageScaling:
        return storage::ScreenshotSettings().setHiDpiImageScaling(value.toString());
    case SettingsSelectBinding::PinDuplicateContentAction:
        return storage::PinToScreenSettings().setDuplicateContentAction(value.toString());
    case SettingsSelectBinding::PinImageScalingEffect:
        return storage::PinToScreenSettings().setImageScalingEffect(value.toString());
    case SettingsSelectBinding::PinTextSelectionOnRecognitionResults:
        return storage::PinToScreenSettings().setTextSelectionOnRecognitionResults(
            value.toString());
    case SettingsSelectBinding::PinMouseWheelZoomMode:
        return storage::PinToScreenSettings().setMouseWheelZoomMode(value.toString());

    case SettingsSelectBinding::ScreenshotPdfPageSize:
        return storage::ScreenshotSettings().setPdfPageSize(value.toString());
    case SettingsSelectBinding::ScreenshotImageFormat:
        return storage::ScreenshotSettings().setImageFormat(value.toString());
    case SettingsSelectBinding::ScreenshotCompressionLevel:
        return storage::ScreenshotSettings().setCompressionLevel(value.toString());
    case SettingsSelectBinding::ScreenshotSaveAsFileDialog:
        return storage::ScreenshotSettings().setSaveAsFileDialog(value.toString());
    case SettingsSelectBinding::FullscreenWindowFilter:
        return storage::GlobalShortcutSettings().setFullscreenWindowFilter(value.toString());
    }
    return false;
}

bool BuiltInSettingsBackend::switchValue(SettingsSwitchBinding binding) const {
    switch (binding) {
    case SettingsSwitchBinding::ScreenshotAreaTypeHint:
        return storage::ScreenshotUiSettings().screenshotAreaTypeHintEnabled();
    case SettingsSwitchBinding::ShowGuidesByDefault:
        return storage::ScreenshotUiSettings().showGuidesByDefault();
    case SettingsSwitchBinding::AdaptiveGuideColors:
        return storage::ScreenshotUiSettings().adaptiveGuideColors();
    case SettingsSwitchBinding::ShowEditSelectionToolbar:
        return storage::ScreenshotUiSettings().showEditSelectionToolbar();
    case SettingsSwitchBinding::TrayEnabled:
        return storage::TraySettings().enabled();
    case SettingsSwitchBinding::TrayUseSystemIconColor:
        return storage::TraySettings().useSystemIconColor();
    case SettingsSwitchBinding::ScreenshotQuickSelectionModification:
        return storage::ScreenshotSettings().quickSelectionModification();
    case SettingsSwitchBinding::ScreenshotCaptureUiInScrollingScreenshot:
        return storage::ScreenshotSettings().captureUiInScrollingScreenshot();
    case SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode:
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        return storage::ScreenshotSettings().autoRecognizeQrCode();
#else
        return false;
#endif
    case SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport:
        return storage::ScreenshotSettings().playShutterSoundOnExport();
    case SettingsSwitchBinding::ScreenshotConfirmBeforeExitingViaShortcut:
        return storage::ScreenshotSettings().confirmBeforeExitingViaShortcut();
    case SettingsSwitchBinding::ScreenshotRestoreOriginalScreenColors:
        return storage::ScreenshotSettings().restoreOriginalScreenColors();
    case SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard:
        return storage::ScreenshotSettings().copyImageFileToClipboard();
    case SettingsSwitchBinding::ScreenshotKeepAnnotationsEditableAfterPinningToScreen:
        return storage::ScreenshotSettings().keepAnnotationsEditableAfterPinningToScreen();
    case SettingsSwitchBinding::ScreenshotShowSaveResult:
        return storage::ScreenshotSettings().showSaveResult();
    case SettingsSwitchBinding::SaveRecognitionResultAsImage:
        return storage::TextRecognitionSettings().saveRecognitionResultAsImage();
    case SettingsSwitchBinding::ShowOriginalImagePreview:
        return storage::TextRecognitionSettings().showOriginalImagePreview();
    case SettingsSwitchBinding::ShowTextHighlighting:
        return storage::TextRecognitionSettings().showTextHighlighting();
    case SettingsSwitchBinding::PinAutomaticTextRecognition:
        return storage::PinToScreenSettings().automaticTextRecognition();
    case SettingsSwitchBinding::PinRectangularTextSelectionWhenDisplayed:
        return storage::PinToScreenSettings().rectangularTextSelectionWhenDisplayed();
    case SettingsSwitchBinding::PinQuickAnnotationForSelectedText:
        return storage::PinToScreenSettings().quickAnnotationForSelectedText();
    case SettingsSwitchBinding::PinAutoResizeWindow:
        return storage::PinToScreenSettings().autoResizeWindow();
    case SettingsSwitchBinding::PinShowWindowButtons:
        return storage::PinToScreenSettings().showWindowButtons();
    case SettingsSwitchBinding::PinShakeWindowToHideOthers:
        return storage::PinToScreenSettings().shakeWindowToHideOthers();
    case SettingsSwitchBinding::PinShowBorderByDefault:
        return storage::PinToScreenSettings().showBorderByDefault();
    case SettingsSwitchBinding::PinShowShadowByDefault:
        return storage::PinToScreenSettings().showShadowByDefault();
    case SettingsSwitchBinding::PinExitAnnotationModeBeforeClosing:
        return storage::PinToScreenSettings().exitAnnotationModeBeforeClosing();
    case SettingsSwitchBinding::PinConfirmBeforeClosingWindow:
        return storage::PinToScreenSettings().confirmBeforeClosingWindow();
    case SettingsSwitchBinding::PinConfirmBeforeDestroyingWindow:
        return storage::PinToScreenSettings().confirmBeforeDestroyingWindow();
    case SettingsSwitchBinding::LoopAnimatedImages:
        return storage::RecordingSettings().loopAnimatedImages();
    case SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen:
        return storage::GlobalShortcutSettings().disableOnFocusedFullscreenWindow();
    case SettingsSwitchBinding::AutoStartAtBoot:
        return app::distribution::isStoreManaged()
                   ? platform::windows::AutoStartRegistration::snapshot().exists
                   : storage::SystemSettings().autoStartAtBoot();
    case SettingsSwitchBinding::DrawingAutomaticallySelectNewlyCreatedElements:
        return storage::DrawingSettings().automaticallySelectNewlyCreatedElements();
    case SettingsSwitchBinding::DrawingDeleteTextAfterCursor:
        return storage::DrawingSettings().deleteTextAfterCursor();
    case SettingsSwitchBinding::DrawingRememberLastUsedTool:
        return storage::DrawingSettings().rememberLastUsedTool();
    case SettingsSwitchBinding::DrawingSyncToolColors:
        return storage::DrawingSettings().syncToolColors();
    case SettingsSwitchBinding::DrawingAlwaysShowFirstToolbarGroupButton:
        return storage::DrawingSettings().alwaysShowFirstToolbarGroupButton();
    }
    return false;
}

void BuiltInSettingsBackend::refreshPlatformSettings() {
    if (app::distribution::isStoreManaged())
        return;
#ifdef Q_OS_MACOS
    m_loginItems->refresh();
#endif
}
QString BuiltInSettingsBackend::fieldError(const QString& fieldId) const {
    Q_UNUSED(fieldId);
    return {};
}
bool BuiltInSettingsBackend::fieldUsesStorageErrors(const QString& fieldId) const {
    Q_UNUSED(fieldId);
    return true;
}
bool BuiltInSettingsBackend::fieldPending(const QString& fieldId) const {
#ifdef Q_OS_MACOS
    if (fieldId == u"system.auto-start-at-boot")
        return m_loginItems->pending();
#endif
    Q_UNUSED(fieldId);
    return false;
}
QString BuiltInSettingsBackend::switchHint(SettingsSwitchBinding binding) const {
    if (app::distribution::isStoreManaged() && binding == SettingsSwitchBinding::AutoStartAtBoot)
        return platform::windows::AutoStartRegistration::hint();
#ifdef Q_OS_MACOS
    if (binding == SettingsSwitchBinding::AutoStartAtBoot)
        return m_loginItems->hint();
#endif
    return {};
}
bool BuiltInSettingsBackend::switchEnabled(SettingsSwitchBinding binding) const {
    if (binding == SettingsSwitchBinding::PinQuickAnnotationForSelectedText)
        return storage::PinToScreenSettings().textSelectionOnRecognitionResults() ==
               QStringLiteral("always");
    if (binding == SettingsSwitchBinding::ScreenshotShowSaveResult)
        return storage::ScreenshotSettings().saveAsFileDialog() == QStringLiteral("snow_shot");
    if (app::distribution::isStoreManaged() && binding == SettingsSwitchBinding::AutoStartAtBoot) {
        const auto state = platform::windows::AutoStartRegistration::snapshot().state;
        return platform::windows::AutoStartRegistration::canChangeState(state);
    }
#if !SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (binding == SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode)
        return false;
#endif
    if (binding == SettingsSwitchBinding::AutoStartAtBoot) {
        return snow_shot::platform::windows::AutoStartRegistration::isSupported();
    }
    return true;
}

bool BuiltInSettingsBackend::applySwitchValue(SettingsSwitchBinding binding, bool value) {
    if (binding == SettingsSwitchBinding::ScreenshotShowSaveResult)
        return switchEnabled(binding) && storage::ScreenshotSettings().setShowSaveResult(value);
    if (binding == SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        return storage::ScreenshotSettings().setAutoRecognizeQrCode(value);
#else
        return false;
#endif
    }
    if (binding == SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport) {
        return storage::ScreenshotSettings().setPlayShutterSoundOnExport(value);
    }
    if (binding == SettingsSwitchBinding::ScreenshotConfirmBeforeExitingViaShortcut) {
        return storage::ScreenshotSettings().setConfirmBeforeExitingViaShortcut(value);
    }
    if (binding == SettingsSwitchBinding::ScreenshotQuickSelectionModification) {
        return storage::ScreenshotSettings().setQuickSelectionModification(value);
    }
    if (binding == SettingsSwitchBinding::ScreenshotCaptureUiInScrollingScreenshot) {
        return storage::ScreenshotSettings().setCaptureUiInScrollingScreenshot(value);
    }
    if (binding == SettingsSwitchBinding::ScreenshotRestoreOriginalScreenColors) {
        return storage::ScreenshotSettings().setRestoreOriginalScreenColors(value);
    }

    if (binding == SettingsSwitchBinding::ScreenshotAreaTypeHint) {
        return storage::ScreenshotUiSettings().setScreenshotAreaTypeHintEnabled(value);
    }
    if (binding == SettingsSwitchBinding::ShowGuidesByDefault) {
        return storage::ScreenshotUiSettings().setShowGuidesByDefault(value);
    }
    if (binding == SettingsSwitchBinding::AdaptiveGuideColors) {
        return storage::ScreenshotUiSettings().setAdaptiveGuideColors(value);
    }
    if (binding == SettingsSwitchBinding::ShowEditSelectionToolbar) {
        return storage::ScreenshotUiSettings().setShowEditSelectionToolbar(value);
    }
    if (binding == SettingsSwitchBinding::TrayEnabled) {
        return storage::TraySettings().setEnabled(value);
    }
    if (binding == SettingsSwitchBinding::TrayUseSystemIconColor) {
        return storage::TraySettings().setUseSystemIconColor(value);
    }
    if (binding == SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard) {
        return storage::ScreenshotSettings().setCopyImageFileToClipboard(value);
    }
    if (binding == SettingsSwitchBinding::ScreenshotKeepAnnotationsEditableAfterPinningToScreen) {
        return storage::ScreenshotSettings().setKeepAnnotationsEditableAfterPinningToScreen(value);
    }
    if (binding == SettingsSwitchBinding::DrawingAutomaticallySelectNewlyCreatedElements) {
        return storage::DrawingSettings().setAutomaticallySelectNewlyCreatedElements(value);
    }
    if (binding == SettingsSwitchBinding::DrawingDeleteTextAfterCursor) {
        return storage::DrawingSettings().setDeleteTextAfterCursor(value);
    }
    if (binding == SettingsSwitchBinding::DrawingRememberLastUsedTool) {
        return storage::DrawingSettings().setRememberLastUsedTool(value);
    }
    if (binding == SettingsSwitchBinding::DrawingSyncToolColors) {
        return storage::DrawingSettings().setSyncToolColors(value);
    }
    if (binding == SettingsSwitchBinding::DrawingAlwaysShowFirstToolbarGroupButton) {
        return storage::DrawingSettings().setAlwaysShowFirstToolbarGroupButton(value);
    }
    if (binding == SettingsSwitchBinding::SaveRecognitionResultAsImage) {
        return storage::TextRecognitionSettings().setSaveRecognitionResultAsImage(value);
    }
    if (binding == SettingsSwitchBinding::ShowOriginalImagePreview) {
        return storage::TextRecognitionSettings().setShowOriginalImagePreview(value);
    }
    if (binding == SettingsSwitchBinding::ShowTextHighlighting) {
        return storage::TextRecognitionSettings().setShowTextHighlighting(value);
    }
    if (binding == SettingsSwitchBinding::PinAutomaticTextRecognition) {
        return storage::PinToScreenSettings().setAutomaticTextRecognition(value);
    }
    if (binding == SettingsSwitchBinding::PinRectangularTextSelectionWhenDisplayed) {
        return storage::PinToScreenSettings().setRectangularTextSelectionWhenDisplayed(value);
    }
    if (binding == SettingsSwitchBinding::PinQuickAnnotationForSelectedText) {
        return switchEnabled(binding) &&
               storage::PinToScreenSettings().setQuickAnnotationForSelectedText(value);
    }
    if (binding == SettingsSwitchBinding::PinAutoResizeWindow) {
        return storage::PinToScreenSettings().setAutoResizeWindow(value);
    }
    if (binding == SettingsSwitchBinding::PinShowWindowButtons) {
        return storage::PinToScreenSettings().setShowWindowButtons(value);
    }
    if (binding == SettingsSwitchBinding::PinShakeWindowToHideOthers) {
        return storage::PinToScreenSettings().setShakeWindowToHideOthers(value);
    }
    if (binding == SettingsSwitchBinding::PinShowBorderByDefault) {
        return storage::PinToScreenSettings().setShowBorderByDefault(value);
    }
    if (binding == SettingsSwitchBinding::PinShowShadowByDefault) {
        return storage::PinToScreenSettings().setShowShadowByDefault(value);
    }
    if (binding == SettingsSwitchBinding::PinExitAnnotationModeBeforeClosing) {
        return storage::PinToScreenSettings().setExitAnnotationModeBeforeClosing(value);
    }
    if (binding == SettingsSwitchBinding::PinConfirmBeforeClosingWindow) {
        return storage::PinToScreenSettings().setConfirmBeforeClosingWindow(value);
    }
    if (binding == SettingsSwitchBinding::PinConfirmBeforeDestroyingWindow) {
        return storage::PinToScreenSettings().setConfirmBeforeDestroyingWindow(value);
    }
    if (binding == SettingsSwitchBinding::LoopAnimatedImages) {
        return storage::RecordingSettings().setLoopAnimatedImages(value);
    }
    if (binding == SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen) {
        return storage::GlobalShortcutSettings().setDisableOnFocusedFullscreenWindow(value);
    }
    if (binding == SettingsSwitchBinding::AutoStartAtBoot) {
        if (!switchEnabled(binding))
            return false;
        const bool accepted = applyStartupSettings(value);
        emit synchronized();
        return accepted;
    }

    switch (binding) {
    case SettingsSwitchBinding::ScreenshotAreaTypeHint:
    case SettingsSwitchBinding::ShowGuidesByDefault:
    case SettingsSwitchBinding::AdaptiveGuideColors:
    case SettingsSwitchBinding::ShowEditSelectionToolbar:
    case SettingsSwitchBinding::TrayEnabled:
    case SettingsSwitchBinding::TrayUseSystemIconColor:
    case SettingsSwitchBinding::ScreenshotQuickSelectionModification:
    case SettingsSwitchBinding::ScreenshotCaptureUiInScrollingScreenshot:
    case SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode:
    case SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport:
    case SettingsSwitchBinding::ScreenshotConfirmBeforeExitingViaShortcut:
    case SettingsSwitchBinding::ScreenshotRestoreOriginalScreenColors:
    case SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard:
    case SettingsSwitchBinding::ScreenshotShowSaveResult:
    case SettingsSwitchBinding::ScreenshotKeepAnnotationsEditableAfterPinningToScreen:
    case SettingsSwitchBinding::SaveRecognitionResultAsImage:
    case SettingsSwitchBinding::ShowOriginalImagePreview:
    case SettingsSwitchBinding::ShowTextHighlighting:
    case SettingsSwitchBinding::PinAutomaticTextRecognition:
    case SettingsSwitchBinding::PinRectangularTextSelectionWhenDisplayed:
    case SettingsSwitchBinding::PinQuickAnnotationForSelectedText:
    case SettingsSwitchBinding::PinAutoResizeWindow:
    case SettingsSwitchBinding::PinShowWindowButtons:
    case SettingsSwitchBinding::PinShakeWindowToHideOthers:
    case SettingsSwitchBinding::PinShowBorderByDefault:
    case SettingsSwitchBinding::PinShowShadowByDefault:
    case SettingsSwitchBinding::PinExitAnnotationModeBeforeClosing:
    case SettingsSwitchBinding::PinConfirmBeforeClosingWindow:
    case SettingsSwitchBinding::PinConfirmBeforeDestroyingWindow:
    case SettingsSwitchBinding::LoopAnimatedImages:
    case SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen:
    case SettingsSwitchBinding::AutoStartAtBoot:
    case SettingsSwitchBinding::DrawingAutomaticallySelectNewlyCreatedElements:
    case SettingsSwitchBinding::DrawingDeleteTextAfterCursor:
    case SettingsSwitchBinding::DrawingRememberLastUsedTool:
    case SettingsSwitchBinding::DrawingSyncToolColors:
    case SettingsSwitchBinding::DrawingAlwaysShowFirstToolbarGroupButton:
        return false;
    }
    return false;
}

int BuiltInSettingsBackend::integerValue(SettingsIntegerBinding binding) const {
    switch (binding) {
    case SettingsIntegerBinding::PinTextMaximumWidth:
        return storage::PinToScreenSettings().textMaximumWidth();
    case SettingsIntegerBinding::PinTextFontSize:
        return storage::PinToScreenSettings().textFontSize();
    }
    return 0;
}

bool BuiltInSettingsBackend::applyIntegerValue(SettingsIntegerBinding binding, int value) {
    switch (binding) {
    case SettingsIntegerBinding::PinTextMaximumWidth:
    case SettingsIntegerBinding::PinTextFontSize: {
        const auto* field = builtInSettingsRegistry().fieldForInteger(binding);
        const auto* schema =
            field ? storage::ConfigurationSchema::entry(field->configurationKey) : nullptr;
        if (!schema || !schema->integerRange || value < schema->integerRange->minimum ||
            value > schema->integerRange->maximum)
            return false;
        const storage::PinToScreenSettings settings;
        return binding == SettingsIntegerBinding::PinTextMaximumWidth
                   ? settings.setTextMaximumWidth(value)
                   : settings.setTextFontSize(value);
    }
    }
    return false;
}

QVariantList BuiltInSettingsBackend::multiSelectValue(SettingsMultiSelectBinding binding) const {
    QVariantList values;
    if (binding == SettingsMultiSelectBinding::DrawingAutomaticSelectionExcludedTools) {
        for (const QString& value : storage::DrawingSettings().automaticSelectionExcludedTools()) {
            values.push_back(value);
        }
    } else if (binding == SettingsMultiSelectBinding::DrawingQuickSelectionDisabledTools) {
        for (const QString& value : storage::DrawingSettings().quickSelectionDisabledTools()) {
            values.push_back(value);
        }
    } else if (const auto trigger = exportTriggerForBinding(binding)) {
        for (const auto& value : storage::ScreenshotSettings().selectedExportTaskIds(*trigger))
            values.push_back(value);
    } else if (binding == SettingsMultiSelectBinding::ScreenshotShowCursor) {
        return QVariant(storage::ScreenshotSettings().cursorScenarios()).toList();
    } else if (binding == SettingsMultiSelectBinding::ScreenshotShutterSoundNotification) {
        return QVariant(storage::ScreenshotSettings().shutterSoundTargets()).toList();
    } else if (binding == SettingsMultiSelectBinding::PinIgnoredExportImageProcessing) {
        return QVariant(storage::PinToScreenSettings().ignoredExportImageProcessing()).toList();
    }
    return values;
}

bool BuiltInSettingsBackend::applyMultiSelectValue(SettingsMultiSelectBinding binding,
                                                   const QVariantList& value) {
    QStringList tools;
    tools.reserve(value.size());
    for (const QVariant& item : value) {
        tools.push_back(item.toString());
    }
    if (binding == SettingsMultiSelectBinding::DrawingAutomaticSelectionExcludedTools) {
        return storage::DrawingSettings().setAutomaticSelectionExcludedTools(tools);
    }
    if (binding == SettingsMultiSelectBinding::DrawingQuickSelectionDisabledTools) {
        return storage::DrawingSettings().setQuickSelectionDisabledTools(tools);
    }
    if (const auto trigger = exportTriggerForBinding(binding))
        return storage::ScreenshotSettings().setSelectedExportTaskIds(*trigger, tools);
    if (binding == SettingsMultiSelectBinding::ScreenshotShowCursor)
        return storage::ScreenshotSettings().setCursorScenarios(tools);
    if (binding == SettingsMultiSelectBinding::ScreenshotShutterSoundNotification) {
        return storage::ScreenshotSettings().setShutterSoundTargets(tools);
    }
    if (binding == SettingsMultiSelectBinding::PinIgnoredExportImageProcessing) {
        return storage::PinToScreenSettings().setIgnoredExportImageProcessing(tools);
    }
    return false;
}

int BuiltInSettingsBackend::sliderValue(SettingsSliderBinding binding) const {
    switch (binding) {
    case SettingsSliderBinding::SkinOpacity:
        return storage::InterfaceSettings().skinOpacity();
    case SettingsSliderBinding::SkinBlurLevel:
        return storage::InterfaceSettings().skinBlurLevel();
    case SettingsSliderBinding::SkinMaskOpacity:
        return storage::InterfaceSettings().skinMaskOpacity();
    case SettingsSliderBinding::ShortcutHintOpacity:
        return storage::ScreenshotUiSettings().shortcutHintOpacity();
    case SettingsSliderBinding::ScreenshotImageQuality:
        return storage::ScreenshotSettings().imageQuality();
    case SettingsSliderBinding::PinBorderWidth:
        return storage::PinToScreenSettings().borderWidth();
    case SettingsSliderBinding::PinMouseWheelOpacityStep:
        return storage::PinToScreenSettings().mouseWheelOpacityStep();
    case SettingsSliderBinding::PinMouseWheelZoomStep:
        return storage::PinToScreenSettings().mouseWheelZoomStep();
    }
    return 0;
}

bool BuiltInSettingsBackend::applySliderValue(SettingsSliderBinding binding, int value) {
    switch (binding) {
    case SettingsSliderBinding::SkinOpacity:
        return storage::InterfaceSettings().setSkinOpacity(value);
    case SettingsSliderBinding::SkinBlurLevel:
        return storage::InterfaceSettings().setSkinBlurLevel(value);
    case SettingsSliderBinding::SkinMaskOpacity:
        return storage::InterfaceSettings().setSkinMaskOpacity(value);
    case SettingsSliderBinding::ShortcutHintOpacity:
        return storage::ScreenshotUiSettings().setShortcutHintOpacity(value);
    case SettingsSliderBinding::ScreenshotImageQuality:
        return storage::ScreenshotSettings().setImageQuality(value);
    case SettingsSliderBinding::PinBorderWidth:
        return storage::PinToScreenSettings().setBorderWidth(value);
    case SettingsSliderBinding::PinMouseWheelOpacityStep:
        return storage::PinToScreenSettings().setMouseWheelOpacityStep(value);
    case SettingsSliderBinding::PinMouseWheelZoomStep:
        return storage::PinToScreenSettings().setMouseWheelZoomStep(value);
    }
    return false;
}

QVector<QColor>
BuiltInSettingsBackend::colorPaletteValue(SettingsColorPaletteBinding binding) const {
    const storage::ScreenshotColorPresetSettings settings;
    switch (binding) {
    case SettingsColorPaletteBinding::StrokeColors:
        return settings.strokeColors();
    case SettingsColorPaletteBinding::FillColors:
        return settings.fillColors();
    case SettingsColorPaletteBinding::HighlightColors:
        return settings.highlightColors();
    }
    return {};
}

bool BuiltInSettingsBackend::applyColorPaletteValue(SettingsColorPaletteBinding binding,
                                                    const QVector<QColor>& value) {
    const storage::ScreenshotColorPresetSettings settings;
    switch (binding) {
    case SettingsColorPaletteBinding::StrokeColors:
        return settings.setStrokeColors(value);
    case SettingsColorPaletteBinding::FillColors:
        return settings.setFillColors(value);
    case SettingsColorPaletteBinding::HighlightColors:
        return settings.setHighlightColors(value);
    }
    return false;
}

QColor BuiltInSettingsBackend::colorValue(SettingsColorBinding binding) const {
    const storage::ScreenshotUiSettings screenshot;
    switch (binding) {
    case SettingsColorBinding::PinTextColor: {
        const QColor color = storage::PinToScreenSettings().textColor();
        return color.isValid() ? color : QApplication::palette().color(QPalette::Text);
    }
    case SettingsColorBinding::PinTextBackgroundColor: {
        const QColor color = storage::PinToScreenSettings().textBackgroundColor();
        return color.isValid() ? color : QApplication::palette().color(QPalette::Base);
    }
    case SettingsColorBinding::ThemePrimaryColor:
        return storage::InterfaceSettings().themePrimaryColor();
    case SettingsColorBinding::SelectionBorderColor:
        return screenshot.selectionBorderColor();
    case SettingsColorBinding::SelectionMaskColor:
        return screenshot.selectionMaskColor();
    case SettingsColorBinding::CursorGuideLineColor:
        return screenshot.cursorGuideLineColor();
    case SettingsColorBinding::SelectionCenterGuideLineColor:
        return screenshot.selectionCenterGuideLineColor();
    case SettingsColorBinding::SelectionGridGuideLineColor:
        return screenshot.selectionGridGuideLineColor();
    case SettingsColorBinding::MonitorCenterGuideLineColor:
        return screenshot.monitorCenterGuideLineColor();
    case SettingsColorBinding::ColorPickerCenterGuideLineColor:
        return screenshot.colorPickerCenterGuideLineColor();
    case SettingsColorBinding::PinBorderColor:
        return storage::PinToScreenSettings().borderColor();
    case SettingsColorBinding::PinBorderActiveColor:
        return storage::PinToScreenSettings().borderActiveColor();
    case SettingsColorBinding::PinLockedBorderColor:
        return storage::PinToScreenSettings().lockedBorderColor();
    case SettingsColorBinding::PinShadowColor:
        return storage::PinToScreenSettings().shadowColor();
    case SettingsColorBinding::PinShadowActiveColor:
        return storage::PinToScreenSettings().shadowActiveColor();
    case SettingsColorBinding::PinLockedShadowColor:
        return storage::PinToScreenSettings().lockedShadowColor();
    }
    return {};
}

bool BuiltInSettingsBackend::applyColorValue(SettingsColorBinding binding, const QColor& value) {
    const storage::ScreenshotUiSettings screenshot;
    switch (binding) {
    case SettingsColorBinding::PinTextColor:
        return storage::PinToScreenSettings().setTextColor(value);
    case SettingsColorBinding::PinTextBackgroundColor:
        return storage::PinToScreenSettings().setTextBackgroundColor(value);
    case SettingsColorBinding::ThemePrimaryColor:
        return styles::ThemeManager::instance().setThemePrimaryColor(value);
    case SettingsColorBinding::SelectionBorderColor:
        return screenshot.setSelectionBorderColor(value);
    case SettingsColorBinding::SelectionMaskColor:
        return screenshot.setSelectionMaskColor(value);
    case SettingsColorBinding::CursorGuideLineColor:
        return screenshot.setCursorGuideLineColor(value);
    case SettingsColorBinding::SelectionCenterGuideLineColor:
        return screenshot.setSelectionCenterGuideLineColor(value);
    case SettingsColorBinding::SelectionGridGuideLineColor:
        return screenshot.setSelectionGridGuideLineColor(value);
    case SettingsColorBinding::MonitorCenterGuideLineColor:
        return screenshot.setMonitorCenterGuideLineColor(value);
    case SettingsColorBinding::ColorPickerCenterGuideLineColor:
        return screenshot.setColorPickerCenterGuideLineColor(value);
    case SettingsColorBinding::PinBorderColor:
        return storage::PinToScreenSettings().setBorderColor(value);
    case SettingsColorBinding::PinBorderActiveColor:
        return storage::PinToScreenSettings().setBorderActiveColor(value);
    case SettingsColorBinding::PinLockedBorderColor:
        return storage::PinToScreenSettings().setLockedBorderColor(value);
    case SettingsColorBinding::PinShadowColor:
        return storage::PinToScreenSettings().setShadowColor(value);
    case SettingsColorBinding::PinShadowActiveColor:
        return storage::PinToScreenSettings().setShadowActiveColor(value);
    case SettingsColorBinding::PinLockedShadowColor:
        return storage::PinToScreenSettings().setLockedShadowColor(value);
    }
    return false;
}

QVariant BuiltInSettingsBackend::radioValue(SettingsRadioBinding binding) const {
    switch (binding) {
    case SettingsRadioBinding::TrayIcon:
        return storage::TraySettings().icon();
    case SettingsRadioBinding::TrayDarkIcon:
        return storage::TraySettings().darkIcon();
    }
    return {};
}

bool BuiltInSettingsBackend::applyRadioValue(SettingsRadioBinding binding, const QVariant& value) {
    switch (binding) {
    case SettingsRadioBinding::TrayIcon:
        return storage::TraySettings().setIcon(value.toString());
    case SettingsRadioBinding::TrayDarkIcon:
        return storage::TraySettings().setDarkIcon(value.toString());
    }
    return false;
}

QString BuiltInSettingsBackend::filePathValue(SettingsFilePathBinding binding) const {
    switch (binding) {
    case SettingsFilePathBinding::SkinPath:
        return storage::InterfaceSettings().skinPath();
    case SettingsFilePathBinding::ToolbarSkinPath:
        return storage::InterfaceSettings().toolbarSkinPath();
    case SettingsFilePathBinding::TrayMenuSkinPath:
        return storage::InterfaceSettings().trayMenuSkinPath();
    case SettingsFilePathBinding::TrayCustomIcon:
        return storage::TraySettings().customIcon();
    case SettingsFilePathBinding::TrayDarkCustomIcon:
        return storage::TraySettings().darkCustomIcon();
    }
    return {};
}

bool BuiltInSettingsBackend::applyFilePathValue(SettingsFilePathBinding binding,
                                                const QString& value) {
    const auto surface = skinSurfaceForFilePath(binding);
    const bool changed = surface.has_value() && filePathValue(binding) != value;
    const QPointer<BuiltInSettingsBackend> receiver(this);
    bool accepted = false;
    switch (binding) {
    case SettingsFilePathBinding::SkinPath:
        accepted = storage::InterfaceSettings().setSkinPath(value);
        break;
    case SettingsFilePathBinding::ToolbarSkinPath:
        accepted = storage::InterfaceSettings().setToolbarSkinPath(value);
        break;
    case SettingsFilePathBinding::TrayMenuSkinPath:
        accepted = storage::InterfaceSettings().setTrayMenuSkinPath(value);
        break;
    case SettingsFilePathBinding::TrayCustomIcon:
        return storage::TraySettings().setCustomIcon(value);
    case SettingsFilePathBinding::TrayDarkCustomIcon:
        return storage::TraySettings().setDarkCustomIcon(value);
    }
    if (accepted && changed && receiver && !value.isEmpty()) {
        // An explicit file edit validates even while rendering is disabled.
        const QPointer<MainWindowSkinController> controller(&MainWindowSkinController::instance());
        if (receiver)
            connectSkinControllerIfNeeded();
        if (receiver && controller)
            controller->validate(*surface);
    }
    return accepted;
}

QString BuiltInSettingsBackend::filePathStatus(SettingsFilePathBinding binding) const {
    const auto* controller = MainWindowSkinController::existingInstance();
    const auto surface = skinSurfaceForFilePath(binding);
    return surface.has_value() && controller != nullptr && !filePathValue(binding).isEmpty()
               ? controller->statusText(*surface)
               : QString();
}

bool BuiltInSettingsBackend::filePathStatusError(SettingsFilePathBinding binding) const {
    const auto* controller = MainWindowSkinController::existingInstance();
    const auto surface = skinSurfaceForFilePath(binding);
    return surface.has_value() && controller != nullptr && !filePathValue(binding).isEmpty() &&
           controller->hasError(*surface);
}

void BuiltInSettingsBackend::reloadFilePathValue(SettingsFilePathBinding binding) {
    const auto surface = skinSurfaceForFilePath(binding);
    if (!surface.has_value() || filePathValue(binding).isEmpty())
        return;
    const QPointer<BuiltInSettingsBackend> receiver(this);
    const QPointer<MainWindowSkinController> controller(&MainWindowSkinController::instance());
    if (!receiver)
        return;
    connectSkinControllerIfNeeded();
    if (receiver && controller) {
        controller->reload(*surface);
        if (controller && receiver)
            controller->validate(*surface);
    }
}

QString BuiltInSettingsBackend::directoryPathValue(SettingsDirectoryPathBinding binding) const {
    switch (binding) {
    case SettingsDirectoryPathBinding::ScreenshotImageDirectory:
        return storage::ScreenshotSettings().imageSaveDirectory();
    case SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory:
        return storage::RecordingSettings().videoSaveDirectory();
    }
    return {};
}

bool BuiltInSettingsBackend::applyDirectoryPathValue(SettingsDirectoryPathBinding binding,
                                                     const QString& value) {
    switch (binding) {
    case SettingsDirectoryPathBinding::ScreenshotImageDirectory:
        return storage::ScreenshotSettings().setImageSaveDirectory(value);
    case SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory:
        return storage::RecordingSettings().setVideoSaveDirectory(value);
    }
    return false;
}

QString BuiltInSettingsBackend::textValue(SettingsTextBinding binding) const {
    switch (binding) {
    case SettingsTextBinding::ScreenshotManualFilenameFormat:
        return storage::ScreenshotSettings().manualSaveFilenameFormat();
    case SettingsTextBinding::ScreenshotAutoFilenameFormat:
        return storage::ScreenshotSettings().autoSaveFilenameFormat();
    case SettingsTextBinding::ScreenRecordingVideoFilenameFormat:
        return storage::RecordingSettings().videoFilenameFormat();
    }
    return {};
}

bool BuiltInSettingsBackend::applyTextValue(SettingsTextBinding binding, const QString& value) {
    switch (binding) {
    case SettingsTextBinding::ScreenshotManualFilenameFormat:
        return storage::ScreenshotSettings().setManualSaveFilenameFormat(value);
    case SettingsTextBinding::ScreenshotAutoFilenameFormat:
        return storage::ScreenshotSettings().setAutoSaveFilenameFormat(value);
    case SettingsTextBinding::ScreenRecordingVideoFilenameFormat:
        return storage::RecordingSettings().setVideoFilenameFormat(value);
    }
    return false;
}

storage::ScreenshotToolbarLayout
BuiltInSettingsBackend::toolbarLayout(storage::ScreenshotToolbarLayoutKind kind) const {
    return storage::ScreenshotToolbarSettings().layout(kind);
}

bool BuiltInSettingsBackend::applyToolbarLayout(storage::ScreenshotToolbarLayoutKind kind,
                                                const storage::ScreenshotToolbarLayout& layout) {
    return storage::ScreenshotToolbarSettings().setLayout(kind, layout);
}

GlobalShortcutRegistrationState
BuiltInSettingsBackend::shortcutState(GlobalShortcutAction action) const {
    return m_shortcutManager.state(action);
}

GlobalShortcutValidationResult
BuiltInSettingsBackend::validateShortcut(GlobalShortcutAction action,
                                         const shortcuts::ShortcutBinding& shortcut) const {
    return m_shortcutManager.validateShortcut(action, shortcut);
}

bool BuiltInSettingsBackend::applyShortcuts(GlobalShortcutAction action,
                                            const shortcuts::ShortcutBindingList& shortcuts) {
    return m_shortcutManager.setShortcuts(action, shortcuts);
}

shortcuts::ShortcutBindingList
BuiltInSettingsBackend::localShortcuts(SettingsLocalShortcutScope scope,
                                       const QString& shortcutId) const {
    if (scope == SettingsLocalShortcutScope::Screenshot) {
        return storage::ScreenshotShortcutSettings().shortcuts(shortcutId);
    }
    if (scope == SettingsLocalShortcutScope::Drawing) {
        return storage::DrawingShortcutSettings().shortcuts(shortcutId);
    }
    if (scope == SettingsLocalShortcutScope::ScreenRecording) {
        return storage::ScreenRecordingShortcutSettings().shortcuts(shortcutId);
    }
    return storage::PinToScreenShortcutSettings().shortcuts(shortcutId);
}

GlobalShortcutValidationResult
BuiltInSettingsBackend::validateLocalShortcut(SettingsLocalShortcutScope scope,
                                              const QString& shortcutId,
                                              const shortcuts::ShortcutBinding& shortcut) const {
    const QString key = localShortcutKey(scope, shortcutId);
    const bool allowModifierOnlyShift = storage::ConfigurationSchema::allowsModifierOnlyShift(key);
    const shortcuts::ShortcutBinding canonical =
        shortcuts::canonicalBinding(shortcut, allowModifierOnlyShift,
                                    key == QStringLiteral("screenshot_shortcuts/toggle_guides"),
                                    shortcuts::ShortcutPolicy::Application);
    if (canonical.portableText.isEmpty() || shortcuts::isUnmappedPortableShortcut(canonical)) {
        return {shortcut.portableText, false, GlobalShortcutFailureReason::InvalidShortcut,
                canonical};
    }
    const bool reserved =
        scope == SettingsLocalShortcutScope::Screenshot
            ? storage::ScreenshotShortcutSettings::isReservedShortcut(canonical, shortcutId) &&
                  !storage::ScreenshotShortcutSettings::isReservedShortcutAllowed(shortcutId,
                                                                                  canonical)
            : scope == SettingsLocalShortcutScope::Drawing &&
                  storage::DrawingShortcutSettings::isReservedShortcut(canonical);
    if (reserved) {
        return {canonical.portableText, false, GlobalShortcutFailureReason::InvalidShortcut,
                canonical};
    }
    const auto& configuration = storage::ApplicationStorage::instance().configuration();
    const auto snapshot = configuration.snapshot();
    if (!storage::localShortcutChangesValid(
            snapshot, {{key, shortcuts::shortcutBindingsToJson({canonical})}}, true)) {
        const bool pinnedReserved =
            scope == SettingsLocalShortcutScope::PinToScreen &&
            storage::PinToScreenShortcutSettings::isReservedShortcut(canonical);
        return {canonical.portableText, false, GlobalShortcutFailureReason::AlreadyInUse, canonical,
                pinnedReserved ? QString()
                               : storage::localShortcutConflictKey(snapshot, key, canonical)};
    }
    return {canonical.portableText, true, GlobalShortcutFailureReason::None, canonical};
}

bool BuiltInSettingsBackend::applyLocalShortcuts(SettingsLocalShortcutScope scope,
                                                 const QString& shortcutId,
                                                 const shortcuts::ShortcutBindingList& shortcuts) {
    for (const shortcuts::ShortcutBinding& shortcut : shortcuts) {
        const GlobalShortcutValidationResult validation =
            validateLocalShortcut(scope, shortcutId, shortcut);
        if (!validation.supported) {
            return false;
        }
    }
    if (scope == SettingsLocalShortcutScope::Screenshot) {
        return storage::ScreenshotShortcutSettings().setShortcuts(shortcutId, shortcuts);
    }
    if (scope == SettingsLocalShortcutScope::Drawing) {
        return storage::DrawingShortcutSettings().setShortcuts(shortcutId, shortcuts);
    }
    if (scope == SettingsLocalShortcutScope::ScreenRecording) {
        return storage::ScreenRecordingShortcutSettings().setShortcuts(shortcutId, shortcuts);
    }
    return storage::PinToScreenShortcutSettings().setShortcuts(shortcutId, shortcuts);
}

quint64 BuiltInSettingsBackend::suspendGlobalShortcuts() {
    return m_shortcutManager.suspendRegistrations();
}

void BuiltInSettingsBackend::resumeGlobalShortcuts(quint64 handle) {
    m_shortcutManager.resumeRegistrations(handle);
}

SettingsActionState BuiltInSettingsBackend::actionState(SettingsActionBinding binding) const {
    const storage::StorageStatus status = storage::ApplicationStorage::instance().status();
    switch (binding) {
    case SettingsActionBinding::ExportLogs:
        return {!status.diagnostics.directory.isEmpty() && !m_exportLogsBusy &&
                    !status.diagnostics.exporting,
                m_exportLogsBusy || status.diagnostics.exporting};
    case SettingsActionBinding::ClearRecordingTemp:
        return {status.appUsage.recordingTempBytes > 0 && !status.cacheClearing &&
                    !status.appUsage.scanning,
                status.cacheClearing || status.appUsage.scanning};
    case SettingsActionBinding::ExportConfiguration:
        return {status.readAvailable && !m_configurationBusy, m_configurationBusy};
    case SettingsActionBinding::ImportConfiguration:
        return {status.writeAvailable && !m_configurationBusy, m_configurationBusy};
    }
    return {};
}

bool BuiltInSettingsBackend::triggerAction(SettingsActionBinding binding, const QString& filePath,
                                           bool includeToolbarStyles) {
    switch (binding) {
    case SettingsActionBinding::ExportLogs: {
        if (!actionState(binding).enabled)
            return false;
        m_exportLogsBusy = true;
        emit synchronized();
        const auto future = diagnostics::DiagnosticsService::instance().exportLogs();
        const auto publication = ScreenshotClipboardService::reservePublication();
        auto* poll = new QTimer(this);
        poll->setInterval(25);
        connect(poll, &QTimer::timeout, this, [this, poll, future, publication, binding] {
            if (future.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
                return;
            poll->stop();
            poll->deleteLater();
            diagnostics::LogExportResult result;
            try {
                result = future.get();
            } catch (...) {
                result.error = QCoreApplication::translate(
                    "DiagnosticsService", "The diagnostics writer stopped unexpectedly");
            }
            if (!result.success) {
                m_exportLogsBusy = false;
                emit synchronized();
                emit operationMessage(QCoreApplication::translate(
                                          "DiagnosticsService", result.error.toUtf8().constData()),
                                      false);
                emit actionFinished(binding, false, result.error);
                return;
            }
            auto* mime = new QMimeData();
            mime->setUrls({QUrl::fromLocalFile(result.path)});
            const auto handle = ScreenshotClipboardService::commitMimeData(
                QApplication::clipboard(), this, mime, publication,
                [this, path = result.path, binding](ScreenshotClipboardCommitResult committed) {
                    m_exportLogsBusy = false;
                    const bool published = committed.succeeded() && !committed.superseded;
                    const QString error =
                        committed.superseded
                            ? QCoreApplication::translate(
                                  "SettingsBackend",
                                  "Another clipboard operation replaced the log export")
                            : committed.errorString();
                    if (published)
                        diagnostics::DiagnosticsService::instance().protectSnapshot(path);
                    else {
                        diagnostics::DiagnosticsService::instance().discardSnapshot(path);
                        emit operationMessage(error, committed.superseded);
                    }
                    emit synchronized();
                    emit actionFinished(binding, published, error);
                });
            if (!handle.isValid()) {
                m_exportLogsBusy = false;
                diagnostics::DiagnosticsService::instance().discardSnapshot(result.path);
                emit synchronized();
                emit operationMessage(
                    QCoreApplication::translate("SettingsBackend", "The clipboard is unavailable"),
                    false);
                emit actionFinished(
                    binding, false,
                    QCoreApplication::translate("SettingsBackend", "The clipboard is unavailable"));
            }
        });
        poll->start();
        return true;
    }
    case SettingsActionBinding::ClearRecordingTemp:
        return storage::ApplicationStorage::instance().requestRecordingTempClear();
    case SettingsActionBinding::ExportConfiguration: {
        if (!actionState(binding).enabled)
            return false;
        m_configurationBusy = true;
        emit synchronized();
        storage::ApplicationStorage& applicationStorage = storage::ApplicationStorage::instance();
        const storage::StorageResult flushed = applicationStorage.flushNow();
        if (!flushed.success) {
            m_configurationBusy = false;
            emit synchronized();
            emit operationMessage(flushed.error, false);
            emit actionFinished(binding, false, flushed.error);
            return true;
        }
        const QString directory = configurationExportDirectory();
        const QString archivePath = QDir(directory).filePath(
            QStringLiteral("snow-shot-configuration-%1-%2.zip")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")),
                     QUuid::createUuid().toString(QUuid::Id128).left(8)));
        auto values = applicationStorage.configuration().snapshot();
        if (!includeToolbarStyles) {
            for (auto it = values.begin(); it != values.end();) {
                if (it.key().startsWith(QStringLiteral("drawing/")) &&
                    it.key().endsWith(QStringLiteral("_style"))) {
                    it = values.erase(it);
                } else {
                    ++it;
                }
            }
        }
        const QString archiveError = storage::ConfigurationArchive::write(
            archivePath, values, storage::ConfigurationStore::currentSchemaVersion());
        if (!archiveError.isEmpty()) {
            m_configurationBusy = false;
            emit synchronized();
            emit operationMessage(archiveError, false);
            emit actionFinished(binding, false, archiveError);
            return true;
        }
        pruneConfigurationExports(directory, archivePath);
        const auto publication = ScreenshotClipboardService::reservePublication();
        auto* mime = new QMimeData();
        mime->setUrls({QUrl::fromLocalFile(archivePath)});
        const auto handle = ScreenshotClipboardService::commitMimeData(
            QApplication::clipboard(), this, mime, publication,
            [this, binding](ScreenshotClipboardCommitResult committed) {
                m_configurationBusy = false;
                emit synchronized();
                emit actionFinished(binding, committed.succeeded(), committed.errorString());
            });
        if (!handle.isValid()) {
            m_configurationBusy = false;
            emit synchronized();
            const QString error =
                QCoreApplication::translate("SettingsBackend", "The clipboard is unavailable");
            emit operationMessage(error, false);
            emit actionFinished(binding, false, error);
        }
        return true;
    }
    case SettingsActionBinding::ImportConfiguration: {
        if (filePath.isEmpty() || !actionState(binding).enabled)
            return false;
        m_configurationBusy = true;
        emit synchronized();
        const auto finish = [this, binding](bool success, const QString& error) {
            m_configurationBusy = false;
            emit synchronized();
            if (!success)
                emit operationMessage(error, false);
            emit actionFinished(binding, success, error);
        };
        storage::ConfigurationArchiveReadResult read =
            storage::ConfigurationArchive::read(filePath);
        if (!read.isValid()) {
            finish(false, read.error);
            return true;
        }
        storage::ApplicationStorage& applicationStorage = storage::ApplicationStorage::instance();
        // An import preserves omitted local save directories. Other keys the archive does not
        // carry revert to schema defaults, using the same salvage and upgrade rules as loading
        // persisted configuration.
        read.preserveOmittedDirectories(applicationStorage.configuration().snapshot());
        std::shared_future<storage::StorageResult> completion;
        const bool accepted = importConfigurationSnapshot(read.values, read.schemaVersion,
                                                          &completion, &read.explicitlyImported);
        const auto complete = [finish, accepted](const storage::StorageResult& result) {
            if (!accepted || !result.success) {
                finish(false,
                       result.error.isEmpty()
                           ? QCoreApplication::translate("SettingsBackend",
                                                         "The configuration could not be imported")
                           : result.error);
                return;
            }
            const auto flushed = storage::ApplicationStorage::instance().flushNow();
            finish(flushed.success, flushed.error);
        };
        if (completion.valid())
            observeCompletion(this, std::move(completion), complete);
        else
            complete(storage::StorageResult::ok());
        return true;
    }
    }
    return false;
}

bool BuiltInSettingsBackend::importConfigurationSnapshot(
    const QMap<QString, QJsonValue>& inputValues, int schemaVersion,
    std::shared_future<storage::StorageResult>* completion,
    const QSet<QString>* explicitlyImported) {
    if (completion)
        *completion = {};
    auto& storage = storage::ApplicationStorage::instance();
    auto& configuration = storage.configuration();
    const auto values =
        storage::ConfigurationSchema::migrateLegacyValues(inputValues, schemaVersion);
    const QString enabledKey = QStringLiteral("system/auto_start_at_boot");
    const QString languageKey = QStringLiteral("interface/language");
    const auto importedValue = [&](const QString& key) {
        const auto fallback = configuration.defaultValue(key);
        const auto normalized =
            storage::ConfigurationSchema::normalize(key, values.value(key, fallback));
        return normalized.valid ? normalized.value : fallback;
    };
    const QString requestedLanguage = importedValue(languageKey).toString();
    const bool languageAvailable =
        LanguageManager::instance().isLanguageAvailable(requestedLanguage);
    const auto previous = configuration.snapshot();
    const auto requestedEnabled = app::distribution::isStoreManaged() ? previous.value(enabledKey)
                                                                      : importedValue(enabledKey);
    // Startup preferences are committed by the native transaction. Keep its previous
    // configuration baseline intact even if querying the OS during rollback fails.
    auto staged = values;
    staged.insert(enabledKey, previous.value(enabledKey));
    auto suppliedKeys = explicitlyImported ? *explicitlyImported
                                           : QSet<QString>(values.keyBegin(), values.keyEnd());
    if (!languageAvailable) {
        staged.insert(languageKey, previous.value(languageKey));
        suppliedKeys.remove(languageKey);
    }
    if (!configuration.applySnapshot(staged, schemaVersion, &suppliedKeys))
        return false;
    bool accepted = languageAvailable;
    std::shared_future<platform::macos::LoginItemResult> loginCompletion;
    if (!app::distribution::isStoreManaged() && previous.value(enabledKey) != requestedEnabled) {
        accepted = applyStartupSettings(requestedEnabled.toBool(), false) && accepted;
#ifdef Q_OS_MACOS
        if (accepted)
            loginCompletion = m_loginItems->completionFuture();
#endif
    }
    if (completion) {
        const QString error =
            languageAvailable ? QString()
                              : QCoreApplication::translate(
                                    "SettingsBackend", "Language %1 is unavailable on this device")
                                    .arg(requestedLanguage);
        *completion = importCompletion(this, {accepted, error}, std::move(loginCompletion));
    }
    emit synchronized();
    return accepted;
}

storage::StorageStatus BuiltInSettingsBackend::storageStatus() const {
    auto status = storage::ApplicationStorage::instance().status();
    status.diagnostics.exporting = status.diagnostics.exporting || m_exportLogsBusy;
    return status;
}

storage::StorageResult BuiltInSettingsBackend::changeStorageDirectory(const QString& directory,
                                                                      bool migrate) {
    return storage::ApplicationStorage::instance().requestDirectoryChange(directory, migrate);
}

void BuiltInSettingsBackend::refreshStorageStatus() {
    diagnostics::DiagnosticsService::instance().requestMaintenance();
    storage::ApplicationStorage::instance().requestStorageUsageRefresh();
}

void BuiltInSettingsBackend::refreshStorageStatusIfStale() {
    storage::ApplicationStorage::instance().requestStorageUsageRefreshIfStale();
}

SettingsResetResult BuiltInSettingsBackend::resetSectionWithResults(SettingsSectionReset reset) {
    auto& resetConfiguration = storage::ApplicationStorage::instance().configuration();
    const auto resetValues = [&resetConfiguration](const QMap<QString, QJsonValue>& values) {
        return resetConfiguration.setValues(values, storage::ConfigurationWriteOrigin::Reset);
    };
    const auto resetKeys = [&resetConfiguration,
                            &resetValues](std::initializer_list<const char*> keys) {
        QMap<QString, QJsonValue> values;
        for (const char* name : keys) {
            const auto key = QString::fromLatin1(name);
            if (storage::ConfigurationSchema::contains(key))
                values.insert(key, resetConfiguration.defaultValue(key));
        }
        return resetValues(values);
    };
    switch (reset) {
    case SettingsSectionReset::ExportTasks: {
        auto defaults = sectionDefaults(reset);
        for (const auto& row : storage::exportTaskRows) {
            const auto scopedKey = storage::exportTaskScopedKey(row.trigger);
            if (!scopedKey.isEmpty() && defaults.contains(row.key.toString()))
                defaults.insert(scopedKey, resetConfiguration.defaultValue(scopedKey));
        }
        return resetValues(defaults);
    }
    case SettingsSectionReset::ScreenshotOutput:
    case SettingsSectionReset::Tray:
    case SettingsSectionReset::ScreenRecordingOutput:
    case SettingsSectionReset::ScreenshotCaptureBehavior:
    case SettingsSectionReset::ScreenshotCaptureCompatibility:
    case SettingsSectionReset::ScreenRecordingAnimation:
    case SettingsSectionReset::PinToScreenToolbar:
    case SettingsSectionReset::ScreenshotActionToolbar:
        return resetValues(sectionDefaults(reset));
    case SettingsSectionReset::ScreenshotCapture: {
        QMap<QString, QJsonValue> defaults = sectionDefaults(reset);
        for (const auto* key :
             {"screenshot/api_mode", "screenshot/window_element_api",
              "screenshot/restore_original_screen_colors", "screenshot/capture_cursor",
              "screenshot/capture_ui_in_scrolling_screenshot"}) {
            const QString configurationKey = QString::fromLatin1(key);
            defaults.insert(configurationKey,
                            storage::ConfigurationSchema::defaultValue(configurationKey));
        }
        return resetValues(defaults);
    }
    case SettingsSectionReset::ScreenRecordingActionToolbar: {
        auto defaults = sectionDefaults(reset);
        for (const auto* key :
             {"screen_recording/record_number_keys", "screen_recording/record_letters_and_symbols",
              "screen_recording/record_control_keys",
              "screen_recording/preserve_keyboard_shortcuts",
              "screen_recording/follow_mouse_smooth_movement",
              "screen_recording/follow_mouse_reduce_jitter",
              "screen_recording/follow_mouse_optimize_full_screen"}) {
            const auto configurationKey = QString::fromLatin1(key);
            defaults.insert(configurationKey,
                            storage::ConfigurationSchema::defaultValue(configurationKey));
        }
        return resetValues(defaults);
    }
    case SettingsSectionReset::ScreenshotEditorShortcuts:
    case SettingsSectionReset::ScreenshotOtherShortcuts:
    case SettingsSectionReset::DrawingShortcuts:
    case SettingsSectionReset::ScreenRecordingShortcuts:
    case SettingsSectionReset::PinToScreenShortcuts:
        return storage::setLocalShortcutValuesAtomic(sectionDefaults(reset),
                                                     storage::ConfigurationWriteOrigin::Reset);
    case SettingsSectionReset::Skin: {
        QMap<QString, QJsonValue> defaults;
        for (const auto* key :
             {"interface/skin_path", "interface/skin_position", "interface/toolbar_skin_path",
              "interface/toolbar_skin_position", "interface/tray_menu_skin_path",
              "interface/tray_menu_skin_position", "interface/skin_display_mode",
              "interface/skin_opacity", "interface/skin_blur_level",
              "interface/skin_mask_opacity"}) {
            const QString configurationKey = QString::fromLatin1(key);
            defaults.insert(configurationKey,
                            storage::ConfigurationSchema::defaultValue(configurationKey));
        }
        return resetValues(defaults);
    }
    case SettingsSectionReset::ScreenshotShortcuts:
        return resetKeys({"global_shortcuts/screenshot", "global_shortcuts/screenshot_fixed",
                          "global_shortcuts/screenshot_ocr", "global_shortcuts/screenshot_ocr_copy",
                          "global_shortcuts/screenshot_scrolling",
                          "global_shortcuts/screenshot_copy", "global_shortcuts/screenshot_save",
                          "global_shortcuts/screenshot_quick_save",
                          "global_shortcuts/screenshot_pin_window_to_screen",
                          "global_shortcuts/screenshot_full_screen",
                          "global_shortcuts/screenshot_focused_window"});
    case SettingsSectionReset::OtherShortcuts:
        return resetKeys({"global_shortcuts/global_canvas",
                          "global_shortcuts/toggle_window_under_cursor_always_on_top",
                          "global_shortcuts/toggle_global_hotkeys",
                          "global_shortcuts/toggle_disable_on_focused_fullscreen_window"});
    case SettingsSectionReset::GlobalPinToScreenShortcuts:
        return resetKeys({"global_shortcuts/pin_clipboard_content",
                          "global_shortcuts/restore_last_closed_windows",
                          "global_shortcuts/hide_show_all_windows",
                          "global_shortcuts/pin_selected_files",
                          "global_shortcuts/switch_window_group",
                          "global_shortcuts/open_pin_to_screen_management"});
    case SettingsSectionReset::GeneralSettings:
        return resetKeys({"interface/theme_mode", "interface/theme_primary_color"});
    case SettingsSectionReset::Language:
        return resetKeys({"interface/language"});
    case SettingsSectionReset::ScreenshotSettings:
        return storage::ApplicationStorage::instance().requestSmartSelectionMode(
                   smartSelectionModeFromId(
                       storage::ConfigurationSchema::defaultValue(
                           QStringLiteral("screenshot_selection/smart_selection"))
                           .toString()),
                   storage::ConfigurationWriteOrigin::Reset) &&
               resetAvailableConfigurationValues({
                   {QStringLiteral("screenshot/keep_annotations_editable_after_pinning_to_screen"),
                    storage::ConfigurationSchema::defaultValue(QStringLiteral(
                        "screenshot/keep_annotations_editable_after_pinning_to_screen"))},
                   {QStringLiteral("screenshot/shutter_sound_notification"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/shutter_sound_notification"))},
                   {QStringLiteral("screenshot/play_shutter_sound_on_export"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/play_shutter_sound_on_export"))},
                   {QStringLiteral("screenshot/auto_recognize_qr_code"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/auto_recognize_qr_code"))},
                   {QStringLiteral("screenshot/confirm_before_exiting_via_shortcut"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/confirm_before_exiting_via_shortcut"))},
                   {QStringLiteral("screenshot/auto_execute_after_text_recognition"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/auto_execute_after_text_recognition"))},
                   {QStringLiteral("screenshot/quick_selection_modification"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/quick_selection_modification"))},
                   {QStringLiteral("screenshot/hidpi_image_scaling"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/hidpi_image_scaling"))},
                   {QStringLiteral("screenshot/selection_resize_mode"),
                    storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("screenshot/selection_resize_mode"))},
               });
    case SettingsSectionReset::ScreenshotInterfaceSettings:
        return resetValues({
            {QStringLiteral("screenshot_ui/selection_transition_animation"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/selection_transition_animation"))},
            {QStringLiteral("screenshot_ui/color_picker_display_mode"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/color_picker_display_mode"))},
            {QStringLiteral("screenshot_ui/selection_border_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/selection_border_color"))},
            {QStringLiteral("screenshot_ui/selection_mask_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/selection_mask_color"))},
            {QStringLiteral("screenshot_ui/shortcut_hint_opacity"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/shortcut_hint_opacity"))},
            {QStringLiteral("screenshot_ui/area_type_hint_enabled"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/area_type_hint_enabled"))},
            {QStringLiteral("screenshot_ui/show_guides_by_default"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/show_guides_by_default"))},
            {QStringLiteral("screenshot_ui/adaptive_guide_colors"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/adaptive_guide_colors"))},
            {QStringLiteral("screenshot_ui/cursor_guide_line_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/cursor_guide_line_color"))},
            {QStringLiteral("screenshot_ui/selection_center_guide_line_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/selection_center_guide_line_color"))},
            {QStringLiteral("screenshot_ui/selection_grid_guide_line_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/selection_grid_guide_line_color"))},
            {QStringLiteral("screenshot_ui/monitor_center_guide_line_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/monitor_center_guide_line_color"))},
            {QStringLiteral("screenshot_ui/color_picker_center_guide_line_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/color_picker_center_guide_line_color"))},
            {QStringLiteral("screenshot_ui/show_edit_selection_toolbar"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_ui/show_edit_selection_toolbar"))},
        });
    case SettingsSectionReset::TextRecognitionBehavior:
        return resetValues({
            {QStringLiteral("text_recognition/show_original_image_preview"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("text_recognition/show_original_image_preview"))},
            {QStringLiteral("text_recognition/save_recognition_result_as_image"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("text_recognition/save_recognition_result_as_image"))},
            {QStringLiteral("text_recognition/default_formatting"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("text_recognition/default_formatting"))},
            {QStringLiteral("text_recognition/default_punctuation"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("text_recognition/default_punctuation"))},
        });
    case SettingsSectionReset::TextRecognitionInterfaceSettings:
        return resetValues({
            {QStringLiteral("text_recognition/fill_style"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("text_recognition/fill_style"))},
            {QStringLiteral("text_recognition/show_text_highlighting"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("text_recognition/show_text_highlighting"))},
        });
    case SettingsSectionReset::DrawingToolbar:
        return resetValues({
            {QStringLiteral("screenshot_toolbar/layout"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("screenshot_toolbar/layout"))},
        });
    case SettingsSectionReset::DrawingQuickSelection:
        return storage::setDrawingStyleValues(
            {
                {QStringLiteral("drawing/sync_tool_colors"), false},
                {QStringLiteral("drawing/shared_tool_color"), QString()},
                {QStringLiteral("screenshot/stroke_color_presets"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("screenshot/stroke_color_presets"))},
                {QStringLiteral("screenshot/fill_color_presets"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("screenshot/fill_color_presets"))},
                {QStringLiteral("screenshot/highlight_color_presets"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("screenshot/highlight_color_presets"))},
                {QStringLiteral("drawing/automatically_select_newly_created_elements"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("drawing/automatically_select_newly_created_elements"))},
                {QStringLiteral("drawing/automatic_selection_excluded_tools"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("drawing/automatic_selection_excluded_tools"))},
                {QStringLiteral("drawing/quick_selection_disabled_tools"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("drawing/quick_selection_disabled_tools"))},
                {QStringLiteral("drawing/delete_text_after_cursor"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("drawing/delete_text_after_cursor"))},
                {QStringLiteral("drawing/remember_last_used_tool"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("drawing/remember_last_used_tool"))},
                {QStringLiteral("drawing/always_show_first_toolbar_group_button"),
                 storage::ConfigurationSchema::defaultValue(
                     QStringLiteral("drawing/always_show_first_toolbar_group_button"))},
            },
            storage::ConfigurationWriteOrigin::Reset);
    case SettingsSectionReset::PinTextStyle:
    case SettingsSectionReset::PinImageRendering:
        return resetValues(sectionDefaults(reset));
    case SettingsSectionReset::PinToScreen:
        return resetValues({
            {QStringLiteral("pin_to_screen/border_width"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/border_width"))},
            {QStringLiteral("pin_to_screen/show_border_by_default"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/show_border_by_default"))},
            {QStringLiteral("pin_to_screen/show_shadow_by_default"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/show_shadow_by_default"))},
            {QStringLiteral("pin_to_screen/shadow_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/shadow_color"))},
            {QStringLiteral("pin_to_screen/shadow_active_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/shadow_active_color"))},
            {QStringLiteral("pin_to_screen/locked_shadow_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/locked_shadow_color"))},
            {QStringLiteral("pin_to_screen/border_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/border_color"))},
            {QStringLiteral("pin_to_screen/border_active_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/border_active_color"))},
            {QStringLiteral("pin_to_screen/locked_border_color"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/locked_border_color"))},
        });
    case SettingsSectionReset::PinToScreenBehavior:
        return resetValues({
            {QStringLiteral("pin_to_screen/shake_window_to_hide_others"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/shake_window_to_hide_others"))},
            {QStringLiteral("pin_to_screen/mouse_wheel_opacity_step"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/mouse_wheel_opacity_step"))},
            {QStringLiteral("pin_to_screen/mouse_wheel_zoom_step"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/mouse_wheel_zoom_step"))},
            {QStringLiteral("pin_to_screen/exit_annotation_mode_before_closing"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/exit_annotation_mode_before_closing"))},
            {QStringLiteral("pin_to_screen/confirm_before_closing_window"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/confirm_before_closing_window"))},
            {QStringLiteral("pin_to_screen/confirm_before_destroying_window"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/confirm_before_destroying_window"))},
            {QStringLiteral("pin_to_screen/show_window_buttons"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/show_window_buttons"))},
            {QStringLiteral("pin_to_screen/duplicate_content_action"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/duplicate_content_action"))},
            {QStringLiteral("pin_to_screen/mouse_wheel_zoom_mode"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/mouse_wheel_zoom_mode"))},
            {QStringLiteral("pin_to_screen/text_selection_on_recognition_results"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/text_selection_on_recognition_results"))},
            {QStringLiteral("pin_to_screen/rectangular_text_selection_when_displayed"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/rectangular_text_selection_when_displayed"))},
            {QStringLiteral("pin_to_screen/automatic_text_recognition"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/automatic_text_recognition"))},
            {QStringLiteral("pin_to_screen/quick_annotation_for_selected_text"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/quick_annotation_for_selected_text"))},
            {QStringLiteral("pin_to_screen/auto_resize_window"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/auto_resize_window"))},
            {QStringLiteral("pin_to_screen/ignore_image_processing_on_export"),
             storage::ConfigurationSchema::defaultValue(
                 QStringLiteral("pin_to_screen/ignore_image_processing_on_export"))},
        });
    case SettingsSectionReset::GlobalShortcuts:
        return resetAvailableConfigurationValues(sectionDefaults(reset));
    case SettingsSectionReset::SystemGeneral: {
        const auto& configuration = storage::ApplicationStorage::instance().configuration();
        SettingsResetResult resetResult(true);
        if (app::distribution::isStoreManaged()) {
            return resetResult;
        }
        emit synchronized();
        const QJsonValue defaultEnabled =
            configuration.defaultValue(QStringLiteral("system/auto_start_at_boot"));
        const bool result = applyStartupSettings(defaultEnabled.toBool(), false);
        resetResult.fields.insert(QStringLiteral("system.auto-start-at-boot"), {result, {}});
#ifdef Q_OS_MACOS
        if (result && m_loginItems->pending())
            resetResult.fields[QStringLiteral("system.auto-start-at-boot")].pendingValue =
                defaultEnabled.toBool();
#endif
        if (!result)
            emit operationMessage(
                QCoreApplication::translate("SettingsBackend", "Could not update the login item"),
                false);
        emit synchronized();
        return resetResult;
    }
    case SettingsSectionReset::None:
        return true;
    }
    return false;
}

} // namespace snow_shot::presentation::settings
