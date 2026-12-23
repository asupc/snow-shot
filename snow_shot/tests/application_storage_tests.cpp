#include "snow_shot/app/distribution.h"
#include "snow_shot/app/edition.h"
#include "snow_shot/shortcuts/annotationoptionshortcut.h"
#include "snow_shot/mouseoperations.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationarchive.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/configurationstore.h"
#include "snow_shot/storage/pinnedwindowrepository.h"
#include "snow_shot/storage/persistedselectioncodec.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/storage/storageusagetracker.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfoList>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <system_error>
#include <thread>

namespace storage = snow_shot::storage;
namespace shortcuts = snow_shot::shortcuts;

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

template <typename Predicate> void waitUntil(Predicate ready, const char* message) {
    QElapsedTimer deadline;
    deadline.start();
    while (!ready() && deadline.elapsed() < 5000) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(ready(), message);
}

QJsonObject shortcutObject(const QString& portable, std::optional<quint32> macKey = std::nullopt) {
    shortcuts::ShortcutBinding binding{portable};
    if (macKey.has_value()) {
        binding.physicalKeys.insert(shortcuts::ShortcutPlatform::MacOS, *macKey);
    }
    return shortcuts::shortcutBindingToJson(binding);
}

QJsonArray structuredShortcuts(const QJsonArray& portableShortcuts) {
    QJsonArray result;
    for (const QJsonValue& value : portableShortcuts) {
        result.push_back(shortcutObject(value.toString()));
    }
    return result;
}

QStringList portable(const shortcuts::ShortcutBindingList& bindings) {
    return shortcuts::portableTextList(bindings);
}

QString systemSaveDirectory(QStandardPaths::StandardLocation location) {
    const QString directory = QStandardPaths::writableLocation(location);
    return directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                               : directory;
}

void writeBytes(const QString& path, const QByteArray& bytes) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "failed to create test directory");
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "failed to open test file");
    require(file.write(bytes) == bytes.size(), "failed to write test file");
}

QByteArray readBytes(const QString& path);
QJsonObject readObject(const QString& path);

void fullscreenWindowFilterPersistsAndDefaultsToGames() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "fullscreen filter requires isolated storage");
    const QString path = temporary.filePath(QStringLiteral("filter.json"));
    const QString key = QStringLiteral("global_shortcuts/fullscreen_window_filter");
    const QString enabledKey =
        QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window");
    const QString scopeKey = QStringLiteral("global_shortcuts/fullscreen_disable_scope");
    const QJsonArray defaultScope{QStringLiteral("global_shortcuts")};
    QMap<QString, QJsonValue> exported;
    {
        storage::ConfigurationStore store(path, true, true, 60000);
        require(store.value(key) == QJsonValue(QStringLiteral("game_windows")) &&
                    !store.value(enabledKey).toBool() && store.value(scopeKey) == defaultScope,
                "new configurations default to game filtering without enabling suppression");
        require(store.setValue(key, QStringLiteral("all_windows")) &&
                    !store.setValue(key, QStringLiteral("unknown")) && !store.setValue(key, true) &&
                    store.value(key) == QJsonValue(QStringLiteral("all_windows")),
                "only the two stable filter identifiers can be persisted");
        require(store.setValue(scopeKey, QJsonArray{QStringLiteral("global_mouse")}) &&
                    store.value(scopeKey) == QJsonArray{} && !store.setValue(scopeKey, true) &&
                    store.setValue(scopeKey, defaultScope),
                "the fullscreen scope filters the removed global-mouse subsystem");
        exported = store.snapshot();
        require(store.flushNow().success, "persist the selected fullscreen filter");
    }
    storage::ConfigurationStore reloaded(path, true, true, 60000);
    require(reloaded.value(key) == QJsonValue(QStringLiteral("all_windows")) &&
                reloaded.value(scopeKey) == defaultScope,
            "fullscreen filter and scope survive a storage restart");
    storage::ConfigurationStore imported(temporary.filePath(QStringLiteral("import.json")), true,
                                         true, 60000);
    require(imported.applySnapshot(exported) &&
                imported.value(key) == QJsonValue(QStringLiteral("all_windows")) &&
                imported.value(scopeKey) == defaultScope,
            "configuration snapshots export and import the filter and its scope");
    require(imported.applySnapshot({{enabledKey, true}}) && imported.value(enabledKey).toBool() &&
                imported.value(key) == QJsonValue(QStringLiteral("game_windows")) &&
                imported.value(scopeKey) == defaultScope,
            "older configurations retain suppression and adopt the default filter and scope");
    require(imported.applySnapshot({{scopeKey, QJsonArray{}}}) &&
                imported.value(scopeKey) == QJsonArray{},
            "an explicitly empty fullscreen scope survives import");
    require(imported.applySnapshot({{key, QStringLiteral("unsupported")}}) &&
                imported.value(key) == QJsonValue(QStringLiteral("game_windows")),
            "invalid imported filters recover to game windows");
}

void sharedRecognitionShortcutSurvivesUpgrade() {
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("config.json"));
    const auto shared = QStringLiteral("screenshot_shortcuts/text_recognition");
    const auto retired = QStringLiteral("pin_to_screen_shortcuts/show_text_recognition_results");
    const auto saveAs = QStringLiteral("pin_to_screen_shortcuts/save_as_file");
    const auto defaultOcr = storage::ConfigurationSchema::defaultValue(shared);
    const auto ocrCopy = QStringLiteral("screenshot_shortcuts/text_recognition_copy");
    const QJsonArray custom{QStringLiteral("F8")};
    const QJsonArray other{QStringLiteral("F9")};
    const QJsonArray quickSave{QStringLiteral("F7")};
    struct Case {
        QJsonValue screenshot;
        QJsonArray pinned;
        QJsonValue expected;
    };
    const QList<Case> cases{
        {defaultOcr, custom, custom},
        {QJsonValue(QJsonValue::Undefined), custom, custom},
        {other, custom, other},
        {QJsonArray{}, custom, QJsonArray{}},
        {defaultOcr, defaultOcr.toArray(), defaultOcr},
        {defaultOcr, QJsonArray{}, defaultOcr},
        {defaultOcr, QJsonArray{QStringLiteral("Escape"), QStringLiteral("F7")}, defaultOcr},
        {defaultOcr, QJsonArray{QStringLiteral("F7"), QStringLiteral("F8")}, custom},
        {defaultOcr, QJsonArray{QString(QChar(0x00d6)), QStringLiteral("F8")}, custom},
    };
    for (const auto& test : cases) {
        auto document = storage::ConfigurationSchema::completeDefaultDocument();
        auto recognition = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
        recognition.insert(QStringLiteral("text_recognition"), test.screenshot);
        recognition.insert(QStringLiteral("quick_save"), quickSave);
        recognition.remove(QStringLiteral("text_recognition_copy"));
        document.insert(QStringLiteral("screenshot_shortcuts"), recognition);
        auto pinned = document.value(QStringLiteral("pin_to_screen_shortcuts")).toObject();
        pinned.insert(QStringLiteral("show_text_recognition_results"), test.pinned);
        pinned.insert(QStringLiteral("save_as_file"), other);
        document.insert(QStringLiteral("pin_to_screen_shortcuts"), pinned);
        writeBytes(path, QJsonDocument(document).toJson());
        storage::ConfigurationStore upgraded(path, true, true, 60000);
        const auto expected = storage::ConfigurationSchema::normalize(shared, test.expected).value;
        require(upgraded.value(shared) == expected &&
                    upgraded.value(saveAs) ==
                        storage::ConfigurationSchema::normalize(saveAs, other).value &&
                    !upgraded.snapshot().contains(retired) &&
                    upgraded.value(ocrCopy) == storage::ConfigurationSchema::defaultValue(ocrCopy),
                "upgrade preserves compatible pin OCR bindings and explicit screenshot choices");
        require(upgraded.flushNow().success &&
                    !QJsonDocument::fromJson(readBytes(path))
                         .object()
                         .value(QStringLiteral("pin_to_screen_shortcuts"))
                         .toObject()
                         .contains(QStringLiteral("show_text_recognition_results")),
                "the obsolete pinned binding is removed from saved settings");
        storage::ConfigurationStore reloaded(path, true, true, 60000);
        require(reloaded.value(shared) == expected, "the shared binding must survive reload");
    }

    auto document = storage::ConfigurationSchema::completeDefaultDocument();
    auto recognition = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
    recognition.remove(QStringLiteral("text_recognition"));
    recognition.insert(QStringLiteral("text_recognition_copy"), QJsonArray{});
    document.insert(QStringLiteral("screenshot_shortcuts"), recognition);
    auto pinned = document.value(QStringLiteral("pin_to_screen_shortcuts")).toObject();
    pinned.insert(QStringLiteral("save_as_file"), defaultOcr);
    document.insert(QStringLiteral("pin_to_screen_shortcuts"), pinned);
    writeBytes(path, QJsonDocument(document).toJson());
    storage::ConfigurationStore upgraded(path, true, true, 60000);
    require(!defaultOcr.toArray().isEmpty() && upgraded.value(shared).toArray().isEmpty() &&
                upgraded.value(saveAs) ==
                    storage::ConfigurationSchema::normalize(saveAs, defaultOcr).value,
            "a new shared OCR default preserves a pre-existing dedicated pin binding");
    require(upgraded.value(ocrCopy) == QJsonArray{},
            "an explicitly unset OCR copy binding survives configuration load");
}

void shadowedOcrCopyShortcutIsRemovedOnLoad() {
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("config.json"));
    const auto key = QStringLiteral("screenshot_shortcuts/text_recognition_copy");
    auto document = storage::ConfigurationSchema::completeDefaultDocument();
    auto screenshot = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
    screenshot.insert(QStringLiteral("text_recognition_copy"),
                      QJsonArray{QStringLiteral("Ctrl+A"), QStringLiteral("F8")});
    document.insert(QStringLiteral("screenshot_shortcuts"), screenshot);
    writeBytes(path, QJsonDocument(document).toJson());
    storage::ConfigurationStore store(path, true, true, 60000);
    const auto expected =
        storage::ConfigurationSchema::normalize(key, QJsonArray{QStringLiteral("F8")}).value;
    require(store.value(key) == expected && store.isDirty() && store.flushNow().success,
            "loading repairs the shadowed OCR copy shortcut and keeps its valid alternative");
    storage::ConfigurationStore reloaded(path, true, true, 60000);
    require(reloaded.value(key) == expected, "the repaired OCR copy shortcut survives reload");
}

void ocrHighlightingSettingsPersistAndValidate() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "OCR highlighting requires isolated storage");
    const QString key = QStringLiteral("text_recognition/show_text_highlighting");
    const storage::StorageInitializationOptions options{temporary.filePath(QStringLiteral("bin")),
                                                        temporary.filePath(QStringLiteral("data")),
                                                        60000};
    auto& appStorage = storage::ApplicationStorage::instance();
    require(appStorage.initialize(options).success, "initialize OCR highlighting storage");
    const storage::TextRecognitionSettings recognition;
    require(storage::ConfigurationSchema::defaultValue(key) == QJsonValue(false) &&
                appStorage.configuration().value(key) == QJsonValue(false) &&
                !recognition.showTextHighlighting(),
            "new and older configurations must default OCR highlighting off");
    require(recognition.setShowTextHighlighting(true) && recognition.showTextHighlighting(),
            "the typed OCR highlighting setter enables the stored preference");
    for (const QJsonValue& value : {QJsonValue(QStringLiteral("true")), QJsonValue(1),
                                    QJsonValue(QJsonValue::Null), QJsonValue(QJsonArray{true})}) {
        require(!storage::ConfigurationSchema::normalize(key, value).valid &&
                    !appStorage.configuration().setValue(key, value) &&
                    recognition.showTextHighlighting(),
                "nonboolean highlighting writes must preserve the enabled preference");
    }
    require(appStorage.flushNow().success, "flush OCR highlighting to disk");
    appStorage.shutdown();
    require(appStorage.initialize(options).success && recognition.showTextHighlighting(),
            "OCR highlighting survives an application storage restart");
    require(recognition.setShowTextHighlighting(false) && appStorage.flushNow().success,
            "the typed OCR highlighting setter persists disabled");
    appStorage.shutdown();
    require(appStorage.initialize(options).success && !recognition.showTextHighlighting(),
            "disabled OCR highlighting survives an application storage restart");
    appStorage.shutdown();

    const QString invalidPath = temporary.filePath(QStringLiteral("invalid.json"));
    writeBytes(invalidPath,
               QJsonDocument(QJsonObject{{QStringLiteral("text_recognition"),
                                          QJsonObject{{QStringLiteral("show_text_highlighting"),
                                                       QStringLiteral("true")}}}})
                   .toJson());
    storage::ConfigurationStore imported(invalidPath, true, true, 60000);
    require(imported.value(key) == QJsonValue(false),
            "invalid stored OCR highlighting must recover to the disabled default");
    require(imported.setValue(key, true) && imported.applySnapshot({}) &&
                imported.value(key) == QJsonValue(false),
            "older snapshots missing OCR highlighting restore the disabled default");
    require(imported.setValue(key, true) &&
                imported.applySnapshot({{key, QStringLiteral("true")}}) &&
                imported.value(key) == QJsonValue(false),
            "invalid imported OCR highlighting restores the disabled default");
}

void scrollingIntervalSettingsPersistAndValidate() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "interval settings require an isolated directory");
    auto& appStorage = storage::ApplicationStorage::instance();
    const storage::StorageInitializationOptions options{temporary.filePath(QStringLiteral("bin")),
                                                        temporary.filePath(QStringLiteral("data")),
                                                        60000};
    static_cast<void>(appStorage.initialize(options));
    const storage::ScreenshotSettings settings;
    const QString key = QStringLiteral("screenshot/scrolling_auto_scroll_interval_ms");
    require(settings.scrollingAutoScrollIntervalMs() == 200, "interval must default to 200 ms");
    for (const int value : {128, 1000, 350}) {
        require(settings.setScrollingAutoScrollIntervalMs(value) &&
                    settings.scrollingAutoScrollIntervalMs() == value,
                "valid intervals must round trip through the settings adapter");
    }
    for (const int value : {127, 1001}) {
        require(!settings.setScrollingAutoScrollIntervalMs(value) &&
                    settings.scrollingAutoScrollIntervalMs() == 350,
                "invalid writes must preserve the accepted setting");
    }
    require(appStorage.flushNow().success, "interval must be persisted to disk");
    appStorage.shutdown();
    static_cast<void>(appStorage.initialize(options));
    require(settings.scrollingAutoScrollIntervalMs() == 350,
            "interval must survive application storage restart");
    appStorage.shutdown();
    for (const QJsonValue& value : {QJsonValue(127), QJsonValue(1001), QJsonValue(200.5),
                                    QJsonValue(QStringLiteral("invalid"))}) {
        const QString path = temporary.filePath(QStringLiteral("invalid.json"));
        writeBytes(
            path, QJsonDocument(
                      QJsonObject{{QStringLiteral("screenshot"),
                                   QJsonObject{{QStringLiteral("scrolling_auto_scroll_interval_ms"),
                                                value}}}})
                      .toJson());
        storage::ConfigurationStore store(path, true, true, 60000);
        require(store.value(key).toInt() == 200,
                "invalid stored intervals must fall back to 200 ms");
    }
}

void selectionAspectRatioSettingsValidateAndPreserveLegacyLock() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "aspect ratio settings require an isolated directory");
    const QString ratioKey = QStringLiteral("screenshot_selection/aspect_ratio");
    const QString lockKey = QStringLiteral("screenshot_selection/lock_aspect_ratio");
    const QStringList ratios{QStringLiteral("free"), QStringLiteral("1:1"),
                             QStringLiteral("3:2"),  QStringLiteral("4:3"),
                             QStringLiteral("16:9"), QStringLiteral("16:10"),
                             QStringLiteral("2:3"),  QStringLiteral("3:4"),
                             QStringLiteral("9:16"), QStringLiteral("10:16")};
    const auto* entry = storage::ConfigurationSchema::entry(ratioKey);
    require(entry != nullptr && entry->defaultValue == QStringLiteral("free") &&
                entry->allowedStringValues == ratios,
            "aspect ratio schema must preserve the ordered toolbar presets and Free default");
    const QString path = temporary.filePath(QStringLiteral("aspect-ratio.json"));
    storage::ConfigurationStore store(path, true, true, 60000);
    require(store.value(ratioKey) == QStringLiteral("free") && !store.value(lockKey).toBool(),
            "new configurations must default to an unlocked Free aspect ratio");
    for (const QString& ratio : ratios) {
        require(store.setValues({{ratioKey, ratio}, {lockKey, ratio != QStringLiteral("free")}}) &&
                    store.value(ratioKey) == ratio,
                "every toolbar aspect ratio must be accepted by storage");
    }
    const auto revision = store.revision();
    int changes = 0;
    QObject::connect(&store, &storage::ConfigurationStore::valueChanged,
                     [&changes](const QString&, const QJsonValue&) { ++changes; });
    require(store.setValues({{ratioKey, QStringLiteral("10:16")}, {lockKey, true}}) &&
                store.revision() == revision && changes == 0,
            "unchanged aspect ratio preferences must not announce changes or advance revision");
    for (const QJsonValue& invalid : {QJsonValue(QStringLiteral("21:9")), QJsonValue(1),
                                      QJsonValue(true), QJsonValue(QJsonValue::Null)}) {
        require(!store.setValue(ratioKey, invalid) &&
                    store.value(ratioKey) == QStringLiteral("10:16") &&
                    store.revision() == revision,
                "invalid aspect ratio writes must preserve the accepted preference");
    }
    require(!store.setValues(
                {{ratioKey, QStringLiteral("1:1")}, {lockKey, QStringLiteral("invalid")}}) &&
                store.value(ratioKey) == QStringLiteral("10:16") && store.value(lockKey).toBool(),
            "a rejected preference transaction must not partially change the aspect ratio");
    require(store.flushNow().success, "aspect ratio preferences must flush to disk");
    storage::ConfigurationStore reloaded(path, true, true, 60000);
    require(reloaded.value(ratioKey) == QStringLiteral("10:16") && reloaded.value(lockKey).toBool(),
            "aspect ratio preferences must survive storage restart");

    for (const QJsonValue& storedRatio :
         {QJsonValue(QJsonValue::Undefined), QJsonValue(QStringLiteral("21:9")), QJsonValue(1)}) {
        QJsonObject selection{{QStringLiteral("lock_aspect_ratio"), true}};
        if (!storedRatio.isUndefined()) {
            selection.insert(QStringLiteral("aspect_ratio"), storedRatio);
        }
        const QString legacyPath = temporary.filePath(QStringLiteral("legacy-aspect-ratio.json"));
        writeBytes(
            legacyPath,
            QJsonDocument(QJsonObject{
                              {QStringLiteral("storage"),
                               QJsonObject{{QStringLiteral("schema_version"),
                                            storage::ConfigurationStore::currentSchemaVersion()}}},
                              {QStringLiteral("screenshot_selection"), selection},
                          })
                .toJson());
        storage::ConfigurationStore legacy(legacyPath, true, true, 60000);
        require(legacy.value(ratioKey) == QStringLiteral("free") && legacy.value(lockKey).toBool(),
                "missing or invalid presets must preserve the legacy custom lock preference");
    }
}

void setLastModified(const QString& path, const QDateTime& when) {
    namespace fs = std::filesystem;
    const auto systemMoment =
        std::chrono::system_clock::time_point{std::chrono::milliseconds(when.toMSecsSinceEpoch())};
    const auto moment =
        fs::file_time_type::clock::now() + std::chrono::duration_cast<fs::file_time_type::duration>(
                                               systemMoment - std::chrono::system_clock::now());
    std::error_code error;
    fs::last_write_time(fs::path(path.toStdWString()), moment, error);
    require(!error, "failed to set test file timestamp");
}

QByteArray readBytes(const QString& path) {
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "failed to read test file");
    return file.readAll();
}

QJsonObject readObject(const QString& path) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(readBytes(path), &error);
    require(error.error == QJsonParseError::NoError && document.isObject(),
            "stored configuration is not valid JSON");
    return document.object();
}

storage::ApplicationStorage& initialize(const QString& executableDirectory,
                                        const QString& appDataDirectory,
                                        int debounceMilliseconds = 60000) {
    auto& applicationStorage = storage::ApplicationStorage::instance();
    static_cast<void>(applicationStorage.initialize(
        {executableDirectory, appDataDirectory, debounceMilliseconds}));
    return applicationStorage;
}

void autoSaveAfterExecutionSettingsMigrateAndPersist() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "auto-save settings require isolated storage");
    using storage::ExportTask;
    using storage::ExportTrigger;
    const auto copy = storage::exportTaskRow(ExportTrigger::ScreenshotCopy).key.toString();
    const auto scopedCopy = storage::exportTaskScopedKey(ExportTrigger::ScreenshotCopy);
    const auto pinned = storage::exportTaskRow(ExportTrigger::PinnedCopy).key.toString();
    const auto pin = storage::exportTaskRow(ExportTrigger::ScreenshotPin).key.toString();
    const QJsonArray save{QStringLiteral("auto_save")};
    const int schemaVersion = storage::ConfigurationSchema::currentVersion();
    require(schemaVersion > 10,
            "scoped tasks must trigger read-only storage in version 10 readers");
    const auto upgradePath = temporary.filePath(QStringLiteral("upgrade-export-tasks.json"));
    const QJsonObject oldVersion{{QStringLiteral("schema_version"), 10}};
    const QJsonArray mixed{QStringLiteral("auto_save"), QStringLiteral("pin_to_screen.normal")};
    const QJsonObject oldTasks{{QStringLiteral("screenshot_copy"), mixed}};
    writeBytes(upgradePath, QJsonDocument(QJsonObject{{QStringLiteral("storage"), oldVersion},
                                                      {QStringLiteral("export_tasks"), oldTasks}})
                                .toJson());
    {
        storage::ConfigurationStore store(upgradePath, true, true, 60000);
        require(store.value(copy) == save &&
                    store.value(scopedCopy) == QJsonArray{QStringLiteral("pin_to_screen.normal")} &&
                    store.flushNow().success,
                "upgrade separates scoped choices from the legacy export list");
        const auto saved = readObject(upgradePath);
        const auto tasks = saved.value(QStringLiteral("export_tasks")).toObject();
        require(saved.value(QStringLiteral("storage"))
                            .toObject()
                            .value(QStringLiteral("schema_version")) == schemaVersion &&
                    tasks.value(QStringLiteral("screenshot_copy")) == save &&
                    tasks.value(QStringLiteral("screenshot_copy_scoped")) ==
                        QJsonArray{QStringLiteral("pin_to_screen.normal")},
                "upgrading persists both task records and marks the new schema for older readers");
    }
    const QStringList legacyCopies{
        QStringLiteral("copy_screenshot"), QStringLiteral("copy_scrolling_screenshot"),
        QStringLiteral("capture_current_monitor"), QStringLiteral("capture_focused_window")};
    for (int scenario = 0; scenario < 8; ++scenario) {
        QJsonObject screenshot{{QStringLiteral("extension"), 42}};
        if (scenario < 4)
            screenshot.insert(QStringLiteral("auto_save_after_execution_actions"),
                              QJsonArray{legacyCopies.at(scenario)});
        else if (scenario == 4)
            screenshot.insert(QStringLiteral("auto_save_after_execution_actions"),
                              QJsonArray{QStringLiteral("copy_pinned_image")});
        else if (scenario == 5) {
            screenshot.insert(QStringLiteral("auto_save_after_execution_actions"),
                              QJsonArray{QStringLiteral("pin_to_screen")});
            screenshot.insert(QStringLiteral("copy_after_pinning_to_screen"), true);
        } else {
            screenshot.insert(QStringLiteral("auto_save_after_copy"), true);
        }
        QJsonObject document{
            {QStringLiteral("storage"), QJsonObject{{QStringLiteral("schema_version"), 7}}},
            {QStringLiteral("screenshot"), screenshot}};
        if (scenario == 7)
            document.insert(QStringLiteral("export_tasks"),
                            QJsonObject{{QStringLiteral("screenshot_copy"), QJsonArray{}}});
        const QString path =
            temporary.filePath(QString::number(scenario) + QStringLiteral(".json"));
        writeBytes(path, QJsonDocument(document).toJson());
        {
            storage::ConfigurationStore store(path, true, true, 60000);
            require(store.value(copy) == (scenario < 4 || scenario == 6 ? save : QJsonArray{}) &&
                        store.value(pinned) ==
                            (scenario == 4 || scenario >= 6 ? save : QJsonArray{}) &&
                        store.value(pin) == (scenario == 5
                                                 ? QJsonArray{QStringLiteral("copy_to_clipboard"),
                                                              QStringLiteral("auto_save")}
                                                 : QJsonArray{}) &&
                        store.flushNow().success,
                    "legacy scenarios merge onto independent rows and explicit rows win");
        }
        storage::ConfigurationStore reloaded(path, true, true, 60000);
        const auto disk = readObject(path).value(QStringLiteral("screenshot")).toObject();
        require(!reloaded.isDirty() && disk.value(QStringLiteral("extension")).toInt() == 42 &&
                    !disk.contains(QStringLiteral("auto_save_after_copy")) &&
                    !disk.contains(QStringLiteral("auto_save_after_execution_actions")) &&
                    !disk.contains(QStringLiteral("copy_after_pinning_to_screen")),
                "migration is durable, removes retired keys and preserves unknown fields");
    }
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    auto& appStorage = initialize(executable, temporary.filePath(QStringLiteral("data")));
    const storage::ScreenshotSettings settings;
    for (const auto& row : storage::exportTaskRows) {
        require(!settings.exportTasks(row.trigger) &&
                    settings.setExportTasks(row.trigger, row.allowed | ExportTask::Close) &&
                    settings.exportTasks(row.trigger) == row.allowed &&
                    settings.selectedExportTaskIds(row.trigger).contains(QStringLiteral("close")) ==
                        row.key.startsWith(u"export_tasks/pinned_"),
                "each action has an independent empty default and only pins can select Close");
    }
    require(!settings.exportTasks(ExportTrigger::ScreenshotSave,
                                  storage::ScreenshotType::FocusedWindow) &&
                settings.exportTasks(ExportTrigger::ScreenshotCopy,
                                     storage::ScreenshotType::CurrentMonitor) ==
                    storage::exportTaskRow(ExportTrigger::ScreenshotCopy).allowed,
            "all-types selections run only on the capture types covered by the row");
    require(appStorage.flushNow().success, "flush export tasks");
    appStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.filePath(QStringLiteral("data"))));
    for (const auto& row : storage::exportTaskRows)
        require(settings.exportTasks(row.trigger) == row.allowed &&
                    settings.setExportTasks(row.trigger, {}),
                "task selections survive reload and can be cleared");
    using storage::ScreenshotType;
    const auto trigger = ExportTrigger::ScreenshotCopy;
    const QStringList selected{
        QStringLiteral("auto_save.normal"), QStringLiteral("pin_to_screen.scrolling"),
        QStringLiteral("auto_save.focused_window"), QStringLiteral("pin_to_screen.focused_window"),
        QStringLiteral("auto_save.current_monitor")};
    require(settings.setSelectedExportTaskIds(trigger, selected) && appStorage.flushNow().success,
            "store independent copy options");
    appStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.filePath(QStringLiteral("data"))));
    require(settings.selectedExportTaskIds(trigger) == selected &&
                settings.exportTasks(trigger, ScreenshotType::Normal) == ExportTask::AutoSave &&
                settings.exportTasks(trigger, ScreenshotType::Scrolling) == ExportTask::Pin &&
                settings.exportTasks(trigger, ScreenshotType::FocusedWindow) ==
                    (ExportTask::AutoSave | ExportTask::Pin) &&
                settings.exportTasks(trigger, ScreenshotType::CurrentMonitor) ==
                    ExportTask::AutoSave,
            "reloaded copy options match each type independently");
    appStorage.shutdown();
}

