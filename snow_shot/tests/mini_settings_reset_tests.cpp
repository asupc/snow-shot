#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/screenshottoolbarlayoutmodel.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationschema.h"

#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>
#include <memory>

namespace {
namespace presentation = snow_shot::presentation;
namespace settings = presentation::settings;
namespace storage = snow_shot::storage;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

// Resetting global shortcuts initializes their manager. This fixture exercises
// persistence/reconciliation while keeping every native shortcut operation inert.
class InertShortcutBackend final : public presentation::GlobalShortcutBackend {
  public:
    void setActivationHandler(ActivationHandler) override {}
    presentation::GlobalShortcutValidationResult
    validateShortcut(const snow_shot::shortcuts::ShortcutBinding& binding) const override {
        return {binding.portableText, !binding.portableText.isEmpty(),
                presentation::GlobalShortcutFailureReason::None, binding};
    }
    presentation::GlobalShortcutBackendResult
    registerShortcut(int, const snow_shot::shortcuts::ShortcutBinding&) override {
        return {true, presentation::GlobalShortcutFailureReason::None, 0};
    }
    void unregisterShortcut(int) override {}
};

template <typename T>
concept HasAutomaticQrRecognition = requires(const T& settings) { settings.autoRecognizeQrCode(); };
template <typename T>
concept HasTableQrEntry = requires(const T& settings) { settings.tableQrTool(); };
static_assert(!HasAutomaticQrRecognition<storage::ScreenshotSettings>);
static_assert(!HasTableQrEntry<storage::ScreenshotToolbarSettings>);

void unsupportedSettingsRemainInert(settings::BuiltInSettingsBackend& backend) {
    require(!settings::builtInSettingsRegistry().catalog().item(
                {QStringLiteral("files-history"), QStringLiteral("storage-status"),
                 QStringLiteral("storage.cloud-settings-sync")}),
            "Mini omits the cloud settings sync entry");
    const auto before = storage::ApplicationStorage::instance().configuration().snapshot();
    constexpr auto qrBinding = settings::SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode;
    require(!backend.switchEnabled(qrBinding) && !backend.switchValue(qrBinding) &&
                !backend.applySwitchValue(qrBinding, true),
            "Mini backend must reject unsupported QR switches even when addressed directly");
    require(!storage::ConfigurationSchema::contains(
                QStringLiteral("screenshot_translation/secondary_target_language")) &&
                !storage::ConfigurationSchema::contains(QStringLiteral(
                    "screenshot_translation/language_detection_confidence_threshold")) &&
                !storage::ConfigurationSchema::contains(
                    QStringLiteral("screenshot/auto_recognize_qr_code")) &&
                !storage::ConfigurationSchema::contains(
                    QStringLiteral("screenshot_shortcuts/qr_code_recognition")),
            "Mini schema must omit removed translation and QR keys");
    require(storage::ApplicationStorage::instance().configuration().snapshot() == before,
            "unsupported settings requests must leave Mini configuration unchanged");
}

void requireDefault(const QString& key) {
    const auto expected = storage::ConfigurationSchema::normalize(
        key, storage::ConfigurationSchema::defaultValue(key));
    const bool restored =
        expected.valid &&
        storage::ApplicationStorage::instance().configuration().value(key) == expected.value;
    if (!restored)
        std::cerr << "Mini reset key: " << key.toStdString() << '\n';
    require(restored, "Mini section reset must restore every retained setting default");
}

void shortcutAndMouseResets(settings::BuiltInSettingsBackend& backend) {
    auto& configuration = storage::ApplicationStorage::instance().configuration();
    require(configuration.setValue(QStringLiteral("global_shortcuts/screenshot"),
                                   QJsonArray{QStringLiteral("Ctrl+Alt+F8")}) &&
                configuration.setValue(QStringLiteral("global_shortcuts/screenshot_copy"),
                                       QJsonArray{QStringLiteral("Ctrl+Alt+F9")}),
            "customize retained screenshot shortcuts before resetting");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenshotShortcuts),
            "Mini screenshot shortcut reset must restore screenshot hotkeys");
    requireDefault(QStringLiteral("global_shortcuts/screenshot"));
    requireDefault(QStringLiteral("global_shortcuts/screenshot_copy"));

    require(configuration.setValue(QStringLiteral("global_shortcuts/global_canvas"),
                                   QJsonArray{QStringLiteral("Ctrl+Alt+F10")}),
            "customize retained other shortcut before resetting");
