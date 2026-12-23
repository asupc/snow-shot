#include "snow_shot/app/distribution.h"
#include "snow_shot/presentation/settings/settingscatalog.h"
#include "snow_shot/ocrtextoptions.h"

#include "snow_shot/app/edition.h"

#include "antd_icons.h"
#include "snow_shot/presentation/components/icons/snowshoticons.h"
#include "snow_shot/presentation/globalactiontraits.h"
#include "snow_shot/shortcuts/annotationoptionshortcut.h"
#include "snow_shot/storage/configurationschema.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QStringView>

#include <span>
#include <type_traits>

#include <algorithm>

namespace snow_shot::presentation::settings {
namespace {
namespace outlined_icons = adqt::icons::antd::outlined;
namespace custom_outlined_icons = snow_shot::presentation::icons::custom::outlined;
namespace custom_twotone_icons = snow_shot::presentation::icons::custom::twotone;

constexpr TranslatableText settingsText(const char* source) {
    return {"SettingsCatalog", source};
}

constexpr auto GLOBAL_SHORTCUTS_PAGE_ID = "global-hotkeys";
constexpr auto PINNED_PAGE_ID = "pin-to-screen-management";

SettingsItemDefinition screenshotItem() {
    SettingsShortcutActionDefinition payload;
    payload.shortcutAction = GlobalShortcutAction::Screenshot;
    payload.command = {SettingsCommandKind::CaptureScreenshot, {}};
    payload.iconFactory = []() { return custom_twotone_icons::ScreenshotFeature(); };
    return {
        QStringLiteral("quick.screenshot"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Take a screenshot")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Capture")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen capture"))},
        globalShortcutConfigurationKey(payload.shortcutAction),
        payload,
    };
}

// Tray presentation overrides for quick actions: a label that keeps a tray
// entry on its historical wording while the settings page shows a longer one,
// and an optional checkmark mirroring runtime state.
struct TrayActionPresentation {
    const char* title = nullptr;
    bool checkable = false;
};

SettingsItemDefinition quickActionItem(const QString& id, const char* title,
                                       const char* description, QVector<TranslatableText> aliases,
                                       GlobalShortcutAction shortcutAction,
                                       std::function<adqt::icons::IconRef()> iconFactory,
                                       TrayActionPresentation tray = {}) {
    SettingsShortcutActionDefinition payload;
    payload.shortcutAction = shortcutAction;
    payload.command = {
        SettingsCommandKind::ExecuteQuickAction,
        {},
        shortcutAction,
    };
    payload.iconFactory = std::move(iconFactory);
    if (tray.title != nullptr) {
        payload.trayLabel = settingsText(tray.title);
    }
    payload.trayCheckable = tray.checkable;
    return {
        id,
        settingsText(title),
        settingsText(description),
        std::move(aliases),
        globalShortcutConfigurationKey(shortcutAction),
        std::move(payload),
    };
}

SettingsItemDefinition screenshotPinToScreenItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-fixed"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Pin the confirmed screenshot selection to the screen"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned screenshot")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin selection to screen"))},
        GlobalShortcutAction::ScreenshotPinToScreen,
        []() { return custom_outlined_icons::PinToScreen(); });
}

SettingsItemDefinition screenshotOcrItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-ocr"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Recognize text in the confirmed screenshot selection"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "OCR")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recognize text"))},
        GlobalShortcutAction::ScreenshotOcr,
        []() { return custom_outlined_icons::TextRecognition(); });
}

SettingsItemDefinition screenshotOcrCopyItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-ocr-copy"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Copy after text recognition"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Recognize text, copy it to the clipboard, and end the screenshot session"),
        {}, GlobalShortcutAction::ScreenshotOcrCopy,
        []() { return custom_outlined_icons::TextRecognition(); });
}

SettingsItemDefinition screenshotScrollingItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-scrolling"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Scrolling screenshot"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Start scrolling capture in the confirmed screenshot selection"),
        {}, GlobalShortcutAction::ScreenshotScrolling,
        []() { return custom_outlined_icons::ScrollingScreenshot(); });
}

SettingsItemDefinition screenshotCopyItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-copy"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Copy to clipboard"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Copy the confirmed screenshot selection to the clipboard"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Copy screenshot")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Clipboard"))},
        GlobalShortcutAction::ScreenshotCopy,
        []() { return custom_outlined_icons::ScreenshotCopy(); });
}

SettingsItemDefinition screenshotSaveItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-save"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Save as file"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Save the confirmed screenshot selection to a file"),
        {}, GlobalShortcutAction::ScreenshotSave, []() { return custom_outlined_icons::Save(); });
}

SettingsItemDefinition screenshotQuickSaveItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-quick-save"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Quick save"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Save the confirmed screenshot selection to the configured folder"),
        {}, GlobalShortcutAction::ScreenshotQuickSave,
        []() { return custom_outlined_icons::QuickSave(); });
}

SettingsItemDefinition screenshotPinWindowToScreenItem() {
    auto item = quickActionItem(
        QStringLiteral("quick.screenshot-pin-window-to-screen"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin window to screen"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin a live view of the window in the selected area"),
        {}, GlobalShortcutAction::ScreenshotPinWindowToScreen,
        []() { return custom_outlined_icons::PinWindowToScreen(); });
    std::get<SettingsShortcutActionDefinition>(item.payload).showInTrayMenu = false;
    return item;
}

SettingsItemDefinition screenshotFullScreenItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-full-screen"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Current monitor"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Capture every monitor and copy the monitor under the pointer"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Full screen")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Monitor capture"))},
        GlobalShortcutAction::ScreenshotFullScreen,
        []() { return custom_outlined_icons::ScreenshotFullScreen(); });
}

SettingsItemDefinition screenshotFocusedWindowItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-focused-window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Focused window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Capture and copy the currently focused window"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Active window")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Window capture"))},
        GlobalShortcutAction::ScreenshotFocusedWindow,
        []() { return custom_outlined_icons::ScreenshotFocusedWindow(); });
}

SettingsItemDefinition screenRecordItem() {
    return quickActionItem(
        QStringLiteral("quick.screen-record"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Start a screen recording from a confirmed selection"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Record screen"))},
        GlobalShortcutAction::ScreenRecord, []() { return custom_outlined_icons::RecordScreen(); });
}

SettingsItemDefinition screenRecordCopyItem() {
    return quickActionItem(
        QStringLiteral("quick.screen-record-copy"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Record/copy video"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Start a screen recording, or stop and copy the current recording"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Copy recording")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Start/copy screen recording"))},
        GlobalShortcutAction::ScreenRecordCopy,
        []() { return custom_outlined_icons::ScreenshotCopy(); });
}