void markerResolutionAndStatus() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create marker test directory");
    const auto storageCleanup =
        qScopeGuard([] { storage::ApplicationStorage::instance().shutdown(); });
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    const QString fallback = QDir(temporary.path()).filePath(QStringLiteral("fallback"));
    require(QDir().mkpath(executable), "failed to create executable directory");

    auto& missing = initialize(executable, fallback);
    require(missing.configurationDirectory() == QDir::cleanPath(fallback) &&
                missing.status().effectiveMode == storage::StorageMode::ApplicationData,
            "missing marker did not select application data storage");

    const QString marker = QDir(executable).filePath(QStringLiteral("__data_directory"));
    if (!snow_shot::app::distribution::isStoreManaged()) {
        const auto defaultExecutable =
            storage::ApplicationStorage::resolveDirectory({executable, {}, 60000});
        require(defaultExecutable.effectiveDirectory == QDir::cleanPath(executable) &&
                    defaultExecutable.paths.defaultDirectory == QDir::cleanPath(executable) &&
                    defaultExecutable.paths.deviceStateDirectory ==
                        QDir(executable).filePath(QStringLiteral(".snow-shot-device-state")) &&
                    defaultExecutable.mode == storage::StorageMode::Portable,
                "standalone startup without marker stores data in the executable directory");

        const QString blockingExe = QDir(temporary.path()).filePath(QStringLiteral("not-a-dir"));
        writeBytes(blockingExe, QByteArrayLiteral("file"));
        const auto unwritableExecutable =
            storage::ApplicationStorage::resolveDirectory({blockingExe, {}, 60000});
        require(unwritableExecutable.effectiveDirectory ==
                        QDir::cleanPath(
                            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)) &&
                    unwritableExecutable.mode == storage::StorageMode::ApplicationData &&
                    !unwritableExecutable.fallbackReason.isEmpty(),
                "unwritable executable directory falls back to application data");

        writeBytes(marker, QByteArrayLiteral("."));
        auto& sameDirPortable = initialize(executable, fallback);
        require(sameDirPortable.configurationDirectory() == QDir::cleanPath(executable) &&
                    sameDirPortable.deviceStateDirectory() ==
                        QDir(executable).filePath(QStringLiteral(".snow-shot-device-state")) &&
                    sameDirPortable.status().effectiveMode == storage::StorageMode::Portable,
                "dot marker selects the executable directory itself");
    }

    writeBytes(marker, QByteArrayLiteral("portable"));
    auto& portable = initialize(executable, fallback);
    if (snow_shot::app::distribution::isStoreManaged()) {
        require(
            portable.configurationDirectory() == QDir::cleanPath(fallback) &&
                portable.status().effectiveMode == storage::StorageMode::ApplicationData &&
                !QFileInfo::exists(QDir(executable).filePath(QStringLiteral("portable"))),
            "packaged storage ignores portable markers and preserves explicit writable fixtures");
        return;
    }
    require(portable.configurationDirectory() ==
                    QDir(executable).filePath(QStringLiteral("portable")) &&
                portable.status().effectiveMode == storage::StorageMode::Portable,
            "relative marker did not select portable storage");

    const QString blocking = QDir(temporary.path()).filePath(QStringLiteral("file-target"));
    writeBytes(blocking, QByteArrayLiteral("file"));
    writeBytes(marker, blocking.toUtf8());
    auto& fallbackStorage = initialize(executable, fallback);
    require(fallbackStorage.configurationDirectory() == QDir::cleanPath(fallback) &&
                !fallbackStorage.status().fallbackReason.isEmpty(),
            "unwritable portable target did not report fallback");
}

void portableSystemIntegrationDefaults() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "portable defaults require isolated storage");
    const auto cleanup = qScopeGuard([] { storage::ApplicationStorage::instance().shutdown(); });
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    const QString fallback = temporary.filePath(QStringLiteral("app-data"));
    const QString enabledKey = QStringLiteral("system/auto_start_at_boot");
    const QString menuKey = QStringLiteral("system/context_menu_mode");
    auto& appStorage = initialize(executable, fallback);
    require(storage::SystemSettings().autoStartAtBoot() ==
                    storage::ConfigurationSchema::defaultValue(enabledKey).toBool() &&
                appStorage.configuration().value(menuKey) == QStringLiteral("image_files"),
            "application data storage keeps the standard integration defaults");
    require(QDir().mkpath(executable), "create a portable executable directory");
    writeBytes(QDir(executable).filePath(snow_shot::app::edition::portableMarkerName()),
               QByteArrayLiteral("portable"));
    static_cast<void>(initialize(executable, fallback));
    if (snow_shot::app::distribution::isStoreManaged()) {
        require(appStorage.status().effectiveMode == storage::StorageMode::ApplicationData &&
                    storage::SystemSettings().autoStartAtBoot() &&
                    appStorage.configuration().value(menuKey) == QStringLiteral("image_files"),
                "Store distribution ignores portable defaults");
        return;
    }
    const auto integrationsDisabled = [&] {
        return !storage::SystemSettings().autoStartAtBoot() &&
               appStorage.configuration().value(menuKey) == QStringLiteral("disabled");
    };
    require(appStorage.status().effectiveMode == storage::StorageMode::Portable &&
                integrationsDisabled() && appStorage.flushNow().success,
            "fresh portable storage disables auto-start and the Windows context menu");
    const QString path =
        QDir(appStorage.configurationDirectory()).filePath(QStringLiteral("config.json"));
    {
        storage::ConfigurationStore persisted(path, true, true, 60000);
        require(!persisted.value(enabledKey).toBool() &&
                    persisted.value(menuKey) == QStringLiteral("disabled"),
                "portable defaults are persisted as disabled preferences");
    }
    require(appStorage.configuration().setValues(
                {{enabledKey, true}, {menuKey, QStringLiteral("image_files")}}) &&
                appStorage.flushNow().success,
            "portable users can explicitly enable both integrations");
    static_cast<void>(initialize(executable, fallback));
    require(storage::SystemSettings().autoStartAtBoot() &&
                appStorage.configuration().value(menuKey) == QStringLiteral("image_files"),
            "portable reload preserves explicitly enabled integrations");
    require(appStorage.configuration().applySnapshot({}) && integrationsDisabled(),
            "an empty configuration import restores portable integration defaults");
    require(appStorage.configuration().setValues(
                {{enabledKey, false}, {menuKey, QStringLiteral("disabled")}}) &&
                appStorage.flushNow().success,
            "portable users can save disabled integrations");
    static_cast<void>(initialize(executable, fallback));
    require(integrationsDisabled(), "portable reload preserves explicitly disabled integrations");

    appStorage.shutdown();
    const QJsonObject version{
        {QStringLiteral("schema_version"), storage::ConfigurationSchema::currentVersion()}};
    for (const QJsonObject& system :
         {QJsonObject{}, QJsonObject{{QStringLiteral("auto_start_at_boot"), QStringLiteral("bad")},
                                     {QStringLiteral("context_menu_mode"), true}}}) {
        writeBytes(path, QJsonDocument(QJsonObject{{QStringLiteral("storage"), version},
                                                   {QStringLiteral("system"), system}})
                             .toJson());
        static_cast<void>(initialize(executable, fallback));
        require(integrationsDisabled(),
                "missing and invalid portable preferences recover disabled defaults");
        appStorage.shutdown();
    }
    writeBytes(path, QByteArrayLiteral("malformed"));
    static_cast<void>(initialize(executable, fallback));
    require(integrationsDisabled(), "corrupt portable configuration recovers disabled defaults");
}

void distributionStoragePaths() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "distribution storage checks require an isolated fixture");
    const bool hadLocalData = qEnvironmentVariableIsSet("LOCALAPPDATA");
    const QByteArray previousLocalData = qgetenv("LOCALAPPDATA");
    const auto restoreEnvironment = qScopeGuard([&] {
        storage::ApplicationStorage::instance().shutdown();
        if (hadLocalData)
            qputenv("LOCALAPPDATA", previousLocalData);
        else
            qunsetenv("LOCALAPPDATA");
    });
    const QString executable = temporary.filePath(QStringLiteral("package-1.0-x64/bin"));
    const QString updatedExecutable = temporary.filePath(QStringLiteral("package-2.0-arm64/bin"));
    const QString explicitData = temporary.filePath(QStringLiteral("explicit-data"));
    const QString localData = temporary.filePath(QStringLiteral("local-app-data"));
    require(qputenv("LOCALAPPDATA", localData.toUtf8()), "set fixture local application data");
    const auto explicitSelection =
        storage::ApplicationStorage::resolveDirectory({executable, explicitData, 60000});
    require(explicitSelection.effectiveDirectory == explicitData &&
                explicitSelection.mode == storage::StorageMode::ApplicationData,
            "both distributions must preserve an explicitly supplied writable test directory");
    if (!snow_shot::app::distribution::isStoreManaged()) {
        require(snow_shot::app::distribution::writableDataDirectory().isEmpty() &&
                    snow_shot::app::distribution::installationIdentity().isEmpty(),
                "standalone storage retains its native application-data and marker policy");
        return;
    }
    const QString family = snow_shot::app::distribution::packageFamilyName();
    const QString expected =
        QDir(localData).filePath(QStringLiteral("Packages/%1/LocalState").arg(family));
    require(
        !family.isEmpty() && snow_shot::app::distribution::writableDataDirectory() == expected &&
            expected != QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) &&
            expected != explicitData,
        "Store data must use its package family LocalState and remain separate from native data");
    require(QDir().mkpath(executable), "create package directory for a portable-marker fixture");
    writeBytes(QDir(executable).filePath(QStringLiteral("__data_directory")),
               QByteArrayLiteral("portable"));
    const auto selected = storage::ApplicationStorage::resolveDirectory({executable, {}, 60000});
    const auto updated =
        storage::ApplicationStorage::resolveDirectory({updatedExecutable, {}, 60000});
    require(selected.effectiveDirectory == expected && updated.effectiveDirectory == expected &&
                selected.mode == storage::StorageMode::ApplicationData &&
                !QFileInfo::exists(QDir(executable).filePath(QStringLiteral("portable"))),
            "package updates and portable markers cannot redirect Store data");
    auto& appStorage = storage::ApplicationStorage::instance();
    require(appStorage.initialize({executable, {}, 60000}).success &&
                appStorage.configurationDirectory() == expected,
            "default Store initialization must open the selected LocalState directory");
    appStorage.shutdown();
    require(qunsetenv("LOCALAPPDATA"), "remove fixture local application data");
    const auto unavailable = storage::ApplicationStorage::resolveDirectory({executable, {}, 60000});
    require(snow_shot::app::distribution::writableDataDirectory().isEmpty() &&
                unavailable.requestedDirectory.isEmpty() &&
                unavailable.effectiveDirectory.isEmpty() &&
                unavailable.mode == storage::StorageMode::Degraded &&
                !unavailable.fallbackReason.isEmpty(),
            "missing Store local application data must fail closed without a relative fallback");
    require(storage::ApplicationStorage::resolveDirectory({executable, explicitData, 60000})
                    .effectiveDirectory == explicitData,
            "explicit writable fixtures remain usable when the Store environment is unavailable");
}

void defaultsAndTypedRoundTrip() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create defaults directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(store.isDirty() && store.flushNow().success,
            "default configuration was not materialized");
    const QJsonObject root = readObject(config);
    require(root == storage::ConfigurationSchema::completeDefaultDocument(),
            "materialized defaults must exactly match the complete schema document");
    const QJsonObject screenshotUi = root.value(QStringLiteral("screenshot_ui")).toObject();
    const QJsonObject toolbarLayout = root.value(QStringLiteral("screenshot_toolbar"))
                                          .toObject()
                                          .value(QStringLiteral("layout"))
                                          .toObject();
    const QJsonObject tray = root.value(QStringLiteral("tray")).toObject();
    require(root.value(QStringLiteral("storage"))
                        .toObject()
                        .value(QStringLiteral("schema_version"))
                        .toInt() == storage::ConfigurationSchema::currentVersion() &&
                root.value(QStringLiteral("screenshot_selection"))
                        .toObject()
                        .value(QStringLiteral("smart_selection")) ==
                    QStringLiteral("window_sub_element") &&
                screenshotUi.value(QStringLiteral("selection_transition_animation")).toInt() ==
                    32 &&
                screenshotUi.value(QStringLiteral("selection_border_color")).toString() ==
                    QStringLiteral("#4096FFFF") &&
                screenshotUi.value(QStringLiteral("selection_mask_color")).toString() ==
                    QStringLiteral("#00000080") &&
                screenshotUi.value(QStringLiteral("shortcut_hint_opacity")).toInt() == 100 &&
                toolbarLayout.size() == 2 &&
                toolbarLayout.value(QStringLiteral("hidden")).toArray().isEmpty() &&
                tray.value(QStringLiteral("enabled")).toBool() &&
                tray.value(QStringLiteral("icon")).toString() == QStringLiteral("default") &&
                tray.value(QStringLiteral("custom_icon")).toString().isEmpty(),
            "schema defaults are incomplete");
    require(readBytes(config).endsWith('\n'), "configuration has no final newline");

    require(
        store.setValues({
            {QStringLiteral("interface/theme_mode"), QStringLiteral("DARK")},
            {QStringLiteral("interface/language"), QStringLiteral("zh-CN")},
            {QStringLiteral("screenshot_selection/smart_selection"), QStringLiteral("disabled")},
            {QStringLiteral("screenshot_ui/selection_mask_color"), QStringLiteral(" #12ab34cd ")},
            {QStringLiteral("screenshot_ui/shortcut_hint_opacity"), 42},
            {QStringLiteral("tray/icon"), QStringLiteral("snow-dark")},
        }) &&
            store.flushNow().success,
        "typed configuration mutation failed");
    storage::ConfigurationStore reloaded(config, true, true, 60000);
    require(
        reloaded.value(QStringLiteral("interface/theme_mode")).toString() ==
                QStringLiteral("dark") &&
            reloaded.value(QStringLiteral("interface/language")).toString() ==
                QStringLiteral("zh_CN") &&
            reloaded.value(QStringLiteral("screenshot/compression_level")).toString() ==
                QStringLiteral("medium") &&
            reloaded.value(QStringLiteral("screenshot_selection/smart_selection")) ==
                QStringLiteral("disabled") &&
            reloaded.value(QStringLiteral("screenshot_ui/selection_mask_color")).toString() ==
                QStringLiteral("#12AB34CD") &&
            reloaded.value(QStringLiteral("screenshot_ui/shortcut_hint_opacity")).toInt() == 42 &&
            reloaded.value(QStringLiteral("tray/icon")).toString() == QStringLiteral("snow-dark"),
        "typed values did not normalize and round-trip");
}

void colorPickerDisplayModesRoundTrip() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "picker settings require isolated storage");
    const QString key = QStringLiteral("screenshot_ui/color_picker_display_mode");
    const QString group = QStringLiteral("screenshot_ui");
    const QString field = QStringLiteral("color_picker_display_mode");
    require(storage::ConfigurationSchema::defaultValue(key) ==
                QStringLiteral("hide_outside_selection"),
            "fresh profiles must retain the original selection-based default");
    for (const auto& mode :
         {QStringLiteral("hide_outside_selection"), QStringLiteral("always_show"),
          QStringLiteral("always_hide"), QStringLiteral("follow_guide_visibility")}) {
        const auto path = temporary.filePath(mode + QStringLiteral(".json"));
        auto root = storage::ConfigurationSchema::completeDefaultDocument();
        auto ui = root.value(group).toObject();
        ui.insert(field, mode);
        root.insert(group, ui);
        writeBytes(path, QJsonDocument(root).toJson());
        storage::ConfigurationStore store(path, true, true, 60000);
        require(store.value(key) == mode && !store.isDirty(),
                "loading a valid picker choice must preserve it without rewriting the profile");
        const auto archive = path + QStringLiteral(".zip");
        require(storage::ConfigurationArchive::write(archive, {{key, mode}},
                                                     storage::ConfigurationSchema::currentVersion())
                    .isEmpty(),
                "write a picker configuration archive");
        const auto imported = storage::ConfigurationArchive::read(archive);
        require(imported.isValid() && imported.values.value(key) == mode &&
                    imported.explicitlyImported.contains(key),
                "archives must preserve each picker choice");
    }
}

void selectionTransitionAnimationMigratesAndPersists() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "selection animation requires isolated storage");
    const QString key = QStringLiteral("screenshot_ui/selection_transition_animation");
    require(storage::ConfigurationSchema::defaultValue(key) == QJsonValue(32),
            "selection animation must default to Soft");
    for (const int value : {0, 32, 72}) {
        const auto normalized = storage::ConfigurationSchema::normalize(key, value);
        require(normalized.valid && !normalized.changed && normalized.value == QJsonValue(value),
                "all three animation values must be canonical integers");
    }
    for (const QJsonValue& invalid :
         {QJsonValue(-1), QJsonValue(42), QJsonValue(72.5), QJsonValue(QStringLiteral("Fast")),
          QJsonValue(QJsonValue::Null)}) {
        require(!storage::ConfigurationSchema::normalize(key, invalid).valid,
                "unsupported animation values must be rejected");
    }
    const QString path = temporary.filePath(QStringLiteral("config.json"));
    for (const bool enabled : {false, true}) {
        QJsonObject root = storage::ConfigurationSchema::completeDefaultDocument();
        auto screenshotUi = root.value(QStringLiteral("screenshot_ui")).toObject();
        screenshotUi.insert(QStringLiteral("selection_transition_animation"), enabled);
        root.insert(QStringLiteral("screenshot_ui"), screenshotUi);
        writeBytes(path, QJsonDocument(root).toJson());
        const int expected = enabled ? 32 : 0;
        {
            storage::ConfigurationStore migrated(path, true, true, 60000);
            require(migrated.value(key) == QJsonValue(expected) && migrated.isDirty() &&
                        migrated.flushNow().success,
                    "legacy animation switches must migrate On to Soft and Off to Disabled");
        }
        require(readObject(path)
                        .value(QStringLiteral("screenshot_ui"))
                        .toObject()
                        .value(QStringLiteral("selection_transition_animation")) ==
                    QJsonValue(expected),
                "legacy animation migration must write the canonical integer to disk");
        storage::ConfigurationStore reloaded(path, true, true, 60000);
        require(reloaded.value(key) == QJsonValue(expected) && !reloaded.isDirty(),
                "animation migration must be idempotent across reloads");
    }
    writeBytes(path, QJsonDocument(
                         QJsonObject{
                             {QStringLiteral("screenshot_ui"),
                              QJsonObject{{QStringLiteral("selection_transition_animation"), 42}}}})
                         .toJson());
    storage::ConfigurationStore repaired(path, true, true, 60000);
    require(repaired.value(key) == QJsonValue(32),
            "unsupported stored animation values must recover to Soft");
}

void saveFormatSchemaSupportsTiff() {
    const QStringList formats{
        QStringLiteral("png"),  QStringLiteral("jpeg"), QStringLiteral("bmp"),
        QStringLiteral("webp"), QStringLiteral("jxl"),  QStringLiteral("avif"),
        QStringLiteral("tiff"), QStringLiteral("pdf"),
    };
    for (const QString& key : {QStringLiteral("screenshot/image_format"),
                               QStringLiteral("screenshot/last_manual_save_format")}) {
        const auto* entry = storage::ConfigurationSchema::entry(key);
        require(entry && entry->allowedStringValues == formats &&
                    entry->defaultValue == QStringLiteral("png"),
                "save formats must add TIFF while preserving existing formats and PNG defaults");
        for (const QString& format : formats) {
            const auto normalized = storage::ConfigurationSchema::normalize(key, format);
            require(normalized.valid && !normalized.changed && normalized.value == format,
                    "canonical save formats must survive configuration normalization");
        }
        require(!storage::ConfigurationSchema::normalize(key, QStringLiteral("unsupported")).valid,
                "save format settings must reject unsupported values");
    }
    const auto repairedManualOptions = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot/manual_save_format_options"),
        QJsonObject{
            {QStringLiteral("png"),
             QJsonObject{{QStringLiteral("quality"), 41},
                         {QStringLiteral("compression_level"), QStringLiteral("medium")},
                         {QStringLiteral("unknown"), true}}},
            {QStringLiteral("jpeg"),
             QJsonObject{{QStringLiteral("quality"), -4},
                         {QStringLiteral("compression_level"), QStringLiteral("high")}}},
            {QStringLiteral("webp"),
             QJsonObject{{QStringLiteral("quality"), 140},
                         {QStringLiteral("compression_level"), QStringLiteral("invalid")}}},
            {QStringLiteral("jxl"), QStringLiteral("malformed")},
            {QStringLiteral("avif"),
             QJsonObject{{QStringLiteral("quality"), 55.5},
                         {QStringLiteral("compression_level"), QStringLiteral("high")}}},
            {QStringLiteral("tiff"),
             QJsonObject{{QStringLiteral("quality"), 41},
                         {QStringLiteral("compression_level"), QStringLiteral("low")}}},
            {QStringLiteral("pdf"), QJsonObject{{QStringLiteral("quality"), 0}}},
            {QStringLiteral("unsupported"), QJsonObject{{QStringLiteral("quality"), 75}}},
        });
    const QJsonObject expectedManualOptions{
        {QStringLiteral("png"),
         QJsonObject{{QStringLiteral("compression_level"), QStringLiteral("medium")}}},
        {QStringLiteral("jpeg"), QJsonObject{{QStringLiteral("quality"), 0}}},
        {QStringLiteral("webp"), QJsonObject{{QStringLiteral("quality"), 100}}},
        {QStringLiteral("avif"),
         QJsonObject{{QStringLiteral("compression_level"), QStringLiteral("high")}}},
        {QStringLiteral("tiff"),
         QJsonObject{{QStringLiteral("compression_level"), QStringLiteral("low")}}},
        {QStringLiteral("pdf"), QJsonObject{{QStringLiteral("quality"), 0}}},
    };
    require(repairedManualOptions.valid && repairedManualOptions.changed &&
                repairedManualOptions.value.toObject() == expectedManualOptions &&
                !storage::ConfigurationSchema::normalize(
                     QStringLiteral("screenshot/manual_save_format_options"), QJsonArray{})
                     .valid,
            "manual-save format options must clamp supported values and remove malformed fields");
    for (const int quality : {0, 1, 99, 100}) {
        require(storage::ConfigurationSchema::normalize(QStringLiteral("screenshot/image_quality"),
                                                        quality)
                    .valid,
                "image quality boundaries must be accepted");
    }
    for (const int quality : {-1, 101}) {
        require(!storage::ConfigurationSchema::normalize(QStringLiteral("screenshot/image_quality"),
                                                         quality)
                     .valid,
                "out-of-range image quality must be rejected");
    }
}