#ifdef Q_OS_WIN
    const QString topmostKey =
        QStringLiteral("global_shortcuts/toggle_window_under_cursor_always_on_top");
    require(configuration.setValue(topmostKey, QJsonArray{QStringLiteral("Ctrl+Alt+F11")}),
            "customize Mini window-under-cursor topmost before resetting");
#endif
    require(backend.resetSection(settings::SettingsSectionReset::OtherShortcuts),
            "Mini other shortcut reset must restore retained hotkeys");
    requireDefault(QStringLiteral("global_shortcuts/global_canvas"));
#ifdef Q_OS_WIN
    requireDefault(topmostKey);
#endif

    require(backend.applyLocalShortcuts(settings::SettingsLocalShortcutScope::Screenshot,
                                        QStringLiteral("quick_save"),
                                        {QStringLiteral("Ctrl+Alt+F7")}),
            "customize retained quick save shortcut before resetting");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenshotEditorShortcuts),
            "Mini local shortcut reset must restore retained local shortcuts");
    requireDefault(QStringLiteral("screenshot_shortcuts/quick_save"));
    requireDefault(QStringLiteral("screenshot_shortcuts/undo"));
    for (const QString& key : {QStringLiteral("global_shortcuts/screenshot_translation"),
                               QStringLiteral("global_shortcuts/translate_selected_text"),
                               QStringLiteral("global_shortcuts/radial_menu"),
                               QStringLiteral("global_mouse/screenshot_translation"),
                               QStringLiteral("global_shortcuts/screenshot_ocr"),
                               QStringLiteral("screenshot_shortcuts/table_recognition"),
                               QStringLiteral("screenshot_shortcuts/qr_code_recognition"),
                               QStringLiteral("screenshot_shortcuts/text_recognition"),
                               QStringLiteral("screenshot_shortcuts/text_translation")}) {
        require(!storage::ConfigurationSchema::contains(key) && configuration.value(key).isNull(),
                "Mini resets must not reintroduce unavailable shortcut keys");
    }
}

void annotationResetRejectsHistoryCollisions(settings::BuiltInSettingsBackend& backend) {
    auto& configuration = storage::ApplicationStorage::instance().configuration();
    const auto original = configuration.snapshot();
    const auto drawingDefaults = storage::DrawingShortcutSettings().allShortcuts();
    constexpr auto drawing = settings::SettingsLocalShortcutScope::Drawing;
    constexpr auto screenshot = settings::SettingsLocalShortcutScope::Screenshot;
    const auto redoDefault = backend.localShortcuts(screenshot, QStringLiteral("redo"));
    require(backend.applyLocalShortcuts(drawing, QStringLiteral("line"),
                                        {QStringLiteral("Ctrl+Alt+F11")}) &&
                backend.applyLocalShortcuts(screenshot, QStringLiteral("redo"), {}) &&
                backend.applyLocalShortcuts(screenshot, QStringLiteral("quick_save"), redoDefault),
            "configure a Mini annotation reset collision with quick save");
    const auto before = configuration.snapshot();
    const auto revision = configuration.revision();
    require(!backend.resetSection(settings::SettingsSectionReset::DrawingShortcuts) &&
                configuration.snapshot() == before && configuration.revision() == revision,
            "Mini Annotation reset must reject history collisions without changing any scope");
    require(backend.applyLocalShortcuts(screenshot, QStringLiteral("quick_save"), {}) &&
                backend.resetSection(settings::SettingsSectionReset::DrawingShortcuts) &&
                storage::DrawingShortcutSettings().allShortcuts() == drawingDefaults &&
                backend.localShortcuts(screenshot, QStringLiteral("redo")) == redoDefault &&
                backend.localShortcuts(screenshot, QStringLiteral("quick_save")).isEmpty(),
            "Mini Annotation reset must restore only its available drawing and history defaults");
    require(configuration.applySnapshot(original), "restore Mini annotation reset fixture");
}

