#include "snow_shot/presentation/globalactiontraits.h"
#include "snow_shot/presentation/settings/settingscatalog.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingssearchindex.h"
#include "snow_shot/storage/configurationschema.h"

#include <QCoreApplication>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace settings = snow_shot::presentation::settings;
namespace storage = snow_shot::storage;
namespace presentation = snow_shot::presentation;

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool isRemovedSurfaceKey(const QString& key) {
    static const QSet<QString> exactKeys{
        QStringLiteral("screen_recording/clarity"),
        QStringLiteral("screen_recording/frame_rate"),
        QStringLiteral("screen_recording/animated_image_clarity"),
        QStringLiteral("screen_recording/animated_image_frame_rate"),
        QStringLiteral("screen_recording/video_quality"),
        QStringLiteral("screen_recording/encoder"),
        QStringLiteral("screen_recording/encoding_preset"),
        QStringLiteral("screen_recording/export_encoding_preset"),
        QStringLiteral("screen_recording/separate_audio_tracks"),
        QStringLiteral("screen_recording/api_mode"),
        QStringLiteral("screenshot/screenshot_delay"),
        QStringLiteral("screenshot/capture_delay"),
        QStringLiteral("screenshot/silent_execution"),
        QStringLiteral("screenshot/auto_execute_after_text_recognition"),
        QStringLiteral("screenshot/keep_annotations_editable_after_pinning_to_screen"),
        QStringLiteral("global_shortcuts/screenshot_delay"),
        QStringLiteral("global_shortcuts/screenshot_ocr"),
        QStringLiteral("global_shortcuts/screenshot_ocr_copy"),
        QStringLiteral("global_shortcuts/screenshot_pin_to_screen"),
        QStringLiteral("global_shortcuts/pin_to_screen_clipboard"),
        QStringLiteral("global_shortcuts/pin_to_screen_selected_files"),
        QStringLiteral("global_shortcuts/toggle_pinned_windows_visibility"),
        QStringLiteral("global_shortcuts/restore_last_closed_pinned_window"),
        QStringLiteral("global_shortcuts/open_pin_to_screen_management"),
        QStringLiteral("global_shortcuts/switch_pinned_window_group"),
        QStringLiteral("global_shortcuts/open_capture_history"),
        QStringLiteral("global_shortcuts/previous_screenshot_history"),
        QStringLiteral("global_shortcuts/next_screenshot_history"),
        QStringLiteral("global_shortcuts/screenshot_translation"),
        QStringLiteral("global_shortcuts/translate_selected_text"),
        QStringLiteral("global_shortcuts/radial_menu"),
        QStringLiteral("global_shortcuts/upload_to_cloud"),
        QStringLiteral("tray/left_click_action"),
        QStringLiteral("tray/middle_click_action"),
        QStringLiteral("tray/menu_options"),
        QStringLiteral("system/context_menu_mode"),
        QStringLiteral("system/context_menu_options"),
        QStringLiteral("system/context_menu_merge"),
        QStringLiteral("system/launch_as_administrator"),
        QStringLiteral("system/restart_as_administrator"),
        QStringLiteral("system/memory_optimization_policy"),
        QStringLiteral("system/application_qos"),
        QStringLiteral("system/process_qos"),
        QStringLiteral("system/power_qos"),
        QStringLiteral("screenshot_ui/toolbar_size"),
        QStringLiteral("screenshot_ui/app_font_family"),
        QStringLiteral("screenshot_ui/app_font_size"),
        QStringLiteral("interface/app_font_family"),
        QStringLiteral("interface/app_font_size"),
        QStringLiteral("network/proxy"),
    };
    if (exactKeys.contains(key))
        return true;
    static const QStringList removedPrefixes{
        QStringLiteral("text_recognition/"),
        QStringLiteral("pin_to_screen/"),
        QStringLiteral("pin_to_screen_shortcuts/"),
        QStringLiteral("pinned_windows/"),
        QStringLiteral("updates/"),
        QStringLiteral("mcp/"),
        QStringLiteral("account/"),
        QStringLiteral("cloud_upload/"),
        QStringLiteral("cloud_settings/"),
        QStringLiteral("screenshot_translation/"),
        QStringLiteral("text_translation/"),
        QStringLiteral("custom_ai/"),
        QStringLiteral("custom_server/"),
        QStringLiteral("global_mouse/"),
        QStringLiteral("radial_menu/"),
        QStringLiteral("screenshot_history/"),
        QStringLiteral("capture_history/"),
        QStringLiteral("silent_execution/"),
        QStringLiteral("context_menu/"),
        QStringLiteral("shell_context_menu/"),
        QStringLiteral("memory_optimization/"),
        QStringLiteral("image_editing/"),
        QStringLiteral("image_split/"),
        QStringLiteral("collage/"),
    };
    return std::any_of(removedPrefixes.cbegin(), removedPrefixes.cend(),
                       [&](const QString& prefix) { return key.startsWith(prefix); });
}