void settingsSchemaDefaultsAndValidationAreComplete() {
    saveFormatSchemaSupportsTiff();
    const auto defaultValue = [](const char* key) {
        return storage::ConfigurationSchema::defaultValue(QString::fromLatin1(key));
    };
    require(
#ifdef Q_OS_MACOS
        !defaultValue("system/auto_start_at_boot").toBool() &&
#else
        defaultValue("system/auto_start_at_boot").toBool() &&
#endif
            defaultValue("text_recognition/save_recognition_result_as_image").toBool() &&
            defaultValue("text_recognition/show_original_image_preview").toBool() &&
            !defaultValue("text_recognition/show_text_highlighting").toBool() &&
            defaultValue("screenshot/double_click_action").toString() == QStringLiteral("copy") &&
            defaultValue("screenshot/middle_mouse_button_action").toString() ==
                QStringLiteral("pin") &&
            defaultValue("screenshot/selection_resize_mode").toString() ==
                QStringLiteral("follow_mouse_movement") &&
            defaultValue("screenshot/compression_level").toString() == QStringLiteral("medium") &&
            defaultValue("screenshot/image_quality").toInt() == 100 &&
            defaultValue("screenshot_ui/area_type_hint_enabled").toBool() &&
            defaultValue("screenshot_ui/shortcut_hint_opacity").toInt() == 100 &&
            defaultValue("screenshot_toolbar/layout")
                .toObject()
                .contains(QStringLiteral("positions")) &&
            defaultValue("screen_recording/output_format").toString() == QStringLiteral("mp4") &&
            defaultValue("screen_recording/area_history").toArray().isEmpty() &&
            defaultValue("tray/icon").toString() == QStringLiteral("default") &&
            defaultValue("tray/dark_icon").toString() == QStringLiteral("inherit") &&
            defaultValue("pinned_history/enabled").toBool() &&
            !defaultValue("pinned_history/keep_permanently").toBool() &&
            !storage::ConfigurationSchema::contains(QStringLiteral("updates/mode")) &&
            !storage::ConfigurationSchema::contains(QStringLiteral("updates/system_proxy")) &&
            !storage::ConfigurationSchema::contains(
                QStringLiteral("capture_history/retention_days")) &&
            !storage::ConfigurationSchema::contains(QStringLiteral("screenshot/ui_scale")) &&
            !storage::ConfigurationSchema::contains(
                QStringLiteral("global_mouse/screenshot_copy")) &&
            !storage::ConfigurationSchema::contains(QStringLiteral("radial_menu/enabled")) &&
            !storage::ConfigurationSchema::contains(
                QStringLiteral("screenshot_translation/target_language")) &&
            !storage::ConfigurationSchema::contains(QStringLiteral("image_editing/enabled")) &&
            !storage::ConfigurationSchema::contains(QStringLiteral("screen_recording/encoder")) &&
            !storage::ConfigurationSchema::contains(
                QStringLiteral("screen_recording/encoding_preset")),
        "retained schema defaults are incomplete or removed settings leaked back");

    for (const auto& entry : storage::ConfigurationSchema::entries()) {
        require(storage::ConfigurationSchema::normalize(entry.key, entry.defaultValue).valid,
                "every schema default must normalize cleanly");
        if (entry.valueKind == storage::ConfigurationValueKind::String &&
            !entry.allowedStringValues.isEmpty()) {
            for (const QString& allowed : entry.allowedStringValues) {
                if (!storage::ConfigurationSchema::normalize(entry.key, allowed).valid) {
                    std::cerr << "invalid advertised select value: " << entry.key.toStdString()
                              << " = " << allowed.toStdString() << '\n';
                    std::exit(1);
                }
            }
            if (storage::ConfigurationSchema::normalize(entry.key,
                                                        QStringLiteral("unsupported-value"))
                    .valid) {
                std::cerr << "select accepted unsupported value: " << entry.key.toStdString()
                          << '\n';
                std::exit(1);
            }
        }
        if (entry.integerRange.has_value()) {
            const auto range = *entry.integerRange;
            require(storage::ConfigurationSchema::normalize(entry.key, range.minimum).valid &&
                        storage::ConfigurationSchema::normalize(entry.key, range.maximum).valid,
                    "schema integer boundaries must be accepted");
            if (range.minimum > std::numeric_limits<int>::min()) {
                const auto below =
                    storage::ConfigurationSchema::normalize(entry.key, range.minimum - 1);
                if (below.valid && below.value.toInt() < range.minimum) {
                    std::cerr << "schema retained integer below minimum: "
                              << entry.key.toStdString() << '\n';
                    std::exit(1);
                }
            }
            if (range.maximum < std::numeric_limits<int>::max()) {
                const auto above =
                    storage::ConfigurationSchema::normalize(entry.key, range.maximum + 1);
                if (above.valid && above.value.toInt() > range.maximum) {
                    std::cerr << "schema retained integer above maximum: "
                              << entry.key.toStdString() << '\n';
                    std::exit(1);
                }
            }
        }
    }

    const auto shortcutDefault = [](const char* key) {
        return storage::ConfigurationSchema::defaultValue(QString::fromLatin1(key)).toArray();
    };
    require(shortcutDefault("screenshot_shortcuts/save_as_file") ==
                    structuredShortcuts(QJsonArray{QStringLiteral("Ctrl+S")}) &&
                shortcutDefault("screenshot_shortcuts/quick_save") ==
                    structuredShortcuts(QJsonArray{QStringLiteral("Ctrl+Shift+S")}) &&
                shortcutDefault("screenshot_shortcuts/qr_code_recognition") ==
                    structuredShortcuts(QJsonArray{QStringLiteral("Ctrl+Q")}) &&
                shortcutDefault("pin_to_screen_shortcuts/copy_to_clipboard") ==
                    structuredShortcuts(QJsonArray{QStringLiteral("Ctrl+C")}) &&
                shortcutDefault("drawing_shortcuts/shape") ==
                    structuredShortcuts(QJsonArray{QStringLiteral("1")}),
            "retained shortcut defaults must remain stable");
}

void screenshotUiSchemaRepairsStructuredValues() {
    require(!storage::ConfigurationSchema::normalize(
                 QStringLiteral("screenshot_toolbar/last_drawing_tool"), QStringLiteral("undo"))
                 .valid,
            "history actions must not become remembered drawing tools");
    const QJsonObject defaultActionLayout =
        storage::ConfigurationSchema::defaultValue(
            QStringLiteral("screenshot_toolbar/action_tools_layout"))
            .toObject();
    require(
        defaultActionLayout ==
            QJsonObject{
                {QStringLiteral("positions"),
                 QJsonArray{
                     QJsonArray{QStringLiteral("barcode-recognition")},
                     QJsonArray{QStringLiteral("record-screen")},
                     QJsonArray{QStringLiteral("pin-window-to-screen"),
                                QStringLiteral("pin-to-screen")},
                     QJsonArray{QStringLiteral("text-recognition")},
                     QJsonArray{QStringLiteral("scrolling-screenshot")},
                     QJsonArray{
#ifdef Q_OS_MACOS
                         QStringLiteral("airdrop"),
#endif
                         QStringLiteral("print"), QStringLiteral("quick-save"),
                         QStringLiteral("save-as-file")},
                     QJsonArray{QStringLiteral("separator")},
                     QJsonArray{QStringLiteral("cancel")},
                     QJsonArray{QStringLiteral("copy")},
                 }},
                {QStringLiteral("hidden"), QJsonArray{}},
            },
        "default action toolbar keeps only local capture, OCR, recording, save, and pin actions");

    const auto validColor = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_ui/cursor_guide_line_color"), QStringLiteral("#abcdef80"));
    require(validColor.valid && validColor.changed &&
                validColor.value.toString() == QStringLiteral("#ABCDEF80"),
            "RGBA colors were not normalized canonically");
    const auto savedTransparentColor = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_ui/cursor_guide_line_color"), QStringLiteral("#00000000"));
    require(savedTransparentColor.valid && !savedTransparentColor.changed &&
                savedTransparentColor.value.toString() == QStringLiteral("#00000000"),
            "existing transparent guide colors must remain valid after default changes");
    require(!storage::ConfigurationSchema::normalize(
                 QStringLiteral("screenshot_ui/cursor_guide_line_color"), QStringLiteral("#ABCDEF"))
                 .valid,
            "RGBA color schema accepted an incomplete value");

    const QJsonObject malformedLayout{
        {QStringLiteral("positions"),
         QJsonArray{
             QJsonArray{QStringLiteral("watermark"), QStringLiteral("shape"),
                        QStringLiteral("unknown"), QStringLiteral("watermark")},
             QJsonArray{QStringLiteral("line"), QStringLiteral("shape")},
             QStringLiteral("not-a-position"),
             QJsonArray{QStringLiteral("unknown-highlight"), QStringLiteral("unknown-pen")},
         }},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("shape"), QStringLiteral("arrow"), QStringLiteral("free-draw"),
                    QStringLiteral("unknown-highlight"), QStringLiteral("arrow")}},
    };
    const auto normalized = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/layout"), malformedLayout);
    const QJsonObject layout = normalized.value.toObject();
    const QJsonArray positions = layout.value(QStringLiteral("positions")).toArray();
    require(
        normalized.valid && normalized.changed && layout.size() == 2 &&
            positions ==
                QJsonArray{
                    QJsonArray{QStringLiteral("select")},
                    QJsonArray{QStringLiteral("select-separator")},
                    QJsonArray{QStringLiteral("watermark"), QStringLiteral("shape")},
                    QJsonArray{QStringLiteral("line")},
                    QJsonArray{QStringLiteral("magnifier")},
                    QJsonArray{QStringLiteral("bracket"), QStringLiteral("angle"),
                               QStringLiteral("distance")},
                    QJsonArray{QStringLiteral("spotlight"), QStringLiteral("highlighter")},
                    QJsonArray{QStringLiteral("text")},
                    QJsonArray{QStringLiteral("speech-bubble"), QStringLiteral("serial-number")},
                    QJsonArray{QStringLiteral("filter")},
                    QJsonArray{QStringLiteral("eraser")},
                    QJsonArray{QStringLiteral("separator")},
                    QJsonArray{QStringLiteral("undo")},
                    QJsonArray{QStringLiteral("redo")},
                } &&
            layout.value(QStringLiteral("hidden")).toArray() ==
                QJsonArray{QStringLiteral("arrow"), QStringLiteral("free-draw")},
        "toolbar layout normalization did not preserve hidden nested membership");

    const QJsonObject invalidSeparatorLayout{
        {QStringLiteral("positions"),
         QJsonArray{QJsonArray{QStringLiteral("shape"), QStringLiteral("separator"),
                               QStringLiteral("undo"), QStringLiteral("redo")},
                    QJsonArray{}}},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("select"), QStringLiteral("select-separator")}}};
    const auto separated = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/layout"), invalidSeparatorLayout);
    const QJsonArray separatedPositions =
        separated.value.toObject().value(QStringLiteral("positions")).toArray();
    require(separated.valid && separated.changed && separatedPositions.size() >= 4 &&
                separatedPositions.at(0).toArray() == QJsonArray{QStringLiteral("shape")} &&
                separatedPositions.at(1).toArray() == QJsonArray{QStringLiteral("magnifier")} &&
                separatedPositions.at(2).toArray() == QJsonArray{QStringLiteral("separator")} &&
                separatedPositions.at(3).toArray() ==
                    QJsonArray{QStringLiteral("undo"), QStringLiteral("redo")},
            "separator must normalize into its own drawing toolbar position");
    QJsonObject selectSeparatorLayout = invalidSeparatorLayout;
    selectSeparatorLayout.insert(
        QStringLiteral("positions"),
        QJsonArray{QJsonArray{QStringLiteral("shape"), QStringLiteral("select-separator"),
                              QStringLiteral("select"), QStringLiteral("separator"),
                              QStringLiteral("undo")},
                   QJsonArray{}});
    selectSeparatorLayout.insert(QStringLiteral("hidden"), QJsonArray{});
    const auto selectSeparated = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/layout"), selectSeparatorLayout);
    const auto selectPositions =
        selectSeparated.value.toObject().value(QStringLiteral("positions")).toArray();
    require(selectSeparated.valid && selectPositions.at(0) == QJsonArray{QStringLiteral("shape")} &&
                selectPositions.at(1) == QJsonArray{QStringLiteral("select-separator")} &&
                selectPositions.at(2) == QJsonArray{QStringLiteral("select")} &&
                selectPositions.at(3) == QJsonArray{QStringLiteral("magnifier")} &&
                selectPositions.at(4) == QJsonArray{QStringLiteral("separator")} &&
                selectPositions.at(5) == QJsonArray{QStringLiteral("undo")} &&
                !storage::ConfigurationSchema::normalize(
                     QStringLiteral("screenshot_toolbar/layout"), selectSeparated.value)
                     .changed,
            "both separators must split stacks without moving Select and normalize idempotently");
    const QJsonObject hiddenSeparatorLayout{
        {QStringLiteral("positions"),
         QJsonArray{QJsonArray{QStringLiteral("shape")}, QJsonArray{}}},
        {QStringLiteral("hidden"), QJsonArray{QStringLiteral("separator")}}};
    const auto hiddenSeparator = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/layout"), hiddenSeparatorLayout);
    require(hiddenSeparator.valid &&
                hiddenSeparator.value.toObject().value(QStringLiteral("hidden")).toArray() ==
                    QJsonArray{QStringLiteral("separator")} &&
                !hiddenSeparator.value.toObject()
                     .value(QStringLiteral("positions"))
                     .toArray()
                     .contains(QJsonArray{QStringLiteral("separator")}),
            "a hidden separator must stay hidden during legacy layout upgrade");

    const QJsonObject malformedActionLayout{
        {QStringLiteral("positions"),
         QJsonArray{
             QJsonArray{QStringLiteral("save-as-file"), QStringLiteral("table-recognition"),
                        QStringLiteral("save-as-file"), QStringLiteral("unknown")},
             QStringLiteral("not-a-position"),
             QJsonArray{QStringLiteral("record-screen"), QStringLiteral("table-recognition")},
         }},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("table-recognition"), QStringLiteral("barcode-recognition"),
                    QStringLiteral("text-recognition"), QStringLiteral("barcode-recognition"),
                    QStringLiteral("unknown")}},
    };
    const auto normalizedActions = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/action_tools_layout"), malformedActionLayout);
    const QJsonObject actionLayout = normalizedActions.value.toObject();
    require(normalizedActions.valid && normalizedActions.changed && actionLayout.size() == 2 &&
                actionLayout.value(QStringLiteral("positions")).toArray() ==
                    QJsonArray{
                        QJsonArray{
#ifdef Q_OS_MACOS
                            QStringLiteral("airdrop"),
#endif
                            QStringLiteral("print"), QStringLiteral("quick-save"),
                            QStringLiteral("save-as-file")},
                        QJsonArray{QStringLiteral("record-screen")},
                        QJsonArray{QStringLiteral("pin-window-to-screen"),
                                   QStringLiteral("pin-to-screen")},
                        QJsonArray{QStringLiteral("scrolling-screenshot")},
                        QJsonArray{QStringLiteral("separator")},
                        QJsonArray{QStringLiteral("cancel")},
                        QJsonArray{QStringLiteral("copy")},
                    } &&
                actionLayout.value(QStringLiteral("hidden")).toArray() ==
                    QJsonArray{QStringLiteral("barcode-recognition"),
                               QStringLiteral("text-recognition")},
            "action toolbar normalization must drop removed tools and append retained defaults");

    const QJsonObject allHiddenActionLayout{
        {QStringLiteral("positions"), QJsonArray{}},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("barcode-recognition"), QStringLiteral("record-screen"),
                    QStringLiteral("pin-window-to-screen"), QStringLiteral("pin-to-screen"),
                    QStringLiteral("text-recognition"), QStringLiteral("scrolling-screenshot"),
#ifdef Q_OS_MACOS
                    QStringLiteral("airdrop"),
#endif
                    QStringLiteral("print"), QStringLiteral("quick-save"),
                    QStringLiteral("save-as-file"), QStringLiteral("separator"),
                    QStringLiteral("cancel"), QStringLiteral("copy")}},
    };
    const auto normalizedAllHidden = storage::ConfigurationSchema::normalize(
        QStringLiteral("screenshot_toolbar/action_tools_layout"), allHiddenActionLayout);
    require(normalizedAllHidden.valid && !normalizedAllHidden.changed &&
                normalizedAllHidden.value.toObject() == allHiddenActionLayout,
            "an all-hidden action toolbar layout must remain valid without restoring tools");

    const QString actionKey = QStringLiteral("screenshot_toolbar/action_tools_layout");
    const auto defaultActions = storage::ConfigurationSchema::defaultValue(actionKey).toObject();
    auto legacyPositions = defaultActions.value(QStringLiteral("positions")).toArray();
    for (int index = 0; index < 3; ++index) {
        legacyPositions.removeLast();
    }
    QJsonObject legacyActions{{QStringLiteral("positions"), legacyPositions},
                              {QStringLiteral("hidden"), QJsonArray{}}};
    require(storage::ConfigurationSchema::normalize(actionKey, legacyActions).value ==
                defaultActions,
            "legacy screenshot layouts must append the formerly fixed result controls");
    legacyPositions[0] =
        QJsonArray{QStringLiteral("table-recognition"), QStringLiteral("barcode-recognition"),
                   QStringLiteral("convert-to-markdown"), QStringLiteral("convert-to-html")};
    legacyActions.insert(QStringLiteral("positions"), legacyPositions);
    const auto upgraded = storage::ConfigurationSchema::normalize(actionKey, legacyActions);
    require(upgraded.value == defaultActions &&
                !storage::ConfigurationSchema::normalize(actionKey, upgraded.value).changed,
            "historical recognition defaults must migrate without duplicating result controls");

    QJsonArray hiddenResultPeers;
    for (const QJsonValue& id : allHiddenActionLayout.value(QStringLiteral("hidden")).toArray()) {
        if (id != QJsonValue(QStringLiteral("separator")) &&
            id != QJsonValue(QStringLiteral("cancel")) &&
            id != QJsonValue(QStringLiteral("copy"))) {
            hiddenResultPeers.append(id);
        }
    }
    const QJsonObject stackedResults{
        {QStringLiteral("positions"),
         QJsonArray{QJsonValue(QJsonArray{QStringLiteral("copy"), QStringLiteral("separator"),
                                          QStringLiteral("cancel")})}},
        {QStringLiteral("hidden"), hiddenResultPeers}};
    const auto separatedResults =
        storage::ConfigurationSchema::normalize(actionKey, stackedResults);
    require(separatedResults.valid &&
                separatedResults.value.toObject().value(QStringLiteral("positions")).toArray() ==
                    QJsonArray{QJsonArray{QStringLiteral("copy")},
                               QJsonArray{QStringLiteral("separator")},
                               QJsonArray{QStringLiteral("cancel")}} &&
                !storage::ConfigurationSchema::normalize(actionKey, separatedResults.value).changed,
            "result controls must persist custom order with separators in their own positions");
}

void screenshotUiAdaptersRoundTripTypedValues() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create screenshot UI adapter directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create screenshot UI executable directory");
    static_cast<void>(initialize(executable, temporary.path()));

    const storage::ScreenshotUiSettings screenshot;
    require(screenshot.screenshotAreaTypeHintEnabled() &&
                screenshot.setScreenshotAreaTypeHintEnabled(false) &&
                !screenshot.screenshotAreaTypeHintEnabled(),
            "screenshot area type hint defaults on and its adapter accepts the switch value");
    require(!screenshot.showGuidesByDefault() &&
                screenshot.cursorGuideLineColor() == QColor(0, 0, 0) &&
                screenshot.selectionCenterGuideLineColor() == QColor(0x40, 0x96, 0xff) &&
                screenshot.monitorCenterGuideLineColor() == QColor(255, 0, 0) &&
                screenshot.setShowGuidesByDefault(true) && screenshot.showGuidesByDefault() &&
                screenshot.setShowGuidesByDefault(false) && !screenshot.showGuidesByDefault(),
            "guide visibility and opaque color defaults must round-trip through screenshot UI "
            "settings");
    require(screenshot.setSelectionCenterGuideLineColor(QColor(14, 25, 36, 47)) &&
                screenshot.selectionCenterGuideLineColor() == QColor(14, 25, 36, 47),
            "selection center guide color must preserve its RGBA value");
    require(screenshot.setSelectionMaskColor(QColor(18, 52, 86, 120)) &&
                screenshot.selectionMaskColor() == QColor(18, 52, 86, 120) &&
                storage::colorToRgbaString(screenshot.selectionMaskColor()) ==
                    QStringLiteral("#12345678") &&
                storage::colorFromRgbaString(QStringLiteral("#ABCDEF01")) ==
                    QColor(171, 205, 239, 1),
            "typed RGBA settings did not round-trip");

    storage::ScreenshotToolbarLayout layout;
    layout.positions = {
        {QStringLiteral("watermark"), QStringLiteral("shape"), QStringLiteral("watermark"),
         QStringLiteral("unknown")},
        {QStringLiteral("line")},
        {QStringLiteral("rectangle-highlight")},
        {QStringLiteral("shape")},
    };
    layout.hidden = {QStringLiteral("shape"), QStringLiteral("arrow"), QStringLiteral("free-draw"),
                     QStringLiteral("pen-highlight"), QStringLiteral("arrow")};
    const storage::ScreenshotToolbarSettings toolbar;
    const QVector<QStringList> expectedPositions{
        {QStringLiteral("select")},
        {QStringLiteral("select-separator")},
        {QStringLiteral("watermark"), QStringLiteral("shape")},
        {QStringLiteral("line")},
        {QStringLiteral("magnifier")},
        {QStringLiteral("bracket"), QStringLiteral("angle"), QStringLiteral("distance")},
        {QStringLiteral("spotlight"), QStringLiteral("highlighter")},
        {QStringLiteral("text")},
        {QStringLiteral("speech-bubble"), QStringLiteral("serial-number")},
        {QStringLiteral("filter")},
        {QStringLiteral("eraser")},
        {QStringLiteral("separator")},
        {QStringLiteral("undo")},
        {QStringLiteral("redo")},
    };
    const storage::ScreenshotToolbarLayout expectedLayout{
        expectedPositions,
        {QStringLiteral("arrow"), QStringLiteral("free-draw")},
    };
    require(toolbar.setLayout(storage::ScreenshotToolbarLayoutKind::DrawingTools, layout) &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools) ==
                    expectedLayout,
            "typed toolbar layout did not preserve normalized visible and hidden entries");

    const storage::ScreenshotToolbarLayout actionLayout{
        {{QStringLiteral("quick-save"), QStringLiteral("save-as-file"),
          QStringLiteral("record-screen")},
         {QStringLiteral("pin-window-to-screen"), QStringLiteral("pin-to-screen")}},
        {QStringLiteral("barcode-recognition"), QStringLiteral("text-recognition"),
         QStringLiteral("scrolling-screenshot"),
#ifdef Q_OS_MACOS
         QStringLiteral("airdrop"),
#endif
         QStringLiteral("print"), QStringLiteral("separator"), QStringLiteral("cancel"),
         QStringLiteral("copy")},
    };
    require(toolbar.setLayout(storage::ScreenshotToolbarLayoutKind::ActionTools, actionLayout) &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools) == actionLayout &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools) ==
                    expectedLayout,
            "drawing and action toolbar layouts must round-trip independently");
    const auto pinnedKind = storage::ScreenshotToolbarLayoutKind::PinnedActionTools;
    const auto pinnedDefault = toolbar.layout(pinnedKind);
    require(pinnedDefault.positions.size() == 7 && pinnedDefault.hidden.isEmpty() &&
                pinnedDefault.positions.first().last() == QStringLiteral("barcode-recognition") &&
                pinnedDefault.positions.last() == QStringList{QStringLiteral("confirm")},
            "pinned defaults must expose local OCR and Confirm Edit without removed tools");
    const storage::ScreenshotToolbarLayout pinnedLayout{
        {{QStringLiteral("barcode-recognition"), QStringLiteral("text-recognition")},
         {QStringLiteral("separator")},
         {QStringLiteral("quick-save"), QStringLiteral("save-as-file")},
         {QStringLiteral("copy")},
         {QStringLiteral("confirm-separator")},
         {QStringLiteral("confirm")}},
        {}};
    auto upgradedPinned = pinnedLayout;
    upgradedPinned.positions[2].prepend(QStringLiteral("print"));
#ifdef Q_OS_MACOS
    upgradedPinned.positions[2].prepend(QStringLiteral("airdrop"));
#endif
    require(toolbar.setLayout(pinnedKind, pinnedLayout) &&
                toolbar.layout(pinnedKind) == upgradedPinned,
            "pinned layouts must append retained local print and platform share actions");
    auto formerBoundaryLayout = upgradedPinned;
    formerBoundaryLayout.positions.prepend({QStringLiteral("drawing-separator")});
    require(toolbar.setLayout(pinnedKind, formerBoundaryLayout) &&
                toolbar.layout(pinnedKind) == upgradedPinned,
            "saved operation layouts must discard removed section boundaries");
    formerBoundaryLayout = upgradedPinned;
    formerBoundaryLayout.hidden.append(QStringLiteral("drawing-separator"));
    require(toolbar.setLayout(pinnedKind, formerBoundaryLayout) &&
                toolbar.layout(pinnedKind) == upgradedPinned,
            "removed section boundaries must not remain among hidden operation tools");
    auto malformedPinned = pinnedLayout;
    malformedPinned.positions.prepend({QStringLiteral("record-screen"), QStringLiteral("unknown")});
    malformedPinned.hidden = {QStringLiteral("text-recognition"), QStringLiteral("unknown")};
    require(
        toolbar.setLayout(pinnedKind, malformedPinned) &&
            toolbar.layout(pinnedKind) == upgradedPinned,
        "pinned normalization must drop foreign and unknown IDs while preferring visible tools");
    storage::ScreenshotToolbarLayout hiddenPinned;
    for (const auto& position : upgradedPinned.positions)
        hiddenPinned.hidden.append(position);
    require(toolbar.setLayout(pinnedKind, hiddenPinned) &&
                toolbar.layout(pinnedKind) == hiddenPinned &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools) == actionLayout,
            "all-hidden pinned layouts must remain empty and independent of screenshot layouts");
    require(toolbar.setLayout(pinnedKind, {}) && toolbar.layout(pinnedKind) == pinnedDefault,
            "restoring pinned defaults must recover the original arrangement");
}