void screenshotSoundPersistsAndResets(settings::BuiltInSettingsBackend& backend,
                                      const QString& configurationPath) {
    constexpr auto binding =
        settings::SettingsMultiSelectBinding::ScreenshotShutterSoundNotification;
    constexpr auto exportBinding =
        settings::SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport;
    const QVariantList defaults{QStringLiteral("direct_capture")};
    const QVariantList normal{QStringLiteral("normal_screenshot")};
    require(backend.multiSelectValue(binding) == defaults && !backend.switchValue(exportBinding) &&
                backend.applyMultiSelectValue(binding, normal) &&
                backend.applySwitchValue(exportBinding, true),
            "Mini shutter sound defaults to direct capture and supports export timing");
    require(storage::ApplicationStorage::instance().configuration().flushNow().success,
            "Mini shutter sound setting must be flushable");
    storage::ConfigurationStore reloaded(configurationPath, true, true, 60000);
    require(reloaded.value(QStringLiteral("screenshot/shutter_sound_notification"))
                        .toVariant()
                        .toList() == normal &&
                reloaded.value(QStringLiteral("screenshot/play_shutter_sound_on_export")) == true,
            "Mini shutter sound settings must survive a reload");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenshotCapture) &&
                backend.multiSelectValue(binding) == normal && backend.switchValue(exportBinding),
            "Mini system screenshot reset must preserve the shutter sound settings");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenshotSettings) &&
                backend.multiSelectValue(binding) == defaults &&
                !backend.switchValue(exportBinding),
            "Mini screenshot interaction reset must restore the shutter sound defaults");
}

void screenshotBehaviorReset(settings::BuiltInSettingsBackend& backend) {
    auto& configuration = storage::ApplicationStorage::instance().configuration();
    require(configuration.setValue(QStringLiteral("screenshot_selection/smart_selection"),
                                   QStringLiteral("disabled")),
            "customize smart selection mode");
    require(configuration.setValue(QStringLiteral("screenshot/confirm_before_exiting_via_shortcut"),
                                   true),
            "customize shortcut exit confirmation before resetting");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenshotSettings),
            "Mini screenshot behavior reset must omit unavailable automatic QR recognition");
    for (const QString& key :
         {QStringLiteral("screenshot_selection/smart_selection"),
          QStringLiteral("screenshot/shutter_sound_notification"),
          QStringLiteral("screenshot/confirm_before_exiting_via_shortcut")})
        requireDefault(key);
    require(!storage::ConfigurationSchema::contains(
                QStringLiteral("screenshot/auto_recognize_qr_code")),
            "Mini screenshot reset must not restore automatic QR recognition");
}

void toolbarAndInterfaceResets(settings::BuiltInSettingsBackend& backend) {
    namespace layout = presentation::toolbar_layout;
    constexpr auto kind = storage::ScreenshotToolbarLayoutKind::ActionTools;
    const auto original = backend.toolbarLayout(kind);
    const auto custom =
        layout::moveItemToPosition(original, kind, QStringLiteral("save-as-file"), 0);
    require(backend.applyToolbarLayout(kind, custom) &&
                backend.toolbarLayout(kind) == custom,
            "Mini action toolbar can be customized");
    require(
        backend.resetSection(settings::SettingsSectionReset::ScreenshotInterfaceSettings) &&
            backend.toolbarLayout(kind) == custom,
        "Mini capture interface reset must preserve the custom action toolbar");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenshotActionToolbar) &&
                backend.toolbarLayout(kind) != custom,
            "Mini action toolbar reset must restore the default toolbar layout");
}
} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    require(snow_shot::app::edition::isMini, "settings reset fixture must be compiled as Mini");
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated Mini reset storage");
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "create isolated Mini reset executable directory");
    auto& appStorage = storage::ApplicationStorage::instance();
    require(appStorage.initialize({executable, temporary.path(), 60000}).success,
            "initialize isolated Mini reset storage");
    {
        presentation::GlobalShortcutManager shortcuts(std::make_unique<InertShortcutBackend>());
        settings::BuiltInSettingsBackend backend(shortcuts);
        unsupportedSettingsRemainInert(backend);
        shortcutAndMouseResets(backend);
        annotationResetRejectsHistoryCollisions(backend);
        screenshotSoundPersistsAndResets(
            backend,
            QDir(appStorage.status().effectiveDirectory).filePath(QStringLiteral("config.json")));
        screenshotBehaviorReset(backend);
        toolbarAndInterfaceResets(backend);
    }
    appStorage.shutdown();
    return 0;
}
