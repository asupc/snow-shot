#include "snow_shot/app/edition.h"
#include "snow_shot/app/editionfeatures.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingssearchindex.h"
#include "snow_shot/presentation/screenshottoolbarlayoutmodel.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationarchive.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool containsPositionItem(const QVector<QStringList>& positions, const QString& item) {
    for (const auto& position : positions)
        if (position.contains(item))
            return true;
    return false;
}

void settingsExcludeRemovedFeatures() {
    namespace settings = snow_shot::presentation::settings;
    const auto& registry = settings::builtInSettingsRegistry();
    const auto& catalog = registry.catalog();
    require(catalog.validationErrors().isEmpty(), "Mini settings catalog must validate");
    for (const QString& page :
         {QStringLiteral("account"), QStringLiteral("translation"),
          QStringLiteral("api-configuration"), QStringLiteral("extended-features"),
          QStringLiteral("text-recognition")}) {
        require(catalog.page(page) == nullptr, "removed settings pages must be unavailable");
    }
    require(catalog.itemForShortcut(snow_shot::presentation::GlobalShortcutAction::Screenshot) !=
                nullptr,
            "screenshot shortcut must remain available");
    const settings::SettingsSearchIndex index(registry);
#ifdef Q_OS_WIN
    const auto* other = catalog.section(QStringLiteral("global-hotkeys"), QStringLiteral("other"));
    require(other, "Mini exposes the other global shortcut actions");
    const auto topmost =
        std::find_if(other->items.cbegin(), other->items.cend(), [](const auto& item) {
            return item.id == QStringLiteral("quick.toggle-window-under-cursor-always-on-top");
        });
    const auto toggles =
        std::find_if(other->items.cbegin(), other->items.cend(), [](const auto& item) {
            return item.id == QStringLiteral("quick.toggle-global-hotkeys");
        });
    require(
        topmost != other->items.cend() && toggles != other->items.cend() && topmost < toggles &&
            catalog.itemForShortcut(
                snow_shot::presentation::GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop),
        "Mini exposes window-under-cursor topmost before the hotkey toggles");
#endif
    require(index.search(QStringLiteral("API key")).isEmpty(),
            "Mini search must not advertise credentials for unavailable online providers");
    for (const auto& entry : index.entries()) {
        const auto* item = catalog.item(entry.location);
        require(item == nullptr || item->configurationKey.isEmpty() ||
                    snow_shot::app::editionConfigurationKeyAvailable(item->configurationKey),
                "search must not expose removed configuration keys");
    }
}

void toolbarDefaultsAndImports() {
    namespace layout = snow_shot::presentation::toolbar_layout;
    namespace storage = snow_shot::storage;
    constexpr auto kind = storage::ScreenshotToolbarLayoutKind::ActionTools;
    const auto defaults = layout::normalizedLayout({}, kind);
    require(!layout::defaultOrder(kind).contains(QStringLiteral("barcode-recognition")),
            "Mini action toolbar editor must omit unavailable barcode recognition");
    require(!containsPositionItem(defaults.positions, QStringLiteral("barcode-recognition")),
            "fresh Mini action toolbar positions must omit unavailable barcode recognition");

    storage::ScreenshotToolbarLayout imported;
    imported.positions = {{QStringLiteral("barcode-recognition"), QStringLiteral("airdrop"),
                           QStringLiteral("record-screen")},
                          {QStringLiteral("save-as-file")}};
    imported.hidden = {QStringLiteral("barcode-recognition")};
    const auto normalized = layout::normalizedLayout(imported, kind);
    for (const auto& position : normalized.positions)
        for (const auto& id : position)
            require(snow_shot::app::editionActionToolAvailable(id),
                    "imported layouts must discard unavailable tools in Mini");
    require(!normalized.hidden.contains(QStringLiteral("barcode-recognition")) &&
                containsPositionItem(normalized.positions, QStringLiteral("record-screen")),
            "normalization must discard unavailable hidden tools and keep supported ones");

    const QString key = QStringLiteral("screenshot_toolbar/action_tools_layout");
    const auto value = storage::ConfigurationSchema::defaultValue(key).toObject();
    for (const auto& group : value.value(QStringLiteral("positions")).toArray())
        for (const auto& item : group.toArray())
            require(item.toString() != QStringLiteral("barcode-recognition"),
                    "stored defaults must omit unavailable barcode recognition");
    require(storage::ConfigurationSchema::normalize(key, value).valid,
            "Mini stored toolbar defaults must normalize");
    require(!storage::ConfigurationSchema::contains(
                QStringLiteral("pin_to_screen/action_tools_layout")) &&
                !storage::ConfigurationSchema::contains(
                    QStringLiteral("pin_to_screen/automatic_text_recognition")),
            "pin-to-screen configuration keys must be removed");

    for (const QString& removedKey :
         {QStringLiteral("api_configuration/server_url"),
          QStringLiteral("screenshot_shortcuts/table_recognition"),
          QStringLiteral("screenshot_shortcuts/text_translation"),
          QStringLiteral("screenshot_conversion/vision_model"),
          QStringLiteral("screenshot_table/model"), QStringLiteral("screenshot_latex/model"),
          QStringLiteral("interface/translation_window_size"),
          QStringLiteral("interface/translation_window_geometry"),
          QStringLiteral("extended_features/translation_page_enabled"),
          QStringLiteral("screenshot/auto_recognize_qr_code"),
          QStringLiteral("screenshot_shortcuts/qr_code_recognition")}) {
        require(!storage::ConfigurationSchema::contains(removedKey) &&
                    !storage::ConfigurationSchema::normalize(removedKey, true).valid,
                "unavailable settings must reject imports and writes");
    }
}