void recordingActionToolbarLayoutRepairsAndPersistsIndependently() {
    const QString key = QStringLiteral("screen_recording/action_tools_layout");
    const QStringList ids{
        QStringLiteral("start-stop"),  QStringLiteral("pause-resume"), QStringLiteral("duration"),
        QStringLiteral("microphone"),  QStringLiteral("system-audio"), QStringLiteral("separator"),
        QStringLiteral("open-folder"), QStringLiteral("close"),        QStringLiteral("trim"),
        QStringLiteral("save"),        QStringLiteral("copy"),
    };
    QJsonArray defaultPositions;
    storage::ScreenshotToolbarLayout defaultLayout;
    for (const QString& id : ids) {
        defaultPositions.append(QJsonArray{id});
        defaultLayout.positions.append({id});
    }
    const QJsonObject defaults{{QStringLiteral("positions"), defaultPositions},
                               {QStringLiteral("hidden"), QJsonArray{}}};
    require(storage::ConfigurationSchema::defaultValue(key) == defaults &&
                !storage::ConfigurationSchema::normalize(key, defaults).changed &&
                !storage::ConfigurationSchema::normalize(key, QJsonArray{}).valid &&
                !storage::ConfigurationSchema::normalize(key, QJsonObject{}).valid,
            "recording toolbar defaults must retain every current action in its original order");

    const QJsonObject malformed{
        {QStringLiteral("positions"),
         QJsonArray{QJsonArray{QStringLiteral("copy"), QStringLiteral("duration"),
                               QStringLiteral("pause-resume"), QStringLiteral("separator"),
                               QStringLiteral("start-stop"), QStringLiteral("copy"),
                               QStringLiteral("unknown")},
                    QStringLiteral("invalid-position"), QJsonArray{}}},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("copy"), QStringLiteral("microphone"),
                    QStringLiteral("open-folder"), QStringLiteral("microphone"),
                    QStringLiteral("unknown")}},
    };
    const QJsonObject repaired{
        {QStringLiteral("positions"),
         QJsonArray{QJsonArray{QStringLiteral("copy")}, QJsonArray{QStringLiteral("duration")},
                    QJsonArray{QStringLiteral("pause-resume")},
                    QJsonArray{QStringLiteral("separator")},
                    QJsonArray{QStringLiteral("start-stop")},
                    QJsonArray{QStringLiteral("system-audio")}, QJsonArray{QStringLiteral("close")},
                    QJsonArray{QStringLiteral("trim")}, QJsonArray{QStringLiteral("save")}}},
        {QStringLiteral("hidden"),
         QJsonArray{QStringLiteral("microphone"), QStringLiteral("open-folder")}},
    };
    const auto normalized = storage::ConfigurationSchema::normalize(key, malformed);
    require(normalized.valid && normalized.changed && normalized.value == repaired &&
                !storage::ConfigurationSchema::normalize(key, normalized.value).changed,
            "recording normalization must keep duration and separator standalone, remove unknown "
            "and duplicate tools, and preserve hidden membership without screenshot migrations");

    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create recording toolbar persistence directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create recording toolbar executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::ScreenshotToolbarSettings toolbar;
    const auto kind = storage::ScreenshotToolbarLayoutKind::RecordingActionTools;
    const auto drawing = toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools);
    const auto screenshot = toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools);
    const auto pinned = toolbar.layout(storage::ScreenshotToolbarLayoutKind::PinnedActionTools);
    require(toolbar.layout(kind) == defaultLayout,
            "recording adapter must expose the schema's complete default arrangement");

    const storage::ScreenshotToolbarLayout custom{
        {{QStringLiteral("start-stop"), QStringLiteral("save")},
         {QStringLiteral("duration")},
         {QStringLiteral("pause-resume"), QStringLiteral("system-audio")},
         {QStringLiteral("separator")},
         {QStringLiteral("trim"), QStringLiteral("copy")}},
        {QStringLiteral("microphone"), QStringLiteral("open-folder"), QStringLiteral("close")},
    };
    int notifications = 0;
    const auto connection = QObject::connect(
        &applicationStorage.configuration(), &storage::ConfigurationStore::valueChanged,
        [&key, &notifications](const QString& changedKey, const QJsonValue&) {
            if (changedKey == key) {
                ++notifications;
            }
        });
    require(toolbar.setLayout(kind, custom) && toolbar.layout(kind) == custom &&
                notifications == 1 &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools) == drawing &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools) == screenshot &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::PinnedActionTools) == pinned,
            "recording toolbar writes must notify live consumers and preserve other layouts");
    QObject::disconnect(connection);
    require(applicationStorage.flushNow().success,
            "flush custom recording toolbar before restarting storage");
    static_cast<void>(initialize(executable, temporary.path()));
    require(toolbar.layout(kind) == custom &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools) == drawing &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools) == screenshot &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::PinnedActionTools) == pinned,
            "recording stacks and hidden tools must survive a storage restart independently");

    const storage::ScreenshotToolbarLayout allHidden{{}, ids};
    require(toolbar.setLayout(kind, allHidden) && toolbar.layout(kind) == allHidden &&
                applicationStorage.flushNow().success,
            "an all-hidden recording toolbar must not restore any visible tools");
    static_cast<void>(initialize(executable, temporary.path()));
    require(toolbar.layout(kind) == allHidden && toolbar.setLayout(kind, {}) &&
                toolbar.layout(kind) == defaultLayout &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools) == drawing &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools) == screenshot &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::PinnedActionTools) == pinned,
            "all-hidden recording layouts must survive restart and restore defaults independently");
}

void verifyPinToScreenShortcutSettings() {
    const storage::PinToScreenShortcutSettings shortcutSettings;
    const shortcuts::ShortcutBindingMap defaults = shortcutSettings.allShortcuts();
    require(
        defaults.size() == 48 && defaults.contains(QStringLiteral("apply_crop")) &&
            defaults.value(QStringLiteral("apply_crop")).isEmpty() &&
            defaults.contains(QStringLiteral("cancel_crop")) &&
            defaults.value(QStringLiteral("cancel_crop")).isEmpty() &&
            portable(defaults.value(QStringLiteral("copy_to_clipboard"))) ==
                QStringList{QStringLiteral("Ctrl+C")} &&
            portable(defaults.value(QStringLiteral("copy_original_content"))) ==
                QStringList{QStringLiteral("Ctrl+Shift+C")} &&
            portable(defaults.value(QStringLiteral("print"))) ==
                QStringList{QStringLiteral("Ctrl+P")} &&
            portable(defaults.value(QStringLiteral("save_as_file"))) ==
                QStringList{QStringLiteral("Ctrl+S")} &&
            portable(defaults.value(QStringLiteral("upload_to_cloud"))) ==
                QStringList{QStringLiteral("Ctrl+U")} &&
            !defaults.contains(QStringLiteral("show_text_recognition_results")) &&
            portable(defaults.value(QStringLiteral("drawing_mode"))) ==
                QStringList{QStringLiteral("Space")} &&
            defaults.contains(QStringLiteral("toggle_playback")) &&
            portable(defaults.value(QStringLiteral("toggle_playback"))) ==
                QStringList{QStringLiteral("Space")} &&
            defaults.contains(QStringLiteral("next_frame")) &&
            defaults.value(QStringLiteral("next_frame")).isEmpty() &&
            defaults.contains(QStringLiteral("previous_frame")) &&
            defaults.value(QStringLiteral("previous_frame")).isEmpty() &&
            defaults.contains(QStringLiteral("decrease_playback_speed")) &&
            defaults.value(QStringLiteral("decrease_playback_speed")).isEmpty() &&
            defaults.contains(QStringLiteral("increase_playback_speed")) &&
            defaults.value(QStringLiteral("increase_playback_speed")).isEmpty() &&
            defaults.contains(QStringLiteral("reset_playback_speed")) &&
            defaults.value(QStringLiteral("reset_playback_speed")).isEmpty() &&
            portable(defaults.value(QStringLiteral("resize_window"))) ==
                QStringList{QStringLiteral("M")} &&
            portable(defaults.value(QStringLiteral("thumbnail_mode"))) ==
                QStringList{QStringLiteral("R")} &&
            portable(defaults.value(QStringLiteral("hide_to_top"))) ==
                QStringList{QStringLiteral("H")} &&
            portable(defaults.value(QStringLiteral("toggle_click_through"))) ==
                QStringList{QStringLiteral("Ctrl+M")} &&
            portable(defaults.value(QStringLiteral("toggle_lock"))) ==
                QStringList{QStringLiteral("L")} &&
            portable(defaults.value(QStringLiteral("always_on_top"))) ==
                QStringList{QStringLiteral("T")} &&
            portable(defaults.value(QStringLiteral("show_border"))) ==
                QStringList{QStringLiteral("B")} &&
            portable(defaults.value(QStringLiteral("show_shadow"))) ==
                QStringList{QStringLiteral("Y")} &&
            portable(defaults.value(QStringLiteral("close_window"))) ==
                QStringList{QStringLiteral("Esc")} &&
            portable(defaults.value(QStringLiteral("destroy_window"))) ==
                QStringList{QStringLiteral("Shift+Esc")} &&
            portable(defaults.value(QStringLiteral("move_cursor_up"))) ==
                QStringList{QStringLiteral("W"), QStringLiteral("Up")} &&
            portable(defaults.value(QStringLiteral("move_cursor_right"))) ==
                QStringList{QStringLiteral("D"), QStringLiteral("Right")} &&
            shortcutSettings.shortcuts(QStringLiteral("click_through")).isEmpty() &&
            !shortcutSettings.setShortcuts(QStringLiteral("click_through"),
                                           {QStringLiteral("M")}) &&
            shortcutSettings.shortcuts(QStringLiteral("unsupported")).isEmpty() &&
            !shortcutSettings.setShortcuts(QStringLiteral("unsupported"), {QStringLiteral("Q")}),
        "pinned-window shortcut adapter must expose forty stable actions and defaults");
    require(portable(defaults.value(QStringLiteral("batch_select_all"))) ==
                    QStringList{QStringLiteral("Ctrl+Alt+A")} &&
                portable(defaults.value(QStringLiteral("batch_image_stitching"))) ==
                    QStringList{QStringLiteral("Ctrl+Alt+J")} &&
                portable(defaults.value(QStringLiteral("batch_copy_files_to_clipboard"))) ==
                    QStringList{QStringLiteral("Ctrl+Alt+C")} &&
                portable(defaults.value(QStringLiteral("batch_save_as_file"))) ==
                    QStringList{QStringLiteral("Ctrl+Alt+S")},
            "batch shortcut defaults must be exposed by the typed adapter");
    require(portable(defaults.value(QStringLiteral("increase_opacity"))) ==
                QStringList{QStringLiteral("]")},
            "increase_opacity must have its default binding");
    require(portable(defaults.value(QStringLiteral("decrease_opacity"))) ==
                QStringList{QStringLiteral("[")},
            "decrease_opacity must have its default binding");
    require(portable(defaults.value(QStringLiteral("increase_scale"))) ==
                QStringList{QStringLiteral(".")},
            "increase_scale must have its default binding");
    require(portable(defaults.value(QStringLiteral("decrease_scale"))) ==
                QStringList{QStringLiteral(",")},
            "decrease_scale must have its default binding");
    require(portable(defaults.value(QStringLiteral("rotate_clockwise"))) ==
                QStringList{QStringLiteral("1")},
            "rotate_clockwise must have its default binding");
    require(portable(defaults.value(QStringLiteral("rotate_counterclockwise"))) ==
                QStringList{QStringLiteral("2")},
            "rotate_counterclockwise must have its default binding");
    require(portable(defaults.value(QStringLiteral("flip_horizontal"))) ==
                QStringList{QStringLiteral("3")},
            "flip_horizontal must have its default binding");
    require(portable(defaults.value(QStringLiteral("flip_vertical"))) ==
                QStringList{QStringLiteral("4")},
            "flip_vertical must have its default binding");
    require(portable(defaults.value(QStringLiteral("reset_transform"))) ==
                QStringList{QStringLiteral("0")},
            "reset_transform must have its default binding");
    require(
        shortcutSettings.setShortcuts(QStringLiteral("drawing_mode"), {QStringLiteral("Alt+E")}) &&
            portable(shortcutSettings.shortcuts(QStringLiteral("drawing_mode"))) ==
                QStringList{QStringLiteral("Alt+E")},
        "pinned-window shortcuts must round-trip through the typed adapter");
    shortcuts::ShortcutBindingMap duplicates = shortcutSettings.allShortcuts();
    duplicates.insert(QStringLiteral("thumbnail_mode"), {QStringLiteral("Ctrl+C")});
    require(!shortcutSettings.setAllShortcutsAtomic(duplicates),
            "pinned-window shortcuts must reject duplicate bindings atomically");
    require(shortcutSettings.setAllShortcutsAtomic(defaults) &&
                shortcutSettings.allShortcuts() == defaults,
            "resetting the complete pinned shortcut map must restore all image commands");
}

void pinToScreenShortcutSettingsRoundTrip() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create pinned-shortcut adapter directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create pinned-shortcut executable directory");
    static_cast<void>(initialize(executable, temporary.path()));
    verifyPinToScreenShortcutSettings();
    storage::ApplicationStorage::instance().shutdown();
}

void pinnedDestroyShortcutMigratesPreviousDefault() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create pinned Destroy shortcut migration directory");
    const QString key = QStringLiteral("pin_to_screen_shortcuts/destroy_window");
    const auto write = [&](const QString& name, int version, const QJsonArray& shortcut) {
        const QString path = temporary.filePath(name);
        writeBytes(path,
                   QJsonDocument(QJsonObject{
                                     {QStringLiteral("storage"),
                                      QJsonObject{{QStringLiteral("schema_version"), version}}},
                                     {QStringLiteral("pin_to_screen_shortcuts"),
                                      QJsonObject{{QStringLiteral("destroy_window"), shortcut}}},
                                 })
                       .toJson());
        return path;
    };
    const auto migratedShortcut = structuredShortcuts(QJsonArray{QStringLiteral("Shift+Esc")});
    const auto oldShortcut = structuredShortcuts(QJsonArray{QStringLiteral("Ctrl+Esc")});
    for (int index = 0; index < 2; ++index) {
        const QJsonArray oldDefault =
            index == 0 ? QJsonArray{QStringLiteral("Ctrl+Esc")} : oldShortcut;
        const QString path = write(QStringLiteral("legacy-%1.json").arg(index), 2, oldDefault);
        {
            storage::ConfigurationStore store(path, true, true, 60000);
            require(store.value(key).toArray() == migratedShortcut && store.isDirty() &&
                        store.value(QStringLiteral("storage/schema_version")).toInt() ==
                            storage::ConfigurationSchema::currentVersion() &&
                        store.flushNow().success,
                    "v2 pinned Destroy default must migrate to Shift+Esc");
        }
        storage::ConfigurationStore reloaded(path, true, true, 60000);
        require(reloaded.value(key).toArray() == migratedShortcut &&
                    reloaded.value(QStringLiteral("storage/schema_version")).toInt() ==
                        storage::ConfigurationSchema::currentVersion(),
                "migrated pinned Destroy shortcut must persist after reload");
    }
    const QString customizedPath =
        write(QStringLiteral("custom.json"), 2, QJsonArray{QStringLiteral("Alt+X")});
    storage::ConfigurationStore customized(customizedPath, true, true, 60000);
    require(customized.value(key).toArray() ==
                structuredShortcuts(QJsonArray{QStringLiteral("Alt+X")}),
            "a customized pinned Destroy shortcut must survive migration");
    const QString currentPath = write(QStringLiteral("current.json"), 3, oldShortcut);
    storage::ConfigurationStore current(currentPath, true, true, 60000);
    require(current.value(key).toArray() == oldShortcut,
            "an explicitly configured Ctrl+Esc on v3 must remain unchanged");
}

void obsoleteClickThroughShortcutIsIgnored() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create obsolete pinned-shortcut directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    writeBytes(config, QByteArrayLiteral("{\n"
                                         "  \"storage\": {\"schema_version\": 2},\n"
                                         "  \"pin_to_screen_shortcuts\": {\n"
                                         "    \"click_through\": [\"Alt+M\"]\n"
                                         "  }\n"
                                         "}\n"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(
        storage::ConfigurationSchema::entry(
            QStringLiteral("pin_to_screen_shortcuts/click_through")) == nullptr &&
            store.value(QStringLiteral("pin_to_screen_shortcuts/click_through")).isNull() &&
            store.value(QStringLiteral("pin_to_screen_shortcuts/toggle_click_through")).toArray() ==
                structuredShortcuts(QJsonArray{QStringLiteral("Ctrl+M")}) &&
            store.flushNow().success &&
            readObject(config)
                    .value(QStringLiteral("pin_to_screen_shortcuts"))
                    .toObject()
                    .value(QStringLiteral("click_through"))
                    .toArray() == QJsonArray{QStringLiteral("Alt+M")},
        "the obsolete click-through shortcut must be ignored but preserved as unknown data");
}

void shortcutSchemaMigrationAndPhysicalMetadataRoundTrip() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create shortcut migration directory");
    const QString config = temporary.filePath(QStringLiteral("config.json"));
    writeBytes(
        config,
        QByteArrayLiteral(
            R"({"storage":{"schema_version":1},"global_shortcuts":{"screenshot":["Ctrl+Alt+K"]},"screenshot_shortcuts":{"copy_color":["Alt+C"]}})"));
    {
        storage::ConfigurationStore store(config, true, true, 60000);
        require(store.value(QStringLiteral("storage/schema_version")).toInt() ==
                        storage::ConfigurationSchema::currentVersion() &&
                    store.value(QStringLiteral("global_shortcuts/screenshot")).toArray() ==
                        QJsonArray{shortcutObject(QStringLiteral("Ctrl+Alt+K"))} &&
                    store.value(QStringLiteral("screenshot_shortcuts/copy_color")).toArray() ==
                        QJsonArray{shortcutObject(QStringLiteral("Alt+C"))} &&
                    !store.value(QStringLiteral("global_shortcuts/screenshot_copy"))
                         .toArray()
                         .isEmpty() &&
                    store.isDirty() && store.flushNow().success,
                "v1 shortcut migration must preserve explicit bindings and fill only missing keys");
    }

    const QJsonObject physicalWithUnknown{
        {QStringLiteral("portable"), QStringLiteral("Ctrl+C")},
        {QStringLiteral("physical_keys"),
         QJsonObject{{QStringLiteral("macos"), 8}, {QStringLiteral("future"), 99}}},
    };
    const QJsonObject invalidPhysical{
        {QStringLiteral("portable"), QStringLiteral("Alt+X")},
        {QStringLiteral("physical_keys"), QJsonObject{{QStringLiteral("macos"), 128}}},
    };
    QJsonObject document = storage::ConfigurationSchema::completeDefaultDocument();
    QJsonObject screenshot = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
    screenshot.insert(
        QStringLiteral("copy_color"),
        QJsonArray{physicalWithUnknown, invalidPhysical,
                   QJsonObject{{QStringLiteral("portable"), QStringLiteral("Ctrl+K, Ctrl+C")}}});
    document.insert(QStringLiteral("screenshot_shortcuts"), screenshot);
    writeBytes(config, QJsonDocument(document).toJson(QJsonDocument::Indented));

    storage::ConfigurationStore store(config, true, true, 60000);
    const QJsonArray repaired =
        store.value(QStringLiteral("screenshot_shortcuts/copy_color")).toArray();
    require(repaired == QJsonArray{shortcutObject(QStringLiteral("Ctrl+C"), 8),
                                   shortcutObject(QStringLiteral("Alt+X"))} &&
                store.isDirty() && store.flushNow().success,
            "v2 repair must retain portable fallbacks while dropping malformed metadata/items");
    storage::ConfigurationStore reloaded(config, true, true, 60000);
    require(reloaded.value(QStringLiteral("screenshot_shortcuts/copy_color")).toArray() == repaired,
            "structured shortcut bindings must round-trip without losing physical metadata");
}

void unmappableLocalShortcutsRecoverAvailableDefaults() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "physical shortcut migration needs isolated storage");
    const auto path = temporary.filePath(QStringLiteral("positions.json"));
    const auto move = QStringLiteral("screenshot_shortcuts/move_tool");
    const auto save = QStringLiteral("screenshot_shortcuts/quick_save");
    const auto empty = QStringLiteral("drawing_shortcuts/angle");
    const auto custom = QStringLiteral("screenshot_shortcuts/move_cursor_left");
    const auto unmappable = QString(QChar(0x00d6));
    shortcuts::ShortcutBinding recorded{unmappable};
#ifdef Q_OS_WIN
    recorded.physicalKeys.insert(shortcuts::ShortcutPlatform::Windows, 0x27);
#else
    recorded.physicalKeys.insert(shortcuts::ShortcutPlatform::MacOS, 41);
#endif
    const auto recordedList = shortcuts::shortcutBindingsToJson({recorded});
    const QJsonArray expected{shortcutObject(QStringLiteral("Alt+F6")),
                              shortcutObject(QStringLiteral("Ctrl+E"))};
    {
        storage::ConfigurationStore store(path, true, true, 60000);
        const auto initial = store.snapshot();
        const auto revision = store.revision();
        const QJsonArray invalid{shortcutObject(unmappable)};
        const QJsonArray mixed{QStringLiteral("Alt+F6"), unmappable};
        require(!storage::localShortcutChangesValid(initial, {{move, invalid}}) &&
                    !store.setValue(move, invalid) &&
                    !store.setValues({{move, mixed}, {save, QJsonArray{QStringLiteral("M")}}}) &&
                    store.snapshot() == initial && store.revision() == revision,
                "a new unmappable shortcut must reject the entire write before publishing it");
        require(store.setValue(move, recordedList) && store.value(move) == recordedList &&
                    store.setValue(QStringLiteral("global_shortcuts/screenshot"), invalid),
                "recorded positions and native hotkeys must not require a portable position");
        const auto archive = temporary.filePath(QStringLiteral("positions.zip"));
        const QMap<QString, QJsonValue> legacy{{move, mixed},
                                               {save, QJsonArray{QStringLiteral("M")}},
                                               {custom, recordedList},
                                               {empty, QJsonArray{unmappable}}};
        require(storage::ConfigurationArchive::write(archive, legacy,
                                                     storage::ConfigurationSchema::currentVersion())
                    .isEmpty(),
                "create an archive containing legacy shortcut names");
        const auto imported = storage::ConfigurationArchive::read(archive);
        require(imported.isValid() &&
                    store.applySnapshot(imported.values, imported.schemaVersion,
                                        &imported.explicitlyImported) &&
                    store.value(move) == expected && store.value(custom) == recordedList &&
                    store.value(empty).toArray().isEmpty() &&
                    store.value(save) == QJsonArray{shortcutObject(QStringLiteral("M"))} &&
                    store.flushNow().success,
                "unmappable keys must yield to free defaults without overwriting valid positions");
    }
    storage::ConfigurationStore reloaded(path, true, true, 60000);
    require(reloaded.value(move) == expected && reloaded.value(custom) == recordedList &&
                !reloaded.isDirty(),
            "physical shortcut recovery must be stable across reloads");
}

void foreignPhysicalShortcutsSurviveWriteImportAndReload() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "shortcut persistence needs isolated storage");
    const auto path = temporary.filePath(QStringLiteral("foreign.json"));
    const auto action = QStringLiteral("screenshot_shortcuts/move_tool");
    shortcuts::ShortcutBinding recorded{QString(QChar(0x00d6))};
    shortcuts::ShortcutBinding unavailable{QStringLiteral("W")};
#ifdef Q_OS_WIN
    recorded.physicalKeys.insert(shortcuts::ShortcutPlatform::MacOS, 41);
    unavailable.physicalKeys.insert(shortcuts::ShortcutPlatform::MacOS, 127);
#else
    recorded.physicalKeys.insert(shortcuts::ShortcutPlatform::Windows, 0x27);
    unavailable.physicalKeys.insert(shortcuts::ShortcutPlatform::Windows, 0x76);
#endif
    const auto saved = shortcuts::shortcutBindingsToJson({recorded, unavailable});
    {
        storage::ConfigurationStore store(path, true, true, 60000);
        require(storage::localShortcutChangesValid(store.snapshot(), {{action, saved}}) &&
                    store.setValue(action, saved) && store.value(action) == saved &&
                    store.flushNow().success,
                "a valid foreign position must survive an explicit write");
    }
    storage::ConfigurationStore reloaded(path, true, true, 60000);
    require(reloaded.value(action) == saved && !reloaded.isDirty(),
            "loading another platform's binding must not rewrite it as a default");
    require(reloaded.applySnapshot({{action, saved}}) && reloaded.value(action) == saved,
            "import must preserve the original legend and foreign position");
}