SettingsItemDefinition openScreenRecordingFolderItem() {
    return quickActionItem(
        QStringLiteral("quick.open-screen-recording-folder"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording folder"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Open the folder where recorded videos are saved"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recording folder"))},
        GlobalShortcutAction::OpenScreenRecordingFolder,
        []() { return custom_outlined_icons::RecordingFolder(); });
}

SettingsItemDefinition switchWindowGroupItem() {
    auto item = quickActionItem(
        QStringLiteral("quick.switch-window-group"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Switch window group"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Preview window groups, then release the shortcut keys to switch"),
        {}, GlobalShortcutAction::SwitchWindowGroup,
        []() { return custom_outlined_icons::WindowGroupSwitch(); });
    std::get<SettingsShortcutActionDefinition>(item.payload).showInTrayMenu = false;
    return item;
}

SettingsItemDefinition openPinToScreenManagementItem() {
    return quickActionItem(
        QStringLiteral("quick.open-pin-to-screen-management"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen management"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Open the pin to screen management page in the main window"),
        {}, GlobalShortcutAction::OpenPinToScreenManagement,
        []() { return custom_outlined_icons::PinToScreenManagement(); });
}

SettingsItemDefinition globalCanvasItem() {
    return quickActionItem(
        QStringLiteral("quick.global-canvas"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Full-screen canvas (enable/disable click-through)"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Open a canvas on the current display or toggle click-through"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Global canvas"))},
        GlobalShortcutAction::GlobalCanvas,
        []() { return custom_outlined_icons::FullScreenCanvas(); });
}

SettingsItemDefinition themeItem() {
    SettingsSelectDefinition payload;
    payload.options = {
        {QStringLiteral("system"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Follow system"))},
        {QStringLiteral("light"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Light"))},
        {QStringLiteral("dark"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Dark"))},
    };
    return {
        QStringLiteral("interface.theme"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Theme")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Match your system appearance or choose a light or dark theme")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Appearance")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Color mode"))},
        QStringLiteral("interface/theme_mode"),
        payload,
    };
}

SettingsItemDefinition themePrimaryColorItem() {
    return {QStringLiteral("interface.theme-primary-color"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Theme primary color")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Choose the primary color used throughout the theme")),
            {},
            QStringLiteral("interface/theme_primary_color"),
            SettingsColorDefinition{SettingsColorBinding::ThemePrimaryColor, false}};
}

SettingsItemDefinition languageItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::Language;
    payload.source = SettingsSelectSource::LanguageCatalog;
    payload.options = {
        {QStringLiteral("system"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Follow system"))},
    };
    return {
        QStringLiteral("interface.language"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Language")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                       "Select the language used throughout the application")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Locale")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Language"))},
        QStringLiteral("interface/language"),
        payload,
    };
}

QVector<SettingsItemDefinition> skinItems() {
    const auto pathItem = [](const QString& id, const QString& key, SettingsFilePathBinding binding,
                             const TranslatableText& title, const TranslatableText& description) {
        return SettingsItemDefinition{
            id,
            title,
            description,
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Background image"))},
            key,
            SettingsFilePathDefinition{
                binding, settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Browse")),
                settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Select skin image")),
                settingsText(QT_TRANSLATE_NOOP(
                    "SettingsCatalog",
                    "Image files (*.png *.jpg *.jpeg *.webp);;PNG images "
                    "(*.png);;JPG images (*.jpg *.jpeg);;WebP images (*.webp)"))}};
    };
    const auto positionItem = [](const QString& id, const QString& key,
                                 SettingsSelectBinding binding, const TranslatableText& title) {
        SettingsSelectDefinition position;
        position.binding = binding;
        position.options = {
            {QStringLiteral("top_left"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Top left"))},
            {QStringLiteral("top_center"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Top center"))},
            {QStringLiteral("top_right"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Top right"))},
            {QStringLiteral("center_left"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Center left"))},
            {QStringLiteral("center"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Center"))},
            {QStringLiteral("center_right"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Center right"))},
            {QStringLiteral("bottom_left"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Bottom left"))},
            {QStringLiteral("bottom_center"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Bottom center"))},
            {QStringLiteral("bottom_right"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Bottom right"))},
        };
        return SettingsItemDefinition{
            id,
            title,
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Choose the image alignment within this surface")),
            {},
            key,
            position};
    };
    SettingsSelectDefinition displayMode;
    displayMode.binding = SettingsSelectBinding::SkinDisplayMode;
    displayMode.options = {
        {QStringLiteral("overlay"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Overlay"))},
        {QStringLiteral("contain"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Contain"))},
    };
    return {
        pathItem(QStringLiteral("interface.skin.path"), QStringLiteral("interface/skin_path"),
                 SettingsFilePathBinding::SkinPath,
                 settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Main interface skin path")),
                 settingsText(QT_TRANSLATE_NOOP(
                     "SettingsCatalog", "Enter or browse to a PNG, JPG or WebP image for the main "
                                        "interface. Clear the path to remove this skin"))),
        positionItem(
            QStringLiteral("interface.skin.position"), QStringLiteral("interface/skin_position"),
            SettingsSelectBinding::SkinPosition,
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Main interface skin position"))),
        pathItem(QStringLiteral("interface.skin.toolbar-path"),
                 QStringLiteral("interface/toolbar_skin_path"),
                 SettingsFilePathBinding::ToolbarSkinPath,
                 settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Toolbar skin path")),
                 settingsText(QT_TRANSLATE_NOOP(
                     "SettingsCatalog", "Choose an image for the screenshot, pin-to-screen, "
                                        "full-screen canvas and screen recording toolbar rows. "
                                        "Clear the path to remove this skin"))),
        positionItem(QStringLiteral("interface.skin.toolbar-position"),
                     QStringLiteral("interface/toolbar_skin_position"),
                     SettingsSelectBinding::ToolbarSkinPosition,
                     settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Toolbar skin position"))),
        pathItem(QStringLiteral("interface.skin.tray-menu-path"),
                 QStringLiteral("interface/tray_menu_skin_path"),
                 SettingsFilePathBinding::TrayMenuSkinPath,
                 settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray menu skin path")),
                 settingsText(QT_TRANSLATE_NOOP(
                     "SettingsCatalog", "Choose an image for Snow Shot's custom tray menu. Native "
                                        "system menus keep their system appearance. Clear the path "
                                        "to remove this skin"))),
        positionItem(QStringLiteral("interface.skin.tray-menu-position"),
                     QStringLiteral("interface/tray_menu_skin_position"),
                     SettingsSelectBinding::TrayMenuSkinPosition,
                     settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray menu skin position"))),
        {QStringLiteral("interface.skin.display-mode"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Skin display mode")),
         settingsText(QT_TRANSLATE_NOOP(
             "SettingsCatalog",
             "Applies to all three skins. Overlay fills each surface and crops the edges. "
             "Contain shows the whole image")),
         {},
         QStringLiteral("interface/skin_display_mode"),
         displayMode},
        {QStringLiteral("interface.skin.opacity"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Skin opacity")),
         settingsText(
             QT_TRANSLATE_NOOP("SettingsCatalog", "Adjust the image opacity for all three skins")),
         {},
         QStringLiteral("interface/skin_opacity"),
         SettingsSliderDefinition{SettingsSliderBinding::SkinOpacity,
                                  settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "%"))}},
        {QStringLiteral("interface.skin.blur-level"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Skin blur level")),
         settingsText(
             QT_TRANSLATE_NOOP("SettingsCatalog", "Soften all three skin images with blur")),
         {},
         QStringLiteral("interface/skin_blur_level"),
         SettingsSliderDefinition{SettingsSliderBinding::SkinBlurLevel, {}}},
        {QStringLiteral("interface.skin.mask-opacity"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Mask opacity")),
         settingsText(QT_TRANSLATE_NOOP(
             "SettingsCatalog", "Adjust the theme background opacity over all three skins to keep "
                                "controls and text readable")),
         {},
         QStringLiteral("interface/skin_mask_opacity"),
         SettingsSliderDefinition{SettingsSliderBinding::SkinMaskOpacity,
                                  settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "%"))}},
    };
}

SettingsItemDefinition selectionTransitionAnimationItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::SelectionTransitionAnimation;
    payload.options = {
        {72, settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fast"))},
        {32, settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Soft"))},
        {0, settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Off"))},
    };
    return {QStringLiteral("interface.screenshot.selection-transition-animation"),
            settingsText(
                QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot selection transition animation")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Animate transitions between smart screenshot selections")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Selection animation"))},
            QStringLiteral("screenshot_ui/selection_transition_animation"),
            payload};
}

SettingsItemDefinition colorPickerDisplayModeItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::ColorPickerDisplayMode;
    payload.options = {
        {QStringLiteral("hide_outside_selection"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Hide when outside selection"))},
        {QStringLiteral("follow_guide_visibility"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Follow guide visibility"))},
        {QStringLiteral("always_show"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Always show"))},
        {QStringLiteral("always_hide"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Always hide"))},
    };
    return {QStringLiteral("interface.screenshot.color-picker-display-mode"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Color picker display mode")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Control when the screenshot color picker is visible")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Magnifier visibility"))},
            QStringLiteral("screenshot_ui/color_picker_display_mode"),
            payload};
}

SettingsItemDefinition screenshotColorItem(const QString& id, const char* title,
                                           const char* description, const QString& key,
                                           SettingsColorBinding binding,
                                           QVector<TranslatableText> aliases = {}) {
    return {id,
            settingsText(title),
            settingsText(description),
            std::move(aliases),
            key,
            SettingsColorDefinition{binding, true}};
}

SettingsItemDefinition syncToolColorsItem() {
    return {QStringLiteral("drawing.sync-tool-colors"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Sync tool colors")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Use one shared stroke, fill, and highlight color for newly created annotations")),
            {},
            QStringLiteral("drawing/sync_tool_colors"),
            SettingsSwitchDefinition{SettingsSwitchBinding::DrawingSyncToolColors}};
}

SettingsItemDefinition strokeColorPresetsItem() {
    return {QStringLiteral("drawing.stroke-color-presets"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Stroke color presets")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Customize the quick-set buttons for annotation stroke colors")),
            {},
            QStringLiteral("screenshot/stroke_color_presets"),
            SettingsColorPaletteDefinition{
                SettingsColorPaletteBinding::StrokeColors, 5,
                settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Stroke color preset %1"))}};
}

SettingsItemDefinition fillColorPresetsItem() {
    return {QStringLiteral("drawing.fill-color-presets"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fill color presets")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Customize the quick-set buttons for annotation fill colors")),
            {},
            QStringLiteral("screenshot/fill_color_presets"),
            SettingsColorPaletteDefinition{
                SettingsColorPaletteBinding::FillColors, 5,
                settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fill color preset %1"))}};
}

SettingsItemDefinition highlightColorPresetsItem() {
    return {
        QStringLiteral("drawing.highlight-color-presets"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Highlight color presets")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Customize the quick-set buttons for annotation highlight colors")),
        {},
        QStringLiteral("screenshot/highlight_color_presets"),
        SettingsColorPaletteDefinition{
            SettingsColorPaletteBinding::HighlightColors, 5,
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Highlight color preset %1"))}};
}

SettingsItemDefinition shortcutHintOpacityItem() {
    return {QStringLiteral("interface.screenshot.shortcut-hint-opacity"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Shortcut hint opacity")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Set the overall opacity of screenshot shortcut hints")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Shortcut hint opacity"))},
            QStringLiteral("screenshot_ui/shortcut_hint_opacity"),
            SettingsSliderDefinition{SettingsSliderBinding::ShortcutHintOpacity,
                                     settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "%"))}};
}

SettingsItemDefinition screenshotAreaTypeHintItem() {
    return {QStringLiteral("interface.screenshot.area-type-hint"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot area type hint")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Show the area type hint at the top of the screenshot window")),
            {},
            QStringLiteral("screenshot_ui/area_type_hint_enabled"),
            SettingsSwitchDefinition{SettingsSwitchBinding::ScreenshotAreaTypeHint}};
}

SettingsItemDefinition showGuidesByDefaultItem() {
    return {QStringLiteral("interface.screenshot.show-guides-by-default"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show guides by default")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Show screenshot guides when a capture starts")),
            {},
            QStringLiteral("screenshot_ui/show_guides_by_default"),
            SettingsSwitchDefinition{SettingsSwitchBinding::ShowGuidesByDefault}};
}

SettingsItemDefinition adaptiveGuideColorsItem() {
    return {QStringLiteral("interface.screenshot.adaptive-guide-colors"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Adaptive guide colors")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Invert guide colors that are similar to their sampled background color")),
            {},
            QStringLiteral("screenshot_ui/adaptive_guide_colors"),
            SettingsSwitchDefinition{SettingsSwitchBinding::AdaptiveGuideColors}};
}

SettingsItemDefinition showEditSelectionToolbarItem() {
    return {QStringLiteral("interface.screenshot.show-edit-selection-toolbar"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show edit selection toolbar")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Show the sub-toolbar for the edit selection tool")),
            {},
            QStringLiteral("screenshot_ui/show_edit_selection_toolbar"),
            SettingsSwitchDefinition{SettingsSwitchBinding::ShowEditSelectionToolbar}};
}

SettingsItemDefinition drawingToolbarEditorItem() {
    return {
        QStringLiteral("interface.toolbar.drawing-toolbar-editor"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Annotation toolbar settings")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Drag annotation tools to reorder them or stack them in the same toolbar position")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tool positions")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Stack annotation tools"))},
        QStringLiteral("screenshot_toolbar/layout"),
        SettingsCustomDefinition{SettingsCustomRenderer::DrawingToolbarEditor}};
}

SettingsItemDefinition screenshotToolbarEditorItem() {
    return {QStringLiteral("interface.screenshot.screenshot-toolbar-editor"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot toolbar settings")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Drag screenshot tools to reorder them or stack them in the same toolbar "
                "position")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Custom screenshot toolbar")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tool positions")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Stack screenshot tools"))},
            QStringLiteral("screenshot_toolbar/action_tools_layout"),
            SettingsCustomDefinition{SettingsCustomRenderer::ScreenshotToolbarEditor}};
}

SettingsItemDefinition pinnedToolbarEditorItem() {
    return {QStringLiteral("interface.pin-to-screen.pinned-toolbar-editor"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen toolbar settings")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Drag pinned tools to reorder them or stack them in the same toolbar position")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Custom pinned toolbar")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Hidden tools"))},
            QStringLiteral("pin_to_screen/action_tools_layout"),
            SettingsCustomDefinition{SettingsCustomRenderer::PinnedToolbarEditor}};
}

SettingsItemDefinition recordingToolbarEditorItem() {
    return {QStringLiteral("interface.screen-recording.recording-toolbar-editor"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording toolbar settings")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Drag recording tools to reorder, stack, or hide them on the recording toolbar")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Custom recording toolbar")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tool positions")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Hidden tools"))},
            QStringLiteral("screen_recording/action_tools_layout"),
            SettingsCustomDefinition{SettingsCustomRenderer::RecordingToolbarEditor}};
}

QVector<SettingsItemDefinition> pinTextStyleItems() {
    SettingsSelectDefinition font;
    font.binding = SettingsSelectBinding::PinTextFont;
    font.source = SettingsSelectSource::FontFamilies;
    font.options = {
        {QStringLiteral(""), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "System default"))}};
    return {
        {QStringLiteral("pin-to-screen.text-maximum-width"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Maximum text width")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                        "Limit the width of pinned text, including padding")),
         {},
         QStringLiteral("pin_to_screen/text_maximum_width"),
         SettingsIntegerDefinition{SettingsIntegerBinding::PinTextMaximumWidth,
                                   settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "px"))}},
        {QStringLiteral("pin-to-screen.text-font-family"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Default text font")),
         settingsText(
             QT_TRANSLATE_NOOP("SettingsCatalog", "Choose the default font for newly pinned text")),
         {},
         QStringLiteral("pin_to_screen/text_font_family"),
         font},
        {QStringLiteral("pin-to-screen.text-font-size"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Default text font size")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                        "Choose the default font size for newly pinned text")),
         {},
         QStringLiteral("pin_to_screen/text_font_size"),
         SettingsIntegerDefinition{SettingsIntegerBinding::PinTextFontSize,
                                   settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "px"))}},
        screenshotColorItem(
            QStringLiteral("pin-to-screen.text-color"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Default text color"),
            QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Use the theme text color until customized. Reset text style to restore it"),
            QStringLiteral("pin_to_screen/text_color"), SettingsColorBinding::PinTextColor),
        screenshotColorItem(
            QStringLiteral("pin-to-screen.text-background-color"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Background color"),
            QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Use the theme background until customized. Reset text style to restore it"),
            QStringLiteral("pin_to_screen/text_background_color"),
            SettingsColorBinding::PinTextBackgroundColor),
    };
}

SettingsItemDefinition pinBorderColorItem() {
    return screenshotColorItem(
        QStringLiteral("interface.pin-to-screen.border-color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Border color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Set the border color of pinned screenshots"),
        QStringLiteral("pin_to_screen/border_color"), SettingsColorBinding::PinBorderColor,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window border"))});
}

SettingsItemDefinition pinShowBorderByDefaultItem() {
    return {
        QStringLiteral("interface.pin-to-screen.show-border-by-default"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show border by default")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show the border on new pinned windows")),
        {},
        QStringLiteral("pin_to_screen/show_border_by_default"),
        SettingsSwitchDefinition{SettingsSwitchBinding::PinShowBorderByDefault}};
}

SettingsItemDefinition pinBorderWidthItem() {
    return {QStringLiteral("interface.pin-to-screen.border-width"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Border width")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Set the border width of pinned windows in logical pixels")),
            {},
            QStringLiteral("pin_to_screen/border_width"),
            SettingsSliderDefinition{SettingsSliderBinding::PinBorderWidth,
                                     settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "px"))}};
}

SettingsItemDefinition pinShowShadowByDefaultItem() {
    return {
        QStringLiteral("interface.pin-to-screen.show-shadow-by-default"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show shadow by default")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show the shadow on new pinned windows")),
        {},
        QStringLiteral("pin_to_screen/show_shadow_by_default"),
        SettingsSwitchDefinition{SettingsSwitchBinding::PinShowShadowByDefault}};
}

SettingsItemDefinition pinShadowColorItem() {
    return screenshotColorItem(
        QStringLiteral("interface.pin-to-screen.shadow-color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Shadow color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Set the shadow color of pinned screenshots"),
        QStringLiteral("pin_to_screen/shadow_color"), SettingsColorBinding::PinShadowColor,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window shadow"))});
}

SettingsItemDefinition pinShadowActiveColorItem() {
    return screenshotColorItem(
        QStringLiteral("interface.pin-to-screen.shadow-active-color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Shadow active color"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Set the shadow color of pinned screenshots while they have focus"),
        QStringLiteral("pin_to_screen/shadow_active_color"),
        SettingsColorBinding::PinShadowActiveColor,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window active shadow"))});
}

SettingsItemDefinition pinLockedShadowColorItem() {
    return screenshotColorItem(
        QStringLiteral("interface.pin-to-screen.locked-shadow-color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Locked shadow color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Set the shadow color of locked pinned screenshots"),
        QStringLiteral("pin_to_screen/locked_shadow_color"),
        SettingsColorBinding::PinLockedShadowColor,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window locked shadow"))});
}

SettingsItemDefinition pinBorderActiveColorItem() {
    return screenshotColorItem(
        QStringLiteral("interface.pin-to-screen.border-active-color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Border active color"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Set the border color of pinned screenshots while they have focus"),
        QStringLiteral("pin_to_screen/border_active_color"),
        SettingsColorBinding::PinBorderActiveColor,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window active border"))});
}

SettingsItemDefinition pinLockedBorderColorItem() {
    return screenshotColorItem(
        QStringLiteral("interface.pin-to-screen.locked-border-color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Locked border color"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Set the border color of locked pinned screenshots"),
        QStringLiteral("pin_to_screen/locked_border_color"),
        SettingsColorBinding::PinLockedBorderColor,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window locked border"))});
}

SettingsItemDefinition trayEnabledItem() {
    return {QStringLiteral("interface.tray.enabled"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Enable tray")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Show the application icon and menu in the system tray")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "System tray"))},
            QStringLiteral("tray/enabled"),
            SettingsSwitchDefinition{SettingsSwitchBinding::TrayEnabled}};
}

SettingsItemDefinition trayIconItem() {
    SettingsRadioDefinition payload;
    payload.options = {
        {QStringLiteral("default"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Default")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-default.png")},
        {QStringLiteral("light"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Light")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-light.png")},
        {QStringLiteral("dark"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Dark")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-dark.png")},
        {QStringLiteral("snow-default"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Snowflake")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-default.png")},
        {QStringLiteral("snow-light"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Snowflake light")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-light.png")},
        {QStringLiteral("snow-dark"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Snowflake dark")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-dark.png")},
    };
    return {QStringLiteral("interface.tray.icon"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Icon")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Choose the bundled icon used in the system tray")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray appearance"))},
            QStringLiteral("tray/icon"),
            payload};
}

#ifdef Q_OS_MACOS
SettingsItemDefinition trayUseSystemIconColorItem() {
    return {QStringLiteral("interface.tray.use-system-icon-color"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Let macOS control tray icon color")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Automatically adapt the icon color to the menu bar background. Uses the image's "
                "transparency as its shape and ignores its original colors")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray appearance"))},
            QStringLiteral("tray/use_system_icon_color"),
            SettingsSwitchDefinition{SettingsSwitchBinding::TrayUseSystemIconColor}};
}
#endif

SettingsItemDefinition trayCustomIconItem() {
    return {
        QStringLiteral("interface.tray.custom-icon"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Custom icon")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Enter or browse to a PNG or ICO file; invalid files use the selected bundled icon")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray icon path"))},
        QStringLiteral("tray/custom_icon"),
        SettingsFilePathDefinition{
            SettingsFilePathBinding::TrayCustomIcon,
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Browse")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Select tray icon")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Image files (*.png *.ico);;PNG images (*.png);;Icon files (*.ico)"))}};
}

SettingsItemDefinition trayDarkIconItem() {
    SettingsRadioDefinition payload = std::get<SettingsRadioDefinition>(trayIconItem().payload);
    payload.binding = SettingsRadioBinding::TrayDarkIcon;
    payload.options.prepend(
        {QStringLiteral("inherit"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Use regular icon settings")),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-default.png")});
    return {QStringLiteral("interface.tray.dark-icon"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Dark theme icon")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Choose the bundled icon used in dark theme, or reuse the regular icon settings")),
            {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray appearance"))},
            QStringLiteral("tray/dark_icon"),
            payload};
}

SettingsItemDefinition trayDarkCustomIconItem() {
    return {
        QStringLiteral("interface.tray.dark-custom-icon"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Dark theme custom icon")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Enter or browse to a PNG or ICO file for dark theme; invalid files use the selected "
            "bundled icon")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray icon path"))},
        QStringLiteral("tray/dark_custom_icon"),
        SettingsFilePathDefinition{
            SettingsFilePathBinding::TrayDarkCustomIcon,
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Browse")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Select dark theme tray icon")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Image files (*.png *.ico);;PNG images (*.png);;Icon files (*.ico)"))}};
}

#ifdef Q_OS_WIN
#endif

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
#endif

#ifndef Q_OS_MACOS
SettingsItemDefinition screenshotApiModeItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::ScreenshotApiMode;
    payload.options = {
        {QStringLiteral("auto"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Auto"))},
        {QStringLiteral("dxgi"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "DXGI"))},
        {QStringLiteral("wgc"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "WGC"))},
        {QStringLiteral("gdi"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "GDI"))},
    };
    return {
        QStringLiteral("screenshot.api-mode"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot capture API")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Choose the preferred API for screenshots and current-monitor "
                               "captures; auto uses WGC on HDR displays and GDI otherwise")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot API")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Capture backend"))},
        QStringLiteral("screenshot/api_mode"),
        payload,
    };
}

SettingsItemDefinition windowElementApiItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::WindowElementApi;
    payload.options = {
        {QStringLiteral("msaa"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "MSAA"))},
        {QStringLiteral("uia"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "UIA"))},
    };
    return {
        QStringLiteral("screenshot.window-element-api"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Window element API")),
        settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "API for detecting window child elements")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Child elements"))},
        QStringLiteral("screenshot/window_element_api"),
        payload,
    };
}

#endif

SettingsItemDefinition smartSelectionItem() {
    return {
        QStringLiteral("screenshot.smart-selection"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Smart selection")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Choose automatic window or window sub-element selection, or select manually")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Child elements")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "MSAA"))},
        QStringLiteral("screenshot_selection/smart_selection"),
        SettingsSelectDefinition{
            SettingsSelectBinding::SmartSelection,
            SettingsSelectSource::Fixed,
            {{QStringLiteral("window_sub_element"),
              settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Window sub-element"))},
             {QStringLiteral("window"),
              settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Window"))},
             {QStringLiteral("disabled"),
              settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Disabled"))}}},
    };
}

#ifdef Q_OS_WIN
SettingsItemDefinition toggleWindowUnderCursorAlwaysOnTopItem() {
    return quickActionItem(
        QStringLiteral("quick.toggle-window-under-cursor-always-on-top"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Toggle always on top for the window under the cursor"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Toggle whether the window under the cursor stays above other windows"),
        {}, GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop,
        []() { return custom_outlined_icons::WindowUnderCursorAlwaysOnTop(); });
}
#endif

SettingsItemDefinition toggleGlobalShortcutsItem() {
    return quickActionItem(
        QStringLiteral("quick.toggle-global-hotkeys"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Disable/enable global shortcuts"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Turn every global shortcut off or back on; this shortcut stays active while global "
            "shortcuts are disabled"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Toggle shortcuts"))},
        GlobalShortcutAction::ToggleGlobalShortcuts,
        []() { return custom_outlined_icons::Disabled(); },
        {QT_TRANSLATE_NOOP("SettingsCatalog", "Disable global shortcuts"), true});
}

SettingsItemDefinition toggleDisableOnFocusedFullscreenWindowItem() {
    return quickActionItem(
        QStringLiteral("quick.toggle-disable-on-focused-fullscreen-window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Toggle automatic disabling in fullscreen windows"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Toggle automatic disabling of the selected inputs in fullscreen windows. This "
            "shortcut stays active while automatic disabling is enabled"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fullscreen suppression"))},
        GlobalShortcutAction::ToggleDisableOnFocusedFullscreenWindow,
        []() { return custom_outlined_icons::ScreenshotFullScreen(); },
        {QT_TRANSLATE_NOOP("SettingsCatalog", "Automatic disabling in fullscreen windows"), true});
}

SettingsItemDefinition pinClipboardContentItem() {
    return quickActionItem(
        QStringLiteral("quick.pin-clipboard-content"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin clipboard content to screen"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin images, supported files, formatted text, or HTML "
                                             "from the clipboard to the screen"),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Clipboard content")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin clipboard content to screen"))},
        GlobalShortcutAction::PinClipboardContent,
        []() { return custom_outlined_icons::PinClipboard(); });
}

SettingsItemDefinition restoreLastClosedWindowsItem() {
    return quickActionItem(
        QStringLiteral("quick.restore-last-closed-windows"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Restore last closed window"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Restore the most recently closed window in the current group"),
        {}, GlobalShortcutAction::RestoreLastClosedWindows,
        []() { return outlined_icons::History(); });
}

SettingsItemDefinition hideShowAllWindowsItem() {
    return quickActionItem(
        QStringLiteral("quick.hide-show-all-windows"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Hide/show all windows"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Hide or show all windows in the current group"), {},
        GlobalShortcutAction::HideShowAllWindows, []() { return outlined_icons::Eye(); });
}

SettingsItemDefinition pinSelectedFilesItem() {
    return quickActionItem(
        QStringLiteral("quick.pin-selected-files"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Pin selected files to screen"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Pin selected image or document files from File Explorer or the desktop to the screen"),
        {}, GlobalShortcutAction::PinSelectedFiles,
        []() { return custom_outlined_icons::Select(); });
}

SettingsItemDefinition fixedSelectItem(const QString& id, const char* title,
                                       const char* description, const QString& key,
                                       SettingsSelectBinding binding,
                                       QVector<SettingsOptionDefinition> options,
                                       QVector<TranslatableText> aliases = {}) {
    SettingsSelectDefinition payload;
    payload.binding = binding;
    payload.options = std::move(options);
    return {id,  settingsText(title), settingsText(description), std::move(aliases),
            key, std::move(payload)};
}

SettingsItemDefinition switchItem(const QString& id, const char* title, const char* description,
                                  const QString& key, SettingsSwitchBinding binding,
                                  QVector<TranslatableText> aliases = {}) {
    return {id,
            settingsText(title),
            settingsText(description),
            std::move(aliases),
            key,
            SettingsSwitchDefinition{binding}};
}

SettingsItemDefinition directoryPathItem(const QString& id, const char* title,
                                         const char* description, const QString& key,
                                         SettingsDirectoryPathBinding binding,
                                         const char* dialogTitle) {
    return {id,
            settingsText(title),
            settingsText(description),
            {},
            key,
            SettingsDirectoryPathDefinition{
                binding, settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Browse")),
                settingsText(dialogTitle)}};
}

SettingsItemDefinition textFormatItem(const QString& id, const char* title, const char* description,
                                      const QString& key, SettingsTextBinding binding) {
    return {id,
            settingsText(title),
            settingsText(description),
            {},
            key,
            SettingsTextDefinition{binding}};
}

SettingsItemDefinition screenshotImageFormatItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot-output.image-format"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Image format"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Choose the format used for automatically saved image files"),
        QStringLiteral("screenshot/image_format"), SettingsSelectBinding::ScreenshotImageFormat,
        {{QStringLiteral("png"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "PNG"))},
         {QStringLiteral("jpeg"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "JPEG"))},
         {QStringLiteral("bmp"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "BMP"))},
         {QStringLiteral("webp"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "WebP"))},
         {QStringLiteral("jxl"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "JPEG XL"))},
         {QStringLiteral("avif"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "AVIF"))},
         {QStringLiteral("tiff"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "TIFF"))},
         {QStringLiteral("pdf"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "PDF"))}});
}

SettingsItemDefinition screenshotCompressionLevelItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot-output.compression-level"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Compression level"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Choose the compression effort used for image output"),
        QStringLiteral("screenshot/compression_level"),
        SettingsSelectBinding::ScreenshotCompressionLevel,
        {{QStringLiteral("low"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Low"))},
         {QStringLiteral("medium"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Medium"))},
         {QStringLiteral("high"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "High"))}});
}

SettingsItemDefinition screenshotImageQualityItem() {
    return {
        QStringLiteral("screenshot-output.image-quality"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image quality")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Set quality for image files saved outside the Snow Shot dialog")),
        {},
        QStringLiteral("screenshot/image_quality"),
        SettingsSliderDefinition{SettingsSliderBinding::ScreenshotImageQuality,
                                 settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "%"))},
    };
}

SettingsItemDefinition ocrFillStyleItem() {
    return fixedSelectItem(
        QStringLiteral("interface.text-recognition.fill-style"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Fill style"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Choose how the area behind recognized text is filled"),
        QStringLiteral("text_recognition/fill_style"), SettingsSelectBinding::OcrFillStyle,
        {{QStringLiteral("blur"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Blur"))},
         {QStringLiteral("background_fill"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Background fill"))}});
}

SettingsItemDefinition showTextHighlightingItem() {
    return switchItem(
        QStringLiteral("interface.text-recognition.show-text-highlighting"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Show text highlighting"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Add a mask to highlight text recognition results"),
        QStringLiteral("text_recognition/show_text_highlighting"),
        SettingsSwitchBinding::ShowTextHighlighting);
}

SettingsItemDefinition screenshotSaveAsFileDialogItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot.save-as-file-dialog"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Save as file dialog"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Choose the dialog used for manual image saves"),
        QStringLiteral("screenshot/save_as_file_dialog"),
        SettingsSelectBinding::ScreenshotSaveAsFileDialog,
        {{QStringLiteral("system"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "System"))},
         {QStringLiteral("snow_shot"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Snow Shot"))}});
}

QVector<SettingsItemDefinition> exportTaskItems() {
    using storage::ExportTrigger;
    const auto item = [](ExportTrigger trigger, TranslatableText title,
                         TranslatableText description) {
        const auto& row = storage::exportTaskRow(trigger);
        SettingsMultiSelectDefinition payload;
        payload.binding = exportTaskBinding(trigger);
        payload.placeholder = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Select tasks"));
        for (const auto& option : storage::exportTaskOptions(trigger))
            payload.options.push_back({option.id.toString(), settingsText(option.label)});
        const QString key = row.key.toString();
        return SettingsItemDefinition{
            QString(key).replace(u'/', u'.'), title, description, {}, key, std::move(payload)};
    };
    return {
        item(ExportTrigger::ScreenshotCopy,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Run after copying a screenshot")),
             settingsText(QT_TRANSLATE_NOOP(
                 "SettingsCatalog",
                 "Applies to standard, scrolling, monitor, and focused-window captures"))),
        item(ExportTrigger::ScreenshotSave,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Run after saving a screenshot")),
             settingsText(QT_TRANSLATE_NOOP(
                 "SettingsCatalog", "Runs after each successful Quick save or Save as file"))),
        item(ExportTrigger::ScreenshotPin,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                            "Run after pinning a screenshot to the screen")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                            "Applies to pins created from the screenshot window"))),
        item(ExportTrigger::ScreenshotPrint,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Run after printing a screenshot")),
             settingsText(
                 QT_TRANSLATE_NOOP("SettingsCatalog", "Runs after the print job is submitted"))),
#ifdef Q_OS_MACOS
        item(ExportTrigger::ScreenshotAirDrop,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                            "Run after sharing a screenshot via AirDrop")),
             settingsText(
                 QT_TRANSLATE_NOOP("SettingsCatalog", "Runs when AirDrop confirms sharing"))),
#endif
        item(
            ExportTrigger::PinnedCopy,
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Run after copying a pinned window")),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                           "Applies when Copy current view copies an image"))),
        item(ExportTrigger::PinnedSave,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Run after saving a pinned window")),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                            "Runs after each successful individual save"))),
        item(ExportTrigger::PinnedPrint,
             settingsText(
                 QT_TRANSLATE_NOOP("SettingsCatalog", "Run after printing a pinned window")),
             settingsText(
                 QT_TRANSLATE_NOOP("SettingsCatalog", "Runs after the print job is submitted"))),
#ifdef Q_OS_MACOS
        item(ExportTrigger::PinnedAirDrop,
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                            "Run after sharing a pinned window via AirDrop")),
             settingsText(
                 QT_TRANSLATE_NOOP("SettingsCatalog", "Runs when AirDrop confirms sharing"))),
#endif
    };
}

SettingsItemDefinition screenshotCopyFileItem() {
    return switchItem(
        QStringLiteral("screenshot.copy-image-file-to-clipboard"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Copy image file to clipboard"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Copy both the image and its exported file to the clipboard"),
        QStringLiteral("screenshot/copy_image_file_to_clipboard"),
        SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard);
}

QVector<SettingsItemDefinition> screenshotOutputItems() {
    return {
        screenshotCopyFileItem(),
        screenshotSaveAsFileDialogItem(),
        switchItem(QStringLiteral("screenshot.show-save-result"),
                   QT_TRANSLATE_NOOP("SettingsCatalog", "Show save result"),
                   QT_TRANSLATE_NOOP(
                       "SettingsCatalog",
                       "Keep the Snow Shot save dialog open after saving to show the result"),
                   QStringLiteral("screenshot/show_save_result"),
                   SettingsSwitchBinding::ScreenshotShowSaveResult),
        directoryPathItem(
            QStringLiteral("screenshot-output.image-save-directory"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Image save directory"),
            QT_TRANSLATE_NOOP(
                "SettingsCatalog",
                "Choose where images are written for automatic save and copy-file actions"),
            QStringLiteral("screenshot/image_save_directory"),
            SettingsDirectoryPathBinding::ScreenshotImageDirectory,
            QT_TRANSLATE_NOOP("SettingsCatalog", "Select image save directory")),
        screenshotImageFormatItem(),
        screenshotCompressionLevelItem(),
        screenshotImageQualityItem(),
        fixedSelectItem(QStringLiteral("screenshot-output.pdf-page-size"),
                        QT_TRANSLATE_NOOP("SettingsCatalog", "PDF page size"),
                        QT_TRANSLATE_NOOP(
                            "SettingsCatalog",
                            "Choose the page size for manually and automatically saved PDF files"),
                        QStringLiteral("screenshot/pdf_page_size"),
                        SettingsSelectBinding::ScreenshotPdfPageSize,
                        {{QStringLiteral("image_size"),
                          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image size"))},
                         {QStringLiteral("a4_portrait"),
                          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Portrait A4"))},
                         {QStringLiteral("a4_landscape"),
                          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Landscape A4"))}}),
        textFormatItem(
            QStringLiteral("screenshot-output.manual-filename-format"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Manual save image filename format"),
            QT_TRANSLATE_NOOP("SettingsCatalog",
                              "Set the generated filename used when saving an image as a file"),
            QStringLiteral("screenshot/manual_save_filename_format"),
            SettingsTextBinding::ScreenshotManualFilenameFormat),
        textFormatItem(
            QStringLiteral("screenshot-output.auto-filename-format"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Auto-save image filename format"),
            QT_TRANSLATE_NOOP("SettingsCatalog",
                              "Set the generated filename used by automatic image file saves"),
            QStringLiteral("screenshot/auto_save_filename_format"),
            SettingsTextBinding::ScreenshotAutoFilenameFormat),
    };
}

QVector<SettingsItemDefinition> videoOutputItems() {
    return {
        directoryPathItem(
            QStringLiteral("screen-recording-output.video-save-directory"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Video save directory"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Choose where recording output files are written"),
            QStringLiteral("screen_recording/video_save_directory"),
            SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory,
            QT_TRANSLATE_NOOP("SettingsCatalog", "Select video save directory")),
        textFormatItem(
            QStringLiteral("screen-recording-output.video-filename-format"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Video filename format"),
            QT_TRANSLATE_NOOP("SettingsCatalog",
                              "Set the generated filename used for recording output files"),
            QStringLiteral("screen_recording/video_filename_format"),
            SettingsTextBinding::ScreenRecordingVideoFilenameFormat),
    };
}

SettingsItemDefinition screenshotOcrActionItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot.auto-execute-after-text-recognition"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Auto execute after text recognition"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Choose what happens automatically when text recognition completes"),
        QStringLiteral("screenshot/auto_execute_after_text_recognition"),
        SettingsSelectBinding::ScreenshotOcrAction,
        {
            {QStringLiteral("no_action"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "No action"))},
            {QStringLiteral("copy_text"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Copy text"))},
            {QStringLiteral("copy_text_and_end_screenshot"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Copy text and end screenshot"))},
            {QStringLiteral("quick_copy_text"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Copy text (global)"))},
            {QStringLiteral("quick_copy_text_and_end_screenshot"),
             settingsText(
                 QT_TRANSLATE_NOOP("SettingsCatalog", "Copy text and end screenshot (global)"))},
            {QStringLiteral("enable_edit_mode"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Enable edit mode"))},
        });
}

SettingsItemDefinition quickSelectionModificationItem() {
    return switchItem(
        QStringLiteral("screenshot.quick-selection-modification"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Quick selection modification"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Allow resizing the selection from its borders while non-move tools are active"),
        QStringLiteral("screenshot/quick_selection_modification"),
        SettingsSwitchBinding::ScreenshotQuickSelectionModification);
}

SettingsItemDefinition hiDpiImageScalingItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot.hidpi-image-scaling"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "HiDPI image scaling"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Automatically downscale exported screenshots based on the display "
                          "scale factor. Enabling this option will blur the image, so use it "
                          "with caution"),
        QStringLiteral("screenshot/hidpi_image_scaling"),
        SettingsSelectBinding::ScreenshotHiDpiImageScaling,
        {
            {QStringLiteral("disabled"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Disabled"))},
            {QStringLiteral("auto"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Auto"))},
            {QStringLiteral("125"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 80% (125%)"))},
            {QStringLiteral("150"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 66.7% (150%)"))},
            {QStringLiteral("175"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 57.1% (175%)"))},
            {QStringLiteral("200"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 50% (200%)"))},
            {QStringLiteral("225"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 44.4% (225%)"))},
            {QStringLiteral("250"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 40% (250%)"))},
            {QStringLiteral("275"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 36.4% (275%)"))},
            {QStringLiteral("300"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 33.3% (300%)"))},
            {QStringLiteral("325"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 30.8% (325%)"))},
            {QStringLiteral("350"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale down to 28.6% (350%)"))},
        });
}

SettingsItemDefinition selectionResizeModeItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot.selection-resize-mode"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Selection resize mode"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Choose how the dragged selection border follows the mouse while resizing"),
        QStringLiteral("screenshot/selection_resize_mode"),
        SettingsSelectBinding::ScreenshotSelectionResizeMode,
        {
            {QStringLiteral("follow_mouse_movement"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Follow mouse movement"))},
            {QStringLiteral("follow_mouse_position"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Follow mouse position"))},
        });
}

#ifndef Q_OS_MACOS
SettingsItemDefinition screenshotRestoreOriginalScreenColorsItem() {
    return switchItem(
        QStringLiteral("screenshot.restore-original-screen-colors"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Restore original screen colors"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Reverse supported full-screen color filters in screenshots"),
        QStringLiteral("screenshot/restore_original_screen_colors"),
        SettingsSwitchBinding::ScreenshotRestoreOriginalScreenColors);
}

#endif

SettingsItemDefinition screenshotShowCursorItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::ScreenshotShowCursor;
    payload.placeholder = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Select scenarios"));
    payload.options = {
        {QStringLiteral("normal_screenshot"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Normal screenshot"))},
        {QStringLiteral("current_monitor"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Current monitor"))},
        {QStringLiteral("focused_window"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Focused window"))},
    };
    return {
        QStringLiteral("screenshot.capture-cursor"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show cursor")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                       "Choose when to show the captured mouse cursor by default")),
        {},
        QStringLiteral("screenshot/capture_cursor"),
        std::move(payload),
    };
}

SettingsItemDefinition screenshotCaptureUiInScrollingScreenshotItem() {
    return switchItem(
        QStringLiteral("screenshot.capture-ui-in-scrolling-screenshot"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Capture UI during scrolling screenshots"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Include the screenshot window and its toolbar in the stitched "
                          "scrolling screenshot"),
        QStringLiteral("screenshot/capture_ui_in_scrolling_screenshot"),
        SettingsSwitchBinding::ScreenshotCaptureUiInScrollingScreenshot);
}

SettingsItemDefinition screenshotShutterSoundNotificationItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::ScreenshotShutterSoundNotification;
    payload.placeholder = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Select scenarios"));
    payload.options = {
        {QStringLiteral("direct_capture"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Focused window and current display"))},
        {QStringLiteral("normal_screenshot"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Normal screenshot"))},
    };
    return {
        QStringLiteral("screenshot.shutter-sound-notification"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Shutter sound notification")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Choose when to play the shutter sound")),
        {},
        QStringLiteral("screenshot/shutter_sound_notification"),
        std::move(payload),
    };
}

SettingsItemDefinition screenshotPlayShutterSoundOnExportItem() {
    return switchItem(
        QStringLiteral("screenshot.play-shutter-sound-on-export"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Play shutter sound on export"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Applies when Normal screenshot is selected"),
        QStringLiteral("screenshot/play_shutter_sound_on_export"),
        SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport);
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
SettingsItemDefinition screenshotAutoRecognizeQrCodeItem() {
    return switchItem(
        QStringLiteral("screenshot.auto-recognize-qr-code"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Auto-recognize QR code"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Recognize QR codes automatically after confirming the screenshot selection area"),
        QStringLiteral("screenshot/auto_recognize_qr_code"),
        SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode);
}
#endif

SettingsItemDefinition screenshotConfirmBeforeExitingViaShortcutItem() {
    return switchItem(
        QStringLiteral("screenshot.confirm-before-exiting-via-shortcut"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Confirm before exiting screenshot via shortcut"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Ask for confirmation when using the cancel screenshot shortcut"),
        QStringLiteral("screenshot/confirm_before_exiting_via_shortcut"),
        SettingsSwitchBinding::ScreenshotConfirmBeforeExitingViaShortcut);
}

SettingsItemDefinition drawingAutomaticallySelectNewlyCreatedElementsItem() {
    return switchItem(
        QStringLiteral("drawing.automatically-select-newly-created-elements"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Automatically select newly created elements"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Select each newly created element while keeping the current drawing tool active"),
        QStringLiteral("drawing/automatically_select_newly_created_elements"),
        SettingsSwitchBinding::DrawingAutomaticallySelectNewlyCreatedElements);
}

QVector<SettingsOptionDefinition> drawingSelectableToolOptions() {
    return {
        {QStringLiteral("shape"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Shape tool"))},
        {QStringLiteral("speech-bubble"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Speech bubble"))},
        {QStringLiteral("arrow"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Arrow"))},
        {QStringLiteral("line"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Line"))},
        {QStringLiteral("distance"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Distance annotation"))},
        {QStringLiteral("angle"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Angle annotation"))},
        {QStringLiteral("bracket"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Symbol annotation"))},
        {QStringLiteral("free-draw"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Brush"))},
        {QStringLiteral("rectangle-highlight"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Rectangle highlight"))},
        {QStringLiteral("pen-highlight"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Brush highlight"))},
        {QStringLiteral("spotlight"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Spotlight"))},
        {QStringLiteral("magnifier"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Magnifier"))},
        {QStringLiteral("rectangle-filter"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Rectangle mosaic"))},
        {QStringLiteral("pen-filter"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Brush mosaic"))},
        {QStringLiteral("text"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text"))},
        {QStringLiteral("serial-number"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Sequence number"))},
    };
}

SettingsItemDefinition drawingAutomaticSelectionExcludedToolsItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::DrawingAutomaticSelectionExcludedTools;
    payload.options = drawingSelectableToolOptions();
    return {
        QStringLiteral("drawing.automatic-selection-excluded-tools"),
        settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Tools excluded from automatic selection")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Do not automatically select elements created with these tools")),
        {},
        QStringLiteral("drawing/automatic_selection_excluded_tools"),
        std::move(payload),
    };
}

SettingsItemDefinition drawingQuickSelectionItem() {
    SettingsMultiSelectDefinition payload;
    payload.options = drawingSelectableToolOptions();
    payload.options.append(
        {QStringLiteral("eraser"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Eraser"))});
    payload.options.append({QStringLiteral("watermark"),
                            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Watermark"))});
    return {
        QStringLiteral("drawing.quick-selection-disabled-tools"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                       "Tools that forbid quick selection of same-type elements")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Prevent left-click selection of matching elements while these tools are active")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Quick selection"))},
        QStringLiteral("drawing/quick_selection_disabled_tools"),
        std::move(payload),
    };
}

SettingsItemDefinition drawingDeleteTextAfterCursorItem() {
    return switchItem(
        QStringLiteral("drawing.delete-text-after-cursor"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Delete text after the cursor"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "While editing text, press Delete to remove selected text or the "
                          "character after the cursor"),
        QStringLiteral("drawing/delete_text_after_cursor"),
        SettingsSwitchBinding::DrawingDeleteTextAfterCursor);
}

SettingsItemDefinition drawingRememberLastUsedToolItem() {
    return switchItem(QStringLiteral("drawing.remember-last-used-tool"),
                      QT_TRANSLATE_NOOP("SettingsCatalog", "Remember last used tool"),
                      QT_TRANSLATE_NOOP("SettingsCatalog",
                                        "Start new screenshot sessions and pin-to-screen "
                                        "annotation mode with the last used annotation tool "
                                        "instead of the move tool"),
                      QStringLiteral("drawing/remember_last_used_tool"),
                      SettingsSwitchBinding::DrawingRememberLastUsedTool,
                      {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Last used tool"))});
}

SettingsItemDefinition drawingAlwaysShowFirstToolbarGroupButtonItem() {
    return switchItem(
        QStringLiteral("drawing.always-show-first-toolbar-group-button"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Keep group main buttons visible"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Each group's main button shows the active tool's icon and tooltip. "
            "When the group has no active tool, it shows the first item in its popover."),
        QStringLiteral("drawing/always_show_first_toolbar_group_button"),
        SettingsSwitchBinding::DrawingAlwaysShowFirstToolbarGroupButton,
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Last used tool"))});
}

SettingsItemDefinition pinZoomModeItem() {
    return fixedSelectItem(
        QStringLiteral("pin-to-screen.mouse-wheel-zoom-mode"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Mouse wheel zoom mode"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Choose the fixed point used when zooming a pinned screenshot"),
        QStringLiteral("pin_to_screen/mouse_wheel_zoom_mode"),
        SettingsSelectBinding::PinMouseWheelZoomMode,
        {
            {QStringLiteral("mouse_position"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Center on mouse position"))},
            {QStringLiteral("top_left"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fix top-left corner"))},
            {QStringLiteral("top_right"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fix top-right corner"))},
            {QStringLiteral("bottom_left"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fix bottom-left corner"))},
            {QStringLiteral("bottom_right"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fix bottom-right corner"))},
            {QStringLiteral("center"),
             settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fix center point"))},
        });
}

SettingsItemDefinition saveRecognitionResultAsImageItem() {
    return switchItem(QStringLiteral("text-recognition.save-recognition-result-as-image"),
                      QT_TRANSLATE_NOOP("SettingsCatalog", "Export recognition result as image"),
                      QT_TRANSLATE_NOOP("SettingsCatalog",
                                        "Include recognition results when exporting an image with "
                                        "the text recognition tool active."),
                      QStringLiteral("text_recognition/save_recognition_result_as_image"),
                      SettingsSwitchBinding::SaveRecognitionResultAsImage);
}

SettingsItemDefinition showOriginalImagePreviewItem() {
    return switchItem(QStringLiteral("text-recognition.show-original-image-preview"),
                      QT_TRANSLATE_NOOP("SettingsCatalog", "Show original image preview"),
                      QT_TRANSLATE_NOOP("SettingsCatalog",
                                        "Display the original image beside recognition results"),
                      QStringLiteral("text_recognition/show_original_image_preview"),
                      SettingsSwitchBinding::ShowOriginalImagePreview);
}

QVector<SettingsOptionDefinition> ocrSelectOptions(const QVector<OcrTextOption>& options) {
    QVector<SettingsOptionDefinition> result;
    result.reserve(options.size());
    for (const auto& option : options) {
        result.append({option.value, {kOcrTextOptionsTranslationContext, option.label}});
    }
    return result;
}

SettingsItemDefinition defaultOcrFormattingItem() {
    return fixedSelectItem(
        QStringLiteral("text-recognition.default-formatting"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Default formatting"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Apply to recognized text when editing or copying"),
        QStringLiteral("text_recognition/default_formatting"),
        SettingsSelectBinding::OcrDefaultFormatting, ocrSelectOptions(ocrFormattingOptions()));
}

SettingsItemDefinition defaultOcrPunctuationItem() {
    return fixedSelectItem(
        QStringLiteral("text-recognition.default-punctuation"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Default punctuation"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Apply to recognized text when editing or copying"),
        QStringLiteral("text_recognition/default_punctuation"),
        SettingsSelectBinding::OcrDefaultPunctuation, ocrSelectOptions(ocrPunctuationOptions()));
}

SettingsItemDefinition pinShowWindowButtonsItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.show-window-buttons"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Show window buttons"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Show the annotation and close buttons in the upper-right corner of pinned windows"),
        QStringLiteral("pin_to_screen/show_window_buttons"),
        SettingsSwitchBinding::PinShowWindowButtons);
}

SettingsItemDefinition pinShakeWindowToHideOthersItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.shake-window-to-hide-others"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Shake a window to hide/show other windows"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Rapidly drag a pinned window back and forth to show hidden pinned "
                          "windows in the current group, or hide the other pinned windows when "
                          "none are hidden"),
        QStringLiteral("pin_to_screen/shake_window_to_hide_others"),
        SettingsSwitchBinding::PinShakeWindowToHideOthers);
}

SettingsItemDefinition pinExitAnnotationModeBeforeClosingItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.exit-annotation-mode-before-closing"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Exit annotation mode before closing"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Exit annotation mode and keep the pinned window open when closing"),
        QStringLiteral("pin_to_screen/exit_annotation_mode_before_closing"),
        SettingsSwitchBinding::PinExitAnnotationModeBeforeClosing);
}

SettingsItemDefinition pinConfirmBeforeClosingWindowItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.confirm-before-closing-window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Confirm before closing window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Ask for confirmation before closing a pinned window"),
        QStringLiteral("pin_to_screen/confirm_before_closing_window"),
        SettingsSwitchBinding::PinConfirmBeforeClosingWindow);
}

SettingsItemDefinition pinConfirmBeforeDestroyingWindowItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.confirm-before-destroying-window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Confirm before destroying window"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Ask for confirmation before permanently destroying a pinned window"),
        QStringLiteral("pin_to_screen/confirm_before_destroying_window"),
        SettingsSwitchBinding::PinConfirmBeforeDestroyingWindow);
}

SettingsItemDefinition pinAutomaticOcrItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.automatic-text-recognition"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Automatic text recognition"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Recognize text automatically when a pinned screenshot is created"),
        QStringLiteral("pin_to_screen/automatic_text_recognition"),
        SettingsSwitchBinding::PinAutomaticTextRecognition);
}

SettingsItemDefinition pinTextSelectionItem() {
    return fixedSelectItem(
        QStringLiteral("pin-to-screen.text-selection-on-recognition-results"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Text selection on recognition results"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Choose when recognized text can be selected on pinned screenshots"),
        QStringLiteral("pin_to_screen/text_selection_on_recognition_results"),
        SettingsSelectBinding::PinTextSelectionOnRecognitionResults,
        {{QStringLiteral("only_when_displayed"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Only when displayed"))},
         {QStringLiteral("always"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Always"))}});
}

SettingsItemDefinition pinDuplicateContentItem() {
    return fixedSelectItem(
        QStringLiteral("pin-to-screen.duplicate-content-action"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "When pinning duplicate content"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Choose what happens when the clipboard content or selected file is already pinned"),
        QStringLiteral("pin_to_screen/duplicate_content_action"),
        SettingsSelectBinding::PinDuplicateContentAction,
        {{QStringLiteral("none"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "None"))},
         {QStringLiteral("shake_window"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Shake window"))},
         {QStringLiteral("restore_last_closed_window"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Restore last closed window"))},
         {QStringLiteral("repeat_action"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Repeat action"))}});
}

SettingsItemDefinition pinImageScalingEffectItem() {
    return fixedSelectItem(
        QStringLiteral("pin-to-screen.image-scaling-effect"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Image scaling effect"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Sharp keeps pixel edges crisp when enlarging. Both modes smooth reductions"),
        QStringLiteral("pin_to_screen/image_scaling_effect"),
        SettingsSelectBinding::PinImageScalingEffect,
        {{QStringLiteral("smooth"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Smooth"))},
         {QStringLiteral("sharp"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Sharp"))}});
}

SettingsItemDefinition pinRectangularTextSelectionItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.rectangular-text-selection-when-displayed"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Rectangular text selection when text is displayed"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Drag from a blank area to select text in a rectangle"),
        QStringLiteral("pin_to_screen/rectangular_text_selection_when_displayed"),
        SettingsSwitchBinding::PinRectangularTextSelectionWhenDisplayed);
}

SettingsItemDefinition pinQuickTextAnnotationItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.quick-annotation-for-selected-text"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Quick annotation for selected text"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Annotate selected canvas text when text selection is set to always"),
        QStringLiteral("pin_to_screen/quick_annotation_for_selected_text"),
        SettingsSwitchBinding::PinQuickAnnotationForSelectedText);
}

SettingsItemDefinition pinWheelOpacityStepItem() {
    return {QStringLiteral("pin-to-screen.mouse-wheel-opacity-step"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Mouse wheel opacity step")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Set how much Ctrl+mouse wheel changes pinned window opacity")),
            {},
            QStringLiteral("pin_to_screen/mouse_wheel_opacity_step"),
            SettingsSliderDefinition{SettingsSliderBinding::PinMouseWheelOpacityStep,
                                     settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "%"))}};
}

SettingsItemDefinition pinWheelZoomStepItem() {
    return {QStringLiteral("pin-to-screen.mouse-wheel-zoom-step"),
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Mouse wheel zoom step")),
            settingsText(QT_TRANSLATE_NOOP(
                "SettingsCatalog", "Set the zoom percentage levels used by the mouse wheel")),
            {},
            QStringLiteral("pin_to_screen/mouse_wheel_zoom_step"),
            SettingsSliderDefinition{SettingsSliderBinding::PinMouseWheelZoomStep,
                                     settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "%"))}};
}

SettingsItemDefinition pinAutoResizeItem() {
    return switchItem(
        QStringLiteral("pin-to-screen.auto-resize-window"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Auto resize window"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Resize scrolling screenshots automatically to remain inside the monitor"),
        QStringLiteral("pin_to_screen/auto_resize_window"),
        SettingsSwitchBinding::PinAutoResizeWindow);
}

SettingsItemDefinition pinIgnoredExportImageProcessingItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::PinIgnoredExportImageProcessing;
    payload.options = {
        {QStringLiteral("opacity"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Opacity"))},
        {QStringLiteral("scale"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Scale"))},
        {QStringLiteral("transform"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Transform"))},
    };
    payload.placeholder =
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image processing options"));
    return {
        QStringLiteral("pin-to-screen.ignore-image-processing-on-export"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Ignore image processing on export")),
        settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Transform includes rotation and both flips")),
        {},
        QStringLiteral("pin_to_screen/ignore_image_processing_on_export"),
        std::move(payload),
    };
}

#ifndef Q_OS_MACOS
#endif

QVector<SettingsItemDefinition> screenRecordingAnimationItems() {
    return {switchItem(QStringLiteral("screen-recording.loop-animated-images"),
                       QT_TRANSLATE_NOOP("SettingsCatalog", "Loop animated images"),
                       QT_TRANSLATE_NOOP("SettingsCatalog",
                                         "Play saved GIF, APNG, and WebP recordings repeatedly"),
                       QStringLiteral("screen_recording/loop_animated_images"),
                       SettingsSwitchBinding::LoopAnimatedImages)};
}
SettingsItemDefinition fullscreenShortcutSuppressionItem() {
    return switchItem(
        QStringLiteral("global-hotkeys.disable-on-focused-fullscreen-window"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Automatically disable when a focused fullscreen window exists"),
        QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Pause the selected inputs while a matching focused window occupies an entire monitor"),
        QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window"),
        SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen);
}

SettingsItemDefinition fullscreenWindowFilterItem() {
    return fixedSelectItem(
        QStringLiteral("global-hotkeys.window-filter-type"),
        QT_TRANSLATE_NOOP("SettingsCatalog", "Window filter type"),
        QT_TRANSLATE_NOOP("SettingsCatalog",
                          "Choose which fullscreen windows trigger automatic disabling"),
        QStringLiteral("global_shortcuts/fullscreen_window_filter"),
        SettingsSelectBinding::FullscreenWindowFilter,
        {{QStringLiteral("all_windows"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "All windows"))},
         {QStringLiteral("game_windows"),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Game windows"))}});
}

#ifndef Q_OS_MACOS
#endif
SettingsItemDefinition autoStartItem() {
    if (app::distribution::isStoreManaged())
        return switchItem(QStringLiteral("system.auto-start-at-boot"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Launch at login"),
                          QT_TRANSLATE_NOOP("SettingsCatalog",
                                            "Start Snow Shot in the background when you log in"),
                          QStringLiteral("system/auto_start_at_boot"),
                          SettingsSwitchBinding::AutoStartAtBoot);
    return switchItem(QStringLiteral("system.auto-start-at-boot"),
                      QT_TRANSLATE_NOOP("SettingsCatalog", "Auto start at boot"),
                      QT_TRANSLATE_NOOP("SettingsCatalog",
                                        "Start Snow Shot in the background when Windows starts"),
                      QStringLiteral("system/auto_start_at_boot"),
                      SettingsSwitchBinding::AutoStartAtBoot);
}

#ifdef Q_OS_WIN
#endif

SettingsItemDefinition localShortcutItem(SettingsLocalShortcutScope scope,
                                         const QString& shortcutId, const char* title,
                                         std::function<adqt::icons::IconRef()> iconFactory) {
    const bool screenshotShortcut = scope == SettingsLocalShortcutScope::Screenshot;
    const bool drawingShortcut = scope == SettingsLocalShortcutScope::Drawing;
    const bool recordingShortcut = scope == SettingsLocalShortcutScope::ScreenRecording;
    const QString scopeName = screenshotShortcut  ? QStringLiteral("screenshot")
                              : drawingShortcut   ? QStringLiteral("drawing")
                              : recordingShortcut ? QStringLiteral("screen-recording")
                                                  : QStringLiteral("pin-to-screen");
    const QString configurationPrefix = screenshotShortcut ? QStringLiteral("screenshot_shortcuts/")
                                        : drawingShortcut  ? QStringLiteral("drawing_shortcuts/")
                                        : recordingShortcut
                                            ? QStringLiteral("screen_recording_shortcuts/")
                                            : QStringLiteral("pin_to_screen_shortcuts/");
    return {
        QStringLiteral("%1-shortcut.%2").arg(scopeName, shortcutId),
        settingsText(title),
        screenshotShortcut
            ? settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                             "Set up to two shortcuts for this screenshot action"))
        : drawingShortcut
            ? settingsText(QT_TRANSLATE_NOOP(
                  "SettingsCatalog", "Set up to two shortcuts for this screenshot annotation tool"))
        : recordingShortcut
            ? settingsText(QT_TRANSLATE_NOOP("SettingsCatalog",
                                             "Set up to two shortcuts for this recording action"))
            : settingsText(QT_TRANSLATE_NOOP(
                  "SettingsCatalog", "Set up to two shortcuts for this pinned window action")),
        {settingsText(
            screenshotShortcut  ? QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot shortcut")
            : drawingShortcut   ? QT_TRANSLATE_NOOP("SettingsCatalog", "Annotation shortcut")
            : recordingShortcut ? QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording shortcut")
                                : QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen shortcut"))},
        configurationPrefix + shortcutId,
        SettingsLocalShortcutDefinition{shortcutId, std::move(iconFactory), scope},
    };
}

QVector<SettingsItemDefinition> screenshotShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("move_tool"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Edit selection"),
                          []() { return custom_outlined_icons::ToolMove(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("move_cursor_up"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor up"),
                          []() { return outlined_icons::ArrowUp(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_cursor_down"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor down"),
                          []() { return outlined_icons::ArrowDown(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_cursor_left"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor left"),
                          []() { return outlined_icons::ArrowLeft(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_cursor_right"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor right"),
                          []() { return outlined_icons::ArrowRight(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_entire_selection"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move entire selection"),
                          []() { return custom_outlined_icons::ToolMove(); }),
        localShortcutItem(
            SettingsLocalShortcutScope::Screenshot,
            QStringLiteral("keep_selection_width_and_height_consistent"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Keep selection width and height consistent"),
            []() { return outlined_icons::Control(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("selection_aspect_ratio_snap"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Selection aspect ratio snap"),
                          []() { return outlined_icons::Control(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("switch_selection_between_window_and_window_sub_element"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Select window/window sub-element"),
                          []() { return outlined_icons::Function(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("next_selection_type"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Next selection type"),
                          []() { return outlined_icons::Swap(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("previous_selection_type"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Previous selection type"),
                          []() { return outlined_icons::Swap(); }),
        localShortcutItem(
            SettingsLocalShortcutScope::Screenshot, QStringLiteral("duplicate_latest_region"),
            QT_TRANSLATE_NOOP("SettingsCatalog",
                              "Duplicate the most recently added region at the pointer"),
            []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("add_screenshot_region"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Add screenshot region"),
                          []() { return custom_outlined_icons::ScreenshotRegionAdd(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("subtract_screenshot_region"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Subtract screenshot region"),
                          []() { return custom_outlined_icons::ScreenshotRegionReduce(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("toggle_cursor_visibility"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Toggle cursor visibility"),
                          []() { return custom_outlined_icons::RecordingCursor(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("recapture"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Recapture"),
                          []() { return custom_outlined_icons::RefreshCapture(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("copy_color"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Copy color"),
                          []() { return outlined_icons::Copy(); }),
        localShortcutItem(
            SettingsLocalShortcutScope::Screenshot, QStringLiteral("toggle_coordinate_mode"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Toggle global/relative coordinates"),
            []() { return outlined_icons::Swap(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("toggle_guides"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Toggle guides"),
                          []() { return outlined_icons::Swap(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("pin_to_screen"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen"),
                          []() { return custom_outlined_icons::PinToScreen(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("pin_window_to_screen"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Pin window to screen"),
                          []() { return custom_outlined_icons::PinWindowToScreen(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("video_recording"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording"),
                          []() { return custom_outlined_icons::RecordScreen(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("scrolling_screenshot"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Scrolling screenshot"),
                          []() { return custom_outlined_icons::ScrollingScreenshot(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("quick_save"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Quick save"),
                          []() { return custom_outlined_icons::QuickSave(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("print"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Print"),
                          []() { return outlined_icons::Printer(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("save_as_file"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Save as file"),
                          []() { return custom_outlined_icons::Save(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("cancel_screenshot"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Cancel screenshot"),
                          []() { return outlined_icons::Close(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("copy_to_clipboard"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Copy to clipboard"),
                          []() { return outlined_icons::Copy(); }),
    };
}

QVector<SettingsItemDefinition> screenshotOtherShortcutItems() {
    return {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("qr_code_recognition"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Barcode recognition"),
                          []() { return outlined_icons::Qrcode(); }),
#endif
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("text_recognition"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition"),
                          []() { return custom_outlined_icons::TextRecognition(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("text_recognition_copy"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Copy after text recognition"),
                          []() { return outlined_icons::Copy(); }),
    };
}

QVector<SettingsItemDefinition> drawingShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("select"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Select tool"),
                          []() { return custom_outlined_icons::ToolSelect(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("shape"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Shape tool"),
                          []() { return custom_outlined_icons::ToolRectangle(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("speech_bubble"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Speech bubble"),
                          []() { return custom_outlined_icons::ToolSpeechBubble(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("arrow"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Arrow"),
                          []() { return custom_outlined_icons::ToolArrow(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("distance"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Distance annotation"),
                          []() { return custom_outlined_icons::DistanceAnnotation(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("bracket"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Symbol annotation"),
                          []() { return custom_outlined_icons::BracketAnnotation(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("angle"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Angle annotation"),
                          []() { return custom_outlined_icons::AngleAnnotation(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("line"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Line"),
                          []() { return custom_outlined_icons::ToolLine(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("brush"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Brush"),
                          []() { return custom_outlined_icons::ToolFreeDraw(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("highlight"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Highlight"),
                          []() { return custom_outlined_icons::ToolHighlight(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("magnifier"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Magnifier"),
                          []() { return custom_outlined_icons::ToolMagnifier(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("spotlight"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Spotlight"),
                          []() { return custom_outlined_icons::ToolSpotlight(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("text"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Text"),
                          []() { return custom_outlined_icons::ToolText(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("serial_number"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Sequence number"),
                          []() { return custom_outlined_icons::ToolSerialNumber(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("filter"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Mosaic"),
                          []() { return custom_outlined_icons::ToolFilter(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("eraser"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Eraser"),
                          []() { return custom_outlined_icons::ToolEraser(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("reset_canvas"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Reset canvas"),
                          []() { return outlined_icons::Reload(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("watermark"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Watermark"),
                          []() { return custom_outlined_icons::ToolWatermark(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing,
                          shortcuts::kCycleAnnotationToolOptions,
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Cycle annotation tool options"),
                          []() { return outlined_icons::Reload(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("undo"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Undo"),
                          []() { return outlined_icons::Undo(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("redo"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Redo"),
                          []() { return outlined_icons::Redo(); }),
    };
}

QVector<SettingsItemDefinition> screenRecordingShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording, QStringLiteral("export"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Export recording content"),
                          []() { return outlined_icons::Export(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("toggle_recording"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Start/pause/resume recording"),
                          []() { return outlined_icons::Pause(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("copy_to_clipboard"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Copy recording"),
                          []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("end_recording"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Close recording window"),
                          []() { return outlined_icons::Close(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("previous_recording_area"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Previous recording area"),
                          []() { return outlined_icons::Left(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("next_recording_area"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Next recording area"),
                          []() { return outlined_icons::Right(); }),
    };
}

QVector<SettingsItemDefinition> pinToScreenShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("copy_to_clipboard"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Copy to clipboard"),
                          []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("copy_original_content"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Copy original content"),
                          []() { return outlined_icons::FileImage(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("print"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Print"),
                          []() { return outlined_icons::Printer(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("save_as_file"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Save as file"),
                          []() { return custom_outlined_icons::Save(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("drawing_mode"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Annotation mode"),
                          []() { return outlined_icons::Edit(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("toggle_playback"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Play/pause"),
                          []() { return outlined_icons::CaretRight(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("next_frame"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Next frame"),
                          []() { return outlined_icons::Right(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("previous_frame"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Previous frame"),
                          []() { return outlined_icons::Left(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("decrease_playback_speed"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Decrease playback speed"),
                          []() { return outlined_icons::Minus(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("increase_playback_speed"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Increase playback speed"),
                          []() { return outlined_icons::Plus(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("reset_playback_speed"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Reset playback speed"),
                          []() { return outlined_icons::Reload(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("resize_window"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Resize window"),
                          []() { return custom_outlined_icons::ToolMove(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("thumbnail_mode"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Thumbnail mode"),
                          []() { return outlined_icons::Compress(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("hide_to_top"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Hide at top"),
                          []() { return outlined_icons::ArrowUp(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("toggle_click_through"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Click-through"),
                          []() { return custom_outlined_icons::Mouse(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("toggle_lock"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Lock mode"),
                          []() { return outlined_icons::Lock(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("always_on_top"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Always on top"),
                          []() { return outlined_icons::ToTop(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("show_border"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Show border"),
                          []() { return custom_outlined_icons::PinnedWindowBorder(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("show_shadow"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Show shadow"),
                          []() { return custom_outlined_icons::PinnedWindowShadow(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("close_window"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Close window"),
                          []() { return outlined_icons::Close(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("destroy_window"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Destroy"),
                          []() { return custom_outlined_icons::DestroyPinnedWindow(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("move_cursor_up"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor up"),
                          []() { return outlined_icons::ArrowUp(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("move_cursor_down"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor down"),
                          []() { return outlined_icons::ArrowDown(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("move_cursor_left"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor left"),
                          []() { return outlined_icons::ArrowLeft(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("move_cursor_right"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Move cursor right"),
                          []() { return outlined_icons::ArrowRight(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("increase_opacity"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Increase opacity by 10%"),
                          []() { return outlined_icons::BgColors(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("decrease_opacity"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Decrease opacity by 10%"),
                          []() { return outlined_icons::BgColors(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("increase_scale"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Increase scale by 10%"),
                          []() { return outlined_icons::Percentage(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("decrease_scale"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Decrease scale by 10%"),
                          []() { return outlined_icons::Percentage(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("rotate_clockwise"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Rotate clockwise"),
                          []() { return outlined_icons::RotateRight(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("rotate_counterclockwise"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Rotate counterclockwise"),
                          []() { return outlined_icons::RotateLeft(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("flip_horizontal"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Flip horizontally"),
                          []() { return custom_outlined_icons::FlipHorizontal(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("flip_vertical"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Flip vertically"),
                          []() { return custom_outlined_icons::FlipVertical(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("reset_transform"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Reset transform"),
                          []() { return outlined_icons::Reload(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("batch_select_all"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Batch actions: select all"),
                          []() { return outlined_icons::Appstore(); }),
        localShortcutItem(
            SettingsLocalShortcutScope::PinToScreen,
            QStringLiteral("batch_copy_files_to_clipboard"),
            QT_TRANSLATE_NOOP("SettingsCatalog", "Batch actions: copy files to clipboard"),
            []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("batch_save_as_file"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Batch actions: save as file"),
                          []() { return custom_outlined_icons::Save(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("apply_crop"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Apply crop"),
                          []() { return custom_outlined_icons::ApplyCrop(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen, QStringLiteral("cancel_crop"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Cancel crop"),
                          []() { return custom_outlined_icons::CancelCrop(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("show_all_windows"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Show all windows"),
                          []() { return outlined_icons::Expand(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("hide_other_windows"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Hide other windows"),
                          []() { return outlined_icons::EyeInvisible(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("close_other_windows"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Close other windows"),
                          []() { return outlined_icons::Close(); }),
        localShortcutItem(SettingsLocalShortcutScope::PinToScreen,
                          QStringLiteral("close_all_windows"),
                          QT_TRANSLATE_NOOP("SettingsCatalog", "Close all windows"),
                          []() { return outlined_icons::CloseCircle(); }),
    };
}

SettingsItemDefinition integerItem(const QString& id, TranslatableText title,
                                   TranslatableText description, const QString& key,
                                   SettingsIntegerBinding binding, TranslatableText suffix,
                                   QVector<TranslatableText> aliases = {}) {
    return {
        id, title, description, aliases, key, SettingsIntegerDefinition{binding, suffix},
    };
}

#if !SNOW_SHOT_EDITION_MINI
#endif

SettingsItemDefinition storageStatusItem() {
    return {
        QStringLiteral("storage.status"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Storage status")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "App-wide storage usage breakdown, location, mode, and latest errors")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Disk usage")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Storage location")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Storage error"))},
        {},
        SettingsCustomDefinition{},
    };
}

SettingsItemDefinition exportLogsItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ExportLogs;
    payload.buttonText = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Copy"));
    payload.iconFactory = []() { return outlined_icons::Copy(); };
    payload.successMessage =
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Logs archive copied to the clipboard"));
    return {
        QStringLiteral("storage.export-logs"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export logs")),
        settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog",
                              "Copy all logs and crash reports as a ZIP archive to the clipboard")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Diagnostics")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Crash reports"))},
        {},
        payload,
    };
}

SettingsItemDefinition clearRecordingTempItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ClearRecordingTemp;
    payload.buttonText = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Delete"));
    payload.iconFactory = []() { return outlined_icons::IconDelete(); };
    payload.confirmation = {
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Delete temporary recording files?")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Leftover working files from finished or interrupted recordings will be removed")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Delete files")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Cancel")),
    };
    return {
        QStringLiteral("storage.clear-recording-temp"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Delete temporary recording files")),
        settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog",
                              "Remove leftover recording working files that are no longer needed")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recording temporary files"))},
        {},
        payload,
    };
}

SettingsItemDefinition exportConfigurationItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ExportConfiguration;
    payload.buttonText = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export"));
    payload.iconFactory = []() { return custom_outlined_icons::ExportConfiguration(); };
    payload.successMessage = settingsText(
        QT_TRANSLATE_NOOP("SettingsCatalog", "Configuration exported to the clipboard"));
    payload.exportOptions = {
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Canvas style configuration")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Include saved annotation styles in the configuration archive")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Cancel")),
    };
    return {
        QStringLiteral("configuration.export"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export configuration")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Copy application settings as a zip archive to the clipboard")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export settings")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Backup settings"))},
        {},
        payload,
    };
}

SettingsItemDefinition importConfigurationItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ImportConfiguration;
    payload.buttonText = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Import"));
    payload.iconFactory = []() { return custom_outlined_icons::ImportConfiguration(); };
    payload.confirmation = {
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Import configuration?")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "All current application settings will be replaced by the archive's values. Some "
            "changes take effect after the app restarts")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Import")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Cancel")),
    };
    payload.fileOpen = {
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Import configuration")),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Zip archives (*.zip);;All files (*.*)")),
    };
    payload.successMessage =
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Configuration imported"));
    return {
        QStringLiteral("configuration.import"),
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Import configuration")),
        settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Restore application settings from a configuration archive")),
        {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Import settings")),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Restore settings"))},
        {},
        payload,
    };
}

// Keep catalog topology and the parameters of inline controls in static data.
// Existing item/list factories still own dynamic choices and specialized payloads.
using CatalogSingleItemFactory = SettingsItemDefinition (*)();
using CatalogItemListFactory = QVector<SettingsItemDefinition> (*)();
using CatalogIconFactory = adqt::icons::IconRef (*)();

enum class CatalogItemKind {
    Switch,
    Color,
    Select,
    TranslationSelect,
    Integer,
    Text,
    Custom,
    LocalShortcut,
};

struct CatalogOptionRecord {
    QStringView value;
    TranslatableText label;
};

struct CatalogInlineItem {
    CatalogItemKind kind;
    QStringView id;
    TranslatableText title;
    TranslatableText description;
    QStringView key;
    int binding = 0;
    TranslatableText suffix;
    std::span<const TranslatableText> aliases;
    std::span<const CatalogOptionRecord> options;
    bool translationSource = false;
    QStringView shortcutId;
    CatalogIconFactory icon = nullptr;
    int maximumShortcutCount = 2;
};

struct CatalogItemFactory {
    CatalogSingleItemFactory factory = nullptr;
    const CatalogInlineItem* parameters = nullptr;
};

struct CatalogSectionRecord {
    QStringView id;
    TranslatableText title;
    TranslatableText description;
    SettingsSectionReset reset;
    std::span<const CatalogItemFactory> items;
    CatalogItemListFactory factory = nullptr;
    SettingsSectionItemLayout layout = SettingsSectionItemLayout::VerticalList;
    bool collapsed = false;
};

struct CatalogRelatedLinkRecord {
    TranslatableText title;
    QStringView page;
    QStringView section;
    QStringView item;
};

struct CatalogPageRecord {
    QStringView id;
    QStringView route;
    TranslatableText title;
    TranslatableText description;
    std::span<const CatalogSectionRecord> sections;
    SettingsPageKind kind = SettingsPageKind::GeneratedSettings;
    std::span<const CatalogRelatedLinkRecord> links;
    std::span<const TranslatableText> aliases;
};

static_assert(std::is_trivially_copyable_v<CatalogInlineItem> &&
              std::is_trivially_copyable_v<CatalogItemFactory> &&
              std::is_trivially_copyable_v<CatalogSectionRecord> &&
              std::is_trivially_copyable_v<CatalogPageRecord>);

constexpr CatalogInlineItem catalogItemScreenshotKeepAnnotationsEditableAfterPinningToScreen{
    .kind = CatalogItemKind::Switch,
    .id = u"screenshot.keep-annotations-editable-after-pinning-to-screen",
    .title = settingsText(
        QT_TRANSLATE_NOOP("SettingsCatalog", "Keep annotations editable after pinning to screen")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Keep screenshot annotations editable with undo and redo history. "
                           "Pinned images retain the original layout without layout compaction")),
    .key = u"screenshot/keep_annotations_editable_after_pinning_to_screen",
    .binding = int(SettingsSwitchBinding::ScreenshotKeepAnnotationsEditableAfterPinningToScreen),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionBorderColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-border-color",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Selection border color")),
    .description = settingsText(
        QT_TRANSLATE_NOOP("SettingsCatalog", "Set the border color of the screenshot selection")),
    .key = u"screenshot_ui/selection_border_color",
    .binding = int(SettingsColorBinding::SelectionBorderColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionMaskColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-mask-color",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Selection mask color")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Set the color and opacity outside the screenshot selection")),
    .key = u"screenshot_ui/selection_mask_color",
    .binding = int(SettingsColorBinding::SelectionMaskColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotCursorGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.cursor-guide-line-color",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Cursor guide line color")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Draw a dashed crosshair at the pointer while guides are enabled")),
    .key = u"screenshot_ui/cursor_guide_line_color",
    .binding = int(SettingsColorBinding::CursorGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionCenterGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-center-guide-line-color",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Selection center guide color")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Draw a solid crosshair at the screenshot selection center")),
    .key = u"screenshot_ui/selection_center_guide_line_color",
    .binding = int(SettingsColorBinding::SelectionCenterGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionGridGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-grid-guide-line-color",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Selection grid guide color")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Draw solid grid lines along the screenshot selection edges")),
    .key = u"screenshot_ui/selection_grid_guide_line_color",
    .binding = int(SettingsColorBinding::SelectionGridGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotMonitorCenterGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.monitor-center-guide-line-color",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Monitor center guide line color")),
    .description = settingsText(
        QT_TRANSLATE_NOOP("SettingsCatalog", "Draw a solid crosshair at the active monitor center "
                                             "while guides are enabled")),
    .key = u"screenshot_ui/monitor_center_guide_line_color",
    .binding = int(SettingsColorBinding::MonitorCenterGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotColorPickerCenterGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.color-picker-center-guide-line-color",
    .title =
        settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Color picker center guide line color")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Draw four guide segments around the sampled center pixel")),
    .key = u"screenshot_ui/color_picker_center_guide_line_color",
    .binding = int(SettingsColorBinding::ColorPickerCenterGuideLineColor),
};

#if defined(Q_OS_MACOS)
constexpr CatalogInlineItem catalogItemScreenRecording{
    .kind = CatalogItemKind::Custom,
    .id = u"screen-recording",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen & System Audio Recording")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Capture screenshots and record your screen and system audio")),
    .key = {},
    .binding = int(SettingsCustomRenderer::PermissionScreenRecording),
};

#endif
#if defined(Q_OS_MACOS)
constexpr CatalogInlineItem catalogItemAccessibility{
    .kind = CatalogItemKind::Custom,
    .id = u"accessibility",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Accessibility")),
    .description = settingsText(QT_TRANSLATE_NOOP(
        "SettingsCatalog", "Select individual window elements for smart selection")),
    .key = {},
    .binding = int(SettingsCustomRenderer::PermissionAccessibility),
};

#endif
#if defined(Q_OS_MACOS)
constexpr CatalogInlineItem catalogItemMicrophone{
    .kind = CatalogItemKind::Custom,
    .id = u"microphone",
    .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Microphone")),
    .description = settingsText(
        QT_TRANSLATE_NOOP("SettingsCatalog", "Optional. Record your microphone when microphone "
                                             "audio is enabled for recording")),
    .key = {},
    .binding = int(SettingsCustomRenderer::PermissionMicrophone),
};

#endif
constexpr CatalogItemFactory catalogPageGlobalHotkeysSectionScreenshotItems[] = {
    {screenshotItem},           {screenshotPinToScreenItem},   {screenshotOcrItem},
    {screenshotOcrCopyItem},    {screenshotScrollingItem},     {screenshotCopyItem},
    {screenshotSaveItem},       {screenshotQuickSaveItem},     {screenshotPinWindowToScreenItem},
    {screenshotFullScreenItem}, {screenshotFocusedWindowItem},
};

constexpr CatalogItemFactory catalogPageGlobalHotkeysSectionPinToScreenItems[] = {
    {pinClipboardContentItem}, {pinSelectedFilesItem},  {restoreLastClosedWindowsItem},
    {hideShowAllWindowsItem},  {switchWindowGroupItem}, {openPinToScreenManagementItem},
};

constexpr CatalogItemFactory catalogPageGlobalHotkeysSectionScreenRecordingItems[] = {
    {screenRecordItem},
    {screenRecordCopyItem},
    {openScreenRecordingFolderItem},
};

constexpr CatalogItemFactory catalogPageGlobalHotkeysSectionOtherItems[] = {
    {globalCanvasItem},
#if defined(Q_OS_WIN)
    {toggleWindowUnderCursorAlwaysOnTopItem},
#endif
    {toggleGlobalShortcutsItem},
    {toggleDisableOnFocusedFullscreenWindowItem},
};

constexpr CatalogItemFactory catalogPageGlobalHotkeysSectionGlobalHotkeysItems[] = {
    {fullscreenShortcutSuppressionItem},
    {fullscreenWindowFilterItem},
};

constexpr CatalogSectionRecord catalogPageGlobalHotkeysSections[] = {
    {
        .id = u"screenshot",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot shortcuts and actions")),
        .reset = SettingsSectionReset::ScreenshotShortcuts,
        .items = catalogPageGlobalHotkeysSectionScreenshotItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"pin-to-screen",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen shortcuts and actions")),
        .reset = SettingsSectionReset::GlobalPinToScreenShortcuts,
        .items = catalogPageGlobalHotkeysSectionPinToScreenItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screen-recording",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording shortcuts and actions")),
        .reset = SettingsSectionReset::None,
        .items = catalogPageGlobalHotkeysSectionScreenRecordingItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"other",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Other")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Other application shortcuts and actions")),
        .reset = SettingsSectionReset::OtherShortcuts,
        .items = catalogPageGlobalHotkeysSectionOtherItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"global-hotkeys",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Automatic disabling")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Fullscreen input settings")),
        .reset = SettingsSectionReset::GlobalShortcuts,
        .items = catalogPageGlobalHotkeysSectionGlobalHotkeysItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogItemFactory catalogPageGeneralSectionLanguageItems[] = {
    {languageItem},
};

constexpr CatalogItemFactory catalogPageGeneralSectionSystemGeneralItems[] = {
    {autoStartItem},
};

constexpr CatalogSectionRecord catalogPageGeneralSections[] = {
    {
        .id = u"language",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Language")),
        .description = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Application language")),
        .reset = SettingsSectionReset::Language,
        .items = catalogPageGeneralSectionLanguageItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"system-general",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Startup")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "General system integration settings")),
        .reset = SettingsSectionReset::SystemGeneral,
        .items = catalogPageGeneralSectionSystemGeneralItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr TranslatableText catalogPageGeneralAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "System settings")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Autostart")),
};

constexpr CatalogItemFactory catalogPageGeneralAppearanceSectionGeneralItems[] = {
    {themeItem},
    {themePrimaryColorItem},
};

constexpr CatalogSectionRecord catalogPageGeneralAppearanceSections[] = {
    {
        .id = u"general",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Theme configuration")),
        .description = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Theme and accent color")),
        .reset = SettingsSectionReset::GeneralSettings,
        .items = catalogPageGeneralAppearanceSectionGeneralItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"skin",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Skins")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Customize the main interface, toolbar rows and custom tray menu")),
        .reset = SettingsSectionReset::Skin,
        .items = {},
        .factory = skinItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr TranslatableText catalogPageGeneralAppearanceAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Interface settings")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Appearance")),
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionScreenshotSettingsItems[] = {
    {smartSelectionItem},
    {selectionResizeModeItem},
    {screenshotOcrActionItem},
    {quickSelectionModificationItem},
    {hiDpiImageScalingItem},
    {nullptr, &catalogItemScreenshotKeepAnnotationsEditableAfterPinningToScreen},
    {screenshotShutterSoundNotificationItem},
    {screenshotPlayShutterSoundOnExportItem},
    {screenshotConfirmBeforeExitingViaShortcutItem},
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    {screenshotAutoRecognizeQrCodeItem},
#endif
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionInterfaceScreenshotItems[] = {
    {selectionTransitionAnimationItem},
    {colorPickerDisplayModeItem},
    {nullptr, &catalogItemInterfaceScreenshotSelectionBorderColor},
    {nullptr, &catalogItemInterfaceScreenshotSelectionMaskColor},
    {shortcutHintOpacityItem},
    {screenshotAreaTypeHintItem},
    {showGuidesByDefaultItem},
    {adaptiveGuideColorsItem},
    {nullptr, &catalogItemInterfaceScreenshotCursorGuideLineColor},
    {nullptr, &catalogItemInterfaceScreenshotSelectionCenterGuideLineColor},
    {nullptr, &catalogItemInterfaceScreenshotSelectionGridGuideLineColor},
    {nullptr, &catalogItemInterfaceScreenshotMonitorCenterGuideLineColor},
    {nullptr, &catalogItemInterfaceScreenshotColorPickerCenterGuideLineColor},
    {showEditSelectionToolbarItem},
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionScreenshotActionToolbarItems[] = {
    {screenshotToolbarEditorItem},
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionDrawingSettingsItems[] = {
    {drawingAutomaticallySelectNewlyCreatedElementsItem},
    {drawingAutomaticSelectionExcludedToolsItem},
    {drawingQuickSelectionItem},
    {drawingDeleteTextAfterCursorItem},
    {drawingRememberLastUsedToolItem},
    {drawingAlwaysShowFirstToolbarGroupButtonItem},
    {syncToolColorsItem},
    {strokeColorPresetsItem},
    {fillColorPresetsItem},
    {highlightColorPresetsItem},
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionDrawingItems[] = {
    {drawingToolbarEditorItem},
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionScreenshotCaptureItems[] = {
    {screenshotShowCursorItem},
    {screenshotCaptureUiInScrollingScreenshotItem},
};

#if !defined(Q_OS_MACOS)
constexpr CatalogItemFactory catalogPageScreenshotsSectionCaptureCompatibilityItems[] = {
    {screenshotApiModeItem},
    {windowElementApiItem},
    {screenshotRestoreOriginalScreenColorsItem},
};

#endif
constexpr CatalogSectionRecord catalogPageScreenshotsSections[] = {
    {
        .id = u"screenshot-settings",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Interaction")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot selection behavior")),
        .reset = SettingsSectionReset::ScreenshotSettings,
        .items = catalogPageScreenshotsSectionScreenshotSettingsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"interface-screenshot",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Capture interface")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Screenshot interface and visual guidance settings")),
        .reset = SettingsSectionReset::ScreenshotInterfaceSettings,
        .items = catalogPageScreenshotsSectionInterfaceScreenshotItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screenshot-action-toolbar",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Action toolbar")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Customize the screenshot action toolbar")),
        .reset = SettingsSectionReset::ScreenshotActionToolbar,
        .items = catalogPageScreenshotsSectionScreenshotActionToolbarItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"drawing-settings",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Annotation tools")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Configure annotation tools and the screenshot annotation toolbar")),
        .reset = SettingsSectionReset::DrawingQuickSelection,
        .items = catalogPageScreenshotsSectionDrawingSettingsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"drawing",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Annotation toolbar")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Configure annotation tools and the screenshot annotation toolbar")),
        .reset = SettingsSectionReset::DrawingToolbar,
        .items = catalogPageScreenshotsSectionDrawingItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screenshot-capture",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Capture content")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Include the pointer and capture controls in screenshots")),
        .reset = SettingsSectionReset::ScreenshotCaptureBehavior,
        .items = catalogPageScreenshotsSectionScreenshotCaptureItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
#if !defined(Q_OS_MACOS)
    {
        .id = u"capture-compatibility",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Advanced capture")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Capture APIs, window detection and color compatibility")),
        .reset = SettingsSectionReset::ScreenshotCaptureCompatibility,
        .items = catalogPageScreenshotsSectionCaptureCompatibilityItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
#endif
};

constexpr CatalogRelatedLinkRecord catalogPageScreenshotsLinks[] = {
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image export")),
     u"files-history",
     u"screenshots",
     {}},
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot shortcuts")),
     u"shortcuts-mouse",
     u"screenshot-shortcuts",
     {}},
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition")),
     u"text-recognition",
     {},
     {}},
};

constexpr TranslatableText catalogPageScreenshotsAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Function settings")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen capture")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Capture & annotation")),
};

constexpr CatalogItemFactory catalogPagePinnedWindowsSectionPinToScreenSettingsItems[] = {
    {pinZoomModeItem},
    {pinAutomaticOcrItem},
    {pinTextSelectionItem},
    {pinRectangularTextSelectionItem},
    {pinQuickTextAnnotationItem},
    {pinAutoResizeItem},
    {pinIgnoredExportImageProcessingItem},
    {pinDuplicateContentItem},
    {pinShakeWindowToHideOthersItem},
    {pinWheelOpacityStepItem},
    {pinWheelZoomStepItem},
    {pinShowWindowButtonsItem},
    {pinExitAnnotationModeBeforeClosingItem},
    {pinConfirmBeforeClosingWindowItem},
    {pinConfirmBeforeDestroyingWindowItem},
};

constexpr CatalogItemFactory catalogPagePinnedWindowsSectionPinToScreenItems[] = {
    {pinShowBorderByDefaultItem}, {pinBorderWidthItem},       {pinBorderColorItem},
    {pinBorderActiveColorItem},   {pinLockedBorderColorItem}, {pinShowShadowByDefaultItem},
    {pinShadowColorItem},         {pinShadowActiveColorItem}, {pinLockedShadowColorItem},
};

constexpr CatalogItemFactory catalogPagePinnedWindowsSectionPinToScreenToolbarItems[] = {
    {pinnedToolbarEditorItem},
};

constexpr CatalogItemFactory catalogPagePinnedWindowsSectionImageRenderingItems[] = {
    {pinImageScalingEffectItem},
};

constexpr CatalogSectionRecord catalogPagePinnedWindowsSections[] = {
    {
        .id = u"pin-to-screen-settings",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Interaction")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window behavior settings")),
        .reset = SettingsSectionReset::PinToScreenBehavior,
        .items = catalogPagePinnedWindowsSectionPinToScreenSettingsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"pin-to-screen",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Window interface")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window appearance settings")),
        .reset = SettingsSectionReset::PinToScreen,
        .items = catalogPagePinnedWindowsSectionPinToScreenItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"pin-to-screen-text-style",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text style")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Defaults for newly pinned text; source formatting is preserved")),
        .reset = SettingsSectionReset::PinTextStyle,
        .items = {},
        .factory = pinTextStyleItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"pin-to-screen-image-rendering",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image rendering")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Image sampling for pinned content and scaled exports")),
        .reset = SettingsSectionReset::PinImageRendering,
        .items = catalogPagePinnedWindowsSectionImageRenderingItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"pin-to-screen-toolbar",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Action toolbar")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Customize the pinned window toolbar")),
        .reset = SettingsSectionReset::PinToScreenToolbar,
        .items = catalogPagePinnedWindowsSectionPinToScreenToolbarItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord catalogPagePinnedWindowsLinks[] = {
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image export")),
     u"files-history",
     u"screenshots",
     {}},
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned-window shortcuts")),
     u"shortcuts-mouse",
     u"pin-to-screen-shortcuts",
     {}},
};

constexpr CatalogItemFactory catalogPageScreenRecordingSectionScreenRecordingActionToolbarItems[] =
    {
        {recordingToolbarEditorItem},
};

constexpr CatalogSectionRecord catalogPageScreenRecordingSections[] = {
    {
        .id = u"animated-images",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Animated images")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "GIF, APNG and WebP looping")),
        .reset = SettingsSectionReset::ScreenRecordingAnimation,
        .items = {},
        .factory = screenRecordingAnimationItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screen-recording-action-toolbar",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Action toolbar")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Customize the screen recording action toolbar")),
        .reset = SettingsSectionReset::ScreenRecordingActionToolbar,
        .items = catalogPageScreenRecordingSectionScreenRecordingActionToolbarItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord catalogPageScreenRecordingLinks[] = {
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Video export")),
     u"files-history",
     u"screen-recording-output",
     {}},
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recording shortcuts")),
     u"shortcuts-mouse",
     u"screen-recording-shortcuts",
     {}},
};

constexpr TranslatableText catalogPageScreenRecordingAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "GIF")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Record video")),
};

constexpr CatalogItemFactory catalogPageTextRecognitionSectionTextRecognitionSettingsItems[] = {
    {saveRecognitionResultAsImageItem},
    {defaultOcrFormattingItem},
    {defaultOcrPunctuationItem},
    {showOriginalImagePreviewItem},
};

constexpr CatalogItemFactory catalogPageTextRecognitionSectionInterfaceTextRecognitionItems[] = {
    {ocrFillStyleItem},
    {showTextHighlightingItem},
};

constexpr CatalogSectionRecord catalogPageTextRecognitionSections[] = {
    {
        .id = u"text-recognition-settings",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recognition output")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition output settings")),
        .reset = SettingsSectionReset::TextRecognitionBehavior,
        .items = catalogPageTextRecognitionSectionTextRecognitionSettingsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"interface-text-recognition",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text background")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition appearance")),
        .reset = SettingsSectionReset::TextRecognitionInterfaceSettings,
        .items = catalogPageTextRecognitionSectionInterfaceTextRecognitionItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord catalogPageTextRecognitionLinks[] = {
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recognition shortcuts")),
     u"shortcuts-mouse",
     u"other-shortcuts",
     {}},
};

constexpr TranslatableText catalogPageTextRecognitionAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "OCR")),
};

constexpr CatalogSectionRecord catalogPageShortcutsMouseSections[] = {
    {
        .id = u"screenshot-shortcuts",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshots")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Shortcut keys for screenshot tools and cursor movement")),
        .reset = SettingsSectionReset::ScreenshotEditorShortcuts,
        .items = {},
        .factory = screenshotShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
    {
        .id = u"drawing-shortcuts",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Annotation")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Shortcut keys for annotation tools")),
        .reset = SettingsSectionReset::DrawingShortcuts,
        .items = {},
        .factory = drawingShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
    {
        .id = u"pin-to-screen-shortcuts",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Shortcut keys for pinned-to-screen windows")),
        .reset = SettingsSectionReset::PinToScreenShortcuts,
        .items = {},
        .factory = pinToScreenShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
    {
        .id = u"screen-recording-shortcuts",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Shortcut keys for recording controls")),
        .reset = SettingsSectionReset::ScreenRecordingShortcuts,
        .items = {},
        .factory = screenRecordingShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
    {
        .id = u"other-shortcuts",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image recognition")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Shortcut keys for image recognition tools")),
        .reset = SettingsSectionReset::ScreenshotOtherShortcuts,
        .items = {},
        .factory = screenshotOtherShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord globalShortcutsLink{
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Global shortcuts")),
    u"global-hotkeys",
    {},
    {}};
constexpr CatalogRelatedLinkRecord catalogPageShortcutsMouseLinks[] = {
    globalShortcutsLink,
};

constexpr TranslatableText catalogPageShortcutsMouseAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Application shortcuts")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Keyboard shortcuts")),
};

constexpr CatalogItemFactory catalogPageDesktopToolsSectionTrayItems[] = {
    {trayEnabledItem},
#if defined(Q_OS_MACOS)
    {trayUseSystemIconColorItem},
#endif
    {trayIconItem},
    {trayCustomIconItem},
    {trayDarkIconItem},
    {trayDarkCustomIconItem},
};

constexpr CatalogSectionRecord catalogPageDesktopToolsSections[] = {
    {
        .id = u"tray",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "System tray icon and appearance")),
        .reset = SettingsSectionReset::Tray,
        .items = catalogPageDesktopToolsSectionTrayItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord catalogPageDesktopToolsLinks[] = {
    {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Theme & skins")),
     u"general-appearance",
     {},
     {}},
};

constexpr CatalogItemFactory catalogPageFilesHistorySectionStorageStatusItems[] = {
    {exportConfigurationItem}, {importConfigurationItem}, {storageStatusItem},
    {exportLogsItem},          {clearRecordingTempItem},
};

constexpr CatalogSectionRecord catalogPageFilesHistorySections[] = {
    {
        .id = u"screenshots",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Image export")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog",
            "Shared image export settings for screenshot and pin-to-screen windows")),
        .reset = SettingsSectionReset::ScreenshotOutput,
        .items = {},
        .factory = screenshotOutputItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"export-tasks",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export tasks")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Choose which tasks run after a successful image export")),
        .reset = SettingsSectionReset::ExportTasks,
        .items = {},
        .factory = exportTaskItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screen-recording-output",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Video export")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Recording output location and filename settings")),
        .reset = SettingsSectionReset::ScreenRecordingOutput,
        .items = {},
        .factory = videoOutputItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"storage-status",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Data storage")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "App-wide storage usage, location, mode, errors, and cleanup")),
        .reset = SettingsSectionReset::None,
        .items = catalogPageFilesHistorySectionStorageStatusItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr TranslatableText catalogPageFilesHistoryAliases[] = {
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Storage and privacy")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Save location")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export")),
    settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Backup")),
};

#if defined(Q_OS_MACOS)
constexpr CatalogItemFactory catalogPageAppPermissionsSectionPermissionsItems[] = {
    {nullptr, &catalogItemScreenRecording},
    {nullptr, &catalogItemAccessibility},
    {nullptr, &catalogItemMicrophone},
};

#endif
#if defined(Q_OS_MACOS)
constexpr CatalogSectionRecord catalogPageAppPermissionsSections[] = {
    {
        .id = u"permissions",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "App permissions")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Permission status and access")),
        .reset = SettingsSectionReset::None,
        .items = catalogPageAppPermissionsSectionPermissionsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

#endif
constexpr CatalogPageRecord catalogPages[] = {
    {
        .id = u"global-hotkeys",
        .route = u"/",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Global shortcuts")),
        .description = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Global shortcuts page")),
        .sections = catalogPageGlobalHotkeysSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = {},
    },
    {
        .id = u"pin-to-screen-management",
        .route = u"/pin-to-screen-management",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen management")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Browse, restore, and delete pinned windows")),
        .sections = {},
        .kind = SettingsPageKind::PinnedWindowManagement,
        .links = {},
        .aliases = {},
    },
    {
        .id = u"general",
        .route = u"/settings/general",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "General")),
        .description = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Language and startup")),
        .sections = catalogPageGeneralSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = catalogPageGeneralAliases,
    },
    {
        .id = u"general-appearance",
        .route = u"/settings/general-appearance",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Appearance")),
        .description =
            settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Theme, skins and toolbar layout")),
        .sections = catalogPageGeneralAppearanceSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = catalogPageGeneralAppearanceAliases,
    },
    {
        .id = u"screenshots",
        .route = u"/settings/screenshots",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshots")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Selection, capture guides and annotation tools")),
        .sections = catalogPageScreenshotsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageScreenshotsLinks,
        .aliases = catalogPageScreenshotsAliases,
    },
    {
        .id = u"pinned-windows",
        .route = u"/settings/pinned-windows",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Pinned window behavior, appearance and tools")),
        .sections = catalogPagePinnedWindowsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPagePinnedWindowsLinks,
        .aliases = {},
    },
    {
        .id = u"screen-recording",
        .route = u"/settings/screen-recording",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Video, audio and animated-image recording preferences")),
        .sections = catalogPageScreenRecordingSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageScreenRecordingLinks,
        .aliases = catalogPageScreenRecordingAliases,
    },
    {
        .id = u"text-recognition",
        .route = u"/settings/text-recognition",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Recognized text and OCR output settings")),
        .sections = catalogPageTextRecognitionSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageTextRecognitionLinks,
        .aliases = catalogPageTextRecognitionAliases,
    },
    {
        .id = u"shortcuts-mouse",
        .route = u"/settings/shortcuts-mouse",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Application shortcuts")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Keyboard shortcuts used within Snow Shot tools")),
        .sections = catalogPageShortcutsMouseSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageShortcutsMouseLinks,
        .aliases = catalogPageShortcutsMouseAliases,
    },
    {
        .id = u"desktop-tools",
        .route = u"/settings/desktop-tools",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Tray and Auxiliary Tools")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Desktop access to your capture tools")),
        .sections = catalogPageDesktopToolsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageDesktopToolsLinks,
        .aliases = {},
    },
    {
        .id = u"files-history",
        .route = u"/settings/files-history",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Export & storage")),
        .description = settingsText(QT_TRANSLATE_NOOP(
            "SettingsCatalog", "Save locations, clipboard behavior, and cleanup")),
        .sections = catalogPageFilesHistorySections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = catalogPageFilesHistoryAliases,
    },
#if defined(Q_OS_MACOS)
    {
        .id = u"app-permissions",
        .route = u"/settings/appPermissions",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "App permissions")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Manage macOS permissions for Snow Shot")),
        .sections = catalogPageAppPermissionsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = {},
    },
#endif
    {
        .id = u"about",
        .route = u"/about",
        .title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "About")),
        .description = settingsText(
            QT_TRANSLATE_NOOP("SettingsCatalog", "Software version and license information")),
        .sections = {},
        .kind = SettingsPageKind::About,
        .links = {},
        .aliases = {},
    },
};

QString catalogString(QStringView value) {
    // Every view belongs to a constexpr record/string literal with program
    // lifetime. Raw data keeps the old literal strings' allocation-free copies;
    // QString still detaches normally if a consumer edits its own copy.
    return QString::fromRawData(value.data(), value.size());
}

QVector<TranslatableText> catalogTexts(std::span<const TranslatableText> records) {
    QVector<TranslatableText> result;
    result.reserve(qsizetype(records.size()));
    for (const auto& record : records) {
        result.push_back(record);
    }
    return result;
}

Q_NEVER_INLINE SettingsItemDefinition catalogInlineItem(const CatalogInlineItem& record) {
    const QString id = catalogString(record.id);
    const QString key = catalogString(record.key);
    switch (record.kind) {
    case CatalogItemKind::Switch:
        return switchItem(id, record.title.source, record.description.source, key,
                          SettingsSwitchBinding(record.binding));
    case CatalogItemKind::Color:
        return screenshotColorItem(id, record.title.source, record.description.source, key,
                                   SettingsColorBinding(record.binding));
    case CatalogItemKind::Select: {
        QVector<SettingsOptionDefinition> options;
        options.reserve(qsizetype(record.options.size()));
        for (const auto& option : record.options) {
            options.push_back({catalogString(option.value), option.label});
        }
        return fixedSelectItem(id, record.title.source, record.description.source, key,
                               SettingsSelectBinding(record.binding), std::move(options));
    }
    case CatalogItemKind::Integer:
        return integerItem(id, record.title, record.description, key,
                           SettingsIntegerBinding(record.binding), record.suffix,
                           catalogTexts(record.aliases));
    case CatalogItemKind::Text:
        return textFormatItem(id, record.title.source, record.description.source, key,
                              SettingsTextBinding(record.binding));
    case CatalogItemKind::Custom:
        return {id,
                record.title,
                record.description,
                catalogTexts(record.aliases),
                key,
                SettingsCustomDefinition{SettingsCustomRenderer(record.binding)}};
    case CatalogItemKind::LocalShortcut:
        return {id,
                record.title,
                record.description,
                catalogTexts(record.aliases),
                key,
                SettingsLocalShortcutDefinition{catalogString(record.shortcutId), record.icon,
                                                SettingsLocalShortcutScope(record.binding),
                                                record.maximumShortcutCount}};
    default:
        Q_UNREACHABLE();
    }
}

Q_NEVER_INLINE QVector<SettingsPageDefinition>
materializeCatalogPages(std::span<const CatalogPageRecord> records) {
    QVector<SettingsPageDefinition> pages;
    pages.reserve(qsizetype(records.size()));
    for (const auto& record : records) {
        QVector<SettingsSectionDefinition> sections;
        sections.reserve(qsizetype(record.sections.size()));
        for (const auto& section : record.sections) {
            QVector<SettingsItemDefinition> items;
            if (section.factory != nullptr) {
                items = section.factory();
            } else {
                items.reserve(qsizetype(section.items.size()));
                for (const auto& item : section.items) {
                    items.push_back(item.factory != nullptr ? item.factory()
                                                            : catalogInlineItem(*item.parameters));
                }
            }
            sections.push_back({catalogString(section.id), section.title, section.description,
                                section.reset, std::move(items), section.layout,
                                section.collapsed});
        }
        QVector<SettingsRelatedLink> links;
        links.reserve(qsizetype(record.links.size()));
        for (const auto& link : record.links) {
            links.push_back({link.title,
                             {catalogString(link.page), catalogString(link.section),
                              catalogString(link.item)}});
        }
        pages.push_back({catalogString(record.id), catalogString(record.route), record.title,
                         record.description, std::move(sections), record.kind, std::move(links),
                         catalogTexts(record.aliases)});
    }
    return pages;
}

QVector<SettingsPageDefinition> builtInPages() {
    return materializeCatalogPages(catalogPages);
}

QVector<SettingsNavigationNode> builtInNavigation() {
    SettingsNavigationPageDefinition globalShortcuts;
    globalShortcuts.id = QStringLiteral("nav.global-hotkeys");
    globalShortcuts.pageId = QString::fromLatin1(GLOBAL_SHORTCUTS_PAGE_ID);
    globalShortcuts.iconFactory = []() { return outlined_icons::Thunderbolt(); };

    SettingsNavigationGroupDefinition settingsGroup;
    settingsGroup.id = QStringLiteral("nav.settings");
    settingsGroup.title = settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Settings"));
    settingsGroup.iconFactory = []() { return outlined_icons::Setting(); };
    settingsGroup.pages = {
        {QStringLiteral("nav.general"), QStringLiteral("general"),
         []() { return outlined_icons::Setting(); }},
        {QStringLiteral("nav.general-appearance"), QStringLiteral("general-appearance"),
         []() { return outlined_icons::Control(); }},
        {QStringLiteral("nav.screenshots"), QStringLiteral("screenshots"),
         []() { return outlined_icons::Function(); }},
        {QStringLiteral("nav.pinned-windows"), QStringLiteral("pinned-windows"),
         []() { return custom_outlined_icons::PinToScreen(); }},
        {QStringLiteral("nav.screen-recording"), QStringLiteral("screen-recording"),
         []() { return custom_outlined_icons::RecordScreen(); }},
        {QStringLiteral("nav.text-recognition"), QStringLiteral("text-recognition"),
         []() { return custom_outlined_icons::TextRecognition(); }},
        {QStringLiteral("nav.shortcuts-mouse"), QStringLiteral("shortcuts-mouse"),
         []() { return custom_outlined_icons::Keyboard(); }},
        {QStringLiteral("nav.desktop-tools"), QStringLiteral("desktop-tools"),
         []() { return outlined_icons::Control(); }},
        {QStringLiteral("nav.files-history"), QStringLiteral("files-history"),
         []() { return outlined_icons::History(); }}};

#ifdef Q_OS_MACOS
    settingsGroup.pages.push_back({QStringLiteral("nav.app-permissions"),
                                   QStringLiteral("app-permissions"),
                                   []() { return outlined_icons::Lock(); }});
#endif
    SettingsNavigationPageDefinition about;
    about.id = QStringLiteral("nav.about");
    about.pageId = QStringLiteral("about");
    about.iconFactory = []() { return outlined_icons::InfoCircle(); };

    SettingsNavigationPageDefinition pinned;
    pinned.id = QStringLiteral("nav.pin-to-screen-management");
    pinned.pageId = QString::fromLatin1(PINNED_PAGE_ID);
    pinned.iconFactory = []() { return custom_outlined_icons::PinToScreenManagement(); };
    return {globalShortcuts, pinned, settingsGroup, about};
}

QString locationText(const SettingsLocation& location) {
    return QStringLiteral("%1/%2/%3").arg(location.pageId, location.sectionId, location.itemId);
}

void addUnique(QStringList* errors, QSet<QString>* values, const QString& value,
               const QString& kind) {
    if (value.trimmed().isEmpty()) {
        errors->push_back(QStringLiteral("%1 must not be empty").arg(kind));
    } else if (values->contains(value)) {
        errors->push_back(QStringLiteral("duplicate %1: %2").arg(kind, value));
    } else {
        values->insert(value);
    }
}

void validateIndexKeyComponent(QStringList* errors, const QString& value, const QString& kind) {
    if (value.contains(QChar(0x1f))) {
        errors->push_back(QStringLiteral("%1 contains the reserved settings index delimiter: %2")
                              .arg(kind, value));
    }
}

} // namespace

bool TranslatableText::isValid() const {
    return context != nullptr && source != nullptr && *context != '\0' && *source != '\0';
}

QString TranslatableText::translated() const {
    return isValid() ? QCoreApplication::translate(context, source) : QString();
}

bool SettingsLocation::isEmpty() const {
    return pageId.trimmed().isEmpty();
}

SettingsCatalog::SettingsCatalog(QVector<SettingsPageDefinition> pages,
                                 QVector<SettingsNavigationNode> navigation,
                                 SettingsLocation defaultLocation)
    : m_pages(std::move(pages)), m_navigation(std::move(navigation)),
      m_defaultLocation(std::move(defaultLocation)) {
    // Compile the authoring tree once.  Consumers can now resolve routes and
    // fields in constant-time without repeatedly walking every page.
    for (int pageIndex = 0; pageIndex < m_pages.size(); ++pageIndex) {
        const SettingsPageDefinition& pageDefinition = m_pages.at(pageIndex);
        if (!m_pageIndexById.contains(pageDefinition.id)) {
            m_pageIndexById.insert(pageDefinition.id, pageIndex);
        }
        if (!m_pageIndexByRoute.contains(pageDefinition.route)) {
            m_pageIndexByRoute.insert(pageDefinition.route, pageIndex);
        }
        for (int sectionIndex = 0; sectionIndex < pageDefinition.sections.size(); ++sectionIndex) {
            const SettingsSectionDefinition& sectionDefinition =
                pageDefinition.sections.at(sectionIndex);
            const QString sectionKey =
                pageDefinition.id + QLatin1Char('\x1f') + sectionDefinition.id;
            if (!m_sectionIndexByLocation.contains(sectionKey)) {
                m_sectionIndexByLocation.insert(sectionKey, sectionIndex);
            }
            for (int itemIndex = 0; itemIndex < sectionDefinition.items.size(); ++itemIndex) {
                const SettingsItemDefinition& itemDefinition =
                    sectionDefinition.items.at(itemIndex);
                const QString itemKey = sectionKey + QLatin1Char('\x1f') + itemDefinition.id;
                if (!m_itemIndexByLocation.contains(itemKey)) {
                    m_itemIndexByLocation.insert(itemKey, itemIndex);
                }
                if (const auto* shortcut =
                        std::get_if<SettingsShortcutActionDefinition>(&itemDefinition.payload)) {
                    const int action = static_cast<int>(shortcut->shortcutAction);
                    if (!m_shortcutItemByAction.contains(action)) {
                        m_shortcutItemByAction.insert(action, itemKey);
                    }
                }
            }
        }
    }
}

const QVector<SettingsPageDefinition>& SettingsCatalog::pages() const {
    return m_pages;
}

const QVector<SettingsNavigationNode>& SettingsCatalog::navigation() const {
    return m_navigation;
}

const SettingsLocation& SettingsCatalog::defaultLocation() const {
    return m_defaultLocation;
}

const SettingsPageDefinition* SettingsCatalog::page(const QString& pageId) const {
    const auto found = m_pageIndexById.constFind(pageId);
    return found == m_pageIndexById.cend() ? nullptr : &m_pages.at(found.value());
}

const SettingsPageDefinition* SettingsCatalog::pageForRoute(const QString& route) const {
    const auto found = m_pageIndexByRoute.constFind(route);
    return found == m_pageIndexByRoute.cend() ? nullptr : &m_pages.at(found.value());
}

const SettingsSectionDefinition* SettingsCatalog::section(const QString& pageId,
                                                          const QString& sectionId) const {
    const SettingsPageDefinition* foundPage = page(pageId);
    if (foundPage == nullptr) {
        return nullptr;
    }
    const QString key = pageId + QLatin1Char('\x1f') + sectionId;
    const auto found = m_sectionIndexByLocation.constFind(key);
    return found == m_sectionIndexByLocation.cend() ? nullptr
                                                    : &foundPage->sections.at(found.value());
}

const SettingsItemDefinition* SettingsCatalog::item(const SettingsLocation& location) const {
    const SettingsSectionDefinition* foundSection = section(location.pageId, location.sectionId);
    if (foundSection == nullptr || location.itemId.isEmpty()) {
        return nullptr;
    }
    const QString key = location.pageId + QLatin1Char('\x1f') + location.sectionId +
                        QLatin1Char('\x1f') + location.itemId;
    const auto found = m_itemIndexByLocation.constFind(key);
    return found == m_itemIndexByLocation.cend() ? nullptr : &foundSection->items.at(found.value());
}

std::optional<SettingsCommand>
SettingsCatalog::commandForShortcut(GlobalShortcutAction action) const {
    const SettingsItemDefinition* itemDefinition = itemForShortcut(action);
    if (itemDefinition != nullptr) {
        return std::get<SettingsShortcutActionDefinition>(itemDefinition->payload).command;
    }
    return std::nullopt;
}

const SettingsItemDefinition* SettingsCatalog::itemForShortcut(GlobalShortcutAction action) const {
    const auto found = m_shortcutItemByAction.constFind(static_cast<int>(action));
    if (found == m_shortcutItemByAction.cend()) {
        return nullptr;
    }
    const QStringList parts = found.value().split(QChar('\x1f'));
    if (parts.size() != 3) {
        return nullptr;
    }
    return item({parts.at(0), parts.at(1), parts.at(2)});
}

QString SettingsCatalog::shortcutActionTitle(GlobalShortcutAction action) const {
    const SettingsItemDefinition* itemDefinition = itemForShortcut(action);
    if (itemDefinition == nullptr) {
        return {};
    }
    const auto* shortcut = std::get_if<SettingsShortcutActionDefinition>(&itemDefinition->payload);
    Q_ASSERT(shortcut != nullptr);
    return shortcut->trayLabel.isValid() ? shortcut->trayLabel.translated()
                                         : itemDefinition->title.translated();
}

QVector<SettingsTrayMenuGroupDefinition> SettingsCatalog::trayMenuGroups() const {
    QVector<SettingsTrayMenuGroupDefinition> groups;
    const SettingsPageDefinition* globalShortcutsPage =
        page(QString::fromLatin1(GLOBAL_SHORTCUTS_PAGE_ID));
    if (globalShortcutsPage != nullptr) {
        groups.reserve(globalShortcutsPage->sections.size() + 1);
        for (const SettingsSectionDefinition& sectionDefinition : globalShortcutsPage->sections) {
            SettingsTrayMenuGroupDefinition group;
            group.id = sectionDefinition.id;
            for (const SettingsItemDefinition& itemDefinition : sectionDefinition.items) {
                const auto* shortcut =
                    std::get_if<SettingsShortcutActionDefinition>(&itemDefinition.payload);
                if (shortcut == nullptr || !shortcut->showInTrayMenu) {
                    continue;
                }
                group.options.push_back(
                    {itemDefinition.id,
                     shortcut->trayLabel.isValid() ? shortcut->trayLabel : itemDefinition.title,
                     SettingsTrayMenuOptionKind::QuickAction, shortcut->shortcutAction,
                     shortcut->iconFactory, shortcut->trayCheckable});
            }
            if (!group.options.isEmpty()) {
                groups.push_back(std::move(group));
            }
        }
    }

    SettingsTrayMenuGroupDefinition systemGroup;
    systemGroup.id = QStringLiteral("system");
    systemGroup.options = {
        {QStringLiteral("tray.window-grouping"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Window grouping")),
         SettingsTrayMenuOptionKind::WindowGrouping, GlobalShortcutAction::Screenshot,
         []() { return custom_outlined_icons::Group(); }},
        {QStringLiteral("tray.show-main-window"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Show main interface")),
         SettingsTrayMenuOptionKind::ShowMainWindow, GlobalShortcutAction::Screenshot,
         []() { return custom_outlined_icons::Window(); }},
        {QStringLiteral("tray.restart-app"),
         settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Restart app")),
         SettingsTrayMenuOptionKind::RestartApp, GlobalShortcutAction::Screenshot,
         []() { return custom_outlined_icons::Restart(); }},
        {QStringLiteral("tray.exit"), settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Exit")),
         SettingsTrayMenuOptionKind::Exit, GlobalShortcutAction::Screenshot,
         []() { return custom_outlined_icons::Exit(); }},
    };
    groups.push_back(std::move(systemGroup));
    return groups;
}

QString TrayCommandManifest::shortcutActionTitle(GlobalShortcutAction action) const {
    for (const SettingsTrayMenuGroupDefinition& group : groups) {
        for (const SettingsTrayMenuOptionDefinition& option : group.options) {
            if (option.kind != SettingsTrayMenuOptionKind::QuickAction ||
                option.shortcutAction != action) {
                continue;
            }
            return option.label.translated();
        }
    }
    return {};
}

// This projection is deliberately authored independently of builtInPages().
// Keeping only tray labels, commands, and icon factories avoids pulling the
// full settings hierarchy into the always-on application bootstrap.
TrayCommandManifest buildBuiltInTrayCommandManifest() {
    TrayCommandManifest manifest;
    const auto quick = [](const QString& id, const char* title, GlobalShortcutAction action,
                          std::function<adqt::icons::IconRef()> iconFactory,
                          bool checkable = false) {
        return SettingsTrayMenuOptionDefinition{
            id,     {"SettingsCatalog", title}, SettingsTrayMenuOptionKind::QuickAction,
            action, std::move(iconFactory),     checkable};
    };

    manifest.groups = {
        {QStringLiteral("screenshot"),
         {quick(QStringLiteral("quick.screenshot"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot"),
                GlobalShortcutAction::Screenshot,
                []() { return custom_twotone_icons::ScreenshotFeature(); }),
          quick(QStringLiteral("quick.screenshot-fixed"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen"),
                GlobalShortcutAction::ScreenshotPinToScreen,
                []() { return custom_outlined_icons::PinToScreen(); }),
          quick(QStringLiteral("quick.screenshot-ocr"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Text recognition"),
                GlobalShortcutAction::ScreenshotOcr,
                []() { return custom_outlined_icons::TextRecognition(); }),
          quick(QStringLiteral("quick.screenshot-ocr-copy"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Copy after text recognition"),
                GlobalShortcutAction::ScreenshotOcrCopy,
                []() { return custom_outlined_icons::TextRecognition(); }),
          quick(QStringLiteral("quick.screenshot-scrolling"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Scrolling screenshot"),
                GlobalShortcutAction::ScreenshotScrolling,
                []() { return custom_outlined_icons::ScrollingScreenshot(); }),
          quick(QStringLiteral("quick.screenshot-copy"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Copy to clipboard"),
                GlobalShortcutAction::ScreenshotCopy,
                []() { return custom_outlined_icons::ScreenshotCopy(); }),
          quick(QStringLiteral("quick.screenshot-save"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Save as file"),
                GlobalShortcutAction::ScreenshotSave,
                []() { return custom_outlined_icons::Save(); }),
          quick(QStringLiteral("quick.screenshot-quick-save"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Quick save"),
                GlobalShortcutAction::ScreenshotQuickSave,
                []() { return custom_outlined_icons::QuickSave(); }),
          quick(QStringLiteral("quick.screenshot-full-screen"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Current monitor"),
                GlobalShortcutAction::ScreenshotFullScreen,
                []() { return custom_outlined_icons::ScreenshotFullScreen(); }),
          quick(QStringLiteral("quick.screenshot-focused-window"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Focused window"),
                GlobalShortcutAction::ScreenshotFocusedWindow,
                []() { return custom_outlined_icons::ScreenshotFocusedWindow(); })}},
        {QStringLiteral("pin-to-screen"),
         {quick(QStringLiteral("quick.pin-clipboard-content"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Pin clipboard content to screen"),
                GlobalShortcutAction::PinClipboardContent,
                []() { return custom_outlined_icons::PinClipboard(); }),
          quick(QStringLiteral("quick.pin-selected-files"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Pin selected files to screen"),
                GlobalShortcutAction::PinSelectedFiles,
                []() { return custom_outlined_icons::Select(); }),
          quick(QStringLiteral("quick.restore-last-closed-windows"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Restore last closed window"),
                GlobalShortcutAction::RestoreLastClosedWindows,
                []() { return outlined_icons::History(); }),
          quick(QStringLiteral("quick.hide-show-all-windows"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Hide/show all windows"),
                GlobalShortcutAction::HideShowAllWindows, []() { return outlined_icons::Eye(); }),
          quick(QStringLiteral("quick.open-pin-to-screen-management"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Pin to screen management"),
                GlobalShortcutAction::OpenPinToScreenManagement,
                []() { return custom_outlined_icons::PinToScreenManagement(); })}},
        {QStringLiteral("screen-recording"),
         {quick(QStringLiteral("quick.screen-record"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording"),
                GlobalShortcutAction::ScreenRecord,
                []() { return custom_outlined_icons::RecordScreen(); }),
          quick(QStringLiteral("quick.screen-record-copy"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Record/copy video"),
                GlobalShortcutAction::ScreenRecordCopy,
                []() { return custom_outlined_icons::ScreenshotCopy(); }),
          quick(QStringLiteral("quick.open-screen-recording-folder"),
                QT_TRANSLATE_NOOP("SettingsCatalog", "Screen recording folder"),
                GlobalShortcutAction::OpenScreenRecordingFolder,
                []() { return custom_outlined_icons::RecordingFolder(); })}},
        {QStringLiteral("other"),
         {quick(QStringLiteral("quick.global-canvas"),
                QT_TRANSLATE_NOOP("SettingsCatalog",
                                  "Full-screen canvas (enable/disable click-through)"),
                GlobalShortcutAction::GlobalCanvas,
                []() { return custom_outlined_icons::FullScreenCanvas(); }),
#ifdef Q_OS_WIN
          quick(QStringLiteral("quick.toggle-window-under-cursor-always-on-top"),
                QT_TRANSLATE_NOOP("SettingsCatalog",
                                  "Toggle always on top for the window under the cursor"),
                GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop,
                []() { return custom_outlined_icons::WindowUnderCursorAlwaysOnTop(); }),
#endif
          quick(
              QStringLiteral("quick.toggle-global-hotkeys"),
              QT_TRANSLATE_NOOP("SettingsCatalog", "Disable global shortcuts"),
              GlobalShortcutAction::ToggleGlobalShortcuts,
              []() { return custom_outlined_icons::Disabled(); }, true),
          quick(
              QStringLiteral("quick.toggle-disable-on-focused-fullscreen-window"),
              QT_TRANSLATE_NOOP("SettingsCatalog", "Automatic disabling in fullscreen windows"),
              GlobalShortcutAction::ToggleDisableOnFocusedFullscreenWindow,
              []() { return custom_outlined_icons::ScreenshotFullScreen(); }, true)}},
        {QStringLiteral("system"),
         {{QStringLiteral("tray.window-grouping"),
           {"SettingsCatalog", QT_TRANSLATE_NOOP("SettingsCatalog", "Window grouping")},
           SettingsTrayMenuOptionKind::WindowGrouping,
           GlobalShortcutAction::Screenshot,
           []() { return custom_outlined_icons::Group(); }},
          {QStringLiteral("tray.show-main-window"),
           {"SettingsCatalog", QT_TRANSLATE_NOOP("SettingsCatalog", "Show main interface")},
           SettingsTrayMenuOptionKind::ShowMainWindow,
           GlobalShortcutAction::Screenshot,
           []() { return custom_outlined_icons::Window(); }},
          {QStringLiteral("tray.restart-app"),
           {"SettingsCatalog", QT_TRANSLATE_NOOP("SettingsCatalog", "Restart app")},
           SettingsTrayMenuOptionKind::RestartApp,
           GlobalShortcutAction::Screenshot,
           []() { return custom_outlined_icons::Restart(); }},
          {QStringLiteral("tray.exit"),
           {"SettingsCatalog", QT_TRANSLATE_NOOP("SettingsCatalog", "Exit")},
           SettingsTrayMenuOptionKind::Exit,
           GlobalShortcutAction::Screenshot,
           []() { return custom_outlined_icons::Exit(); }}}}};

    return manifest;
}

const TrayCommandManifest& builtInTrayCommandManifest() {
    static const TrayCommandManifest manifest = buildBuiltInTrayCommandManifest();
    return manifest;
}

QString ShortcutToolPresentation::title() const {
    return label.translated();
}

const ShortcutToolPresentation* builtInShortcutTool(GlobalShortcutAction action) {
    // Materialize only the shortcut items. Auxiliary tools can be used before the
    // settings window and do not need its page hierarchy or search index.
    static const auto tools = [] {
        std::array<ShortcutToolPresentation, globalActionTraitsCatalog.size()> result;
        for (const auto& section : catalogPageGlobalHotkeysSections) {
            for (const auto& factory : section.items) {
                auto item =
                    factory.factory ? factory.factory() : catalogInlineItem(*factory.parameters);
                auto* shortcut = std::get_if<SettingsShortcutActionDefinition>(&item.payload);
                if (shortcut && globalActionSupportedInBuild(shortcut->shortcutAction)) {
                    result[static_cast<std::size_t>(shortcut->shortcutAction)] = {
                        item.title, std::move(shortcut->iconFactory)};
                }
            }
        }
        return result;
    }();
    const auto index = static_cast<std::size_t>(action);
    return index < tools.size() && tools[index].iconFactory ? &tools[index] : nullptr;
}

SettingsLocation SettingsCatalog::resolveLocation(const SettingsLocation& requested) const {
    const SettingsPageDefinition* foundPage = page(requested.pageId);
    if (foundPage == nullptr) {
        return m_defaultLocation;
    }
    SettingsLocation resolved{foundPage->id, {}, {}};
    const SettingsSectionDefinition* foundSection = section(foundPage->id, requested.sectionId);
    if (foundSection == nullptr) {
        if (foundPage->sections.isEmpty()) {
            return foundPage->kind != SettingsPageKind::GeneratedSettings ? resolved
                                                                          : m_defaultLocation;
        }
        foundSection = &foundPage->sections.constFirst();
    }
    resolved.sectionId = foundSection->id;
    if (!requested.itemId.isEmpty()) {
        const SettingsLocation itemLocation{resolved.pageId, resolved.sectionId, requested.itemId};
        if (item(itemLocation) != nullptr) {
            resolved.itemId = requested.itemId;
        }
    }
    return resolved;
}

QVector<SettingsSectionSummary> SettingsCatalog::sectionSummaries(const QString& pageId) const {
    QVector<SettingsSectionSummary> result;
    const SettingsPageDefinition* foundPage = page(pageId);
    if (foundPage == nullptr) {
        return result;
    }
    result.reserve(foundPage->sections.size());
    for (const SettingsSectionDefinition& sectionDefinition : foundPage->sections) {
        result.push_back({sectionDefinition.id, sectionDefinition.title.translated()});
    }
    return result;
}

QStringList SettingsCatalog::validationErrors() const {
    QStringList errors;
    QSet<QString> pageIds;
    QSet<QString> routes;
    QSet<QString> sectionLocations;
    QSet<QString> itemIds;
    QSet<QString> navigationIds;
    QSet<QString> searchIds;
    QSet<QString> objectNames;
    QSet<GlobalShortcutAction> shortcutActions;

    for (const SettingsPageDefinition& pageDefinition : m_pages) {
        addUnique(&errors, &pageIds, pageDefinition.id, QStringLiteral("page id"));
        validateIndexKeyComponent(&errors, pageDefinition.id, QStringLiteral("page id"));
        addUnique(&errors, &routes, pageDefinition.route, QStringLiteral("route"));
        if (!pageDefinition.route.startsWith(u'/')) {
            errors.push_back(
                QStringLiteral("page route must be absolute: %1").arg(pageDefinition.route));
        }
        if (pageDefinition.sections.isEmpty() &&
            pageDefinition.kind == SettingsPageKind::GeneratedSettings) {
            errors.push_back(QStringLiteral("page has no sections: %1").arg(pageDefinition.id));
        }
        addUnique(&errors, &searchIds, QStringLiteral("page:%1").arg(pageDefinition.id),
                  QStringLiteral("generated search id"));
        addUnique(&errors, &objectNames,
                  generatedObjectName(QStringLiteral("settings-page"), pageDefinition.id),
                  QStringLiteral("generated object name"));
        if (!pageDefinition.title.isValid() || !pageDefinition.description.isValid()) {
            errors.push_back(QStringLiteral("page text is incomplete: %1").arg(pageDefinition.id));
        }
        for (const SettingsRelatedLink& link : pageDefinition.relatedLinks) {
            const auto* targetPage = page(link.location.pageId);
            if (!link.title.isValid() || targetPage == nullptr ||
                (!link.location.sectionId.isEmpty() &&
                 section(link.location.pageId, link.location.sectionId) == nullptr) ||
                (!link.location.itemId.isEmpty() && item(link.location) == nullptr)) {
                errors.push_back(
                    QStringLiteral("invalid related settings link: %1").arg(pageDefinition.id));
            }
        }
        for (const SettingsSectionDefinition& sectionDefinition : pageDefinition.sections) {
            addUnique(&errors, &sectionLocations,
                      QStringLiteral("%1/%2").arg(pageDefinition.id, sectionDefinition.id),
                      QStringLiteral("section location"));
            validateIndexKeyComponent(&errors, sectionDefinition.id, QStringLiteral("section id"));
            addUnique(&errors, &searchIds,
                      QStringLiteral("section:%1/%2").arg(pageDefinition.id, sectionDefinition.id),
                      QStringLiteral("generated search id"));
            addUnique(&errors, &objectNames,
                      generatedObjectName(
                          QStringLiteral("settings-section"),
                          QStringLiteral("%1-%2").arg(pageDefinition.id, sectionDefinition.id)),
                      QStringLiteral("generated object name"));
            if (!sectionDefinition.title.isValid() ||
                !sectionDefinition.searchDescription.isValid()) {
                errors.push_back(QStringLiteral("section text is incomplete: %1/%2")
                                     .arg(pageDefinition.id, sectionDefinition.id));
            }
            if (sectionDefinition.items.isEmpty()) {
                errors.push_back(QStringLiteral("section has no items: %1/%2")
                                     .arg(pageDefinition.id, sectionDefinition.id));
            }
            for (const SettingsItemDefinition& itemDefinition : sectionDefinition.items) {
                addUnique(&errors, &itemIds, itemDefinition.id, QStringLiteral("item id"));
                validateIndexKeyComponent(&errors, itemDefinition.id, QStringLiteral("item id"));
                addUnique(&errors, &searchIds, QStringLiteral("item:%1").arg(itemDefinition.id),
                          QStringLiteral("generated search id"));
                addUnique(&errors, &objectNames,
                          generatedObjectName(QStringLiteral("settings-item"), itemDefinition.id),
                          QStringLiteral("generated object name"));
                if (!itemDefinition.title.isValid() || !itemDefinition.description.isValid()) {
                    errors.push_back(
                        QStringLiteral("item text is incomplete: %1").arg(itemDefinition.id));
                }
                for (const TranslatableText& alias : itemDefinition.aliases) {
                    if (!alias.isValid()) {
                        errors.push_back(QStringLiteral("item alias text is incomplete: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                const auto* schemaEntry =
                    itemDefinition.configurationKey.isEmpty()
                        ? nullptr
                        : storage::ConfigurationSchema::entry(itemDefinition.configurationKey);
                if (!itemDefinition.configurationKey.isEmpty() && schemaEntry == nullptr) {
                    errors.push_back(QStringLiteral("unknown configuration key for %1: %2")
                                         .arg(itemDefinition.id, itemDefinition.configurationKey));
                }
                if (const auto* select =
                        std::get_if<SettingsSelectDefinition>(&itemDefinition.payload);
                    select != nullptr) {
                    QString expectedKey;
                    SettingsSelectSource expectedSource = SettingsSelectSource::Fixed;
                    switch (select->binding) {
                    case SettingsSelectBinding::FullscreenWindowFilter:
                        expectedKey = QStringLiteral("global_shortcuts/fullscreen_window_filter");
                        break;
                    case SettingsSelectBinding::Theme:
                        expectedKey = QStringLiteral("interface/theme_mode");
                        break;
                    case SettingsSelectBinding::SkinDisplayMode:
                        expectedKey = QStringLiteral("interface/skin_display_mode");
                        break;
                    case SettingsSelectBinding::SkinPosition:
                        expectedKey = QStringLiteral("interface/skin_position");
                        break;
                    case SettingsSelectBinding::ToolbarSkinPosition:
                        expectedKey = QStringLiteral("interface/toolbar_skin_position");
                        break;
                    case SettingsSelectBinding::TrayMenuSkinPosition:
                        expectedKey = QStringLiteral("interface/tray_menu_skin_position");
                        break;
                    case SettingsSelectBinding::PinTextFont:
                        expectedKey = QStringLiteral("pin_to_screen/text_font_family");
                        expectedSource = SettingsSelectSource::FontFamilies;
                        break;
                    case SettingsSelectBinding::Language:
                        expectedKey = QStringLiteral("interface/language");
                        expectedSource = SettingsSelectSource::LanguageCatalog;
                        break;
                    case SettingsSelectBinding::ScreenshotApiMode:
                        expectedKey = QStringLiteral("screenshot/api_mode");
                        break;
                    case SettingsSelectBinding::SmartSelection:
                        expectedKey = QStringLiteral("screenshot_selection/smart_selection");
                        break;
                    case SettingsSelectBinding::WindowElementApi:
                        expectedKey = QStringLiteral("screenshot/window_element_api");
                        break;
                    case SettingsSelectBinding::SelectionTransitionAnimation:
                        expectedKey =
                            QStringLiteral("screenshot_ui/selection_transition_animation");
                        break;
                    case SettingsSelectBinding::ColorPickerDisplayMode:
                        expectedKey = QStringLiteral("screenshot_ui/color_picker_display_mode");
                        break;
                    case SettingsSelectBinding::OcrFillStyle:
                        expectedKey = QStringLiteral("text_recognition/fill_style");
                        break;
                    case SettingsSelectBinding::OcrDefaultFormatting:
                        expectedKey = QStringLiteral("text_recognition/default_formatting");
                        break;
                    case SettingsSelectBinding::OcrDefaultPunctuation:
                        expectedKey = QStringLiteral("text_recognition/default_punctuation");
                        break;
                    case SettingsSelectBinding::ScreenshotOcrAction:
                        expectedKey =
                            QStringLiteral("screenshot/auto_execute_after_text_recognition");
                        break;
                    case SettingsSelectBinding::PinDuplicateContentAction:
                        expectedKey = QStringLiteral("pin_to_screen/duplicate_content_action");
                        break;
                    case SettingsSelectBinding::PinImageScalingEffect:
                        expectedKey = QStringLiteral("pin_to_screen/image_scaling_effect");
                        break;
                    case SettingsSelectBinding::PinTextSelectionOnRecognitionResults:
                        expectedKey =
                            QStringLiteral("pin_to_screen/text_selection_on_recognition_results");
                        break;
                    case SettingsSelectBinding::PinMouseWheelZoomMode:
                        expectedKey = QStringLiteral("pin_to_screen/mouse_wheel_zoom_mode");
                        break;

                    case SettingsSelectBinding::ScreenshotPdfPageSize:
                        expectedKey = QStringLiteral("screenshot/pdf_page_size");
                        break;
                    case SettingsSelectBinding::ScreenshotImageFormat:
                        expectedKey = QStringLiteral("screenshot/image_format");
                        break;
                    case SettingsSelectBinding::ScreenshotCompressionLevel:
                        expectedKey = QStringLiteral("screenshot/compression_level");
                        break;
                    case SettingsSelectBinding::ScreenshotSaveAsFileDialog:
                        expectedKey = QStringLiteral("screenshot/save_as_file_dialog");
                        break;
                    case SettingsSelectBinding::ScreenshotHiDpiImageScaling:
                        expectedKey = QStringLiteral("screenshot/hidpi_image_scaling");
                        break;
                    case SettingsSelectBinding::ScreenshotSelectionResizeMode:
                        expectedKey = QStringLiteral("screenshot/selection_resize_mode");
                        break;
                    }
                    if (schemaEntry == nullptr ||
                        (schemaEntry->valueKind != storage::ConfigurationValueKind::String &&
                         schemaEntry->valueKind != storage::ConfigurationValueKind::Integer) ||
                        select->options.isEmpty()) {
                        errors.push_back(
                            QStringLiteral("select item is incomplete: %1").arg(itemDefinition.id));
                    }
                    if (itemDefinition.configurationKey != expectedKey ||
                        select->source != expectedSource) {
                        errors.push_back(QStringLiteral("select binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                    QSet<QString> configuredValues;
                    for (const SettingsOptionDefinition& option : select->options) {
                        configuredValues.insert(option.value.toString());
                        if (!option.label.isValid()) {
                            errors.push_back(QStringLiteral("select option text is incomplete: %1")
                                                 .arg(itemDefinition.id));
                        }
                        if (schemaEntry != nullptr && !storage::ConfigurationSchema::normalize(
                                                           itemDefinition.configurationKey,
                                                           QJsonValue::fromVariant(option.value))
                                                           .valid) {
                            errors.push_back(QStringLiteral("select option is invalid: %1")
                                                 .arg(itemDefinition.id));
                        }
                    }
                    QSet<QString> allowed;
                    if (schemaEntry != nullptr) {
                        for (const QString& allowedValue : schemaEntry->allowedStringValues) {
                            allowed.insert(allowedValue);
                        }
                    }
                    if (!allowed.isEmpty() && configuredValues != allowed) {
                        errors.push_back(QStringLiteral("select options do not match schema: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* switchDefinition =
                        std::get_if<SettingsSwitchDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (switchDefinition->binding) {
                    case SettingsSwitchBinding::ScreenshotAreaTypeHint:
                        expectedKey = QStringLiteral("screenshot_ui/area_type_hint_enabled");
                        break;
                    case SettingsSwitchBinding::ShowGuidesByDefault:
                        expectedKey = QStringLiteral("screenshot_ui/show_guides_by_default");
                        break;
                    case SettingsSwitchBinding::AdaptiveGuideColors:
                        expectedKey = QStringLiteral("screenshot_ui/adaptive_guide_colors");
                        break;
                    case SettingsSwitchBinding::ShowEditSelectionToolbar:
                        expectedKey = QStringLiteral("screenshot_ui/show_edit_selection_toolbar");
                        break;
                    case SettingsSwitchBinding::TrayEnabled:
                        expectedKey = QStringLiteral("tray/enabled");
                        break;
                    case SettingsSwitchBinding::TrayUseSystemIconColor:
                        expectedKey = QStringLiteral("tray/use_system_icon_color");
                        break;
                    case SettingsSwitchBinding::ScreenshotQuickSelectionModification:
                        expectedKey = QStringLiteral("screenshot/quick_selection_modification");
                        break;
                    case SettingsSwitchBinding::ScreenshotCaptureUiInScrollingScreenshot:
                        expectedKey =
                            QStringLiteral("screenshot/capture_ui_in_scrolling_screenshot");
                        break;
                    case SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport:
                        expectedKey = QStringLiteral("screenshot/play_shutter_sound_on_export");
                        break;
                    case SettingsSwitchBinding::ScreenshotConfirmBeforeExitingViaShortcut:
                        expectedKey =
                            QStringLiteral("screenshot/confirm_before_exiting_via_shortcut");
                        break;
                    case SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode:
                        expectedKey = QStringLiteral("screenshot/auto_recognize_qr_code");
                        break;
                    case SettingsSwitchBinding::ScreenshotRestoreOriginalScreenColors:
                        expectedKey = QStringLiteral("screenshot/restore_original_screen_colors");
                        break;
                    case SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard:
                        expectedKey = QStringLiteral("screenshot/copy_image_file_to_clipboard");
                        break;
                    case SettingsSwitchBinding::
                        ScreenshotKeepAnnotationsEditableAfterPinningToScreen:
                        expectedKey = QStringLiteral(
                            "screenshot/keep_annotations_editable_after_pinning_to_screen");
                        break;
                    case SettingsSwitchBinding::ScreenshotShowSaveResult:
                        expectedKey = QStringLiteral("screenshot/show_save_result");
                        break;
                    case SettingsSwitchBinding::SaveRecognitionResultAsImage:
                        expectedKey =
                            QStringLiteral("text_recognition/save_recognition_result_as_image");
                        break;
                    case SettingsSwitchBinding::ShowOriginalImagePreview:
                        expectedKey =
                            QStringLiteral("text_recognition/show_original_image_preview");
                        break;
                    case SettingsSwitchBinding::ShowTextHighlighting:
                        expectedKey = QStringLiteral("text_recognition/show_text_highlighting");
                        break;
                    case SettingsSwitchBinding::PinAutomaticTextRecognition:
                        expectedKey = QStringLiteral("pin_to_screen/automatic_text_recognition");
                        break;
                    case SettingsSwitchBinding::PinRectangularTextSelectionWhenDisplayed:
                        expectedKey = QStringLiteral(
                            "pin_to_screen/rectangular_text_selection_when_displayed");
                        break;
                    case SettingsSwitchBinding::PinQuickAnnotationForSelectedText:
                        expectedKey =
                            QStringLiteral("pin_to_screen/quick_annotation_for_selected_text");
                        break;
                    case SettingsSwitchBinding::PinAutoResizeWindow:
                        expectedKey = QStringLiteral("pin_to_screen/auto_resize_window");
                        break;
                    case SettingsSwitchBinding::PinShowWindowButtons:
                        expectedKey = QStringLiteral("pin_to_screen/show_window_buttons");
                        break;
                    case SettingsSwitchBinding::PinShakeWindowToHideOthers:
                        expectedKey = QStringLiteral("pin_to_screen/shake_window_to_hide_others");
                        break;
                    case SettingsSwitchBinding::PinShowBorderByDefault:
                        expectedKey = QStringLiteral("pin_to_screen/show_border_by_default");
                        break;
                    case SettingsSwitchBinding::PinShowShadowByDefault:
                        expectedKey = QStringLiteral("pin_to_screen/show_shadow_by_default");
                        break;
                    case SettingsSwitchBinding::PinExitAnnotationModeBeforeClosing:
                        expectedKey =
                            QStringLiteral("pin_to_screen/exit_annotation_mode_before_closing");
                        break;
                    case SettingsSwitchBinding::PinConfirmBeforeClosingWindow:
                        expectedKey = QStringLiteral("pin_to_screen/confirm_before_closing_window");
                        break;
                    case SettingsSwitchBinding::PinConfirmBeforeDestroyingWindow:
                        expectedKey =
                            QStringLiteral("pin_to_screen/confirm_before_destroying_window");
                        break;
                    case SettingsSwitchBinding::LoopAnimatedImages:
                        expectedKey = QStringLiteral("screen_recording/loop_animated_images");
                        break;
                    case SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen:
                        expectedKey =
                            QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window");
                        break;
                    case SettingsSwitchBinding::AutoStartAtBoot:
                        expectedKey = QStringLiteral("system/auto_start_at_boot");
                        break;
                    case SettingsSwitchBinding::DrawingAutomaticallySelectNewlyCreatedElements:
                        expectedKey =
                            QStringLiteral("drawing/automatically_select_newly_created_elements");
                        break;
                    case SettingsSwitchBinding::DrawingDeleteTextAfterCursor:
                        expectedKey = QStringLiteral("drawing/delete_text_after_cursor");
                        break;
                    case SettingsSwitchBinding::DrawingRememberLastUsedTool:
                        expectedKey = QStringLiteral("drawing/remember_last_used_tool");
                        break;
                    case SettingsSwitchBinding::DrawingSyncToolColors:
                        expectedKey = QStringLiteral("drawing/sync_tool_colors");
                        break;
                    case SettingsSwitchBinding::DrawingAlwaysShowFirstToolbarGroupButton:
                        expectedKey =
                            QStringLiteral("drawing/always_show_first_toolbar_group_button");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::Boolean) {
                        errors.push_back(QStringLiteral("switch binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* multi =
                        std::get_if<SettingsMultiSelectDefinition>(&itemDefinition.payload)) {
                    QString scopedKey;
                    QString expectedKey;
                    switch (multi->binding) {
                    case SettingsMultiSelectBinding::DrawingAutomaticSelectionExcludedTools:
                        expectedKey = QStringLiteral("drawing/automatic_selection_excluded_tools");
                        break;
                    case SettingsMultiSelectBinding::DrawingQuickSelectionDisabledTools:
                        expectedKey = QStringLiteral("drawing/quick_selection_disabled_tools");
                        break;
                    default:
                        if (const auto trigger = exportTriggerForBinding(multi->binding)) {
                            expectedKey = storage::exportTaskRow(*trigger).key.toString();
                            scopedKey = storage::exportTaskScopedKey(*trigger);
                        }
                        break;
                    case SettingsMultiSelectBinding::ScreenshotShowCursor:
                        expectedKey = QStringLiteral("screenshot/capture_cursor");
                        break;
                    case SettingsMultiSelectBinding::ScreenshotShutterSoundNotification:
                        expectedKey = QStringLiteral("screenshot/shutter_sound_notification");
                        break;
                    case SettingsMultiSelectBinding::PinIgnoredExportImageProcessing:
                        expectedKey =
                            QStringLiteral("pin_to_screen/ignore_image_processing_on_export");
                        break;
                    }
                    QSet<QString> configuredValues;
                    for (const SettingsOptionDefinition& option : multi->options) {
                        configuredValues.insert(option.value.toString());
                        if (!option.label.isValid()) {
                            errors.push_back(
                                QStringLiteral("multi-select option text is incomplete: %1")
                                    .arg(itemDefinition.id));
                        }
                    }
                    QSet<QString> allowed;
                    if (schemaEntry != nullptr) {
                        allowed = QSet<QString>(schemaEntry->allowedStringValues.cbegin(),
                                                schemaEntry->allowedStringValues.cend());
                    }
                    if (const auto* scopedEntry = storage::ConfigurationSchema::entry(scopedKey)) {
                        for (const auto& id : scopedEntry->allowedStringValues)
                            allowed.insert(id);
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::StringList ||
                        multi->options.isEmpty() || configuredValues != allowed) {
                        errors.push_back(QStringLiteral("multi-select binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* integer =
                        std::get_if<SettingsIntegerDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (integer->binding) {
                    case SettingsIntegerBinding::PinTextMaximumWidth:
                        expectedKey = QStringLiteral("pin_to_screen/text_maximum_width");
                        break;
                    case SettingsIntegerBinding::PinTextFontSize:
                        expectedKey = QStringLiteral("pin_to_screen/text_font_size");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::Integer ||
                        !schemaEntry->integerRange.has_value()) {
                        errors.push_back(QStringLiteral("integer binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* shortcut =
                        std::get_if<SettingsShortcutActionDefinition>(&itemDefinition.payload)) {
                    const QString expectedKey =
                        globalShortcutConfigurationKey(shortcut->shortcutAction);
                    if (schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::ShortcutList ||
                        schemaEntry->maximumListItems != 2 || !shortcut->iconFactory ||
                        itemDefinition.configurationKey != expectedKey) {
                        errors.push_back(QStringLiteral("shortcut item is incomplete: %1")
                                             .arg(itemDefinition.id));
                    }
                    if (shortcutActions.contains(shortcut->shortcutAction)) {
                        errors.push_back(
                            QStringLiteral("duplicate shortcut action: %1").arg(itemDefinition.id));
                    } else {
                        shortcutActions.insert(shortcut->shortcutAction);
                    }
                    if (shortcut->command.kind == SettingsCommandKind::Navigate) {
                        if (shortcut->command.location.isEmpty() ||
                            resolveLocation(shortcut->command.location) !=
                                shortcut->command.location) {
                            errors.push_back(QStringLiteral("shortcut navigation is invalid: %1")
                                                 .arg(itemDefinition.id));
                        }
                    } else if (shortcut->command.location != SettingsLocation{}) {
                        errors.push_back(
                            QStringLiteral("shortcut command location is unexpected: %1")
                                .arg(itemDefinition.id));
                    }
                    const SettingsCommandKind expectedCommand =
                        shortcut->shortcutAction == GlobalShortcutAction::Screenshot
                            ? SettingsCommandKind::CaptureScreenshot
                        : shortcut->shortcutAction == GlobalShortcutAction::OpenSettings
                            ? SettingsCommandKind::Navigate
                            : SettingsCommandKind::ExecuteQuickAction;
                    if (shortcut->command.kind != expectedCommand) {
                        errors.push_back(QStringLiteral("shortcut command is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                    if (shortcut->command.kind == SettingsCommandKind::ExecuteQuickAction &&
                        shortcut->command.shortcutAction != shortcut->shortcutAction) {
                        errors.push_back(QStringLiteral("quick action command is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* local =
                        std::get_if<SettingsLocalShortcutDefinition>(&itemDefinition.payload)) {
                    validateIndexKeyComponent(&errors, local->shortcutId,
                                              QStringLiteral("local shortcut id"));
                    const QString expectedKey =
                        (local->scope == SettingsLocalShortcutScope::Screenshot
                             ? QStringLiteral("screenshot_shortcuts/")
                         : local->scope == SettingsLocalShortcutScope::Drawing
                             ? QStringLiteral("drawing_shortcuts/")
                         : local->scope == SettingsLocalShortcutScope::ScreenRecording
                             ? QStringLiteral("screen_recording_shortcuts/")
                             : QStringLiteral("pin_to_screen_shortcuts/")) +
                        local->shortcutId;
                    if (local->shortcutId.isEmpty() || !local->iconFactory ||
                        itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::ShortcutList ||
                        local->maximumShortcutCount < 1 ||
                        schemaEntry->maximumListItems != local->maximumShortcutCount) {
                        errors.push_back(QStringLiteral("local shortcut item is incomplete: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* slider =
                        std::get_if<SettingsSliderDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (slider->binding) {
                    case SettingsSliderBinding::ShortcutHintOpacity:
                        expectedKey = QStringLiteral("screenshot_ui/shortcut_hint_opacity");
                        break;
                    case SettingsSliderBinding::ScreenshotImageQuality:
                        expectedKey = QStringLiteral("screenshot/image_quality");
                        break;
                    case SettingsSliderBinding::SkinOpacity:
                        expectedKey = QStringLiteral("interface/skin_opacity");
                        break;
                    case SettingsSliderBinding::SkinBlurLevel:
                        expectedKey = QStringLiteral("interface/skin_blur_level");
                        break;
                    case SettingsSliderBinding::SkinMaskOpacity:
                        expectedKey = QStringLiteral("interface/skin_mask_opacity");
                        break;
                    case SettingsSliderBinding::PinBorderWidth:
                        expectedKey = QStringLiteral("pin_to_screen/border_width");
                        break;
                    case SettingsSliderBinding::PinMouseWheelOpacityStep:
                        expectedKey = QStringLiteral("pin_to_screen/mouse_wheel_opacity_step");
                        break;
                    case SettingsSliderBinding::PinMouseWheelZoomStep:
                        expectedKey = QStringLiteral("pin_to_screen/mouse_wheel_zoom_step");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::Integer ||
                        !schemaEntry->integerRange.has_value() ||
                        (slider->binding != SettingsSliderBinding::SkinBlurLevel &&
                         !slider->suffix.isValid())) {
                        errors.push_back(QStringLiteral("slider binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* color =
                        std::get_if<SettingsColorDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (color->binding) {
                    case SettingsColorBinding::PinTextColor:
                        expectedKey = QStringLiteral("pin_to_screen/text_color");
                        break;
                    case SettingsColorBinding::PinTextBackgroundColor:
                        expectedKey = QStringLiteral("pin_to_screen/text_background_color");
                        break;
                    case SettingsColorBinding::ThemePrimaryColor:
                        expectedKey = QStringLiteral("interface/theme_primary_color");
                        break;
                    case SettingsColorBinding::SelectionBorderColor:
                        expectedKey = QStringLiteral("screenshot_ui/selection_border_color");
                        break;
                    case SettingsColorBinding::SelectionMaskColor:
                        expectedKey = QStringLiteral("screenshot_ui/selection_mask_color");
                        break;
                    case SettingsColorBinding::CursorGuideLineColor:
                        expectedKey = QStringLiteral("screenshot_ui/cursor_guide_line_color");
                        break;
                    case SettingsColorBinding::SelectionCenterGuideLineColor:
                        expectedKey =
                            QStringLiteral("screenshot_ui/selection_center_guide_line_color");
                        break;
                    case SettingsColorBinding::SelectionGridGuideLineColor:
                        expectedKey =
                            QStringLiteral("screenshot_ui/selection_grid_guide_line_color");
                        break;
                    case SettingsColorBinding::MonitorCenterGuideLineColor:
                        expectedKey =
                            QStringLiteral("screenshot_ui/monitor_center_guide_line_color");
                        break;
                    case SettingsColorBinding::ColorPickerCenterGuideLineColor:
                        expectedKey =
                            QStringLiteral("screenshot_ui/color_picker_center_guide_line_color");
                        break;
                    case SettingsColorBinding::PinBorderColor:
                        expectedKey = QStringLiteral("pin_to_screen/border_color");
                        break;
                    case SettingsColorBinding::PinBorderActiveColor:
                        expectedKey = QStringLiteral("pin_to_screen/border_active_color");
                        break;
                    case SettingsColorBinding::PinLockedBorderColor:
                        expectedKey = QStringLiteral("pin_to_screen/locked_border_color");
                        break;
                    case SettingsColorBinding::PinShadowColor:
                        expectedKey = QStringLiteral("pin_to_screen/shadow_color");
                        break;
                    case SettingsColorBinding::PinShadowActiveColor:
                        expectedKey = QStringLiteral("pin_to_screen/shadow_active_color");
                        break;
                    case SettingsColorBinding::PinLockedShadowColor:
                        expectedKey = QStringLiteral("pin_to_screen/locked_shadow_color");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::String ||
                        color->alphaChannelEnabled !=
                            (color->binding != SettingsColorBinding::ThemePrimaryColor)) {
                        errors.push_back(QStringLiteral("color binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* palette =
                        std::get_if<SettingsColorPaletteDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (palette->binding) {
                    case SettingsColorPaletteBinding::StrokeColors:
                        expectedKey = QStringLiteral("screenshot/stroke_color_presets");
                        break;
                    case SettingsColorPaletteBinding::FillColors:
                        expectedKey = QStringLiteral("screenshot/fill_color_presets");
                        break;
                    case SettingsColorPaletteBinding::HighlightColors:
                        expectedKey = QStringLiteral("screenshot/highlight_color_presets");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::StringList ||
                        palette->colorCount <= 0 || !palette->buttonLabel.isValid() ||
                        (schemaEntry != nullptr &&
                         schemaEntry->defaultValue.toArray().size() != palette->colorCount)) {
                        errors.push_back(QStringLiteral("color palette binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* radio =
                        std::get_if<SettingsRadioDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (radio->binding) {
                    case SettingsRadioBinding::TrayIcon:
                        expectedKey = QStringLiteral("tray/icon");
                        break;
                    case SettingsRadioBinding::TrayDarkIcon:
                        expectedKey = QStringLiteral("tray/dark_icon");
                        break;
                    }
                    QSet<QString> configuredValues;
                    for (const SettingsRadioOptionDefinition& option : radio->options) {
                        configuredValues.insert(option.value.toString());
                        if (!option.label.isValid() || option.iconResource.isEmpty()) {
                            errors.push_back(QStringLiteral("radio option is incomplete: %1")
                                                 .arg(itemDefinition.id));
                        }
                    }
                    QSet<QString> allowed;
                    if (schemaEntry != nullptr) {
                        for (const QString& value : schemaEntry->allowedStringValues) {
                            allowed.insert(value);
                        }
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::String ||
                        radio->options.isEmpty() || configuredValues != allowed) {
                        errors.push_back(QStringLiteral("radio binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* filePath =
                        std::get_if<SettingsFilePathDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (filePath->binding) {
                    case SettingsFilePathBinding::TrayCustomIcon:
                        expectedKey = QStringLiteral("tray/custom_icon");
                        break;
                    case SettingsFilePathBinding::TrayDarkCustomIcon:
                        expectedKey = QStringLiteral("tray/dark_custom_icon");
                        break;
                    case SettingsFilePathBinding::SkinPath:
                        expectedKey = QStringLiteral("interface/skin_path");
                        break;
                    case SettingsFilePathBinding::ToolbarSkinPath:
                        expectedKey = QStringLiteral("interface/toolbar_skin_path");
                        break;
                    case SettingsFilePathBinding::TrayMenuSkinPath:
                        expectedKey = QStringLiteral("interface/tray_menu_skin_path");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::String ||
                        !filePath->buttonText.isValid() || !filePath->dialogTitle.isValid() ||
                        !filePath->fileFilter.isValid()) {
                        errors.push_back(QStringLiteral("file path binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* directoryPath =
                        std::get_if<SettingsDirectoryPathDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (directoryPath->binding) {
                    case SettingsDirectoryPathBinding::ScreenshotImageDirectory:
                        expectedKey = QStringLiteral("screenshot/image_save_directory");
                        break;
                    case SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory:
                        expectedKey = QStringLiteral("screen_recording/video_save_directory");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::String ||
                        !directoryPath->buttonText.isValid() ||
                        !directoryPath->dialogTitle.isValid()) {
                        errors.push_back(
                            QStringLiteral("directory path binding is incompatible: %1")
                                .arg(itemDefinition.id));
                    }
                }
                if (const auto* text =
                        std::get_if<SettingsTextDefinition>(&itemDefinition.payload)) {
                    QString expectedKey;
                    switch (text->binding) {
                    case SettingsTextBinding::ScreenshotManualFilenameFormat:
                        expectedKey = QStringLiteral("screenshot/manual_save_filename_format");
                        break;
                    case SettingsTextBinding::ScreenshotAutoFilenameFormat:
                        expectedKey = QStringLiteral("screenshot/auto_save_filename_format");
                        break;
                    case SettingsTextBinding::ScreenRecordingVideoFilenameFormat:
                        expectedKey = QStringLiteral("screen_recording/video_filename_format");
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || schemaEntry == nullptr ||
                        schemaEntry->valueKind != storage::ConfigurationValueKind::String) {
                        errors.push_back(QStringLiteral("text binding is incompatible: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* action =
                        std::get_if<SettingsActionDefinition>(&itemDefinition.payload)) {
                    if (!itemDefinition.configurationKey.isEmpty() ||
                        !action->buttonText.isValid() || !action->iconFactory) {
                        errors.push_back(
                            QStringLiteral("action item is incomplete: %1").arg(itemDefinition.id));
                    }
                    if (action->confirmation.has_value() &&
                        (!action->confirmation->title.isValid() ||
                         !action->confirmation->message.isValid() ||
                         !action->confirmation->acceptText.isValid() ||
                         !action->confirmation->rejectText.isValid())) {
                        errors.push_back(QStringLiteral("action confirmation is incomplete: %1")
                                             .arg(itemDefinition.id));
                    }
                    if (action->fileOpen.has_value() && (!action->fileOpen->dialogTitle.isValid() ||
                                                         !action->fileOpen->fileFilter.isValid())) {
                        errors.push_back(QStringLiteral("action file open is incomplete: %1")
                                             .arg(itemDefinition.id));
                    }
                    if (action->successMessage.has_value() && !action->successMessage->isValid()) {
                        errors.push_back(QStringLiteral("action success message is incomplete: %1")
                                             .arg(itemDefinition.id));
                    }
                }
                if (const auto* custom =
                        std::get_if<SettingsCustomDefinition>(&itemDefinition.payload)) {
                    bool rendererSupported = false;
                    QString expectedKey;
                    storage::ConfigurationValueKind expectedKind =
                        storage::ConfigurationValueKind::Structured;
                    switch (custom->renderer) {
                    case SettingsCustomRenderer::PermissionScreenRecording:
                    case SettingsCustomRenderer::PermissionAccessibility:
                    case SettingsCustomRenderer::PermissionMicrophone:
                    case SettingsCustomRenderer::StorageStatus:
                        rendererSupported = true;
                        break;
                    case SettingsCustomRenderer::DrawingToolbarEditor:
                        rendererSupported = true;
                        expectedKey = QStringLiteral("screenshot_toolbar/layout");
                        expectedKind = storage::ConfigurationValueKind::Structured;
                        break;
                    case SettingsCustomRenderer::PinnedToolbarEditor:
                        rendererSupported = true;
                        expectedKey = QStringLiteral("pin_to_screen/action_tools_layout");
                        expectedKind = storage::ConfigurationValueKind::Structured;
                        break;
                    case SettingsCustomRenderer::ScreenshotToolbarEditor:
                        rendererSupported = true;
                        expectedKey = QStringLiteral("screenshot_toolbar/action_tools_layout");
                        expectedKind = storage::ConfigurationValueKind::Structured;
                        break;
                    case SettingsCustomRenderer::RecordingToolbarEditor:
                        rendererSupported = true;
                        expectedKey = QStringLiteral("screen_recording/action_tools_layout");
                        expectedKind = storage::ConfigurationValueKind::Structured;
                        break;
                    }
                    if (itemDefinition.configurationKey != expectedKey || !rendererSupported ||
                        (!expectedKey.isEmpty() &&
                         (schemaEntry == nullptr || schemaEntry->valueKind != expectedKind))) {
                        errors.push_back(
                            QStringLiteral("custom item is incomplete: %1").arg(itemDefinition.id));
                    }
                }
            }
        }
    }

    QSet<QString> navigatedPages;
    const auto validateNavigationPage = [&](const SettingsNavigationPageDefinition& navPage) {
        addUnique(&errors, &navigationIds, navPage.id, QStringLiteral("navigation id"));
        if (page(navPage.pageId) == nullptr) {
            errors.push_back(
                QStringLiteral("navigation references unknown page: %1").arg(navPage.pageId));
        } else if (navigatedPages.contains(navPage.pageId)) {
            errors.push_back(QStringLiteral("page appears more than once in navigation: %1")
                                 .arg(navPage.pageId));
        } else {
            navigatedPages.insert(navPage.pageId);
        }
        if (!navPage.iconFactory) {
            errors.push_back(
                QStringLiteral("navigation icon factory is missing: %1").arg(navPage.id));
        }
    };
    for (const SettingsNavigationNode& node : m_navigation) {
        if (const auto* navPage = std::get_if<SettingsNavigationPageDefinition>(&node)) {
            validateNavigationPage(*navPage);
        } else if (const auto* group = std::get_if<SettingsNavigationGroupDefinition>(&node)) {
            addUnique(&errors, &navigationIds, group->id, QStringLiteral("navigation id"));
            if (!group->title.isValid() || !group->iconFactory || group->pages.isEmpty()) {
                errors.push_back(
                    QStringLiteral("navigation group is incomplete: %1").arg(group->id));
            }
            for (const SettingsNavigationPageDefinition& groupedPage : group->pages) {
                validateNavigationPage(groupedPage);
            }
        }
    }
    for (const SettingsPageDefinition& pageDefinition : m_pages) {
        if (!navigatedPages.contains(pageDefinition.id)) {
            errors.push_back(
                QStringLiteral("page is absent from navigation: %1").arg(pageDefinition.id));
        }
    }

    const SettingsPageDefinition* defaultPage = page(m_defaultLocation.pageId);
    const SettingsSectionDefinition* defaultSection =
        section(m_defaultLocation.pageId, m_defaultLocation.sectionId);
    const bool defaultItemValid =
        m_defaultLocation.itemId.isEmpty() || item(m_defaultLocation) != nullptr;
    if (m_defaultLocation.isEmpty() || defaultPage == nullptr || defaultSection == nullptr ||
        !defaultItemValid) {
        errors.push_back(
            QStringLiteral("invalid default location: %1").arg(locationText(m_defaultLocation)));
    }
    return errors;
}

SettingsCatalog buildBuiltInSettingsCatalog() {
    auto pages = builtInPages();
    const QHash<QString, QVector<TranslatableText>> aliases{
        {QStringLiteral("screenshot.capture-cursor"),
         {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Mouse pointer"))}},
        {QStringLiteral("system.auto-start-at-boot"),
         {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Autostart")),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Launch at login"))}},
        {QStringLiteral("screenshot-output.image-save-directory"),
         {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Save location")),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Screenshot folder"))}},
        {QStringLiteral("screen-recording-output.video-save-directory"),
         {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Save location")),
          settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "Recording folder"))}},
        {QStringLiteral("screen-recording.animated-image-frame-rate"),
         {settingsText(QT_TRANSLATE_NOOP("SettingsCatalog", "GIF frame rate"))}},
    };
    for (auto& page : pages) {
        for (auto& section : page.sections) {
            for (auto& item : section.items) {
                item.aliases += aliases.value(item.id);
            }
        }
    }
    return {std::move(pages),
            builtInNavigation(),
            {QString::fromLatin1(GLOBAL_SHORTCUTS_PAGE_ID), QStringLiteral("screenshot"),
             QStringLiteral("quick.screenshot")}};
}

QString generatedObjectName(const QString& prefix, const QString& stableId) {
    QString result = stableId.toLower();
    result.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
    result.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    return QStringLiteral("%1-%2").arg(prefix, result);
}

} // namespace snow_shot::presentation::settings
