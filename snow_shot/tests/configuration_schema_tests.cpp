#include "snow_shot/app/edition.h"
#include "snow_shot/storage/configurationstore.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/exporttasks.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <utility>

namespace {
using snow_shot::storage::ConfigurationSchema;
using snow_shot::storage::ConfigurationSchemaEntry;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

QString outputDirectory(QStandardPaths::StandardLocation location) {
    const QString directory = QStandardPaths::writableLocation(location);
    return directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                               : directory;
}

const QStringList& selectionOffsetKeys() {
    static const QStringList keys{QStringLiteral("screenshot_selection/shadow_offset_x"),
                                  QStringLiteral("screenshot_selection/shadow_offset_y"),
                                  QStringLiteral("screenshot_selection/border_offset_x"),
                                  QStringLiteral("screenshot_selection/border_offset_y")};
    return keys;
}

void schemaMetadataIsConsistent() {
    const auto& entries = ConfigurationSchema::entries();
    require(!entries.isEmpty(), "the configuration schema must contain entries");
    require(ConfigurationSchema::currentVersion() == 13 &&
                ConfigurationSchema::defaultValue(QStringLiteral("storage/schema_version")) ==
                    ConfigurationSchema::currentVersion(),
            "the schema version must remain available as a validated setting");

    QSet<QString> keys;
    bool checkedAllowedValues = false;
    bool checkedObject = false;
    bool checkedArray = false;
    const auto* storage = entries.constData();
    for (const auto& entry : entries) {
        require(!entry.key.isEmpty() && !keys.contains(entry.key),
                "configuration schema keys must remain nonempty and unique");
        keys.insert(entry.key);
        require(ConfigurationSchema::entry(entry.key) == &entry &&
                    ConfigurationSchema::contains(entry.key) &&
                    ConfigurationSchema::defaultValue(entry.key) == entry.defaultValue,
                "indexed lookups must return the canonical entry and default");

        ConfigurationSchemaEntry copy = entry;
        copy.key[0] = QChar(u'#');
        require(copy.key != entry.key && ConfigurationSchema::entry(entry.key) == &entry,
                "copied keys must detach from immutable schema text");
        if (!entry.allowedStringValues.isEmpty() && !entry.allowedStringValues.front().isEmpty()) {
            copy.allowedStringValues[0][0] =
                entry.allowedStringValues.front().front() == QChar(u'#') ? QChar(u'?')
                                                                         : QChar(u'#');
            require(copy.allowedStringValues != entry.allowedStringValues,
                    "copied allowed values must detach from immutable schema text");
            checkedAllowedValues = true;
        }
        if (entry.defaultValue.isObject()) {
            auto object = copy.defaultValue.toObject();
            object.insert(QStringLiteral("schema-test-copy"), true);
            copy.defaultValue = object;
            require(copy.defaultValue != entry.defaultValue,
                    "copied JSON object defaults must remain independent");
            checkedObject = true;
        } else if (entry.defaultValue.isArray()) {
            auto array = copy.defaultValue.toArray();
            array.append(QStringLiteral("schema-test-copy"));
            copy.defaultValue = array;
            require(copy.defaultValue != entry.defaultValue,
                    "copied JSON array defaults must remain independent");
            checkedArray = true;
        }
    }

    auto detachedEntries = entries;
    detachedEntries[0].key = QStringLiteral("schema-test-replacement");
    require(entries.constData() == storage && &ConfigurationSchema::entries() == &entries &&
                ConfigurationSchema::entry(entries.front().key) == &entries.front() &&
                detachedEntries[0].key != entries.front().key,
            "lookups and detached vector copies must preserve canonical entry addresses");
    require(checkedAllowedValues && checkedObject && checkedArray,
            "copy independence must cover option strings and structured defaults");
}

void removedFeatureSettingsAreAbsent() {
    static const QStringList removedPrefixes{
        QStringLiteral("floating_toolbar/"),
        QStringLiteral("radial_menu/"),
        QStringLiteral("global_mouse/"),
        QStringLiteral("cloud_upload/"),
        QStringLiteral("api_configuration/"),
        QStringLiteral("screenshot_translation/"),
        QStringLiteral("screenshot_conversion/"),
        QStringLiteral("screenshot_table/"),
        QStringLiteral("screenshot_latex/"),
        QStringLiteral("extended_features/"),
        QStringLiteral("mcp/"),
        QStringLiteral("capture_history/"),
        QStringLiteral("screenshot_history/"),
        QStringLiteral("collage/"),
        QStringLiteral("context_menu_shortcuts/"),
        QStringLiteral("image_editing/"),
        QStringLiteral("silent_execution/"),
        QStringLiteral("updates/"),
        QStringLiteral("network/"),
    };
    static const QStringList removedKeys{
        QStringLiteral("interface/app_font"),
        QStringLiteral("interface/app_font_size"),
        QStringLiteral("screenshot_ui/toolbar_size"),
        QStringLiteral("screenshot/delay_seconds"),
        QStringLiteral("text_recognition/resident_process"),
        QStringLiteral("text_recognition/model_hot_start"),
        QStringLiteral("text_recognition/hardware_acceleration"),
        QStringLiteral("text_recognition/model_type"),
        QStringLiteral("text_recognition/text_detection_processing"),
        QStringLiteral("screen_recording/separate_audio_tracks"),
        QStringLiteral("screen_recording/clarity"),
        QStringLiteral("screen_recording/frame_rate"),
        QStringLiteral("screen_recording/animated_image_clarity"),
        QStringLiteral("screen_recording/animated_image_frame_rate"),
        QStringLiteral("screen_recording/encoder"),
        QStringLiteral("screen_recording/audio_quality"),
        QStringLiteral("screen_recording/video_quality"),
        QStringLiteral("screen_recording/encoding_preset"),
        QStringLiteral("screen_recording/export_encoding_preset"),
        QStringLiteral("screen_recording/api_mode"),
        QStringLiteral("system/application_priority"),
        QStringLiteral("system/application_qos"),
        QStringLiteral("system/power_qos"),
        QStringLiteral("system/memory_optimization_policy"),
        QStringLiteral("tray/left_click_action"),
        QStringLiteral("tray/middle_click_action"),
        QStringLiteral("tray/menu_options"),
    };

    for (const auto& entry : ConfigurationSchema::entries()) {
        for (const auto& prefix : removedPrefixes) {
            require(!entry.key.startsWith(prefix),
                    "removed feature settings must not remain in the schema");
        }
        require(!removedKeys.contains(entry.key),
                "removed feature settings must not remain in the schema");
        require(!entry.key.contains(QStringLiteral("translation")) &&
                    !entry.key.contains(QStringLiteral("radial_menu")) &&
                    !entry.key.contains(QStringLiteral("floating_toolbar")) &&
                    !entry.key.contains(QStringLiteral("global_mouse")),
                "removed feature domains must not remain in the schema");
    }

    for (const auto& key :
         {QStringLiteral("screenshot/image_quality"),
          QStringLiteral("screenshot/auto_recognize_qr_code"),
          QStringLiteral("text_recognition/save_recognition_result_as_image"),
          QStringLiteral("text_recognition/show_original_image_preview"),
          QStringLiteral("text_recognition/default_formatting"),
          QStringLiteral("text_recognition/default_punctuation"),
          QStringLiteral("screen_recording/enable_microphone"),
          QStringLiteral("screen_recording/enable_system_audio"),
          QStringLiteral("screen_recording/loop_animated_images"),
          QStringLiteral("screen_recording/output_format"),
          QStringLiteral("interface/skin_path"),
          QStringLiteral("interface/skin_opacity"),
          QStringLiteral("pinned_history/enabled"),
          QStringLiteral("tray/enabled"),
          QStringLiteral("system/auto_start_at_boot")}) {
        if (key == QStringLiteral("screenshot/auto_recognize_qr_code") &&
            !snow_shot::app::edition::qrRecognition) {
            require(!ConfigurationSchema::contains(key),
                    "QR settings must be absent when QR recognition is disabled");
            continue;
        }
        require(ConfigurationSchema::contains(key),
                "basic screenshot, OCR, recording, skin, pinned-window, tray, and startup settings "
                "must remain available");
    }
}

void selectionOffsetsAreSignedIntegers() {
    for (const auto& key : selectionOffsetKeys()) {
        require(ConfigurationSchema::defaultValue(key) == 0 &&
                    ConfigurationSchema::normalize(key, -64).valid &&
                    ConfigurationSchema::normalize(key, 64).valid &&
                    !ConfigurationSchema::normalize(key, -65).valid &&
                    !ConfigurationSchema::normalize(key, 65).valid &&
                    !ConfigurationSchema::normalize(key, 1.5).valid,
                "offsets default to zero and require signed integers in range");
    }
}

void basicRecordingSettingsAreValidated() {
    const auto microphone = QStringLiteral("screen_recording/enable_microphone");
    const auto systemAudio = QStringLiteral("screen_recording/enable_system_audio");
    const auto looping = QStringLiteral("screen_recording/loop_animated_images");
    const auto format = QStringLiteral("screen_recording/output_format");
    const auto mouseRate = QStringLiteral("screen_recording/mouse_effects_frame_rate");

    require(ConfigurationSchema::defaultValue(microphone) == false &&
                ConfigurationSchema::defaultValue(systemAudio) == true &&
                ConfigurationSchema::defaultValue(looping) == true &&
                ConfigurationSchema::defaultValue(format) == QStringLiteral("mp4"),
            "basic recording defaults must remain stable");
    for (const auto& value :
         {QStringLiteral("mp4"), QStringLiteral("m4a"), QStringLiteral("gif"),
          QStringLiteral("apng"), QStringLiteral("webp"), QStringLiteral("choose_at_export")}) {
        require(ConfigurationSchema::normalize(format, value).valid,
                "the recording output formats must remain available");
    }
    require(!ConfigurationSchema::normalize(format, QStringLiteral("mkv")).valid,
            "unknown recording output formats must be rejected");
    for (const int rate : {30, 60, 120}) {
        require(ConfigurationSchema::normalize(mouseRate, rate).valid,
                "mouse effects frame rates must include supported values");
    }
    require(!ConfigurationSchema::normalize(mouseRate, 29).valid &&
                !ConfigurationSchema::normalize(mouseRate, 121).valid &&
                !ConfigurationSchema::normalize(mouseRate, 60.5).valid,
            "mouse effects frame rates must reject out-of-range and fractional values");
}

void settingsPersistAndRejectInvalidValues() {
    using snow_shot::storage::ConfigurationStore;
    QTemporaryDir directory;
    require(directory.isValid(), "create temporary settings directory");
    const auto path = directory.filePath(QStringLiteral("snow-shot.json"));
    const auto opacity = QStringLiteral("interface/skin_opacity");
    const auto skinPosition = QStringLiteral("interface/skin_position");
    const auto retention = QStringLiteral("pinned_history/retention_days");
    const auto imageQuality = QStringLiteral("screenshot/image_quality");
    const auto loop = QStringLiteral("screen_recording/loop_animated_images");

    ConfigurationStore store(path, true, true);
    require(store.setValue(opacity, 55) && store.setValue(skinPosition, QStringLiteral("top_left")) &&
                store.setValue(retention, 14) && store.setValue(imageQuality, 85) &&
                store.setValue(loop, false),
            "basic preferences must be writable and normalized");
    require(!store.setValue(opacity, 101) && store.value(opacity).toInt() == 55,
            "invalid skin opacity must be rejected without replacing the current value");
    require(!store.setValue(QStringLiteral("screenshot/delay_seconds"), 5),
            "removed screenshot delay must not be writable");
    require(store.flushNow().success, "persist the basic preference checkpoint");

    const ConfigurationStore reopened(path, true, false);
    require(reopened.value(opacity).toInt() == 55 &&
                reopened.value(skinPosition) == QStringLiteral("top_left") &&
                reopened.value(retention).toInt() == 14 &&
                reopened.value(imageQuality).toInt() == 85 && reopened.value(loop) == false,
            "basic preferences must survive a restart");

    const auto* retentionEntry = ConfigurationSchema::entry(retention);
    require(retentionEntry && retentionEntry->integerRange,
            "pinned-window retention must expose its integer range");
    const auto& range = *retentionEntry->integerRange;
    require(ConfigurationSchema::normalize(retention, range.minimum).valid &&
                ConfigurationSchema::normalize(retention, range.maximum).valid &&
                !ConfigurationSchema::normalize(retention, range.minimum - 1).valid &&
                !ConfigurationSchema::normalize(retention, range.maximum + 1).valid,
            "pinned-window retention must enforce its documented range");
}

void nativeDefaultsRemainIntact(const QString& movies, const QString& pictures) {
    require(ConfigurationSchema::defaultValue(
                QStringLiteral("screen_recording/video_save_directory")) == movies &&
                ConfigurationSchema::defaultValue(
                    QStringLiteral("screenshot/image_save_directory")) == pictures,
            "directory factories must preserve eager native defaults");
    require(ConfigurationSchema::defaultValue(
                QStringLiteral("pin_to_screen/automatic_text_recognition")) ==
                QJsonValue(!snow_shot::app::edition::isMini),
            "edition-specific OCR defaults must remain intact");
    require(ConfigurationSchema::defaultValue(QStringLiteral("system/auto_start_at_boot")) == true &&
                ConfigurationSchema::defaultValue(
                    QStringLiteral("screenshot_ui/selection_display_unit")) ==
                    QStringLiteral("physical_pixels"),
            "startup and coordinate defaults must remain intact");
}

void exportTaskSchemaMatchesRegistry() {
    using namespace snow_shot::storage;
    for (const auto& row : exportTaskRows) {
        const auto key = row.key.toString();
        const auto* entry = ConfigurationSchema::entry(key);
        require(entry && entry->valueKind == ConfigurationValueKind::StringList &&
                    entry->defaultValue == QJsonArray{},
                "every export-task row must have a string-list schema entry");
        const auto expected = exportTaskIds(row.allowed);
        require(QSet<QString>(entry->allowedStringValues.cbegin(),
                              entry->allowedStringValues.cend()) ==
                    QSet<QString>(expected.cbegin(), expected.cend()),
                "export-task schema options must match the task registry");
        const auto scopedKey = exportTaskScopedKey(row.trigger);
        if (!scopedKey.isEmpty()) {
            const auto* scoped = ConfigurationSchema::entry(scopedKey);
            require(scoped && scoped->valueKind == ConfigurationValueKind::StringList &&
                        scoped->defaultValue == QJsonArray{},
                    "every trigger-scoped export-task row must have a schema entry");
            const auto scopedExpected = exportTaskScopedOptionIds(row.trigger);
            require(QSet<QString>(scoped->allowedStringValues.cbegin(),
                                  scoped->allowedStringValues.cend()) ==
                        QSet<QString>(scopedExpected.cbegin(), scopedExpected.cend()),
                    "scoped export-task schema options must match the task registry");
        }
    }
}

void toolbarLayoutsExcludeRemovedTools() {
    static const QStringList removedToolIds{
        QStringLiteral("text-translation"),  QStringLiteral("latex-recognition"),
        QStringLiteral("table-recognition"), QStringLiteral("stitch-images"),
        QStringLiteral("split-images"),      QStringLiteral("edit-images"),
        QStringLiteral("compress-images"),   QStringLiteral("screenshot-delay"),
        QStringLiteral("upload-to-cloud"),   QStringLiteral("mcp"),
        QStringLiteral("image-editing"),     QStringLiteral("image-compression")};
    const auto containsRemovedTool = [&](const QJsonValue& value) {
        const auto text = QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson());
        return std::any_of(removedToolIds.cbegin(), removedToolIds.cend(),
                           [&](const QString& id) { return text.contains(id); });
    };