void applicationEnterBindingsMigrateAndPersist() {
    const QString key = QStringLiteral("screenshot_shortcuts/copy_to_clipboard");
    const QString globalKey = QStringLiteral("global_shortcuts/screenshot");
    const QJsonArray legacy{QStringLiteral("Return"), QStringLiteral("Num+Enter"),
                            QStringLiteral("Enter"), QStringLiteral("Num+Return")};
    const QJsonArray canonical{shortcutObject(QStringLiteral("Enter"))};
    const auto normalized = storage::ConfigurationSchema::normalize(key, legacy);
    require(normalized.valid && normalized.changed && normalized.value == canonical,
            "legacy Enter spellings must collapse to one application shortcut");
    const auto normalizedAgain = storage::ConfigurationSchema::normalize(key, canonical);
    require(normalizedAgain.valid && !normalizedAgain.changed,
            "canonical Enter settings must be stable on subsequent loads");
    const QJsonArray global{shortcutObject(QStringLiteral("Return")),
                            shortcutObject(QStringLiteral("Num+Enter"))};
    require(storage::ConfigurationSchema::normalize(globalKey, global).value == global,
            "global hotkey settings must retain distinct Enter bindings");
    QTemporaryDir temporary;
    const QString path = temporary.filePath(QStringLiteral("enter.json"));
    auto document = storage::ConfigurationSchema::completeDefaultDocument();
    auto screenshot = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
    screenshot.insert(QStringLiteral("copy_to_clipboard"), legacy);
    document.insert(QStringLiteral("screenshot_shortcuts"), screenshot);
    writeBytes(path, QJsonDocument(document).toJson());
    {
        storage::ConfigurationStore store(path, true, true, 60000);
        require(store.value(key) == canonical && store.flushNow().success,
                "loading legacy Enter settings must normalize and persist them");
    }
    storage::ConfigurationStore reloaded(path, true, true, 60000);
    require(reloaded.value(key) == canonical, "normalized Enter bindings must survive reload");
    require(reloaded.applySnapshot({{key, legacy}, {globalKey, global}}) &&
                reloaded.value(key) == canonical && reloaded.value(globalKey) == global,
            "configuration imports must unify only application Enter bindings");
    const QJsonArray modified{QStringLiteral("Ctrl+Num+Return"), QStringLiteral("Ctrl+Enter")};
    require(reloaded.setValue(key, modified) &&
                reloaded.value(key) == QJsonArray{shortcutObject(QStringLiteral("Ctrl+Enter"))},
            "saving modified Enter aliases must preserve Ctrl and deduplicate");
}

void duplicateShortcutDefaultsSurviveUpgrade() {
    const QString key = QStringLiteral("screenshot_shortcuts/duplicate_latest_region");
    const auto defaults = storage::ConfigurationSchema::defaultValue(key);
    for (const bool conflict : {false, true}) {
        QTemporaryDir temporary;
        auto document = storage::ConfigurationSchema::completeDefaultDocument();
        auto screenshot = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
        screenshot.remove(QStringLiteral("duplicate_latest_region"));
        if (conflict)
            screenshot.insert(QStringLiteral("quick_save"), defaults);
        document.insert(QStringLiteral("screenshot_shortcuts"), screenshot);
        const QString path = temporary.filePath(QStringLiteral("config.json"));
        writeBytes(path, QJsonDocument(document).toJson());
        const QJsonValue expected = conflict ? QJsonValue(QJsonArray{}) : defaults;
        {
            storage::ConfigurationStore store(path, true, true, 60000);
            require(store.value(key) == expected && store.flushNow().success,
                    "new duplication defaults share history R but yield to unrelated explicit R");
        }
        storage::ConfigurationStore reloaded(path, true, true, 60000);
        require(reloaded.value(key) == expected && !reloaded.isDirty(),
                "contextual shortcut upgrade survives reload without repeated migration");
    }
}

void localShortcutDefaultsPreserveConfiguredBindings() {
    const QString nextKey = QStringLiteral("screenshot_shortcuts/next_selection_type");
    const QString previousKey = QStringLiteral("screenshot_shortcuts/previous_selection_type");
    const QString quickSaveKey = QStringLiteral("screenshot_shortcuts/quick_save");
    const QString saveKey = QStringLiteral("screenshot_shortcuts/save_as_file");
    const QJsonValue nextDefault = storage::ConfigurationSchema::defaultValue(nextKey);
    const QJsonValue previousDefault = storage::ConfigurationSchema::defaultValue(previousKey);

    for (int conflicts = 0; conflicts < 4; ++conflicts) {
        QTemporaryDir temporary;
        require(temporary.isValid(), "shortcut migration needs an isolated directory");
        QMap<QString, QJsonValue> legacy;
        for (const auto& entry : storage::ConfigurationSchema::entries())
            legacy.insert(entry.key, entry.defaultValue);
        legacy.remove(nextKey);
        legacy.remove(previousKey);
        if ((conflicts & 1) != 0)
            legacy.insert(quickSaveKey, nextDefault);
        if ((conflicts & 2) != 0)
            legacy.insert(saveKey, previousDefault);

        QJsonObject document = storage::ConfigurationSchema::completeDefaultDocument();
        auto screenshot = document.value(QStringLiteral("screenshot_shortcuts")).toObject();
        screenshot.remove(QStringLiteral("next_selection_type"));
        screenshot.remove(QStringLiteral("previous_selection_type"));
        screenshot.insert(QStringLiteral("quick_save"), legacy.value(quickSaveKey));
        screenshot.insert(QStringLiteral("save_as_file"), legacy.value(saveKey));
        document.insert(QStringLiteral("screenshot_shortcuts"), screenshot);
        const QString path = temporary.filePath(QStringLiteral("config.json"));
        writeBytes(path, QJsonDocument(document).toJson());

        const auto verify = [&](const storage::ConfigurationStore& store) {
            require(store.value(nextKey) ==
                            ((conflicts & 1) != 0 ? QJsonValue(QJsonArray{}) : nextDefault) &&
                        store.value(previousKey) ==
                            ((conflicts & 2) != 0 ? QJsonValue(QJsonArray{}) : previousDefault) &&
                        store.value(quickSaveKey) == legacy.value(quickSaveKey) &&
                        store.value(saveKey) == legacy.value(saveKey),
                    "missing cycling defaults must yield to saved bindings independently");
        };
        {
            storage::ConfigurationStore store(path, true, true, 60000);
            verify(store);
            require(store.isDirty() && store.flushNow().success,
                    "resolved cycling defaults must be persisted during upgrade");
        }
        {
            storage::ConfigurationStore reloaded(path, true, true, 60000);
            verify(reloaded);
            require(!reloaded.isDirty(), "resolved shortcut defaults must be stable on reload");
        }
        const QString importPath = temporary.filePath(QStringLiteral("import.json"));
        {
            storage::ConfigurationStore imported(importPath, true, true, 60000);
            require(imported.applySnapshot(legacy), "legacy shortcut snapshots must import");
            verify(imported);
            require(imported.flushNow().success, "resolved snapshot defaults must persist");
        }
        storage::ConfigurationStore importedReloaded(importPath, true, true, 60000);
        verify(importedReloaded);

        const QString executable = temporary.filePath(QStringLiteral("bin"));
        require(QDir().mkpath(executable), "shortcut migration executable directory exists");
        auto& appStorage = initialize(executable, temporary.path());
        verify(appStorage.configuration());
        require(storage::ScreenshotShortcutSettings().setShortcuts(
                    QStringLiteral("toggle_coordinate_mode"), {QStringLiteral("Alt+F10")}),
                "upgrading shortcuts must preserve unrelated settings edits");
        appStorage.shutdown();

        if (conflicts == 3) {
            document.insert(QStringLiteral("storage"),
                            QJsonObject{{QStringLiteral("schema_version"),
                                         storage::ConfigurationSchema::currentVersion() + 1}});
            const QByteArray bytes = QJsonDocument(document).toJson();
            const QString futurePath = temporary.filePath(QStringLiteral("future.json"));
            writeBytes(futurePath, bytes);
            storage::ConfigurationStore future(futurePath, true, true, 60000);
            verify(future);
            require(!future.isWritable() && !future.isDirty() && readBytes(futurePath) == bytes,
                    "future configurations must remain read-only while filling missing defaults");
        }
    }

    QTemporaryDir temporary;
    require(temporary.isValid(), "local shortcut default variants need isolated storage");
    const QString variantsPath = temporary.filePath(QStringLiteral("variants.json"));
    storage::ConfigurationStore store(variantsPath, true, true, 60000);
    const QString moveKey = QStringLiteral("screenshot_shortcuts/move_tool");
    const QJsonArray customNext{shortcutObject(QStringLiteral("Alt+F6"))};
    const QMap<QString, QJsonValue> variants{
        {nextKey, customNext},
        {previousKey, QJsonArray{}},
        {quickSaveKey, QJsonArray{shortcutObject(QStringLiteral("M"))}},
        {QStringLiteral("drawing_shortcuts/shape"), nextDefault},
        {QStringLiteral("pin_to_screen_shortcuts/drawing_mode"), nextDefault},
    };
    require(store.applySnapshot(variants) && store.value(nextKey) == customNext &&
                store.value(previousKey) == QJsonArray{} &&
                store.value(moveKey) == QJsonArray{shortcutObject(QStringLiteral("Ctrl+E"))},
            "explicit cycling choices must survive while only conflicting default alternatives "
            "are omitted");
    require(store.applySnapshot(
                {{QStringLiteral("pin_to_screen_shortcuts/drawing_mode"), nextDefault}}) &&
                store.value(nextKey) == nextDefault && store.value(previousKey) == previousDefault,
            "saved shortcuts in other scopes must not suppress screenshot defaults");
    require(store.applySnapshot({{nextKey, 42}, {quickSaveKey, nextDefault}}) &&
                store.value(nextKey) == QJsonArray{} && store.value(quickSaveKey) == nextDefault,
            "repairing an invalid shortcut must not introduce a conflicting default");
    const QString copyKey = QStringLiteral("screenshot_shortcuts/copy_to_clipboard");
    const QString cycleKey = QStringLiteral("drawing_shortcuts/cycle_annotation_tool_options");
    const QString shapeKey = QStringLiteral("drawing_shortcuts/shape");
    const QString smartSelectionKey = QStringLiteral(
        "screenshot_shortcuts/switch_selection_between_window_and_window_sub_element");
    const QJsonArray tab{shortcutObject(QStringLiteral("Tab"))};
    require(store.applySnapshot({{smartSelectionKey, tab}}) && store.value(cycleKey) == tab,
            "a Screenshot Tab binding must not suppress the Annotation default");
    require(store.applySnapshot({{shapeKey, tab}}) && store.value(shapeKey) == tab &&
                store.value(cycleKey) == QJsonArray{} && store.flushNow().success,
            "an existing Annotation Tab binding must suppress the cycle default");
    storage::ConfigurationStore cycleReloaded(variantsPath, true, true, 60000);
    require(cycleReloaded.value(shapeKey) == tab && cycleReloaded.value(cycleKey) == QJsonArray{},
            "the occupied Tab and unassigned annotation cycle must survive reload");
    const QJsonArray copyDefault{shortcutObject(QStringLiteral("Ctrl+C")),
                                 shortcutObject(QStringLiteral("Enter"))};
    require(storage::ConfigurationSchema::defaultValue(copyKey) == copyDefault &&
                store.applySnapshot({}) && store.value(copyKey) == copyDefault,
            "missing screenshot copy shortcuts must default to Ctrl+C and Enter");
    for (const auto& configured :
         {QJsonArray{shortcutObject(QStringLiteral("Ctrl+C"))},
          QJsonArray{shortcutObject(QStringLiteral("Alt+C"))}, QJsonArray{}}) {
        require(store.applySnapshot({{copyKey, configured}}) &&
                    store.value(copyKey) == configured && store.flushNow().success,
                "the new Enter default must preserve saved and disabled copy shortcuts");
        storage::ConfigurationStore reloaded(variantsPath, true, true, 60000);
        require(reloaded.value(copyKey) == configured,
                "saved screenshot copy shortcuts must survive reload without appending Enter");
    }
#ifdef Q_OS_MACOS
    const QJsonArray physicalTab{shortcutObject(QStringLiteral("Meta+K"), 48)};
    require(store.applySnapshot({{quickSaveKey, physicalTab}}) &&
                store.value(nextKey) == QJsonArray{} && store.value(quickSaveKey) == physicalTab,
            "default conflicts must compare physical key metadata rather than display text");
#endif
}

void previousSelectionStorageIsRetired() {
    const QString legacyKey = QStringLiteral("screenshot_selection/previous_selection");
    const QString radiusKey = QStringLiteral("screenshot_selection/corner_radius");
    const QJsonObject previousSelection{{QStringLiteral("left"), 10},
                                        {QStringLiteral("top"), 20},
                                        {QStringLiteral("width"), 100},
                                        {QStringLiteral("height"), 60}};
    require(!storage::ConfigurationSchema::contains(legacyKey),
            "previous selection must no longer have a redundant configuration field");
    for (const int version : {1, storage::ConfigurationSchema::currentVersion(),
                              storage::ConfigurationSchema::currentVersion() + 1}) {
        QTemporaryDir temporary;
        require(temporary.isValid(), "previous selection migration needs isolated storage");
        QJsonObject document = storage::ConfigurationSchema::completeDefaultDocument();
        document.insert(QStringLiteral("storage"),
                        QJsonObject{{QStringLiteral("schema_version"), version}});
        auto selection = document.value(QStringLiteral("screenshot_selection")).toObject();
        selection.insert(QStringLiteral("previous_selection"), previousSelection);
        selection.insert(QStringLiteral("corner_radius"), 7);
        selection.insert(QStringLiteral("unknown_selection_option"), true);
        document.insert(QStringLiteral("screenshot_selection"), selection);
        const QString path = temporary.filePath(QStringLiteral("config.json"));
        const QByteArray bytes = QJsonDocument(document).toJson();
        writeBytes(path, bytes);
        storage::ConfigurationStore store(path, true, true, 60000);
        require(!store.snapshot().contains(legacyKey) && store.value(radiusKey) == QJsonValue(7) &&
                    !store.setValue(legacyKey, previousSelection),
                "retired selection storage must be excluded from snapshots and mutations");
        if (version > storage::ConfigurationSchema::currentVersion()) {
            require(!store.isWritable() && !store.isDirty() && readBytes(path) == bytes,
                    "future configuration files must retain retired fields unchanged");
            continue;
        }
        require(store.isDirty() && store.flushNow().success,
                "supported configurations must persist removal of redundant selection storage");
        const auto cleaned = QJsonDocument::fromJson(readBytes(path))
                                 .object()
                                 .value(QStringLiteral("screenshot_selection"))
                                 .toObject();
        require(!cleaned.contains(QStringLiteral("previous_selection")) &&
                    cleaned.value(QStringLiteral("corner_radius")) == QJsonValue(7) &&
                    cleaned.value(QStringLiteral("unknown_selection_option")) == QJsonValue(true),
                "removing redundant storage must preserve selection preferences and unknown keys");
        storage::ConfigurationStore reloaded(path, true, true, 60000);
        require(!reloaded.isDirty() && !reloaded.snapshot().contains(legacyKey),
                "retired storage must remain absent after reload");
        require(reloaded.applySnapshot({{legacyKey, previousSelection}, {radiusKey, 9}}) &&
                    reloaded.flushNow().success && !reloaded.snapshot().contains(legacyKey),
                "legacy snapshots must import without restoring redundant selection storage");
        const auto imported = QJsonDocument::fromJson(readBytes(path))
                                  .object()
                                  .value(QStringLiteral("screenshot_selection"))
                                  .toObject();
        require(!imported.contains(QStringLiteral("previous_selection")) &&
                    imported.value(QStringLiteral("corner_radius")) == QJsonValue(9),
                "imported selection preferences must persist without the retired field");
    }
}

void recordingPostProcessingPreferencesPersistAndValidate() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated post-processing settings storage");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "create post-processing settings executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::RecordingSettings recording;
    require(
        recording.lastTrimExportFormat() == QStringLiteral("mp4") &&
            recording.setOutputFormat(QStringLiteral("choose_at_export")) &&
            recording.setLastTrimExportFormat(QStringLiteral("m4a")) &&
            storage::RecordingSettings().outputFormat() == QStringLiteral("choose_at_export") &&
            !recording.setLastTrimExportFormat(QStringLiteral("choose_at_export")) &&
            storage::RecordingSettings().lastTrimExportFormat() == QStringLiteral("m4a"),
        "the export format preference persists independently and accepts only concrete formats");
    require(!recording.postProcessingEnabled() &&
                recording.postProcessingEffect() == QStringLiteral("progress_bar") &&
                recording.progressBarSize() == 12 && recording.setProgressBarSize(3) &&
                recording.progressBarSize() == 3 && recording.setProgressBarSize(32) &&
                !recording.setProgressBarSize(2) && !recording.setProgressBarSize(33) &&
                recording.progressBarColor() == QColor(22, 119, 255) &&
                recording.setPostProcessingEnabled(true) &&
                recording.setPostProcessingEffect(QStringLiteral("playback_time")) &&
                recording.setProgressBarColor(QColor(12, 34, 56, 78)) &&
                storage::RecordingSettings().postProcessingEnabled() &&
                storage::RecordingSettings().postProcessingEffect() ==
                    QStringLiteral("playback_time") &&
                storage::RecordingSettings().progressBarColor() == QColor(12, 34, 56, 78) &&
                !recording.setPostProcessingEffect(QStringLiteral("unsupported")) &&
                !recording.setProgressBarColor(QColor()) &&
                recording.postProcessingEffect() == QStringLiteral("playback_time") &&
                recording.progressBarColor() == QColor(12, 34, 56, 78),
            "post-processing preferences validate and persist including alpha");
    require(applicationStorage.flushNow().success, "flush post-processing settings");
    applicationStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.path()));
    require(recording.postProcessingEnabled() &&
                recording.postProcessingEffect() == QStringLiteral("playback_time") &&
                recording.progressBarColor() == QColor(12, 34, 56, 78),
            "post-processing preferences survive storage restart");
    require(recording.outputFormat() == QStringLiteral("choose_at_export") &&
                recording.lastTrimExportFormat() == QStringLiteral("m4a"),
            "capture and trim format choices survive a storage restart");
    require(recording.progressBarSize() == 32, "bar height survives storage restart");
    applicationStorage.shutdown();
}

void configurableMouseBindings() {
    using namespace snow_shot::mouse;
    const Bindings bindings;
    require(bindings.get(Action::ShotCopy) ==
                    Binding{Kind::DoubleClick, Qt::LeftButton, Qt::NoModifier} &&
                bindings.get(Action::ShotPin) ==
                    Binding{Kind::Click, Qt::MiddleButton, Qt::NoModifier} &&
                bindings.get(Action::Close) ==
                    Binding{Kind::DoubleClick, Qt::LeftButton, Qt::NoModifier} &&
                bindings.get(Action::ShotSave).kind == Kind::None,
            "screenshot and pinned mouse bindings are fixed and complete");
    require(bindings.match(Category::Screenshot, Binding{Kind::DoubleClick, Qt::LeftButton,
                                                         Qt::NoModifier}) == Action::ShotCopy &&
                bindings.match(Category::Pinned, Binding{Kind::Click, Qt::MiddleButton,
                                                         Qt::NoModifier}) == Action::ResetZoom &&
                !bindings.match(Category::Screenshot,
                                Binding{Kind::Click, Qt::BackButton, Qt::ShiftModifier}),
            "fixed bindings match only their intended categories");
}

void screenshotMouseActionSettingsRoundTrip() {
    configurableMouseBindings();
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated screenshot mouse settings storage");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "create screenshot mouse settings executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::ScreenshotSettings screenshot;
    require(screenshot.doubleClickAction() == QStringLiteral("copy") &&
                screenshot.middleMouseButtonAction() == QStringLiteral("pin"),
            "screenshot mouse actions must retain their defaults");
    for (const QString& action :
         {QStringLiteral("copy"), QStringLiteral("save"), QStringLiteral("quick_save"),
          QStringLiteral("pin"), QStringLiteral("ocr"), QStringLiteral("ocr_copy"),
          QStringLiteral("cancel"), QStringLiteral("none")}) {
        const QString previousMiddleAction = screenshot.middleMouseButtonAction();
        require(screenshot.setDoubleClickAction(action) &&
                    screenshot.doubleClickAction() == action &&
                    screenshot.middleMouseButtonAction() == previousMiddleAction,
                "double-click actions must round-trip without changing the middle-click action");
        require(screenshot.setMiddleMouseButtonAction(action) &&
                    screenshot.middleMouseButtonAction() == action &&
                    screenshot.doubleClickAction() == action,
                "middle-click actions must round-trip without changing the double-click action");
    }
    const std::pair<QString, QString> persistedActions[] = {
        {QStringLiteral("ocr"), QStringLiteral("ocr_copy")},
        {QStringLiteral("ocr_copy"), QStringLiteral("ocr")},
        {QStringLiteral("cancel"), QStringLiteral("none")},
        {QStringLiteral("none"), QStringLiteral("cancel")},
    };
    for (const auto& [doubleAction, middleAction] : persistedActions) {
        require(screenshot.setDoubleClickAction(doubleAction) &&
                    screenshot.setMiddleMouseButtonAction(middleAction) &&
                    applicationStorage.flushNow().success,
                "save independent screenshot mouse actions");
        applicationStorage.shutdown();
        static_cast<void>(initialize(executable, temporary.path()));
        require(screenshot.doubleClickAction() == doubleAction &&
                    screenshot.middleMouseButtonAction() == middleAction,
                "both screenshot mouse actions must survive restart independently");
        require(!screenshot.setDoubleClickAction(QStringLiteral("unsupported")) &&
                    !screenshot.setMiddleMouseButtonAction(QStringLiteral("unsupported")) &&
                    screenshot.doubleClickAction() == doubleAction &&
                    screenshot.middleMouseButtonAction() == middleAction,
                "invalid screenshot mouse actions must preserve both saved choices");
    }
    applicationStorage.shutdown();
}

void pinnedMouseActionSettingsRoundTrip() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create pinned mouse settings directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable),
            "failed to create pinned mouse settings executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::PinToScreenSettings pin;
    require(pin.doubleClickAction() == QStringLiteral("close") &&
                pin.middleMouseButtonAction() == QStringLiteral("reset_zoom"),
            "pinned mouse settings default to Close and Reset zoom");
    using namespace snow_shot::mouse;
    const Binding leftDouble{Kind::DoubleClick, Qt::LeftButton};
    const Bindings fixedBindings;
    require(fixedBindings.match(Category::Pinned, leftDouble) == Action::Close &&
                fixedBindings.get(Action::Thumbnail) == Binding{},
            "fixed pinned mouse bindings default to Close while Thumbnail mode stays unbound");
    require(pin.setDoubleClickAction(QStringLiteral("thumbnail_mode")) &&
                applicationStorage.flushNow().success,
            "save the pinned double-click action");
    applicationStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.path()));
    require(pin.doubleClickAction() == QStringLiteral("thumbnail_mode"),
            "a saved Thumbnail mode action survives a storage restart");
    for (const QString& action :
         {QStringLiteral("none"), QStringLiteral("reset_zoom"), QStringLiteral("thumbnail_mode"),
          QStringLiteral("hide_to_top"), QStringLiteral("show_text_recognition_results"),
          QStringLiteral("close"), QStringLiteral("destroy")}) {
        require(pin.setDoubleClickAction(action) && pin.doubleClickAction() == action &&
                    pin.setMiddleMouseButtonAction(action) &&
                    pin.middleMouseButtonAction() == action,
                "pinned mouse actions must round-trip through storage");
    }
    require(!pin.setDoubleClickAction(QStringLiteral("unsupported")) &&
                pin.doubleClickAction() == QStringLiteral("destroy") &&
                !pin.setMiddleMouseButtonAction(QStringLiteral("unsupported")) &&
                pin.middleMouseButtonAction() == QStringLiteral("destroy"),
            "invalid pinned mouse actions must preserve the saved choices");
    require(pin.setDoubleClickAction(QStringLiteral("show_text_recognition_results")) &&
                pin.middleMouseButtonAction() == QStringLiteral("destroy"),
            "selecting double-click recognition must preserve the middle-click action");
    require(applicationStorage.flushNow().success, "flush pinned mouse actions");
    applicationStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.path()));
    require(pin.doubleClickAction() == QStringLiteral("show_text_recognition_results") &&
                pin.middleMouseButtonAction() == QStringLiteral("destroy"),
            "pinned recognition and Destroy actions must survive a storage restart");
    require(pin.setMiddleMouseButtonAction(QStringLiteral("show_text_recognition_results")) &&
                pin.setDoubleClickAction(QStringLiteral("reset_zoom")),
            "middle-click recognition must be independently configurable");
    require(applicationStorage.flushNow().success, "flush middle-click recognition");
    applicationStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.path()));
    require(pin.doubleClickAction() == QStringLiteral("reset_zoom") &&
                pin.middleMouseButtonAction() == QStringLiteral("show_text_recognition_results"),
            "middle-click recognition must survive a storage restart");
    applicationStorage.shutdown();
}

