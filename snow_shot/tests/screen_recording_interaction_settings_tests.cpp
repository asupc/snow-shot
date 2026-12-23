#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QApplication>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}
} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    QTemporaryDir temporary;
    require(temporary.isValid(), "isolated settings directory must exist");
    namespace storage = snow_shot::storage;
    namespace settings = snow_shot::presentation::settings;
    auto& applicationStorage = storage::ApplicationStorage::instance();
    require(applicationStorage
                .initialize({temporary.filePath(QStringLiteral("bin")),
                             temporary.filePath(QStringLiteral("data")), 60000})
                .success,
            "isolated storage must initialize");
    storage::RecordingSettings recording;
    const QString followKey = QStringLiteral("screen_recording/follow_mouse");
    require(!recording.followMouse() &&
                !storage::ConfigurationSchema::defaultValue(followKey).toBool(),
            "follow mouse must default to disabled");
    require(!applicationStorage.configuration().setValue(followKey, QStringLiteral("true")) &&
                recording.setFollowMouse(true) && recording.followMouse(),
            "follow mouse accepts and persists only boolean values");
    const QString smoothKey = QStringLiteral("screen_recording/follow_mouse_smooth_movement");
    const QString jitterKey = QStringLiteral("screen_recording/follow_mouse_reduce_jitter");
    const QString optimizeKey =
        QStringLiteral("screen_recording/follow_mouse_optimize_full_screen");
    require(recording.followMouseSmoothMovement() && recording.followMouseReduceJitter() &&
                storage::ConfigurationSchema::defaultValue(smoothKey).toBool() &&
                storage::ConfigurationSchema::defaultValue(jitterKey).toBool() &&
                recording.followMouseOptimizeFullScreen() &&
                storage::ConfigurationSchema::defaultValue(optimizeKey).toBool(),
            "all follow options default to checked");
    require(!applicationStorage.configuration().setValue(smoothKey, QStringLiteral("false")) &&
                !applicationStorage.configuration().setValue(jitterKey, QStringLiteral("false")),
            "follow motion options reject non-boolean preferences");
    require(recording.setFollowMouseSmoothMovement(false) &&
                !recording.followMouseSmoothMovement() && recording.followMouseReduceJitter() &&
                recording.setFollowMouseReduceJitter(false) &&
                recording.setFollowMouseOptimizeFullScreen(false),
            "follow motion options can be disabled independently");
    const QStringList keyboardKeys{QStringLiteral("screen_recording/record_number_keys"),
                                   QStringLiteral("screen_recording/record_letters_and_symbols"),
                                   QStringLiteral("screen_recording/record_control_keys"),
                                   QStringLiteral("screen_recording/preserve_keyboard_shortcuts")};
    for (const auto& keyboardKey : keyboardKeys) {
        require(storage::ConfigurationSchema::defaultValue(keyboardKey).toBool() &&
                    applicationStorage.configuration().value(keyboardKey).toBool(),
                "keyboard categories and shortcut preservation must default to enabled");
        require(!applicationStorage.configuration().setValue(keyboardKey, QStringLiteral("false")),
                "keyboard filters reject non-boolean settings");
    }
    require(recording.setRecordNumberKeys(false) && recording.setRecordLettersAndSymbols(false) &&
                recording.setRecordControlKeys(false) &&
                recording.setPreserveKeyboardShortcuts(false),
            "keyboard category preferences must persist");
    require(!recording.webcamEnabled() && recording.webcamSize() == 150 &&
                recording.webcamFrameRate() == 30 &&
                recording.webcamShape() == QStringLiteral("square") &&
                recording.webcamOffsetLeft() == 48 && recording.webcamOffsetBottom() == 48 &&
                recording.webcamOrientation() == 0,
            "webcam defaults must be disabled and a 150 px square");
    require(recording.setWebcamEnabled(true) && recording.setWebcamLayout(500, QPoint(320, 240)) &&
                recording.setWebcamFrameRate(12) &&
                recording.setWebcamShape(QStringLiteral("circle")) &&
                recording.setWebcamOrientation(7),
            "webcam settings must persist");
    require(!recording.setWebcamSize(49) && !recording.setWebcamSize(501) &&
                !recording.setWebcamFrameRate(0) && !recording.setWebcamFrameRate(31) &&
                !recording.setWebcamLayout(200, QPoint(-1, 0)) &&
                !recording.setWebcamLayout(200, QPoint(0, 32769)) &&
                !recording.setWebcamShape(QStringLiteral("oval")) &&
                !recording.setWebcamOrientation(-1) && !recording.setWebcamOrientation(8),
            "webcam settings reject invalid bounds and shapes");
    snow_shot::presentation::GlobalShortcutManager shortcuts;
    settings::BuiltInSettingsBackend backend(shortcuts);
    const QString promptsKey = QStringLiteral("screen_recording/show_status_prompts");
    require(recording.showStatusPrompts() &&
                storage::ConfigurationSchema::defaultValue(promptsKey).toBool(),
            "recording status prompts must default to enabled");
    require(recording.setShowStatusPrompts(false) && !recording.showStatusPrompts(),
            "recording status prompts must persist through RecordingSettings");
    require(!applicationStorage.configuration().setValue(promptsKey, QStringLiteral("false")) &&
                !recording.showStatusPrompts(),
            "recording status prompts must reject non-boolean preferences");
    const QString autoHideKey = QStringLiteral("screen_recording/auto_hide_toolbar");
    require(!recording.autoHideToolbar() &&
                !storage::ConfigurationSchema::defaultValue(autoHideKey).toBool() &&
                recording.setAutoHideToolbar(true) && recording.autoHideToolbar(),
            "recording toolbar auto-hide must default to false and persist");
    require(!applicationStorage.configuration().setValue(autoHideKey, QStringLiteral("true")) &&
                recording.autoHideToolbar(),
            "toolbar auto-hide must reject non-boolean configuration values");
    const QString key = QStringLiteral("screen_recording/auto_exit_after_recording_ends");
    require(!recording.autoExitAfterRecordingEnds() &&
                !storage::ConfigurationSchema::defaultValue(key).toBool() &&
                recording.setAutoExitAfterRecordingEnds(true) &&
                recording.autoExitAfterRecordingEnds(),
            "auto exit after recording must default to false and persist");
    const QString notifyKey = QStringLiteral("screen_recording/notify_after_export_completes");
    require(!recording.notifyAfterExportCompletes() &&
                !storage::ConfigurationSchema::defaultValue(notifyKey).toBool() &&
                recording.setNotifyAfterExportCompletes(true) &&
                recording.notifyAfterExportCompletes(),
            "export completion notifications must default to false and persist");
    const QString deleteKey = QStringLiteral("screen_recording/delete_files_on_recording_close");
    require(!recording.deleteFilesOnRecordingClose() &&
                !storage::ConfigurationSchema::defaultValue(deleteKey).toBool() &&
                recording.setDeleteFilesOnRecordingClose(true) &&
                recording.deleteFilesOnRecordingClose(),
            "deleting files on recording close must default to false and persist");
    require(recording.setMouseHighlightRadius(96), "a custom highlight radius must be accepted");
    require(applicationStorage.configuration().flushNow().success,
            "recording preferences must be flushable");
    storage::ConfigurationStore reloaded(temporary.filePath(QStringLiteral("data/config.json")),
                                         true, true, 60000);
    require(reloaded.value(followKey).toBool(), "follow mouse survives configuration reload");
    require(!reloaded.value(smoothKey).toBool() && !reloaded.value(jitterKey).toBool() &&
                !reloaded.value(optimizeKey).toBool(),
            "unchecked follow motion options survive configuration reload");
    require(
        reloaded.value(QStringLiteral("screen_recording/enable_webcam")).toBool() &&
            reloaded.value(QStringLiteral("screen_recording/webcam_size")).toInt() == 500 &&
            reloaded.value(QStringLiteral("screen_recording/webcam_frame_rate")).toInt() == 12 &&
            reloaded.value(QStringLiteral("screen_recording/webcam_shape")).toString() ==
                QStringLiteral("circle") &&
            reloaded.value(QStringLiteral("screen_recording/webcam_offset_left")).toInt() == 320 &&
            reloaded.value(QStringLiteral("screen_recording/webcam_offset_bottom")).toInt() ==
                240 &&
            reloaded.value(QStringLiteral("screen_recording/webcam_orientation")).toInt() == 7,
        "webcam values survive a configuration reload");
    require(reloaded.value(key).toBool(), "recording auto-exit must survive configuration reload");
    for (const auto& keyboardKey : keyboardKeys) {
        require(!reloaded.value(keyboardKey).toBool(),
                "unchecked keyboard options must survive configuration reload");
    }
    require(reloaded.value(autoHideKey).toBool(),
            "recording toolbar auto-hide must survive configuration reload");
    require(!reloaded.value(promptsKey).toBool(),
            "disabled recording status prompts must survive configuration reload");
    require(reloaded.value(notifyKey).toBool(),
            "export notifications must survive configuration reload");
    require(reloaded.value(deleteKey).toBool(),
            "deleting files on recording close must survive configuration reload");
    require(reloaded.value(QStringLiteral("screen_recording/mouse_highlight_radius")).toInt() == 96,
            "custom highlight radius must survive configuration reload");
    require(backend.resetSection(settings::SettingsSectionReset::ScreenRecordingActionToolbar),
            "action toolbar reset must succeed");
    require(recording.mouseHighlightRadius() == 96 &&
                recording.autoExitAfterRecordingEnds() &&
                recording.notifyAfterExportCompletes() &&
                recording.deleteFilesOnRecordingClose() && recording.autoHideToolbar() &&
                !recording.showStatusPrompts(),
            "Action Toolbar reset must preserve recording interaction preferences");
    require(recording.recordNumberKeys() && recording.recordLettersAndSymbols() &&
                recording.recordControlKeys() && recording.preserveKeyboardShortcuts(),
            "Action Toolbar reset must restore all keyboard options to checked");
    require(recording.followMouse() && recording.followMouseSmoothMovement() &&
                recording.followMouseReduceJitter() && recording.followMouseOptimizeFullScreen(),
            "Action Toolbar reset checks all follow options and preserves Follow mouse");
    require(recording.webcamEnabled() && recording.webcamSize() == 500 &&
                recording.webcamFrameRate() == 12 &&
                recording.webcamShape() == QStringLiteral("circle") &&
                recording.webcamOffsetLeft() == 320 && recording.webcamOffsetBottom() == 240 &&
                recording.webcamOrientation() == 7,
            "Action Toolbar reset preserves webcam preferences");
    applicationStorage.shutdown();
    return 0;
}