const settings::SettingsFieldDescriptor&
requireField(const settings::SettingsRegistry& registry,
             const settings::SettingsFieldDescriptor* field, const QString& key,
             const char* message) {
    require(field != nullptr && field->configurationKey == key, message);
    require(registry.validationErrors().isEmpty(), "field lookup should use a valid registry");
    return *field;
}

void builtInCatalogContainsOnlyTheBasicProductSurface() {
    const auto& registry = settings::builtInSettingsRegistry();
    require(registry.isValid() && registry.validationErrors().isEmpty(),
            "the built-in settings catalog should validate");

    const QSet<QString> expectedPages{
        QStringLiteral("global-hotkeys"),
        QStringLiteral("general"),
        QStringLiteral("general-appearance"),
        QStringLiteral("screenshots"),
        QStringLiteral("screen-recording"),
        QStringLiteral("shortcuts-mouse"),
        QStringLiteral("desktop-tools"),
        QStringLiteral("files-history"),
#ifdef Q_OS_MACOS
        QStringLiteral("app-permissions"),
#endif
    };
    for (const auto& page : registry.pages())
        require(expectedPages.contains(page.id), "unexpected settings page remains after trimming");

    for (const auto& field : registry.fields()) {
        if (isRemovedSurfaceKey(field.configurationKey)) {
            std::cerr << "removed settings field key: " << field.configurationKey.toStdString()
                      << '\n';
            require(false, "a removed feature still exposes a settings field");
        }
        if (isRemovedSurfaceKey(field.id)) {
            std::cerr << "removed settings field id: " << field.id.toStdString() << '\n';
            require(false, "a removed feature still exposes a settings item");
        }
    }
    for (const auto& entry : storage::ConfigurationSchema::entries()) {
        if (isRemovedSurfaceKey(entry.key)) {
            std::cerr << "removed configuration schema key: " << entry.key.toStdString() << '\n';
            require(false, "a removed feature still persists through the configuration schema");
        }
    }

    for (const auto& persistence : registry.persistence())
        require(storage::ConfigurationSchema::contains(persistence.key),
                "every persisted settings field should exist in the configuration schema");
}

void basicCaptureAndRecordingSettingsRemain() {
    const auto& registry = settings::builtInSettingsRegistry();
    requireField(registry,
                 registry.fieldForShortcut(presentation::GlobalShortcutAction::Screenshot),
                 QStringLiteral("global_shortcuts/screenshot"),
                 "the base screenshot shortcut should remain available");
    requireField(registry,
                 registry.fieldForShortcut(presentation::GlobalShortcutAction::ScreenRecord),
                 QStringLiteral("global_shortcuts/screen_record"),
                 "the basic screen recording shortcut should remain available");
    requireField(registry,
                 registry.fieldForSelect(settings::SettingsSelectBinding::ScreenshotImageFormat),
                 QStringLiteral("screenshot/image_format"),
                 "screenshot image format should remain configurable");
    requireField(registry,
                 registry.fieldForDirectoryPath(
                     settings::SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory),
                 QStringLiteral("screen_recording/video_save_directory"),
                 "the basic recording output directory should remain configurable");
    requireField(
        registry,
        registry.fieldForText(settings::SettingsTextBinding::ScreenRecordingVideoFilenameFormat),
        QStringLiteral("screen_recording/video_filename_format"),
        "the basic recording filename format should remain configurable");
    requireField(registry,
                 registry.fieldForCustom(settings::SettingsCustomRenderer::RecordingToolbarEditor),
                 QStringLiteral("screen_recording/action_tools_layout"),
                 "the recording toolbar layout should remain configurable");
}