void settingsAdaptersRoundTripAndRejectInvalidValues() {
    storage::ApplicationStorage::instance().shutdown();
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create settings adapter directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create settings executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());

    const storage::SystemSettings system;
    require(system.autoStartAtBoot() == storage::ConfigurationSchema::defaultValue(
                                            QStringLiteral("system/auto_start_at_boot"))
                                            .toBool(),
            "startup must use the platform default");
    require(system.setAutoStartAtBoot(!system.autoStartAtBoot()) &&
                system.autoStartAtBoot() == !storage::ConfigurationSchema::defaultValue(
                                                 QStringLiteral("system/auto_start_at_boot"))
                                                 .toBool(),
            "startup preference must round-trip through the typed adapter");

    const storage::InterfaceSettings interface;
    require(interface.themeMode() == QStringLiteral("system") &&
                interface.setThemeMode(QStringLiteral("DARK")) &&
                interface.themeMode() == QStringLiteral("dark") &&
                interface.setLanguage(QStringLiteral("zh-CN")) &&
                interface.language() == QStringLiteral("zh_CN") &&
                interface.setSkinDisplayMode(QStringLiteral("contain")) &&
                interface.skinDisplayMode() == QStringLiteral("contain") &&
                interface.setSkinOpacity(80) && interface.skinOpacity() == 80 &&
                interface.setSkinBlurLevel(2) && interface.skinBlurLevel() == 2 &&
                interface.setSkinMaskOpacity(60) && interface.skinMaskOpacity() == 60 &&
                interface.setSkinPath(QStringLiteral("D:/skins/main.snowskin")) &&
                interface.skinPath() == QStringLiteral("D:/skins/main.snowskin") &&
                !interface.setSkinDisplayMode(QStringLiteral("unsupported")),
            "interface and skin adapters must validate and round-trip");

    const storage::TextRecognitionSettings ocr;
    require(ocr.saveRecognitionResultAsImage() && ocr.setSaveRecognitionResultAsImage(false) &&
                !ocr.saveRecognitionResultAsImage() && ocr.showOriginalImagePreview() &&
                ocr.setShowOriginalImagePreview(false) && !ocr.showOriginalImagePreview() &&
                !ocr.showTextHighlighting() && ocr.setShowTextHighlighting(true) &&
                ocr.showTextHighlighting(),
            "OCR adapters must round-trip retained local recognition options");

    const storage::ScreenshotSettings screenshot;
    require(screenshot.doubleClickAction() == QStringLiteral("copy") &&
                screenshot.middleMouseButtonAction() == QStringLiteral("pin") &&
                screenshot.setDoubleClickAction(QStringLiteral("quick_save")) &&
                screenshot.setMiddleMouseButtonAction(QStringLiteral("ocr_copy")) &&
                screenshot.doubleClickAction() == QStringLiteral("quick_save") &&
                screenshot.middleMouseButtonAction() == QStringLiteral("ocr_copy") &&
                !screenshot.setDoubleClickAction(QStringLiteral("unsupported")) &&
                screenshot.hiDpiImageScaling() == QStringLiteral("disabled") &&
                screenshot.selectionResizeMode() == QStringLiteral("follow_mouse_movement") &&
                screenshot.restoreOriginalScreenColors() &&
                screenshot.setRestoreOriginalScreenColors(false) &&
                !screenshot.restoreOriginalScreenColors() &&
                screenshot.setImageSaveDirectory(QStringLiteral("D:/Captures")) &&
                screenshot.imageSaveDirectory() == QStringLiteral("D:/Captures") &&
                screenshot.setCompressionLevel(QStringLiteral("high")) &&
                screenshot.compressionLevel() == QStringLiteral("high") &&
                screenshot.setImageQuality(73) && screenshot.imageQuality() == 73 &&
                !screenshot.setImageQuality(101) &&
                screenshot.setManualSaveFilenameFormat(QStringLiteral("capture_{yyyyMMdd}")) &&
                screenshot.manualSaveFilenameFormat() == QStringLiteral("capture_{yyyyMMdd}"),
            "screenshot adapters must validate and round-trip retained settings");

    const storage::ExportTask task = storage::ExportTask::AutoSave;
    const storage::ExportTrigger trigger = storage::ExportTrigger::ScreenshotCopy;
    require(screenshot.setExportTasks(trigger, task) &&
                screenshot.exportTasks(trigger, storage::ScreenshotType::CurrentMonitor) == task &&
                screenshot.selectedExportTaskIds(trigger) ==
                    QStringList{QStringLiteral("auto_save")},
            "local export task selections must round-trip without online upload");

    const storage::RecordingSettings recording;
    require(recording.outputFormat() == QStringLiteral("mp4") &&
                recording.setOutputFormat(QStringLiteral("choose_at_export")) &&
                recording.outputFormat() == QStringLiteral("choose_at_export") &&
                recording.setLastTrimExportFormat(QStringLiteral("m4a")) &&
                recording.lastTrimExportFormat() == QStringLiteral("m4a") &&
                !recording.setLastTrimExportFormat(QStringLiteral("choose_at_export")) &&
                recording.setMicrophoneEnabled(true) && recording.microphoneEnabled() &&
                recording.setSystemAudioEnabled(true) && recording.systemAudioEnabled() &&
                recording.setMicrophoneGainDb(6) && recording.microphoneGainDb() == 6 &&
                recording.setSystemAudioGainDb(-3) && recording.systemAudioGainDb() == -3 &&
                recording.setPostProcessingEnabled(true) && recording.postProcessingEnabled() &&
                recording.setPostProcessingEffect(QStringLiteral("playback_time")) &&
                recording.postProcessingEffect() == QStringLiteral("playback_time") &&
                recording.setProgressBarSize(32) && recording.progressBarSize() == 32 &&
                recording.setVideoSaveDirectory(QStringLiteral("D:/Recordings")) &&
                recording.videoSaveDirectory() == QStringLiteral("D:/Recordings") &&
                recording.setVideoFilenameFormat(QStringLiteral("Recording_{yyyyMMdd}")) &&
                recording.videoFilenameFormat() == QStringLiteral("Recording_{yyyyMMdd}"),
            "recording adapters must round-trip formats, audio, and local post-processing");

    const storage::ScreenshotUiSettings ui;
    require(ui.selectionTransitionAnimation() == snow_shot::SelectionTransitionAnimation::Soft &&
                ui.setSelectionTransitionAnimation(snow_shot::SelectionTransitionAnimation::Fast) &&
                ui.selectionTransitionAnimation() ==
                    snow_shot::SelectionTransitionAnimation::Fast &&
                ui.setSelectionDisplayUnit(QStringLiteral("logical_pixels")) &&
                ui.selectionDisplayUnit() == QStringLiteral("logical_pixels") &&
                ui.setSelectionToolbarHidden(true) && ui.selectionToolbarHidden() &&
                ui.setColorPickerDisplayMode(QStringLiteral("always_show")) &&
                ui.colorPickerDisplayMode() == QStringLiteral("always_show") &&
                ui.setColorPickerCoordinateMode(QStringLiteral("relative")) &&
                ui.colorPickerCoordinateMode() == QStringLiteral("relative") &&
                ui.setColorPickerFormat(QStringLiteral("rgb")) &&
                ui.colorPickerFormat() == QStringLiteral("rgb") && ui.setShortcutHintOpacity(42) &&
                ui.shortcutHintOpacity() == 42 && !ui.setShortcutHintOpacity(101) &&
                ui.setShowEditSelectionToolbar(true) && ui.showEditSelectionToolbar(),
            "screenshot UI adapters must validate display and color-picker preferences");

    const storage::TraySettings tray;
    require(tray.enabled() && tray.setEnabled(false) && !tray.enabled() &&
                tray.setIcon(QStringLiteral("snow-dark")) &&
                tray.icon() == QStringLiteral("snow-dark") &&
                !tray.setIcon(QStringLiteral("unsupported")) &&
                tray.darkIcon() == QStringLiteral("inherit") &&
                tray.setCustomIcon(QStringLiteral("D:/tray.png")) &&
                tray.customIcon() == QStringLiteral("D:/tray.png"),
            "tray adapters must keep only basic icon and visibility settings");

    const storage::ScreenshotToolbarSettings toolbar;
    const auto pinnedLayout =
        toolbar.layout(storage::ScreenshotToolbarLayoutKind::PinnedActionTools);
    const auto drawingLayout = toolbar.layout(storage::ScreenshotToolbarLayoutKind::DrawingTools);
    const auto actionLayout = toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools);
    require(!pinnedLayout.positions.isEmpty() && !drawingLayout.positions.isEmpty() &&
                !actionLayout.positions.isEmpty() &&
                toolbar.setLayout(storage::ScreenshotToolbarLayoutKind::ActionTools,
                                  {{}, {QStringLiteral("copy")}}) &&
                toolbar.layout(storage::ScreenshotToolbarLayoutKind::ActionTools).hidden ==
                    QStringList{QStringLiteral("copy")},
            "toolbar layout adapters must preserve retained screenshot and pinned tools");

    const storage::ScreenshotShortcutSettings screenshotShortcuts;
    const storage::DrawingShortcutSettings drawingShortcuts;
    const storage::PinToScreenShortcutSettings pinnedShortcuts;
    const storage::ScreenRecordingShortcutSettings recordingShortcuts;
    require(screenshotShortcuts.allShortcuts().size() == 33 &&
                drawingShortcuts.allShortcuts().size() == 19 &&
                pinnedShortcuts.allShortcuts().size() == 43 &&
                recordingShortcuts.allShortcuts().size() == 6 &&
                portable(screenshotShortcuts.shortcuts(QStringLiteral("qr_code_recognition"))) ==
                    QStringList{QStringLiteral("Ctrl+Q")} &&
                portable(pinnedShortcuts.shortcuts(QStringLiteral("copy_to_clipboard"))) ==
                    QStringList{QStringLiteral("Ctrl+C")} &&
                !screenshotShortcuts.setShortcuts(QStringLiteral("unsupported"),
                                                  {QStringLiteral("Q")}) &&
                screenshotShortcuts.setShortcuts(QStringLiteral("save_as_file"),
                                                 {QStringLiteral("Alt+S")}) &&
                portable(screenshotShortcuts.shortcuts(QStringLiteral("save_as_file"))) ==
                    QStringList{QStringLiteral("Alt+S")},
            "shortcut adapters must expose only retained screenshot, pinned, drawing, and "
            "recording actions");

    require(applicationStorage.flushNow().success,
            "new settings adapter mutations must be flushable");
    applicationStorage.shutdown();
    static_cast<void>(initialize(executable, temporary.path()));
    require(storage::InterfaceSettings().themeMode() == QStringLiteral("dark") &&
                storage::InterfaceSettings().language() == QStringLiteral("zh_CN") &&
                storage::ScreenshotSettings().doubleClickAction() == QStringLiteral("quick_save") &&
                storage::RecordingSettings().outputFormat() == QStringLiteral("choose_at_export") &&
                storage::ScreenshotUiSettings().selectionTransitionAnimation() ==
                    snow_shot::SelectionTransitionAnimation::Fast &&
                !storage::TraySettings().enabled(),
            "selected settings must survive storage restart");
    storage::ApplicationStorage::instance().shutdown();
}

void cursorScenarioSettingsMigrateAndPersist() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create invalid cursor setting directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    writeBytes(config, QByteArrayLiteral("{\n"
                                         "  \"storage\": {\"schema_version\": 1},\n"
                                         "  \"screenshot\": {\"capture_cursor\": \"enabled\"}\n"
                                         "}\n"));
    storage::ConfigurationStore store(config, true, true, 60000);
    const QString key = QStringLiteral("screenshot/capture_cursor");
    require(store.value(key) == QJsonArray{} && store.isDirty() && store.flushNow().success &&
                readObject(config)
                        .value(QStringLiteral("screenshot"))
                        .toObject()
                        .value(QStringLiteral("capture_cursor")) == QJsonArray{},
            "invalid cursor settings must be repaired to an empty list");
    for (const bool enabled : {false, true}) {
        const QJsonArray expected =
            enabled ? QJsonArray{QStringLiteral("normal_screenshot")} : QJsonArray{};
        const QString path = config + QString::number(int(enabled));
        const QJsonObject version{
            {QStringLiteral("schema_version"), storage::ConfigurationSchema::currentVersion()}};
        const QJsonObject group{{QStringLiteral("capture_cursor"), enabled}};
        writeBytes(path, QJsonDocument(QJsonObject{{QStringLiteral("storage"), version},
                                                   {QStringLiteral("screenshot"), group}})
                             .toJson());
        storage::ConfigurationStore migrated(path, true, true, 60000);
        require(migrated.value(key) == expected && migrated.flushNow().success &&
                    readObject(path)
                            .value(QStringLiteral("screenshot"))
                            .toObject()
                            .value(QStringLiteral("capture_cursor")) == expected &&
                    migrated.applySnapshot({{key, enabled}}) && migrated.value(key) == expected,
                "legacy cursor booleans must migrate without opting in direct captures");
        const auto archive = path + QStringLiteral(".zip");
        require(storage::ConfigurationArchive::write(archive, {{key, enabled}},
                                                     storage::ConfigurationSchema::currentVersion())
                    .isEmpty(),
                "create a legacy cursor archive");
        const auto imported = storage::ConfigurationArchive::read(archive);
        require(imported.isValid() && imported.values.value(key) == expected &&
                    imported.explicitlyImported.contains(key),
                "archive imports preserve the legacy cursor preference");
    }
    const auto normalized = storage::ConfigurationSchema::normalize(
        key, QJsonArray{QStringLiteral(" Current_Monitor "), QStringLiteral("unknown"), true,
                        QStringLiteral("current_monitor"), QStringLiteral("focused_window")});
    require(normalized.valid && normalized.changed &&
                normalized.value ==
                    QJsonArray{QStringLiteral("current_monitor"), QStringLiteral("focused_window")},
            "cursor scenarios must use the standard canonical list rules");
    const QStringList direct{QStringLiteral("current_monitor"), QStringLiteral("focused_window")};
    require(store.setValue(key, QJsonArray::fromStringList(direct)) && store.flushNow().success,
            "persist both direct cursor scenarios");
    storage::ConfigurationStore reloaded(config, true, true, 60000);
    require(reloaded.value(key) == QJsonArray::fromStringList(direct),
            "direct cursor defaults survive restart independently of normal screenshots");
}

void smartSelectionAccessorAndSignal() {
    using snow_shot::SmartSelectionMode;
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create smart-selection directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create smart-selection executable directory");
    auto& app = initialize(executable, temporary.path());
    const QString key = QStringLiteral("screenshot_selection/smart_selection");
    require(app.smartSelectionMode() == SmartSelectionMode::WindowSubElement,
            "smart selection must default to window sub-elements");
    int changes = 0;
    auto observed = SmartSelectionMode::WindowSubElement;
    const auto connection =
        QObject::connect(&app, &storage::ApplicationStorage::smartSelectionModeChanged,
                         [&changes, &observed](SmartSelectionMode mode) {
                             ++changes;
                             observed = mode;
                         });
    for (const auto mode : {SmartSelectionMode::Window, SmartSelectionMode::Disabled,
                            SmartSelectionMode::WindowSubElement}) {
        const int before = changes;
        require(app.requestSmartSelectionMode(mode) && app.smartSelectionMode() == mode &&
                    observed == mode && changes == before + 1 && app.flushNow().success,
                "each smart selection mode must persist and signal once");
        storage::ConfigurationStore reloaded(
            QDir(app.configurationDirectory()).filePath(QStringLiteral("config.json")), true, true,
            60000);
        require(reloaded.value(key) == snow_shot::smartSelectionModeId(mode),
                "smart selection mode must survive reload");
    }
    require(!app.configuration().setValue(key, QStringLiteral("unknown")) &&
                !app.configuration().setValue(key, true),
            "live writes must reject invalid or legacy mode values");
    QObject::disconnect(connection);
}

void legacyShutterSoundSettingsMigrate() {
    const QString key = QStringLiteral("screenshot/shutter_sound_notification");
    const QString obsolete = QStringLiteral("screenshot_sound_notification");
    const QString direct = QStringLiteral("direct_capture");
    const QString normal = QStringLiteral("normal_screenshot");
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated shutter sound migration storage");
    const QString path = temporary.filePath(QStringLiteral("config.json"));
    const auto verify = [&](QJsonValue shutter, QJsonValue screenshot, QJsonArray expected) {
        const QJsonObject group{{QStringLiteral("shutter_sound_notification"), shutter},
                                {obsolete, screenshot}};
        writeBytes(path,
                   QJsonDocument(QJsonObject{{QStringLiteral("storage"),
                                              QJsonObject{{QStringLiteral("schema_version"), 7}}},
                                             {QStringLiteral("screenshot"), group}})
                       .toJson());
        storage::ConfigurationStore store(path, true, true, 60000);
        require(store.value(key) == expected &&
                    store.value(QStringLiteral("screenshot/play_shutter_sound_on_export")) ==
                        false &&
                    store.flushNow().success,
                "migrated shutter sound keeps its scenarios and defaults to capture timing");
        const auto saved = readObject(path).value(QStringLiteral("screenshot")).toObject();
        require(saved.value(QStringLiteral("shutter_sound_notification")) == expected &&
                    !saved.contains(obsolete),
                "the combined scenario selection must replace the obsolete setting on disk");
    };
    const auto missing = QJsonValue(QJsonValue::Undefined);
    verify(true, false, {direct});
    verify(false, true, {normal});
    verify(true, true, {direct, normal});
    verify(false, false, {});
    verify(missing, true, {direct, normal});
    verify(false, missing, {});
    verify(QJsonArray{QStringLiteral("disabled")}, missing, {});
    verify(QJsonArray{normal}, false, {normal});
}

void smartSelectionLegacyValuesMigrate() {
    const QString key = QStringLiteral("screenshot_selection/smart_selection");
    const QString targetKey = QStringLiteral("screenshot_selection/selection_target");
    QTemporaryDir temporary;
    require(temporary.isValid(), "smart-selection migration requires isolated storage");
    int fixture = 0;
    const auto verify = [&](QJsonValue value, QJsonValue target, const QString& expected) {
        QJsonObject selection;
        if (!value.isUndefined())
            selection.insert(QStringLiteral("smart_selection"), value);
        if (!target.isUndefined())
            selection.insert(QStringLiteral("selection_target"), target);
        const QString path =
            temporary.filePath(QString::number(fixture++) + QStringLiteral(".json"));
        writeBytes(path,
                   QJsonDocument(QJsonObject{{QStringLiteral("storage"),
                                              QJsonObject{{QStringLiteral("schema_version"), 1}}},
                                             {QStringLiteral("screenshot_selection"), selection}})
                       .toJson());
        storage::ConfigurationStore store(path, true, true, 60000);
        require(store.value(key) == expected && store.flushNow().success,
                "legacy smart selection must preserve the effective target");
        const auto stored =
            readObject(path).value(QStringLiteral("screenshot_selection")).toObject();
        require(stored.value(QStringLiteral("smart_selection")) == expected &&
                    !stored.contains(QStringLiteral("selection_target")),
                "migration must persist the mode and remove the obsolete target");
        QMap<QString, QJsonValue> legacy;
        if (!value.isUndefined())
            legacy.insert(key, value);
        if (!target.isUndefined())
            legacy.insert(targetKey, target);
        const auto migrated = storage::ConfigurationSchema::migrateLegacyValues(legacy);
        require(migrated.value(key) == expected && !migrated.contains(targetKey) &&
                    storage::ConfigurationSchema::migrateLegacyValues(migrated) == migrated,
                "archive migration must remove legacy targets and be idempotent");
    };
    verify(false, QStringLiteral("window_sub_element"), QStringLiteral("window"));
    verify(true, QStringLiteral("window"), QStringLiteral("window"));
    verify(true, QJsonValue(QJsonValue::Undefined), QStringLiteral("window_sub_element"));
    verify(QJsonValue(QJsonValue::Undefined), QStringLiteral("window"), QStringLiteral("window"));
    verify(true, QStringLiteral("invalid"), QStringLiteral("window_sub_element"));
    verify(QStringLiteral("disabled"), QStringLiteral("window"), QStringLiteral("disabled"));
    verify(QStringLiteral("window_sub_element"), QStringLiteral("window"),
           QStringLiteral("window_sub_element"));
}

void unknownFieldsArePreserved() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create unknown-field directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    writeBytes(config,
               QByteArrayLiteral("{\n"
                                 "  \"storage\": {\"schema_version\": 1, \"future_flag\": true},\n"
                                 "  \"interface\": {\"theme_mode\": \"light\"},\n"
                                 "  \"extension\": {\"nested\": [1, 2, 3]}\n"
                                 "}\n"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(store.setValue(QStringLiteral("interface/sidebar_collapsed"), true) &&
                store.flushNow().success,
            "failed to update document containing unknown fields");
    const QJsonObject root = readObject(config);
    require(root.value(QStringLiteral("storage"))
                    .toObject()
                    .value(QStringLiteral("future_flag"))
                    .toBool() &&
                root.value(QStringLiteral("extension"))
                        .toObject()
                        .value(QStringLiteral("nested"))
                        .toArray()
                        .size() == 3,
            "unknown schema fields were erased");
}

void malformedConfigurationIsCopiedAndReplaced() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create malformed directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    writeBytes(config, QByteArrayLiteral("{broken"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(store.compatibility() == storage::ConfigurationCompatibility::RecoveredDefaults &&
                store.isDirty(),
            "malformed configuration did not load recoverable defaults");
    require(!QDir(temporary.path())
                 .entryInfoList({QStringLiteral("config.json.corrupt.*.json")}, QDir::Files)
                 .isEmpty(),
            "malformed configuration was not copied to a corrupt backup");
    require(store.flushNow().success &&
                readObject(config)
                        .value(QStringLiteral("storage"))
                        .toObject()
                        .value(QStringLiteral("schema_version"))
                        .toInt() == storage::ConfigurationSchema::currentVersion(),
            "malformed configuration was not replaced cleanly");

    const QString expiredBackup =
        QDir(temporary.path())
            .filePath(QStringLiteral("config.json.corrupt.20000101T000000000Z.json"));
    writeBytes(expiredBackup, QByteArrayLiteral("old"));
    QFile expiredFile(expiredBackup);
    require(expiredFile.open(QIODevice::ReadWrite), "failed to open aged corrupt backup");
    require(expiredFile.setFileTime(QDateTime::currentDateTimeUtc().addDays(-31),
                                    QFileDevice::FileModificationTime),
            "failed to age corrupt configuration backup");
    expiredFile.close();
    storage::ConfigurationStore cleanup(config, true, true, 60000);
    require(!QFileInfo::exists(expiredBackup) &&
                !QDir(temporary.path())
                     .entryInfoList({QStringLiteral("config.json.corrupt.*.json")}, QDir::Files)
                     .isEmpty(),
            "expired corrupt configuration backups were not cleaned up");

    writeBytes(config, QByteArrayLiteral("{\"storage\": {}}"));
    storage::ConfigurationStore missingVersion(config, true, true, 60000);
    require(missingVersion.compatibility() ==
                storage::ConfigurationCompatibility::RecoveredDefaults,
            "missing schema version was not treated as corrupt");
}

void futureVersionIsReadOnly() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create future-version directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    const int futureVersion = storage::ConfigurationStore::currentSchemaVersion() + 1;
    writeBytes(
        config,
        QJsonDocument(
            QJsonObject{{QStringLiteral("storage"),
                         QJsonObject{{QStringLiteral("schema_version"), futureVersion}}},
                        {QStringLiteral("interface"),
                         QJsonObject{{QStringLiteral("theme_mode"), QStringLiteral("dark")}}},
                        {QStringLiteral("future"), QJsonObject{{QStringLiteral("value"), 42}}}})
            .toJson());
    const QByteArray original = readBytes(config);
    storage::ConfigurationStore store(config, true, true, 60000);
    bool rejected = false;
    QObject::connect(&store, &storage::ConfigurationStore::mutationRejected,
                     [&rejected](const QString&, const QString&) { rejected = true; });
    require(store.compatibility() == storage::ConfigurationCompatibility::FutureVersion &&
                !store.isWritable() &&
                store.value(QStringLiteral("interface/theme_mode")).toString() ==
                    QStringLiteral("dark") &&
                !store.setValue(QStringLiteral("interface/theme_mode"), QStringLiteral("light")) &&
                rejected && store.flushNow().success && readBytes(config) == original,
            "future configuration was not loaded conservatively in read-only mode");

    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create future-version executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::StorageStatus status = applicationStorage.status();
    require(status.effectiveMode == storage::StorageMode::FutureVersionReadOnly &&
                !status.writeAvailable &&
                status.configurationCompatibility ==
                    storage::ConfigurationCompatibility::FutureVersion &&
                !applicationStorage.configuration().isWritable(),
            "application storage did not propagate future-version read-only mode");
}

void failedWriteCanBeRetried() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create retry directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    require(QDir().mkpath(config), "failed to create blocking config directory");
    storage::ConfigurationStore store(config, true, true, 60000);
    require(!store.flushNow().success && store.isDirty(),
            "failed configuration write did not remain dirty");
    require(QDir(config).removeRecursively(), "failed to remove blocking config directory");
    require(store.flushNow().success && !store.isDirty() && QFileInfo::exists(config),
            "configuration write did not recover on retry");
}

