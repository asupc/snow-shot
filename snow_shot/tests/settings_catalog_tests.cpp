#include "snow_shot/ocrtextoptions.h"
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
        QStringLiteral("text_recognition/model_type"),
        QStringLiteral("text_recognition/resident_process"),
        QStringLiteral("text_recognition/model_hot_start"),
        QStringLiteral("text_recognition/hardware_acceleration"),
        QStringLiteral("text_recognition/text_detection_processing"),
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
        QStringLiteral("global_shortcuts/screenshot_delay"),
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
        QStringLiteral("updates/mode"),
        QStringLiteral("updates/system_proxy"),
        QStringLiteral("updates/http_proxy"),
        QStringLiteral("network/proxy"),
    };
    if (exactKeys.contains(key))
        return true;
    static const QStringList removedPrefixes{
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
        QStringLiteral("global-hotkeys"),   QStringLiteral("pin-to-screen-management"),
        QStringLiteral("general"),          QStringLiteral("general-appearance"),
        QStringLiteral("screenshots"),      QStringLiteral("pinned-windows"),
        QStringLiteral("screen-recording"), QStringLiteral("text-recognition"),
        QStringLiteral("shortcuts-mouse"),  QStringLiteral("desktop-tools"),
        QStringLiteral("files-history"),    QStringLiteral("about"),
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

void basicCaptureOcrAndRecordingSettingsRemain() {
    const auto& registry = settings::builtInSettingsRegistry();
    requireField(registry,
                 registry.fieldForShortcut(presentation::GlobalShortcutAction::Screenshot),
                 QStringLiteral("global_shortcuts/screenshot"),
                 "the base screenshot shortcut should remain available");
    requireField(registry,
                 registry.fieldForShortcut(presentation::GlobalShortcutAction::ScreenshotOcr),
                 QStringLiteral("global_shortcuts/screenshot_ocr"),
                 "the local OCR shortcut should remain available");
    requireField(registry,
                 registry.fieldForShortcut(presentation::GlobalShortcutAction::ScreenRecord),
                 QStringLiteral("global_shortcuts/screen_record"),
                 "the basic screen recording shortcut should remain available");
    requireField(registry, registry.fieldForSelect(settings::SettingsSelectBinding::OcrFillStyle),
                 QStringLiteral("text_recognition/fill_style"),
                 "OCR background fill style should remain configurable");
    requireField(registry,
                 registry.fieldForSwitch(settings::SettingsSwitchBinding::ShowTextHighlighting),
                 QStringLiteral("text_recognition/show_text_highlighting"),
                 "OCR text highlighting should remain configurable");
    requireField(registry,
                 registry.fieldForSwitch(settings::SettingsSwitchBinding::ShowOriginalImagePreview),
                 QStringLiteral("text_recognition/show_original_image_preview"),
                 "the OCR original-image preview should remain configurable");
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

    require(registry.pagePlan(QStringLiteral("pin-to-screen-management")) != nullptr,
            "pinned-window management should remain accessible");
    require(registry.fieldForCustom(settings::SettingsCustomRenderer::PinnedToolbarEditor) !=
                nullptr,
            "the pinned-window toolbar editor should remain available");
}

void ocrDefaultsUseSharedOptionValues() {
    const auto& registry = settings::builtInSettingsRegistry();
    const auto* formatting =
        registry.fieldForSelect(settings::SettingsSelectBinding::OcrDefaultFormatting);
    const auto* punctuation =
        registry.fieldForSelect(settings::SettingsSelectBinding::OcrDefaultPunctuation);
    require(formatting != nullptr && punctuation != nullptr,
            "OCR default formatting and punctuation fields should exist");
    const auto& formatDef =
        std::get<settings::SettingsSelectDefinition>(formatting->definition->payload);
    const auto& punctuationDef =
        std::get<settings::SettingsSelectDefinition>(punctuation->definition->payload);
    require(formatDef.options.size() == snow_shot::ocrFormattingOptions().size() &&
                punctuationDef.options.size() == snow_shot::ocrPunctuationOptions().size(),
            "OCR defaults should use the shared option counts");
    for (qsizetype index = 0; index < formatDef.options.size(); ++index)
        require(formatDef.options[index].value.toString() ==
                    snow_shot::ocrFormattingOptions()[index].value,
                "OCR formatting option values should stay in sync with the toolbar");
    for (qsizetype index = 0; index < punctuationDef.options.size(); ++index)
        require(punctuationDef.options[index].value.toString() ==
                    snow_shot::ocrPunctuationOptions()[index].value,
                "OCR punctuation option values should stay in sync with the toolbar");
}

void trayManifestContainsOnlyBaseActions() {
    const auto& manifest = settings::builtInTrayCommandManifest();
    bool hasScreenshot = false;
    bool hasOcr = false;
    bool hasRecording = false;
    for (const auto& group : manifest.groups) {
        for (const auto& option : group.options) {
            require(!option.id.contains(QStringLiteral("translation"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("history"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("radial"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("mcp"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("cloud"), Qt::CaseInsensitive) &&
                        !option.id.contains(QStringLiteral("account"), Qt::CaseInsensitive),
                    "the tray manifest must not expose removed feature commands");
            hasScreenshot |=
                option.shortcutAction == presentation::GlobalShortcutAction::Screenshot;
            hasOcr |= option.shortcutAction == presentation::GlobalShortcutAction::ScreenshotOcr;
            hasRecording |=
                option.shortcutAction == presentation::GlobalShortcutAction::ScreenRecord;
        }
    }
    require(hasScreenshot && hasOcr && hasRecording,
            "the tray manifest should retain screenshot, OCR and recording actions");
}

void searchIndexMatchesTheTrimmedSurface() {
    const settings::SettingsSearchIndex index(settings::builtInSettingsRegistry());
    require(!index.search(QStringLiteral("Screen recording")).isEmpty(),
            "screen recording settings should be searchable");
    require(!index.search(QStringLiteral("Text recognition")).isEmpty(),
            "OCR settings should be searchable");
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
    basicCaptureOcrAndRecordingSettingsRemain();
    trayStartupAndSkinSettingsRemain();
    ocrDefaultsUseSharedOptionValues();
    trayManifestContainsOnlyBaseActions();
    searchIndexMatchesTheTrimmedSurface();
    return 0;
}