void isolatedStorageAndToolbarPreferences() {
    namespace storage = snow_shot::storage;
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated Mini storage");
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    const QString fallback = temporary.filePath(QStringLiteral("mini-app-data"));
    require(QDir().mkpath(executable), "create Mini storage executable directory");
    const auto writeMarker = [&executable](const QString& name, const QByteArray& value) {
        QFile marker(QDir(executable).filePath(name));
        require(marker.open(QIODevice::WriteOnly), "create isolated portable marker");
        require(marker.write(value) == value.size(), "write isolated portable marker");
    };
    const storage::StorageInitializationOptions options{executable, fallback, 60000};
    writeMarker(QStringLiteral("__data_directory"), QByteArrayLiteral("full-portable"));
    const auto withoutMiniMarker = storage::ApplicationStorage::resolveDirectory(options);
    require(withoutMiniMarker.effectiveDirectory == QDir::cleanPath(fallback) &&
                withoutMiniMarker.mode == storage::StorageMode::ApplicationData,
            "Mini must ignore the Full edition portable marker");
    writeMarker(snow_shot::app::edition::portableMarkerName(), QByteArrayLiteral("mini-portable"));
    const QString miniPortable = QDir(executable).filePath(QStringLiteral("mini-portable"));
    const auto withMiniMarker = storage::ApplicationStorage::resolveDirectory(options);
    require(withMiniMarker.effectiveDirectory == miniPortable &&
                withMiniMarker.mode == storage::StorageMode::Portable,
            "Mini must resolve its own portable marker independently");

    auto& appStorage = storage::ApplicationStorage::instance();
    require(appStorage.initialize(options).success, "initialize independent Mini portable storage");
    require(appStorage.configurationDirectory() == miniPortable,
            "Mini configuration must be stored in its own portable directory");
    const storage::ScreenshotToolbarSettings toolbarSettings;
    constexpr auto kind = storage::ScreenshotToolbarLayoutKind::ActionTools;
    const auto defaults = toolbarSettings.layout(kind);
    require(!containsPositionItem(defaults.positions, QStringLiteral("barcode-recognition")),
            "fresh stored action layouts must omit barcode recognition");
    const auto custom = snow_shot::presentation::toolbar_layout::moveItemToPosition(
        defaults, kind, QStringLiteral("save-as-file"), 0);
    require(toolbarSettings.setLayout(kind, custom),
            "Mini must accept custom action toolbar layouts");
    require(appStorage.flushNow().success, "persist custom Mini toolbar layout");
    appStorage.shutdown();
    require(appStorage.initialize(options).success, "reload Mini storage after toolbar change");
    const auto reloaded = toolbarSettings.layout(kind);
    require(!reloaded.positions.isEmpty() &&
                reloaded.positions.constFirst().contains(QStringLiteral("save-as-file")) &&
                !containsPositionItem(reloaded.positions,
                                      QStringLiteral("barcode-recognition")),
            "custom action toolbar layout must survive a Mini storage restart");
    appStorage.shutdown();
    require(!QDir(executable).exists(QStringLiteral("full-portable")),
            "Mini storage must not create the Full edition portable directory");
}