void checkpointAttemptsIndependentWrites() {
    for (const bool blockConfiguration : {false, true}) {
        QTemporaryDir fixture;
        require(fixture.isValid(), "checkpoint needs isolated storage");
        const QString root = fixture.filePath(QStringLiteral("data"));
        auto& app = storage::ApplicationStorage::instance();
        storage::StorageInitializationOptions options{fixture.filePath(QStringLiteral("bin")), root,
                                                      60000};
        options.isolateAuxiliaryStorage = true;
        require(app.initialize(options).success && app.checkpoint().result().success,
                "checkpoint fixture initialized and settled");
        const QString config = QDir(root).filePath(QStringLiteral("config.json"));
        const QString pinIndex =
            QDir(root).filePath(QStringLiteral("pinned_windows_v2/index.json"));
        require(!QFileInfo::exists(pinIndex) || QFile::remove(pinIndex),
                "remove only the isolated pin manifest before blocking publication");
        require(QDir().mkpath(pinIndex), "block atomic pin manifest publication");
        auto groups = app.pinnedWindows().groups();
        groups.append({QStringLiteral("00000000-0000-0000-0000-000000000001"),
                       QStringLiteral("Checkpoint"), false});
        require(app.pinnedWindows().setGroups(groups, QStringLiteral("default")).success,
                "valid pin group change accepted before the checkpoint");
        require(app.configuration().setValue(QStringLiteral("interface/theme_mode"),
                                             QStringLiteral("dark")),
                "independent configuration change accepted before the checkpoint");
        if (blockConfiguration) {
            require(QFile::remove(config) && QDir().mkdir(config),
                    "block only the isolated configuration publication");
        }
        const auto checkpoint = app.checkpoint();
        require(!checkpoint.pinnedWindows.success &&
                    checkpoint.configuration.success == !blockConfiguration &&
                    !checkpoint.result().success &&
                    checkpoint.result().error == checkpoint.pinnedWindows.error &&
                    app.configuration().isDirty() == blockConfiguration,
                "pin failure cannot skip independent configuration attempt or hide either result");
        if (!blockConfiguration) {
            require(readObject(config)
                            .value(QStringLiteral("interface"))
                            .toObject()
                            .value(QStringLiteral("theme_mode")) == QStringLiteral("dark"),
                    "configuration is durable despite failed pin checkpoint");
        }
        require(QDir().rmdir(pinIndex) && (!blockConfiguration || QDir().rmdir(config)) &&
                    app.checkpoint().result().success,
                "explicit checkpoint retries each failed repository after fixture recovery");
        app.shutdown();
    }

    QTemporaryDir fixture;
    const QString root = fixture.filePath(QStringLiteral("data"));
    const QString config = QDir(root).filePath(QStringLiteral("config.json"));
    const QByteArray future =
        QByteArrayLiteral("{\"storage\":{\"schema_version\":999},\"future\":true}");
    writeBytes(config, future);
    auto& app = storage::ApplicationStorage::instance();
    storage::StorageInitializationOptions options{fixture.filePath(QStringLiteral("bin")), root,
                                                  60000};
    options.isolateAuxiliaryStorage = true;
    require(app.initialize(options).success, "future read-only checkpoint fixture initialized");
    const auto checkpoint = app.checkpoint();
    require(checkpoint.configuration.success && !checkpoint.pinnedWindows.success &&
                !checkpoint.result().success && readBytes(config) == future,
            "clean read-only configuration is a no-op and pin writeability policy stays explicit");
    app.shutdown();
}

void checkpointReservesItsSnapshotAndWrites() {
    QTemporaryDir fixture;
    auto& app = storage::ApplicationStorage::instance();
    storage::StorageInitializationOptions options{fixture.filePath(QStringLiteral("bin")),
                                                  fixture.filePath(QStringLiteral("data")), 60000};
    options.isolateAuxiliaryStorage = true;
    require(app.initialize(options).success, "reentrant checkpoint fixture initialized");
    int snapshots = 0;
    const auto connection =
        QObject::connect(&app, &storage::ApplicationStorage::checkpointRequested, &app, [&] {
            ++snapshots;
            require(!app.checkpoint().result().success,
                    "nested checkpoint cannot recursively acquire the same snapshot");
#ifdef Q_OS_WIN
            require(!app.requestDirectoryChange(fixture.filePath(QStringLiteral("target")), true)
                         .success,
                    "relocation cannot change roots while a checkpoint is taking its snapshot");
#endif
            require(app.configuration().setValue(QStringLiteral("interface/theme_mode"),
                                                 QStringLiteral("dark")),
                    "snapshot callbacks can capture their final metadata");
        });
    require(app.checkpoint().result().success && snapshots == 1 && !app.configuration().isDirty() &&
                app.configurationDirectory() == options.appDataDirectory,
            "one checkpoint persists the GUI snapshot against its original root");
    QObject::disconnect(connection);
    require(app.checkpoint().result().success,
            "checkpoint reservation is released after completion");
    app.shutdown();
}

void checkpointRevalidatesStorageAfterSnapshot() {
    enum class Change { Shutdown, ReplaceRoot, ReplaceRepositories };
    for (const auto change : {Change::Shutdown, Change::ReplaceRoot, Change::ReplaceRepositories}) {
        QTemporaryDir fixture;
        auto& app = storage::ApplicationStorage::instance();
        storage::StorageInitializationOptions options{fixture.filePath(QStringLiteral("bin")),
                                                      fixture.filePath(QStringLiteral("source")),
                                                      60000};
        options.isolateAuxiliaryStorage = true;
        require(app.initialize(options).success && app.checkpoint().result().success,
                "snapshot lifecycle fixture initialized and settled");
        const QString currentRoot = change == Change::ReplaceRoot
                                        ? fixture.filePath(QStringLiteral("replacement"))
                                        : options.appDataDirectory;
        int snapshots = 0;
        const auto connection =
            QObject::connect(&app, &storage::ApplicationStorage::checkpointRequested, &app, [&] {
                ++snapshots;
                app.shutdown();
                if (change != Change::Shutdown) {
                    auto next = options;
                    next.appDataDirectory = currentRoot;
                    require(app.initialize(next).success &&
                                app.configuration().setValue(QStringLiteral("interface/theme_mode"),
                                                             QStringLiteral("dark")),
                            "snapshot callback replaces storage and accepts a new mutation");
                }
            });
        const auto checkpoint = app.checkpoint();
        require(snapshots == 1 && !checkpoint.configuration.success &&
                    !checkpoint.pinnedWindows.success &&
                    app.isInitialized() == (change != Change::Shutdown) &&
                    app.configurationDirectory() == currentRoot,
                "checkpoint rejects changed lifecycle ownership after its GUI snapshot");
        if (change != Change::Shutdown)
            require(app.configuration().isDirty(),
                    "aborted checkpoint does not persist replacement repositories");
        QObject::disconnect(connection);
        if (change == Change::Shutdown)
            require(app.initialize(options).success, "restore shutdown checkpoint fixture");
        require(app.checkpoint().result().success,
                "rejected snapshot releases its reservation for the current storage owner");
        app.shutdown();
    }
}

void concurrentFlushKeepsLatestRevision() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create concurrency directory");
    const QString config = QDir(temporary.path()).filePath(QStringLiteral("config.json"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(store.flushNow().success, "failed to write concurrency defaults");

    std::atomic<bool> start{false};
    std::thread first([&store, &start]() {
        while (!start.load()) {
            std::this_thread::yield();
        }
        for (int index = 0; index < 50; ++index) {
            static_cast<void>(
                store.setValue(QStringLiteral("interface/sidebar_collapsed"), index % 2 == 0));
            static_cast<void>(store.flushNow());
        }
    });
    std::thread second([&store, &start]() {
        while (!start.load()) {
            std::this_thread::yield();
        }
        for (int index = 0; index < 50; ++index) {
            static_cast<void>(
                store.setValue(QStringLiteral("interface/theme_mode"),
                               index % 2 == 0 ? QStringLiteral("dark") : QStringLiteral("light")));
            static_cast<void>(store.flushNow());
        }
    });
    start = true;
    first.join();
    second.join();
    require(store.setValues({
                {QStringLiteral("interface/sidebar_collapsed"), true},
                {QStringLiteral("interface/theme_mode"), QStringLiteral("dark")},
            }) &&
                store.flushNow().success,
            "failed to flush final concurrent revision");
    const QJsonObject interface = readObject(config).value(QStringLiteral("interface")).toObject();
    require(interface.value(QStringLiteral("sidebar_collapsed")).toBool() &&
                interface.value(QStringLiteral("theme_mode")).toString() == QStringLiteral("dark"),
            "an older concurrent snapshot overwrote the latest revision");
}

void persistedSelectionCodecIsCanonicalAndStrict() {
    storage::PersistedSelection selection;
    selection.rectangle = QRect(4, 5, 120, 80);
    selection.cornerRadius = 8;
    selection.shadowWidth = 3;
    selection.shadowColor = QColor(10, 20, 30, 120);
    selection.lockAspectRatio = true;
    const QJsonObject encoded = storage::persistedSelectionToJson(selection);
    const auto decoded = storage::normalizePersistedSelection(encoded);
    require(decoded.valid && decoded.value == selection && !decoded.changed,
            "persisted selection codec did not round-trip canonically");

    QJsonObject malformed = encoded;
    malformed.insert(QStringLiteral("corner_radius"), 257);
    require(!storage::normalizePersistedSelection(malformed).valid,
            "persisted selection codec accepted an out-of-range radius");
}

void idlePinnedRetentionSweepPreservesQuietPeriod() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create quiet retention fixture");
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create quiet retention executable directory");
    auto& applicationStorage = initialize(executable, temporary.path(), 60000);
    require(applicationStorage.flushNow().success, "flush startup storage tasks before idle sweep");
    auto& activity = snow_shot::runtime::RuntimeActivityTracker::shared();
    QElapsedTimer timer;
    timer.start();
    while (activity.snapshot().activeCount != 0 && timer.elapsed() < 5000) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(activity.snapshot().activeCount == 0, "startup work eventually releases its leases");
    const auto before = activity.snapshot();
    applicationStorage.requestPinnedWindowRetentionCleanup(false);
    timer.restart();
    while (activity.snapshot().activeCount != 0 && timer.elapsed() < 5000) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto after = activity.snapshot();
    require(after.activeCount == 0 && after.generation > before.generation,
            "periodic retention reserves admission through its actual worker completion");
    require(after.idlePeriod == before.idlePeriod && after.lastActivity == before.lastActivity,
            "a no-op periodic retention sweep preserves the user quiet period");
    applicationStorage.shutdown();
}

void pendingClosedPinsReceiveBackgroundRetentionCleanup() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create pin retention directory");
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "failed to create pin retention executable directory");
    auto& applicationStorage = initialize(executable, temporary.path(), 60000);
    auto& repository = applicationStorage.pinnedWindows();
    auto policy = repository.policy();
    policy.maxEntries = 1;
    require(repository.setPolicy(policy).success, "set closed-pin retention limit");

    const auto makeRecord = [](const QString& id) {
        storage::PinnedWindowRecord record;
        record.id = id;
        record.sourceKind = storage::PinnedWindowSourceKind::ClipboardText;
        record.originalText = QStringLiteral("Pinned text");
        record.nativeGeometry = QRect(0, 0, 2, 2);
        record.canvasSourceRect = QRectF(record.nativeGeometry);
        record.contentCanvasRect = record.canvasSourceRect;
        record.surfaceCanvasRect = record.canvasSourceRect;
        record.initialWindowSize = record.nativeGeometry.size();
        return record;
    };
    const QString firstId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString secondId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    repository.reserveCreation(firstId);
    repository.reserveCreation(secondId);
    require(repository.markClosedDeferred(firstId).success &&
                repository.markClosedDeferred(secondId).success,
            "record closes before their sources are saved");
    require(repository.createReserved(makeRecord(firstId)).success &&
                repository.createReserved(makeRecord(secondId)).success &&
                repository.summaries().size() == 2,
            "pending closed sources are retained until cleanup runs");

    applicationStorage.requestPinnedWindowRetentionCleanup();
    QElapsedTimer timer;
    timer.start();
    while (repository.summaries().size() != 1 && timer.elapsed() < 5000) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto records = repository.summaries();
    require(records.size() == 1 && records.front().id == secondId && records.front().ignored,
            "background cleanup prunes the oldest pending closed pin");

    const QString thirdId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    require(repository.upsert(makeRecord(thirdId)).success &&
                repository.markClosedDeferred(thirdId).success &&
                repository.loadRecord(thirdId)->ignored,
            "ordinary close state is visible before background cleanup");
    applicationStorage.requestPinnedWindowRetentionCleanup();
    applicationStorage.shutdown();
    auto& reopened = initialize(executable, temporary.path(), 60000);
    const auto persisted = reopened.pinnedWindows().summaries();
    require(persisted.size() == 1 && persisted.front().id == thirdId,
            "shutdown drains pending pin retention cleanup before flushing");
    reopened.shutdown();
}

void isolatedInitializationPreservesApplicationAuxiliaryStorage() {
    auto& app = storage::ApplicationStorage::instance();
    app.shutdown();
    QTemporaryDir fixture;
    const QString recordingDirectory =
        storage::StorageUsageTracker::defaultRecordingTempDirectory();
    const QString recording = QDir(recordingDirectory).filePath(QStringLiteral("old.pcm"));
    const QString diagnostic = fixture.filePath(QStringLiteral("external-logs/sentinel.log"));
    writeBytes(recording, QByteArrayLiteral("recording"));
    setLastModified(recording, QDateTime::currentDateTime().addDays(-1));
    writeBytes(diagnostic, QByteArrayLiteral("diagnostic"));
    auto& diagnostics = snow_shot::diagnostics::DiagnosticsService::instance();
    snow_shot::diagnostics::DiagnosticsOptions logOptions;
    logOptions.directories = {QFileInfo(diagnostic).absolutePath()};
    logOptions.installMessageHandler = false;
    logOptions.enableCrashCapture = false;
    require(diagnostics.initialize(logOptions), "initialize disposable diagnostic root");
    const auto cleanup = qScopeGuard([&] {
        app.shutdown();
        diagnostics.shutdown();
        QFile::remove(recording);
        QDir().rmdir(recordingDirectory);
    });

    storage::StorageInitializationOptions options{fixture.filePath(QStringLiteral("bin")),
                                                  fixture.filePath(QStringLiteral("probe")), 60000};
    options.isolateAuxiliaryStorage = true;
    require(app.initialize(options).success && app.flushNow().success,
            "isolated storage initializes without touching application-global caches");
    app.requestStorageUsageRefresh();
    require(app.flushNow().success, "isolated usage refresh drains");
    const auto usage = app.status().appUsage;
    require(usage.recordingTempBytes == 0 && usage.diagnosticsBytes == 0,
            "isolated usage snapshot excludes application-global roots");
    require(app.requestRecordingTempClearAsync().get().success,
            "isolated recording cleanup remains confined to the isolated scope");
    require(app.flushNow().success && readBytes(recording) == "recording" &&
                readBytes(diagnostic) == "diagnostic",
            "isolated maintenance preserves every external sentinel");
}

void appUsageScanAndCacheCleanup() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create app usage directory");
    storage::ApplicationStorage::instance().shutdown();
    const auto shutdown = qScopeGuard([] { storage::ApplicationStorage::instance().shutdown(); });
    const QString executable = QDir(temporary.path()).filePath(QStringLiteral("bin"));
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("root"));
    auto& applicationStorage = initialize(executable, root, 60000);
    require(applicationStorage.flushNow().success, "initial flush must succeed");
    require(!applicationStorage.status().appUsage.scanning,
            "a flushed storage must not report scanning");

    const QString recordingTemp = storage::StorageUsageTracker::defaultRecordingTempDirectory();
    QDir(recordingTemp).removeRecursively();
    const QString staleRecording = QDir(recordingTemp).filePath(QStringLiteral("stale.pcm"));
    const QString activeRecording = QDir(recordingTemp).filePath(QStringLiteral("active.pcm"));
    writeBytes(staleRecording, QByteArray(32, 'x'));
    writeBytes(activeRecording, QByteArray(48, 'x'));
    setLastModified(staleRecording, QDateTime::currentDateTime().addSecs(-7200));
    setLastModified(activeRecording, QDateTime::currentDateTime().addSecs(3600));
    writeBytes(QDir(root).filePath(QStringLiteral("pinned_windows_v2/index.json")),
               QByteArray(30, 'x'));
    writeBytes(QDir(root).filePath(QStringLiteral("assets/ocr/model.bin")), QByteArray(150, 'x'));

    applicationStorage.requestStorageUsageRefresh();
    require(applicationStorage.flushNow().success, "post-scan flush must succeed");
    const storage::StorageStatus scanned = applicationStorage.status();
    require(!scanned.appUsage.scanning, "a refreshed storage must not report scanning");
    require(scanned.appUsage.pinnedWindowBytes == 30,
            "pinned window bytes must match the test payload");
    require(scanned.appUsage.ocrAssetBytes == 150, "ocr asset bytes must match the test payload");
    require(scanned.appUsage.recordingTempBytes == 80,
            "recording temp bytes must match the test payloads");
    require(scanned.appUsage.otherBytes > 0,
            "other bytes must cover the materialized configuration");
    require(scanned.appUsage.totalBytes() ==
                30 + 150 + 80 + scanned.appUsage.otherBytes + scanned.appUsage.diagnosticsBytes,
            "total app usage must be the sum of all retained categories");

    QObject completionObserver;
    int clearNotifications = 0;
    storage::StorageCacheKind lastCleared = storage::StorageCacheKind::RecordingTemp;
    QObject::connect(&applicationStorage, &storage::ApplicationStorage::cacheClearFinished,
                     &completionObserver, [&](storage::StorageCacheKind kind, bool success) {
                         require(success, "cache clear notification reports successful cleanup");
                         lastCleared = kind;
                         ++clearNotifications;
                     });
    const auto recordingClear = applicationStorage.requestRecordingTempClearAsync();
    require(recordingClear.valid() && recordingClear.get().success,
            "recording temp clear did not complete successfully");
    require(applicationStorage.flushNow().success, "post-recording-clear flush must succeed");
    waitUntil(
        [&] {
            return clearNotifications == 1 &&
                   lastCleared == storage::StorageCacheKind::RecordingTemp &&
                   !applicationStorage.status().cacheClearing;
        },
        "recording cache clear remained busy after completion");
    require(!QFile::exists(staleRecording), "recording temp clear left stale files behind");
    require(QFile::exists(activeRecording), "recording temp clear must keep active-session files");
    require(applicationStorage.status().appUsage.recordingTempBytes == 48,
            "recording temp bytes must only cover the active session after the clear");
}

} // namespace

class LifetimeObservedApplication final : public QCoreApplication {
  public:
    using QCoreApplication::QCoreApplication;

    int quitObserverCount() const {
        return receivers(SIGNAL(aboutToQuit()));
    }
};

int applicationDestructionChild(int& argc, char** argv) {
    storage::ApplicationStorage* applicationStorage = nullptr;
    storage::ConfigurationStore* configuration = nullptr;
    storage::PinnedWindowRepository* pins = nullptr;
    {
        LifetimeObservedApplication application(argc, argv);
        const QString directory = application.arguments().at(2);
        applicationStorage = &storage::ApplicationStorage::instance();
        require(
            applicationStorage
                ->initialize({QDir(directory).filePath(QStringLiteral("bin")), directory, 60000})
                .success,
            "no-exec storage host must initialize");
        configuration = &applicationStorage->configuration();
        pins = &applicationStorage->pinnedWindows();
        require(storage::ScreenshotSettings().setCursorScenarios({}) &&
                    applicationStorage->flushNow().success &&
                    storage::ScreenshotSettings().setCursorScenarios(
                        {QStringLiteral("normal_screenshot")}) &&
                    configuration->isDirty(),
                "no-exec storage host must leave a debounced configuration write pending");
        const auto timers = applicationStorage->findChildren<QTimer*>();
        require(timers.size() == 1 && timers.front()->isActive() &&
                    !timers.front()->isSingleShot() &&
                    timers.front()->intervalAsDuration() == std::chrono::seconds{360},
                "no-exec storage host must schedule retention checks every 360 seconds");
    }
    require(applicationStorage->isInitialized() &&
                &applicationStorage->configuration() == configuration &&
                &applicationStorage->pinnedWindows() == pins &&
                storage::ScreenshotSettings().showCursor(storage::ScreenshotType::Normal),
            "application destruction must preserve repositories for remaining consumers");
    require(applicationStorage->findChildren<QTimer*>().isEmpty() && !configuration->isDirty(),
            "application destruction must retire retention and flush pending configuration");
    // Deliberately leave explicit shutdown to the singleton destructor after Qt teardown.
    return 0;
}

void applicationDestructionRetiresStorageRuntime() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "no-exec storage host needs isolated storage");
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("QT_FATAL_WARNINGS"), QStringLiteral("1"));
    child.setProcessEnvironment(environment);
    child.setProcessChannelMode(QProcess::MergedChannels);
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--application-destruction-child"), temporary.path()});
    require(child.waitForStarted(5000), "start no-exec storage lifetime host");
    const bool finished = child.waitForFinished(30000);
    if (!finished) {
        child.kill();
        child.waitForFinished(5000);
    }
    require(finished && child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0,
            qPrintable(QStringLiteral("no-exec storage lifetime host must exit cleanly: %1")
                           .arg(QString::fromUtf8(child.readAll()))));
    require(readObject(temporary.filePath(QStringLiteral("config.json")))
                    .value(QStringLiteral("screenshot"))
                    .toObject()
                    .value(QStringLiteral("capture_cursor")) ==
                QJsonArray{QStringLiteral("normal_screenshot")},
            "application destruction must persist the pending no-exec host mutation");
}

void applicationQuitPreservesStorageForConsumerDestruction(
    LifetimeObservedApplication& application) {
    QTemporaryDir temporary;
    require(temporary.isValid(), "quit-lifetime storage directory unavailable");
    auto& applicationStorage = storage::ApplicationStorage::instance();
    const storage::StorageInitializationOptions options{temporary.filePath(QStringLiteral("bin")),
                                                        temporary.path(), 60000};
    applicationStorage.shutdown();
    int unrelatedQuitNotifications = 0;
    QObject unrelatedObserver;
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &unrelatedObserver,
                     [&unrelatedQuitNotifications] { ++unrelatedQuitNotifications; });
    const int originalObservers = application.quitObserverCount();
    const auto activeStorageTimers = [&] {
        int active = 0;
        for (auto* timer : applicationStorage.findChildren<QTimer*>()) {
            if (timer->isActive())
                ++active;
        }
        return active;
    };
    for (int iteration = 0; iteration < 8; ++iteration) {
        require(applicationStorage.initialize(options).success,
                "repeated quit-lifetime initialization must succeed");
        require(application.quitObserverCount() == originalObservers + 1,
                "initialized storage must own exactly one application quit observer");
        require(activeStorageTimers() == 1,
                "initialized storage must schedule one periodic retention sweep");
        require(applicationStorage.initialize(options).success,
                "quit-lifetime storage must support reinitialization");
        require(application.quitObserverCount() == originalObservers + 1,
                "reinitializing storage must replace its application quit observer");
        require(activeStorageTimers() == 1,
                "reinitializing storage must replace its periodic retention timer");
        applicationStorage.shutdown();
        require(application.quitObserverCount() == originalObservers,
                "storage shutdown must release only its application quit observer");
        require(activeStorageTimers() == 0,
                "storage shutdown must retire timers before the application thread is destroyed");
        applicationStorage.shutdown();
        require(application.quitObserverCount() == originalObservers,
                "repeated storage shutdown must preserve unrelated quit observers");
        require(activeStorageTimers() == 0,
                "repeated storage shutdown must leave retention scheduling stopped");
    }
    require(applicationStorage.initialize(options).success,
            "quit-lifetime storage must initialize");
    auto* pins = &applicationStorage.pinnedWindows();
    auto* configuration = &applicationStorage.configuration();
    require(storage::ScreenshotSettings().setCursorScenarios({QStringLiteral("normal_screenshot")}),
            "pending settings must be accepted");
    QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
    QCoreApplication::exec();
    require(unrelatedQuitNotifications == 1,
            "storage lifecycle changes must preserve unrelated application quit callbacks");
    require(applicationStorage.isInitialized(),
            "aboutToQuit must preserve initialized storage until consumers are destroyed");
    require(storage::ScreenshotSettings().showCursor(storage::ScreenshotType::Normal),
            "destructors must still read settings");
    require(&applicationStorage.pinnedWindows() == pins &&
                &applicationStorage.configuration() == configuration,
            "settings reads after quit must not replace repositories held by consumers");
    const auto saved = readObject(temporary.filePath(QStringLiteral("config.json")));
    require(saved.value(QStringLiteral("screenshot"))
                    .toObject()
                    .value(QStringLiteral("capture_cursor")) ==
                QJsonArray{QStringLiteral("normal_screenshot")},
            "aboutToQuit must flush pending settings before the event loop exits");
    applicationStorage.shutdown();
    require(application.quitObserverCount() == originalObservers,
            "shutdown after quit must release its application quit observer");
    require(activeStorageTimers() == 0,
            "shutdown after quit must release timers while preserving consumer repositories");
    applicationDestructionRetiresStorageRuntime();
}