    const QStringList layoutKeys{
        QStringLiteral("screenshot_toolbar/layout"),
        QStringLiteral("pin_to_screen/action_tools_layout"),
        QStringLiteral("screenshot_toolbar/action_tools_layout"),
        QStringLiteral("screen_recording/action_tools_layout")};
    for (const auto& key : layoutKeys) {
        const auto* entry = ConfigurationSchema::entry(key);
        require(entry && entry->defaultValue.isObject(),
                "basic toolbars must expose structured layout defaults");
        require(!containsRemovedTool(entry->defaultValue),
                "default toolbars must not contain removed tools");
        const auto normalized = ConfigurationSchema::normalize(key, entry->defaultValue);
        require(normalized.valid && !containsRemovedTool(normalized.value),
                "basic toolbar defaults must normalize without removed tools");
    }

    const QJsonObject legacyLayout{
        {QStringLiteral("positions"),
         QJsonArray{QJsonArray{QStringLiteral("pin-window-to-screen"),
                               QStringLiteral("text-translation"),
                               QStringLiteral("image-editing")},
                    QJsonArray{QStringLiteral("stitch-images"),
                               QStringLiteral("compress-images")}}},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("screenshot-delay"), QStringLiteral("upload-to-cloud"),
                    QStringLiteral("mcp")}}};
    const auto normalized = ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/action_tools_layout"), legacyLayout);
    require(normalized.valid && !containsRemovedTool(normalized.value),
            "legacy toolbar layouts must drop removed tools");
}