void trayStartupAndSkinSettingsRemain() {
    const auto& registry = settings::builtInSettingsRegistry();
    requireField(registry, registry.fieldForSwitch(settings::SettingsSwitchBinding::TrayEnabled),
                 QStringLiteral("tray/enabled"), "the basic tray toggle should remain available");
    requireField(registry, registry.fieldForRadio(settings::SettingsRadioBinding::TrayIcon),
                 QStringLiteral("tray/icon"), "the tray icon should remain selectable");
    requireField(registry,
                 registry.fieldForSwitch(settings::SettingsSwitchBinding::AutoStartAtBoot),
                 QStringLiteral("system/auto_start_at_boot"),
                 "the login start toggle should remain available");
    requireField(
        registry, registry.fieldForSelect(settings::SettingsSelectBinding::SkinDisplayMode),
        QStringLiteral("interface/skin_display_mode"), "skin display mode should remain available");
    requireField(registry, registry.fieldForFilePath(settings::SettingsFilePathBinding::SkinPath),
                 QStringLiteral("interface/skin_path"), "skin selection should remain available");
    requireField(
        registry, registry.fieldForFilePath(settings::SettingsFilePathBinding::ToolbarSkinPath),
        QStringLiteral("interface/toolbar_skin_path"), "toolbar skin should remain available");
    requireField(
        registry, registry.fieldForFilePath(settings::SettingsFilePathBinding::TrayMenuSkinPath),
        QStringLiteral("interface/tray_menu_skin_path"), "tray menu skin should remain available");

    require(registry.pagePlan(QStringLiteral("pin-to-screen-management")) == nullptr,
            "pinned-window management page must be removed");
    require(registry.pagePlan(QStringLiteral("pinned-windows")) == nullptr,
            "pinned-windows settings page must be removed");
    require(registry.pagePlan(QStringLiteral("text-recognition")) == nullptr,
            "text-recognition settings page must be removed");
    require(registry.pagePlan(QStringLiteral("about")) == nullptr,
            "about settings page must be removed");
}

void trayManifestContainsOnlyBaseActions() {
    const auto& manifest = settings::builtInTrayCommandManifest();
    bool hasScreenshot = false;
    bool hasRecording = false;
    for (const auto& group : manifest.groups) {
        for (const auto& option : group.options) {
            require(!option.id.contains(QStringLiteral("translation"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("history"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("radial"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("mcp"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("cloud"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("account"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("ocr"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("pin"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("about"), Qt::CaseInsensitive),
                    "the tray manifest must not expose removed feature commands");
            hasScreenshot |=
                option.shortcutAction == presentation::GlobalShortcutAction::Screenshot;
            hasRecording |=
                option.shortcutAction == presentation::GlobalShortcutAction::ScreenRecord;
        }
    }
    require(hasScreenshot && hasRecording,
            "the tray manifest should retain screenshot and recording actions");
}

void searchIndexMatchesTheTrimmedSurface() {
    const settings::SettingsSearchIndex index(settings::builtInSettingsRegistry());
    require(!index.search(QStringLiteral("Screen recording")).isEmpty(),
            "screen recording settings should be searchable");
    require(index.search(QStringLiteral("Text recognition")).isEmpty(),
            "removed text recognition settings should not appear in search");
    for (const auto& entry : index.search(QStringLiteral("Pin to screen"))) {
        require(!entry.id.contains(QStringLiteral("pin-to-screen"), Qt::CaseInsensitive) &&
                    !entry.title.contains(QStringLiteral("Pin to screen"), Qt::CaseInsensitive),
                "removed pin to screen settings should not appear in search");
    }
    require(index.search(QStringLiteral("QoS")).isEmpty(),
            "removed system scheduling settings should not appear in search");
    require(index.search(QStringLiteral("Radial menu")).isEmpty(),
            "the removed radial menu should not appear in search");
    require(index.search(QStringLiteral("MCP")).isEmpty(), "MCP should not appear in search");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    builtInCatalogContainsOnlyTheBasicProductSurface();
    basicCaptureAndRecordingSettingsRemain();
    trayStartupAndSkinSettingsRemain();
    trayManifestContainsOnlyBaseActions();
    searchIndexMatchesTheTrimmedSurface();
    return 0;
}