void fullArchiveImportPreservesSupportedChoices() {
    namespace storage = snow_shot::storage;
    QTemporaryDir temporary;
    require(temporary.isValid(), "create isolated configuration archive fixture");
    const QString executable = temporary.filePath(QStringLiteral("bin"));
    require(QDir().mkpath(executable), "create archive fixture executable directory");
    const storage::StorageInitializationOptions options{
        executable, temporary.filePath(QStringLiteral("mini-app-data")), 60000};
    auto& appStorage = storage::ApplicationStorage::instance();
    require(appStorage.initialize(options).success, "initialize isolated archive import storage");
    const auto original = appStorage.configuration().snapshot();
    const QJsonObject legacyLayout{
        {QStringLiteral("positions"),
         QJsonArray{QJsonArray{QStringLiteral("barcode-recognition"),
                               QStringLiteral("record-screen")},
                    QJsonArray{QStringLiteral("save-as-file")}}},
        {QStringLiteral("hidden"), QJsonArray{QStringLiteral("airdrop")}}};
    const QMap<QString, QJsonValue> unavailable{
        {QStringLiteral("api_configuration/server_url"), QStringLiteral("https://example.test")},
        {QStringLiteral("api_configuration/custom_models"), QJsonArray()},
        {QStringLiteral("api_configuration/text_translation"), QJsonArray()},
        {QStringLiteral("screenshot_translation/source_language"), QStringLiteral("auto")},
        {QStringLiteral("global_shortcuts/screenshot_translation"),
         QJsonArray{QStringLiteral("Ctrl+Alt+T")}},
        {QStringLiteral("global_mouse/screenshot_translation"), QJsonObject()},
        {QStringLiteral("screenshot/auto_recognize_qr_code"), true},
        {QStringLiteral("screenshot_shortcuts/qr_code_recognition"),
         QJsonArray{QStringLiteral("Ctrl+Alt+2")}},
        {QStringLiteral("screenshot_shortcuts/table_recognition"),
         QJsonArray{QStringLiteral("Ctrl+Alt+1")}},
        {QStringLiteral("screenshot_shortcuts/text_translation"),
         QJsonArray{QStringLiteral("Ctrl+Alt+3")}},
        {QStringLiteral("interface/translation_window_size"), QJsonObject()},
        {QStringLiteral("extended_features/translation_page_enabled"), true}};
    QMap<QString, QJsonValue> fullSnapshot = unavailable;
    fullSnapshot.insert(QStringLiteral("interface/theme_mode"), QStringLiteral("dark"));
    fullSnapshot.insert(QStringLiteral("screenshot_toolbar/action_tools_layout"), legacyLayout);
    const QString archivePath = temporary.filePath(QStringLiteral("full-settings.snowshot"));
    require(storage::ConfigurationArchive::write(
                archivePath, fullSnapshot, storage::ConfigurationStore::currentSchemaVersion())
                .isEmpty(),
            "write Full-like archive through the public snapshot API");
    const auto imported = storage::ConfigurationArchive::read(archivePath);
    require(imported.isValid(), "archive read must succeed");
    require(imported.values.size() == 2,
            "archive read must keep only the supported Full settings in Mini");
    require(appStorage.configuration().snapshot() == original,
            "reading an archive must not mutate live Mini settings");
    for (auto it = unavailable.cbegin(); it != unavailable.cend(); ++it) {
        require(!imported.values.contains(it.key()),
                "archive read must remove unsupported QR, API and translation keys");
    }
    const auto layoutValue =
        imported.values.value(QStringLiteral("screenshot_toolbar/action_tools_layout")).toObject();
    for (const auto& group : layoutValue.value(QStringLiteral("positions")).toArray())
        for (const auto& id : group.toArray())
            require(snow_shot::app::editionActionToolAvailable(id.toString()),
                    "archive normalization must remove unavailable visible tools");
    require(appStorage.configuration().applySnapshot(imported.values, imported.schemaVersion),
            "apply normalized Full archive into Mini storage");
    const storage::ScreenshotToolbarSettings toolbarSettings;
    const auto requireImportedChoices = [&] {
        require(appStorage.configuration().value(QStringLiteral("interface/theme_mode")) ==
                    QJsonValue(QStringLiteral("dark")),
                "Mini import must preserve the supported theme choice");
        const auto layout =
            toolbarSettings.layout(storage::ScreenshotToolbarLayoutKind::ActionTools);
        require(containsPositionItem(layout.positions, QStringLiteral("record-screen")) &&
                    !containsPositionItem(layout.positions,
                                          QStringLiteral("barcode-recognition")) &&
                    !layout.hidden.contains(QStringLiteral("barcode-recognition")),
                "applied archive layout must keep supported tools and exclude barcode recognition");
        for (auto it = unavailable.cbegin(); it != unavailable.cend(); ++it) {
            require(!appStorage.configuration().snapshot().contains(it.key()),
                    "applied Mini storage must exclude unsupported Full settings");
        }
    };
    requireImportedChoices();
    require(appStorage.flushNow().success, "persist imported Mini configuration");
    appStorage.shutdown();
    require(appStorage.initialize(options).success, "reload imported Mini configuration");
    requireImportedChoices();
    appStorage.shutdown();
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    require(snow_shot::app::edition::isMini, "this test must be compiled as Mini");
    require(snow_shot::app::edition::productName() == QStringLiteral("Snow Shot Mini") &&
                snow_shot::app::edition::applicationName() == QStringLiteral("snow_shot_mini") &&
                snow_shot::app::edition::portableMarkerName() ==
                    QStringLiteral("__mini_data_directory"),
            "Mini must use independent product and portable storage identities");
    settingsExcludeRemovedFeatures();
    toolbarDefaultsAndImports();
    isolatedStorageAndToolbarPreferences();
    fullArchiveImportPreservesSupportedChoices();
    return 0;
}