void trayDarkIconSettingsPersistAndValidate() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "tray theme settings require isolated storage");
    const QString config = temporary.filePath(QStringLiteral("config.json"));
    writeBytes(config,
               QJsonDocument(
                   QJsonObject{{QStringLiteral("storage"),
                                QJsonObject{{QStringLiteral("schema_version"),
                                             storage::ConfigurationSchema::currentVersion()}}},
                               {QStringLiteral("tray"),
                                QJsonObject{{QStringLiteral("icon"), QStringLiteral("snow-dark")},
                                            {QStringLiteral("custom_icon"),
                                             QStringLiteral("regular.ico")}}}})
                   .toJson());
    auto& appStorage = storage::ApplicationStorage::instance();
    const storage::StorageInitializationOptions options{temporary.path(), temporary.path(), 60000};
    require(appStorage.initialize(options).success, "initialize legacy tray settings");
    storage::TraySettings settings;
    require(settings.icon() == QStringLiteral("snow-dark") &&
                settings.customIcon() == QStringLiteral("regular.ico") &&
                settings.darkIcon() == QStringLiteral("inherit") &&
                settings.darkCustomIcon().isEmpty() && !settings.useSystemIconColor(),
            "existing configurations must retain their icons and inherit them in dark theme");
    require(settings.setUseSystemIconColor(true) &&
                settings.setDarkIcon(QStringLiteral("snow-light")) &&
                settings.setDarkCustomIcon(QStringLiteral("dark.png")) &&
                !settings.setDarkIcon(QStringLiteral("invalid")) &&
                settings.darkIcon() == QStringLiteral("snow-light") &&
                appStorage.flushNow().success,
            "dark theme settings must validate and persist independently");
    appStorage.shutdown();
    require(appStorage.initialize(options).success &&
                settings.icon() == QStringLiteral("snow-dark") &&
                settings.customIcon() == QStringLiteral("regular.ico") &&
                settings.darkIcon() == QStringLiteral("snow-light") &&
                settings.darkCustomIcon() == QStringLiteral("dark.png") &&
                settings.useSystemIconColor(),
            "icon choices and system coloring must survive a storage restart");
    appStorage.shutdown();
    storage::ConfigurationStore imported(config, true, true, 60000);
    require(imported.applySnapshot(
                {{QStringLiteral("tray/icon"), QStringLiteral("light")},
                 {QStringLiteral("tray/custom_icon"), QStringLiteral("legacy.png")}}) &&
                imported.value(QStringLiteral("tray/dark_icon")).toString() ==
                    QStringLiteral("inherit") &&
                imported.value(QStringLiteral("tray/dark_custom_icon")).toString().isEmpty() &&
                !imported.value(QStringLiteral("tray/use_system_icon_color")).toBool(true) &&
                imported.value(QStringLiteral("tray/custom_icon")).toString() ==
                    QStringLiteral("legacy.png"),
            "importing older snapshots must restore compatible dark icon defaults");
    require(
        !imported.setValue(QStringLiteral("tray/use_system_icon_color"), QStringLiteral("true")) &&
            !imported.value(QStringLiteral("tray/use_system_icon_color")).toBool(true),
        "system icon coloring must reject non-boolean values without changing its default");
}

void invalidTrayClickSettingsUseIndependentDefaults() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary invalid tray settings directory");
    const QString config = temporary.filePath(QStringLiteral("config.json"));
    writeBytes(
        config,
        QByteArrayLiteral(
            R"({"storage":{"schema_version":1},"tray":{"enabled":false,"icon":"snow-dark","left_click_action":"invalid","middle_click_action":"invalid"}})"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(
        !store.value(QStringLiteral("tray/enabled")).toBool(true) &&
            store.value(QStringLiteral("tray/icon")).toString() == QStringLiteral("snow-dark") &&
            !storage::ConfigurationSchema::contains(QStringLiteral("tray/left_click_action")) &&
            !storage::ConfigurationSchema::contains(QStringLiteral("tray/middle_click_action")) &&
            store.flushNow().success,
        "removed tray click actions are discarded while basic tray settings are preserved");
}

void legacyTrayShortcutCommandMigratesToQuickAction() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create legacy tray settings directory");
    const QString config = temporary.filePath(QStringLiteral("config.json"));
    writeBytes(
        config,
        QByteArrayLiteral(
            R"({"storage":{"schema_version":2},"tray":{"enabled":false,"icon":"snow-dark","menu_options":["quick.screenshot","tray.window-grouping","tray.exit"]}})"));
    storage::ConfigurationStore store(config, true, true, 60000);
    require(!store.value(QStringLiteral("tray/enabled")).toBool(true) &&
                store.value(QStringLiteral("tray/icon")).toString() ==
                    QStringLiteral("snow-dark") &&
                !storage::ConfigurationSchema::contains(QStringLiteral("tray/menu_options")) &&
                store.flushNow().success,
            "legacy tray menus are discarded while basic tray preferences survive");
}

void trayClickSettingsSurviveRestart() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary tray settings directory");
    const QString executable = temporary.filePath(QStringLiteral("app"));
    QDir().mkpath(executable);
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::TraySettings tray;
    require(tray.enabled() && tray.icon() == QStringLiteral("default") &&
                tray.darkIcon() == QStringLiteral("inherit") && !tray.useSystemIconColor(),
            "missing tray settings must use basic defaults");
    require(tray.setEnabled(false) && tray.setIcon(QStringLiteral("snow-dark")) &&
                tray.setCustomIcon(QStringLiteral("D:/tray.png")) &&
                tray.setDarkIcon(QStringLiteral("inherit")) &&
                tray.setDarkCustomIcon(QStringLiteral("D:/tray-dark.png")) &&
                tray.setUseSystemIconColor(true) && applicationStorage.flushNow().success,
            "basic tray visibility and icon preferences must persist");
    static_cast<void>(initialize(executable, temporary.path()));
    require(!tray.enabled() && tray.icon() == QStringLiteral("snow-dark") &&
                tray.customIcon() == QStringLiteral("D:/tray.png") &&
                tray.darkIcon() == QStringLiteral("inherit") &&
                tray.darkCustomIcon() == QStringLiteral("D:/tray-dark.png") &&
                tray.useSystemIconColor(),
            "basic tray settings must survive storage restart");
    applicationStorage.shutdown();
}

void watermarkContentSettingsRepairAndSurviveRestart() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary watermark-content settings directory");
    const QString executable = temporary.filePath(QStringLiteral("app"));
    require(QDir().mkpath(executable), "create watermark-content executable directory");
    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::WatermarkContentSettings settings;
    require(settings.content() == storage::WatermarkContent{},
            "missing watermark content defaults to empty text and template");
    const storage::WatermarkContent expected{QStringLiteral("版权 © 雪"),
                                             QStringLiteral("  {text}\t{YYYY-MM-DD_HH-mm-ss}  ")};
    require(settings.setContent(expected) && applicationStorage.flushNow().success,
            "watermark content saves Unicode and exact template whitespace");
    static_cast<void>(initialize(executable, temporary.path()));
    require(settings.content() == expected, "watermark content survives application restart");
    const QString key = QStringLiteral("drawing/watermark_content");
    const auto normalized = storage::ConfigurationSchema::normalize(
        key, QJsonObject{{QStringLiteral("text"), 42},
                         {QStringLiteral("template_value"), expected.templateValue},
                         {QStringLiteral("template_application_time"), QJsonObject()}});
    require(normalized.valid && normalized.changed && normalized.value.toObject().size() == 2 &&
                normalized.value.toObject().value(QStringLiteral("text")).toString().isEmpty() &&
                normalized.value.toObject().value(QStringLiteral("template_value")).toString() ==
                    expected.templateValue &&
                !storage::ConfigurationSchema::normalize(key, QJsonArray()).valid,
            "invalid content fields repair independently and session timestamps are excluded");
    require(applicationStorage.configuration().setValue(key, normalized.value) &&
                settings.content() == storage::WatermarkContent{QString(), expected.templateValue},
            "typed content adapter reads repaired fields");
    require(settings.setContent({}) && applicationStorage.flushNow().success,
            "cleared watermark content saves empty values");
    static_cast<void>(initialize(executable, temporary.path()));
    require(settings.content() == storage::WatermarkContent{},
            "cleared watermark content remains empty after restart");
    applicationStorage.shutdown();
}

void watermarkTemplateSettingsRepairAndSurviveRestart() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary watermark-template settings directory");
    const QString executable = temporary.filePath(QStringLiteral("app"));
    require(QDir().mkpath(executable), "failed to create watermark-template executable directory");
    const QString config = temporary.filePath(QStringLiteral("config.json"));
    writeBytes(
        config,
        QByteArrayLiteral(
            R"({"storage":{"schema_version":1},"drawing":{"watermark_templates":[{"name":"  Release  ","value":"  {text} {YYYY}  ","extra":true},7,{"name":"   ","value":"x"},{"name":"Bad","value":42},{"name":"Whitespace","value":"   "},{"name":"Release","value":"  {text} {YYYY}  "},{"name":"Release","value":"{DD}"}]}})"));

    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::WatermarkTemplateSettings settings;
    const QVector<storage::WatermarkTemplate> repaired = settings.templates();
    require(repaired ==
                QVector<storage::WatermarkTemplate>{
                    {QStringLiteral("Release"), QStringLiteral("  {text} {YYYY}  ")},
                    {QStringLiteral("Release"), QStringLiteral("  {text} {YYYY}  ")},
                    {QStringLiteral("Release"), QStringLiteral("{DD}")},
                },
            "watermark-template repair must preserve valid order, duplicates, and exact values");
    require(applicationStorage.flushNow().success,
            "repaired watermark-template settings must flush");

    const QJsonArray stored = readObject(config)
                                  .value(QStringLiteral("drawing"))
                                  .toObject()
                                  .value(QStringLiteral("watermark_templates"))
                                  .toArray();
    require(stored.size() == 3 && stored.at(0).toObject().size() == 2 &&
                stored.at(0).toObject().value(QStringLiteral("name")).toString() ==
                    QStringLiteral("Release") &&
                stored.at(0).toObject().value(QStringLiteral("value")).toString() ==
                    QStringLiteral("  {text} {YYYY}  "),
            "watermark-template repair must persist a canonical JSON array");

    require(settings.setTemplates({
                {QStringLiteral("  Duplicate  "), QStringLiteral(" {text} ")},
                {QStringLiteral("Duplicate"), QStringLiteral(" {text} ")},
                {QStringLiteral("Invalid"), QStringLiteral(" \t ")},
                {QStringLiteral("   "), QStringLiteral("{YYYY}")},
            }) &&
                applicationStorage.flushNow().success,
            "watermark-template settings must save valid entries");
    static_cast<void>(initialize(executable, temporary.path()));
    require(settings.templates() ==
                QVector<storage::WatermarkTemplate>{
                    {QStringLiteral("Duplicate"), QStringLiteral(" {text} ")},
                    {QStringLiteral("Duplicate"), QStringLiteral(" {text} ")},
                },
            "watermark-template settings must survive restart without deduplicating");
    applicationStorage.shutdown();
}

void drawTemplateSettingsRepairAndSurviveRestart() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary draw-template settings directory");
    const QString executable = temporary.filePath(QStringLiteral("app"));
    require(QDir().mkpath(executable), "failed to create draw-template executable directory");
    const QString config = temporary.filePath(QStringLiteral("config.json"));
    const QByteArray payload =
        QByteArrayLiteral(R"({"schemaVersion":1,"selectedIds":[1],"elements":[1]})");
    const QString encoded = QString::fromLatin1(payload.toBase64());
    writeBytes(
        config,
        QJsonDocument(
            QJsonObject{
                {QStringLiteral("storage"), QJsonObject{{QStringLiteral("schema_version"), 1}}},
                {QStringLiteral("drawing"),
                 QJsonObject{
                     {QStringLiteral("draw_templates"),
                      QJsonArray{
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("  Mark  ")},
                                      {QStringLiteral("payload"), encoded},
                                      {QStringLiteral("extra"), 1}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("Mark")},
                                      {QStringLiteral("payload"), encoded}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("Bad")},
                                      {QStringLiteral("payload"), QStringLiteral("!invalid!")}},
                          QJsonObject{{QStringLiteral("name"), QStringLiteral("  ")},
                                      {QStringLiteral("payload"), encoded}},
                      }}}},
            })
            .toJson(QJsonDocument::Compact));

    auto& applicationStorage = initialize(executable, temporary.path());
    const storage::DrawTemplateSettings settings;
    require(settings.templates() ==
                QVector<storage::DrawTemplate>{{QStringLiteral("Mark"), payload},
                                               {QStringLiteral("Mark"), payload}},
            "draw-template repair must retain order and duplicate names");
    require(applicationStorage.flushNow().success, "repaired draw-template settings must flush");
    const QJsonArray stored = readObject(config)
                                  .value(QStringLiteral("drawing"))
                                  .toObject()
                                  .value(QStringLiteral("draw_templates"))
                                  .toArray();
    require(stored.size() == 2 && stored.at(0).toObject().size() == 2,
            "draw-template repair must discard malformed entries and extra fields");
    require(!settings.setTemplates({{QStringLiteral("Invalid"), QByteArrayLiteral("no")}}),
            "draw-template settings must reject malformed payloads");
    require(settings.setTemplates(
                {{QStringLiteral("  First  "), payload}, {QStringLiteral("First"), payload}}) &&
                applicationStorage.flushNow().success,
            "draw-template settings must persist valid entries");
    static_cast<void>(initialize(executable, temporary.path()));
    require(settings.templates() ==
                QVector<storage::DrawTemplate>{{QStringLiteral("First"), payload},
                                               {QStringLiteral("First"), payload}},
            "draw templates must survive restart without deduplicating");
    applicationStorage.shutdown();
}

void pinnedManagementConfigurationAndTrayMigration() {
    QTemporaryDir directory;
    require(directory.isValid(), "pin management storage fixture exists");
    const QString path = directory.filePath(QStringLiteral("pinned.json"));
    storage::ConfigurationStore store(path, true, true, 30000);
    require(store.value(QStringLiteral("pinned_history/enabled")).toBool() &&
                store.value(QStringLiteral("pinned_history/keep_permanently")).toBool() == false &&
                store.value(QStringLiteral("pinned_history/retention_days")).toInt() == 7 &&
                store.value(QStringLiteral("pinned_history/max_entries")).toInt() == 100 &&
                store.value(QStringLiteral("pinned_history/max_disk_mib")).toInt() == 1024 &&
                store.value(QStringLiteral("pinned_history/compression_level")).toString() ==
                    QStringLiteral("medium"),
            "pinned history retains its basic local retention defaults");
    require(!storage::ConfigurationSchema::contains(QStringLiteral("tray/menu_options")) &&
                !storage::ConfigurationSchema::contains(QStringLiteral("tray/left_click_action")) &&
                !storage::ConfigurationSchema::contains(QStringLiteral("tray/middle_click_action")),
            "over-configured tray menus and click routing are removed");
    const auto shortcut =
        store.value(QStringLiteral("global_shortcuts/restore_last_closed_windows")).toArray();
#ifdef Q_OS_MACOS
    require(shortcut == QJsonArray{shortcutObject(QStringLiteral("Meta+Shift+3"), 20)},
            "macOS restores with physical Control Shift 3");
#else
    require(shortcut == QJsonArray{shortcutObject(QStringLiteral("Ctrl+F3"))},
            "Windows restore defaults to Ctrl F3");
#endif
    require(store.flushNow().success, "pinned defaults flush to disk");
}

void recordingGainSettingsPersistAndValidate() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "audio gain storage fixture exists");
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "audio gain executable directory exists");
    auto& appStorage = initialize(executable, temporary.filePath(QStringLiteral("settings")));
    const storage::RecordingSettings settings;
    require(settings.microphoneGainDb() == 0 && settings.systemAudioGainDb() == 0,
            "both new and legacy recording gains default to zero");
    require(settings.setMicrophoneGainDb(-24) && settings.setSystemAudioGainDb(24),
            "independent gains accept symmetric endpoints");
    require(!settings.setMicrophoneGainDb(-25) && !settings.setSystemAudioGainDb(25) &&
                settings.microphoneGainDb() == -24 && settings.systemAudioGainDb() == 24,
            "out of range gains reject without replacing values");
    require(appStorage.configuration().flushNow().success, "gain preferences flush");
    initialize(executable, temporary.filePath(QStringLiteral("settings")));
    require(settings.microphoneGainDb() == -24 && settings.systemAudioGainDb() == 24,
            "independent gain preferences survive restart");
    require(appStorage.configuration().setValues(
                {{QStringLiteral("screen_recording/microphone_gain_db"),
                  storage::ConfigurationSchema::defaultValue(
                      QStringLiteral("screen_recording/microphone_gain_db"))},
                 {QStringLiteral("screen_recording/system_audio_gain_db"),
                  storage::ConfigurationSchema::defaultValue(
                      QStringLiteral("screen_recording/system_audio_gain_db"))}}) &&
                settings.microphoneGainDb() == 0 && settings.systemAudioGainDb() == 0,
            "gain defaults restore unity independently");
    appStorage.shutdown();
}

int main(int argc, char** argv) {
    if (argc == 3 && QByteArray(argv[1]) == "--application-destruction-child") {
        return applicationDestructionChild(argc, argv);
    }
#ifdef Q_OS_MACOS
    if (argc == 2 && QByteArray(argv[1]) == "--directory-resolution-only") {
        require(QCoreApplication::instance() == nullptr,
                "startup directory resolution runs before the Qt application exists");
        const QString expected = QFileInfo(QString::fromLocal8Bit(argv[0])).canonicalPath();
        QTemporaryDir temporary;
        require(temporary.isValid(), "startup directory resolution needs isolated storage");
        require(QDir::setCurrent(temporary.path()), "change to an unrelated launch directory");
        const storage::StorageInitializationOptions options{
            {}, temporary.filePath(QStringLiteral("data")), 60000};
        const auto early = storage::ApplicationStorage::resolveDirectory(options);
        require(early.paths.executableDirectory == expected,
                "pre-application startup resolves the executable rather than the launch directory");
        require(early.effectiveDirectory == options.appDataDirectory,
                "pre-application resolution uses the requested isolated storage");
        LifetimeObservedApplication application(argc, argv);
        require(
            early.paths.executableDirectory == QCoreApplication::applicationDirPath() &&
                storage::ApplicationStorage::resolveDirectory(options).paths.executableDirectory ==
                    early.paths.executableDirectory,
            "executable directory stays stable across Qt application initialization");
        const QString explicitDirectory = temporary.filePath(QStringLiteral("bin"));
        require(storage::ApplicationStorage::resolveDirectory(
                    {explicitDirectory, options.appDataDirectory, 60000})
                        .paths.executableDirectory == explicitDirectory,
                "explicit executable directories remain authoritative");
        return 0;
    }
#endif
    LifetimeObservedApplication application(argc, argv);
    if (application.arguments().contains(QStringLiteral("--isolated-initialization-only"))) {
        isolatedInitializationPreservesApplicationAuxiliaryStorage();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--save-formats-only"))) {
        saveFormatSchemaSupportsTiff();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--checkpoint-only"))) {
        checkpointAttemptsIndependentWrites();
        checkpointReservesItsSnapshotAndWrites();
        checkpointRevalidatesStorageAfterSnapshot();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--cursor-scenarios-only"))) {
        cursorScenarioSettingsMigrateAndPersist();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--shutter-sound-only"))) {
        legacyShutterSoundSettingsMigrate();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--smart-selection-only"))) {
        QCoreApplication::setOrganizationName(QStringLiteral("SnowShotTests"));
        QCoreApplication::setApplicationName(QStringLiteral("smart-selection-storage-tests"));
        defaultsAndTypedRoundTrip();
        smartSelectionAccessorAndSignal();
        smartSelectionLegacyValuesMigrate();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--portable-system-integration-only"))) {
        portableSystemIntegrationDefaults();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--distribution-paths-only"))) {
        markerResolutionAndStatus();
        storage::ApplicationStorage::instance().shutdown();
        distributionStoragePaths();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--color-picker-display-mode-only"))) {
        colorPickerDisplayModesRoundTrip();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--selection-transition-animation-only"))) {
        defaultsAndTypedRoundTrip();
        selectionTransitionAnimationMigratesAndPersists();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--ocr-highlighting-only"))) {
        ocrHighlightingSettingsPersistAndValidate();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--memory-activity-only"))) {
        idlePinnedRetentionSweepPreservesQuietPeriod();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--recording-audio-only"))) {
        recordingGainSettingsPersistAndValidate();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--recording-post-processing-only"))) {
        recordingPostProcessingPreferencesPersistAndValidate();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--scrolling-interval-only"))) {
        scrollingIntervalSettingsPersistAndValidate();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--selection-aspect-ratio-only"))) {
        selectionAspectRatioSettingsValidateAndPreserveLegacyLock();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--global-mouse-only"))) {
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--fullscreen-filter-only"))) {
        fullscreenWindowFilterPersistsAndDefaultsToGames();
        return 0;
    }
    QCoreApplication::setOrganizationName(QStringLiteral("SnowShotTests"));
    QCoreApplication::setApplicationName(QStringLiteral("storage-tests"));
    if (application.arguments().contains(QStringLiteral("--ocr-settings-only"))) {
        ocrHighlightingSettingsPersistAndValidate();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--tray-theme-icons-only"))) {
        trayDarkIconSettingsPersistAndValidate();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--tray-click-settings-only"))) {
        settingsSchemaDefaultsAndValidationAreComplete();
        invalidTrayClickSettingsUseIndependentDefaults();
        trayClickSettingsSurviveRestart();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--schema-version-only"))) {
        autoSaveAfterExecutionSettingsMigrateAndPersist();
        futureVersionIsReadOnly();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--auto-save-after-execution-only"))) {
        autoSaveAfterExecutionSettingsMigrateAndPersist();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--local-shortcut-migration-only"))) {
        unmappableLocalShortcutsRecoverAvailableDefaults();
        foreignPhysicalShortcutsSurviveWriteImportAndReload();
        applicationEnterBindingsMigrateAndPersist();
        sharedRecognitionShortcutSurvivesUpgrade();
        shadowedOcrCopyShortcutIsRemovedOnLoad();
        duplicateShortcutDefaultsSurviveUpgrade();
        localShortcutDefaultsPreserveConfiguredBindings();
        previousSelectionStorageIsRetired();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--shortcut-settings-only"))) {
        settingsSchemaDefaultsAndValidationAreComplete();
        settingsAdaptersRoundTripAndRejectInvalidValues();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--quit-lifetime-only"))) {
        applicationQuitPreservesStorageForConsumerDestruction(application);
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--toolbar-layout-only"))) {
        screenshotUiSchemaRepairsStructuredValues();
        screenshotUiAdaptersRoundTripTypedValues();
        recordingActionToolbarLayoutRepairsAndPersistsIndependently();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--image-conversion-only"))) {
        screenshotUiSchemaRepairsStructuredValues();
        screenshotUiAdaptersRoundTripTypedValues();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--draw-template-only"))) {
        drawTemplateSettingsRepairAndSurviveRestart();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--watermark-content-only"))) {
        watermarkContentSettingsRepairAndSurviveRestart();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--pin-shortcuts-only"))) {
        settingsSchemaDefaultsAndValidationAreComplete();
        pinnedMouseActionSettingsRoundTrip();
        pinnedDestroyShortcutMigratesPreviousDefault();
        pinToScreenShortcutSettingsRoundTrip();
        obsoleteClickThroughShortcutIsIgnored();
        storage::ApplicationStorage::instance().shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--screenshot-mouse-actions-only"))) {
        screenshotMouseActionSettingsRoundTrip();
        return 0;
    }
    ocrHighlightingSettingsPersistAndValidate();
    pinnedManagementConfigurationAndTrayMigration();
    markerResolutionAndStatus();
    defaultsAndTypedRoundTrip();
    colorPickerDisplayModesRoundTrip();
    selectionTransitionAnimationMigratesAndPersists();
    autoSaveAfterExecutionSettingsMigrateAndPersist();
    selectionAspectRatioSettingsValidateAndPreserveLegacyLock();
    settingsSchemaDefaultsAndValidationAreComplete();
    pinnedDestroyShortcutMigratesPreviousDefault();
    fullscreenWindowFilterPersistsAndDefaultsToGames();
    obsoleteClickThroughShortcutIsIgnored();
    shortcutSchemaMigrationAndPhysicalMetadataRoundTrip();
    localShortcutDefaultsPreserveConfiguredBindings();
    applicationEnterBindingsMigrateAndPersist();
    previousSelectionStorageIsRetired();
    invalidTrayClickSettingsUseIndependentDefaults();
    trayDarkIconSettingsPersistAndValidate();
    legacyTrayShortcutCommandMigratesToQuickAction();
    trayClickSettingsSurviveRestart();
    watermarkTemplateSettingsRepairAndSurviveRestart();
    watermarkContentSettingsRepairAndSurviveRestart();
    drawTemplateSettingsRepairAndSurviveRestart();
    screenshotUiSchemaRepairsStructuredValues();
    screenshotUiAdaptersRoundTripTypedValues();
    recordingActionToolbarLayoutRepairsAndPersistsIndependently();
    settingsAdaptersRoundTripAndRejectInvalidValues();
    screenshotMouseActionSettingsRoundTrip();
    pinnedMouseActionSettingsRoundTrip();
    recordingPostProcessingPreferencesPersistAndValidate();
    cursorScenarioSettingsMigrateAndPersist();
    smartSelectionAccessorAndSignal();
    smartSelectionLegacyValuesMigrate();
    legacyShutterSoundSettingsMigrate();
    unknownFieldsArePreserved();
    malformedConfigurationIsCopiedAndReplaced();
    futureVersionIsReadOnly();
    failedWriteCanBeRetried();
    checkpointAttemptsIndependentWrites();
    checkpointReservesItsSnapshotAndWrites();
    checkpointRevalidatesStorageAfterSnapshot();
    concurrentFlushKeepsLatestRevision();
    persistedSelectionCodecIsCanonicalAndStrict();
    pendingClosedPinsReceiveBackgroundRetentionCleanup();
    isolatedInitializationPreservesApplicationAuxiliaryStorage();
    appUsageScanAndCacheCleanup();
    applicationQuitPreservesStorageForConsumerDestruction(application);
    storage::ApplicationStorage::instance().shutdown();
    return 0;
}