void boundStylesMigrateOnceAndSurviveRestart() {
    using namespace snow_shot::storage;
    QTemporaryDir directory;
    require(directory.isValid(), "create temporary style settings");
    const auto path = directory.filePath(QStringLiteral("snow-shot.json"));
    const auto textKey = QStringLiteral("drawing/text_style");
    const auto arrowKey = QStringLiteral("drawing/arrow_style");
    const auto serial = QStringLiteral("drawing/serial_number_text_style");
    const auto bubble = QStringLiteral("drawing/speech_bubble_text_style");
    const auto shape = QStringLiteral("drawing/shape_text_style");
    const auto label = QStringLiteral("drawing/arrow_text_style");
    const auto boundArrow = QStringLiteral("drawing/serial_number_arrow_style");
    const QJsonObject text{{QStringLiteral("font_size"), 29},
                           {QStringLiteral("horizontal_align"), 2},
                           {QStringLiteral("vertical_align"), 2},
                           {QStringLiteral("bold"), true}};
    const QJsonObject arrow{{QStringLiteral("stroke_width"), 7}, {QStringLiteral("arrow_type"), 1}};
    const QJsonObject priorShape{{QStringLiteral("font_size"), 17}};
    auto centered = text;
    centered.remove(QStringLiteral("horizontal_align"));
    centered.remove(QStringLiteral("vertical_align"));

    const auto legacyPath = directory.filePath(QStringLiteral("legacy.json"));
    {
        QFile file(legacyPath);
        const QJsonObject document{
            {QStringLiteral("storage"), QJsonObject{{QStringLiteral("schema_version"), 12}}},
            {QStringLiteral("drawing"), QJsonObject{{QStringLiteral("text_style"), text},
                                                    {QStringLiteral("arrow_style"), arrow}}}};
        require(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(document).toJson()) > 0,
                "write previous-version preferences");
    }
    {
        ConfigurationStore legacy(legacyPath, true, true);
        require(legacy.value(shape) == text && legacy.value(serial) == text &&
                    legacy.value(boundArrow) == arrow && legacy.value(bubble) == centered &&
                    legacy.value(label) == centered && legacy.flushNow().success,
                "opening existing settings seeds all bound profiles from saved standalone styles");
    }
    require(ConfigurationStore(legacyPath, true, false).value(shape) == text,
            "the migrated preferences remain after a second launch");

    ConfigurationStore store(path, true, true);
    require(store.applySnapshot({{textKey, text}, {arrowKey, arrow}, {shape, priorShape}}, 12),
            "import the previous schema with custom standalone styles");
    require(store.value(serial) == text && store.value(shape) == priorShape &&
                store.value(label) == centered && store.value(bubble) == centered &&
                store.value(boundArrow) == arrow,
            "migration seeds missing styles, centers inside labels, and retains existing settings");
    require(store.setValue(textKey, QJsonObject{}) && store.setValue(arrowKey, QJsonObject{}) &&
                store.setValue(label, priorShape) && store.flushNow().success,
            "persist independent edits before reopening");
    const ConfigurationStore reopened(path, true, false);
    require(reopened.value(textKey).toObject().isEmpty() &&
                reopened.value(arrowKey).toObject().isEmpty() &&
                reopened.value(label) == priorShape && reopened.value(serial) == text &&
                reopened.value(bubble) == centered && reopened.value(boundArrow) == arrow,
            "a restart preserves migrated profiles independently of later edits");
}
} // namespace

int main(int argc, char** argv) {
    const QString movies = outputDirectory(QStandardPaths::MoviesLocation);
    const QString pictures = outputDirectory(QStandardPaths::PicturesLocation);
    QCoreApplication application(argc, argv);
    QStandardPaths::setTestModeEnabled(true);

    schemaMetadataIsConsistent();
    removedFeatureSettingsAreAbsent();
    selectionOffsetsAreSignedIntegers();
    basicRecordingSettingsAreValidated();
    settingsPersistAndRejectInvalidValues();
    nativeDefaultsRemainIntact(movies, pictures);
    exportTaskSchemaMatchesRegistry();
    toolbarLayoutsExcludeRemovedTools();
    boundStylesMigrateOnceAndSurviveRestart();
    return 0;
}
