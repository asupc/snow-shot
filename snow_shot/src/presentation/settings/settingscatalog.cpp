#include "snow_shot/app/distribution.h"
#include "snow_shot/presentation/settings/settingscatalog.h"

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
    return {source};
}

constexpr auto GLOBAL_SHORTCUTS_PAGE_ID = "global-hotkeys";

SettingsItemDefinition screenshotItem() {
    SettingsShortcutActionDefinition payload;
    payload.shortcutAction = GlobalShortcutAction::Screenshot;
    payload.command = {SettingsCommandKind::CaptureScreenshot, {}};
    payload.iconFactory = []() { return custom_twotone_icons::ScreenshotFeature(); };
    return {
        QStringLiteral("quick.screenshot"),
        settingsText("截图"),
        settingsText("执行截图"),
        {settingsText("截图"), settingsText("屏幕截图")},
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

SettingsItemDefinition screenshotScrollingItem() {
    return quickActionItem(QStringLiteral("quick.screenshot-scrolling"), "滚动截图",
                           "在已确认的截图选区内开始滚动截图", {},
                           GlobalShortcutAction::ScreenshotScrolling,
                           []() { return custom_outlined_icons::ScrollingScreenshot(); });
}

SettingsItemDefinition screenshotCopyItem() {
    return quickActionItem(
        QStringLiteral("quick.screenshot-copy"), "复制到剪贴板", "将已确认的截图选区复制到剪贴板",
        {settingsText("复制截图"), settingsText("剪贴板")}, GlobalShortcutAction::ScreenshotCopy,
        []() { return custom_outlined_icons::ScreenshotCopy(); });
}

SettingsItemDefinition screenshotSaveItem() {
    return quickActionItem(QStringLiteral("quick.screenshot-save"), "保存为文件",
                           "将已确认的截图选区保存为文件", {}, GlobalShortcutAction::ScreenshotSave,
                           []() { return custom_outlined_icons::Save(); });
}

SettingsItemDefinition screenshotQuickSaveItem() {
    return quickActionItem(QStringLiteral("quick.screenshot-quick-save"), "快速保存",
                           "将已确认的截图选区保存到配置的文件夹", {},
                           GlobalShortcutAction::ScreenshotQuickSave,
                           []() { return custom_outlined_icons::QuickSave(); });
}

SettingsItemDefinition screenshotFullScreenItem() {
    return quickActionItem(QStringLiteral("quick.screenshot-full-screen"), "当前显示器",
                           "截取所有显示器并复制鼠标指针所在显示器",
                           {settingsText("全屏"), settingsText("显示器截图")},
                           GlobalShortcutAction::ScreenshotFullScreen,
                           []() { return custom_outlined_icons::ScreenshotFullScreen(); });
}

SettingsItemDefinition screenshotFocusedWindowItem() {
    return quickActionItem(QStringLiteral("quick.screenshot-focused-window"), "焦点窗口",
                           "截取并复制当前焦点窗口",
                           {settingsText("活动窗口"), settingsText("窗口截图")},
                           GlobalShortcutAction::ScreenshotFocusedWindow,
                           []() { return custom_outlined_icons::ScreenshotFocusedWindow(); });
}

SettingsItemDefinition screenRecordItem() {
    return quickActionItem(QStringLiteral("quick.screen-record"), "屏幕录制",
                           "从已确认的截图选区开始屏幕录制", {settingsText("录制屏幕")},
                           GlobalShortcutAction::ScreenRecord,
                           []() { return custom_outlined_icons::RecordScreen(); });
}

SettingsItemDefinition screenRecordCopyItem() {
    return quickActionItem(QStringLiteral("quick.screen-record-copy"), "录制/复制视频",
                           "开始屏幕录制，或停止并复制当前录制内容",
                           {settingsText("复制录制内容"), settingsText("开始/复制屏幕录制")},
                           GlobalShortcutAction::ScreenRecordCopy,
                           []() { return custom_outlined_icons::ScreenshotCopy(); });
}

SettingsItemDefinition openScreenRecordingFolderItem() {
    return quickActionItem(QStringLiteral("quick.open-screen-recording-folder"), "屏幕录制文件夹",
                           "打开保存录制视频的文件夹", {settingsText("录制文件夹")},
                           GlobalShortcutAction::OpenScreenRecordingFolder,
                           []() { return custom_outlined_icons::RecordingFolder(); });
}

SettingsItemDefinition globalCanvasItem() {
    return quickActionItem(QStringLiteral("quick.global-canvas"), "全屏画布（开启/关闭鼠标穿透）",
                           "在当前显示器上打开画布或切换鼠标穿透", {settingsText("全局画布")},
                           GlobalShortcutAction::GlobalCanvas,
                           []() { return custom_outlined_icons::FullScreenCanvas(); });
}

SettingsItemDefinition themeItem() {
    SettingsSelectDefinition payload;
    payload.options = {
        {QStringLiteral("system"), settingsText("跟随系统")},
        {QStringLiteral("light"), settingsText("浅色")},
        {QStringLiteral("dark"), settingsText("深色")},
    };
    return {
        QStringLiteral("interface.theme"),
        settingsText("主题"),
        settingsText("跟随系统外观，或选择浅色或深色主题"),
        {settingsText("外观"), settingsText("颜色模式")},
        QStringLiteral("interface/theme_mode"),
        payload,
    };
}

SettingsItemDefinition themePrimaryColorItem() {
    return {QStringLiteral("interface.theme-primary-color"),
            settingsText("主题主色"),
            settingsText("选择整个主题使用的主色"),
            {},
            QStringLiteral("interface/theme_primary_color"),
            SettingsColorDefinition{SettingsColorBinding::ThemePrimaryColor, false}};
}

QVector<SettingsItemDefinition> skinItems() {
    const auto pathItem = [](const QString& id, const QString& key, SettingsFilePathBinding binding,
                             const TranslatableText& title, const TranslatableText& description) {
        return SettingsItemDefinition{
            id,
            title,
            description,
            {settingsText("背景图像")},
            key,
            SettingsFilePathDefinition{
                binding, settingsText("浏览"), settingsText("选择皮肤图像"),
                settingsText("图像文件 (*.png *.jpg *.jpeg *.webp);;PNG 图像 (*.png);;JPG 图像 "
                             "(*.jpg *.jpeg);;WebP 图像 (*.webp)")}};
    };
    const auto positionItem = [](const QString& id, const QString& key,
                                 SettingsSelectBinding binding, const TranslatableText& title) {
        SettingsSelectDefinition position;
        position.binding = binding;
        position.options = {
            {QStringLiteral("top_left"), settingsText("左上角")},
            {QStringLiteral("top_center"), settingsText("顶部居中")},
            {QStringLiteral("top_right"), settingsText("右上角")},
            {QStringLiteral("center_left"), settingsText("左侧居中")},
            {QStringLiteral("center"), settingsText("居中")},
            {QStringLiteral("center_right"), settingsText("右侧居中")},
            {QStringLiteral("bottom_left"), settingsText("左下角")},
            {QStringLiteral("bottom_center"), settingsText("底部居中")},
            {QStringLiteral("bottom_right"), settingsText("右下角")},
        };
        return SettingsItemDefinition{id, title, settingsText("选择图像在此界面内的对齐位置"),
                                      {}, key,   position};
    };
    SettingsSelectDefinition displayMode;
    displayMode.binding = SettingsSelectBinding::SkinDisplayMode;
    displayMode.options = {
        {QStringLiteral("overlay"), settingsText("覆盖")},
        {QStringLiteral("contain"), settingsText("适应")},
    };
    return {
        pathItem(
            QStringLiteral("interface.skin.path"), QStringLiteral("interface/skin_path"),
            SettingsFilePathBinding::SkinPath, settingsText("主界面皮肤路径"),
            settingsText("输入或浏览选择用于主界面的 PNG、JPG 或 WebP 图像。清空路径可移除此皮肤")),
        positionItem(QStringLiteral("interface.skin.position"),
                     QStringLiteral("interface/skin_position"), SettingsSelectBinding::SkinPosition,
                     settingsText("主界面皮肤位置")),
        pathItem(QStringLiteral("interface.skin.toolbar-path"),
                 QStringLiteral("interface/toolbar_skin_path"),
                 SettingsFilePathBinding::ToolbarSkinPath, settingsText("工具栏皮肤路径"),
                 settingsText("为截图、全屏画布和屏幕录制工具栏选择图像。清空路径可移除此皮肤")),
        positionItem(QStringLiteral("interface.skin.toolbar-position"),
                     QStringLiteral("interface/toolbar_skin_position"),
                     SettingsSelectBinding::ToolbarSkinPosition, settingsText("工具栏皮肤位置")),
        pathItem(
            QStringLiteral("interface.skin.tray-menu-path"),
            QStringLiteral("interface/tray_menu_skin_path"),
            SettingsFilePathBinding::TrayMenuSkinPath, settingsText("托盘菜单皮肤路径"),
            settingsText("为 Snow Shot "
                         "自定义托盘菜单选择图像。系统原生菜单保留系统外观。清空路径可移除此皮肤")),
        positionItem(QStringLiteral("interface.skin.tray-menu-position"),
                     QStringLiteral("interface/tray_menu_skin_position"),
                     SettingsSelectBinding::TrayMenuSkinPosition, settingsText("托盘菜单皮肤位置")),
        {QStringLiteral("interface.skin.display-mode"),
         settingsText("皮肤显示模式"),
         settingsText("适用于三种皮肤。覆盖模式填满各个界面并裁剪边缘，适应模式显示完整图像"),
         {},
         QStringLiteral("interface/skin_display_mode"),
         displayMode},
        {QStringLiteral("interface.skin.opacity"),
         settingsText("皮肤不透明度"),
         settingsText("调整三种皮肤的图像不透明度"),
         {},
         QStringLiteral("interface/skin_opacity"),
         SettingsSliderDefinition{SettingsSliderBinding::SkinOpacity, settingsText("%")}},
        {QStringLiteral("interface.skin.blur-level"),
         settingsText("皮肤模糊程度"),
         settingsText("通过模糊柔化三种皮肤图像"),
         {},
         QStringLiteral("interface/skin_blur_level"),
         SettingsSliderDefinition{SettingsSliderBinding::SkinBlurLevel, {}}},
        {QStringLiteral("interface.skin.mask-opacity"),
         settingsText("遮罩不透明度"),
         settingsText("调整三种皮肤上方的主题背景不透明度，以保持控件和文字清晰可读"),
         {},
         QStringLiteral("interface/skin_mask_opacity"),
         SettingsSliderDefinition{SettingsSliderBinding::SkinMaskOpacity, settingsText("%")}},
    };
}

SettingsItemDefinition selectionTransitionAnimationItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::SelectionTransitionAnimation;
    payload.options = {
        {72, settingsText("快速")},
        {32, settingsText("柔和")},
        {0, settingsText("关闭")},
    };
    return {QStringLiteral("interface.screenshot.selection-transition-animation"),
            settingsText("截图选区过渡动画"),
            settingsText("在智能截图选区之间切换时显示动画"),
            {settingsText("选区动画")},
            QStringLiteral("screenshot_ui/selection_transition_animation"),
            payload};
}

SettingsItemDefinition colorPickerDisplayModeItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::ColorPickerDisplayMode;
    payload.options = {
        {QStringLiteral("hide_outside_selection"), settingsText("移出选区时隐藏")},
        {QStringLiteral("follow_guide_visibility"), settingsText("跟随辅助线显示状态")},
        {QStringLiteral("always_show"), settingsText("始终显示")},
        {QStringLiteral("always_hide"), settingsText("始终隐藏")},
    };
    return {QStringLiteral("interface.screenshot.color-picker-display-mode"),
            settingsText("颜色拾取器显示模式"),
            settingsText("控制截图颜色拾取器何时显示"),
            {settingsText("放大镜可见性")},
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
            settingsText("同步工具颜色"),
            settingsText("为新建标注使用统一的描边、填充和高亮颜色"),
            {},
            QStringLiteral("drawing/sync_tool_colors"),
            SettingsSwitchDefinition{SettingsSwitchBinding::DrawingSyncToolColors}};
}

SettingsItemDefinition strokeColorPresetsItem() {
    return {QStringLiteral("drawing.stroke-color-presets"),
            settingsText("描边颜色预设"),
            settingsText("自定义标注描边颜色的快捷设置按钮"),
            {},
            QStringLiteral("screenshot/stroke_color_presets"),
            SettingsColorPaletteDefinition{SettingsColorPaletteBinding::StrokeColors, 5,
                                           settingsText("描边颜色预设 %1")}};
}

SettingsItemDefinition fillColorPresetsItem() {
    return {QStringLiteral("drawing.fill-color-presets"),
            settingsText("填充颜色预设"),
            settingsText("自定义标注填充颜色的快捷设置按钮"),
            {},
            QStringLiteral("screenshot/fill_color_presets"),
            SettingsColorPaletteDefinition{SettingsColorPaletteBinding::FillColors, 5,
                                           settingsText("填充颜色预设 %1")}};
}

SettingsItemDefinition highlightColorPresetsItem() {
    return {QStringLiteral("drawing.highlight-color-presets"),
            settingsText("高亮颜色预设"),
            settingsText("自定义标注高亮颜色的快捷设置按钮"),
            {},
            QStringLiteral("screenshot/highlight_color_presets"),
            SettingsColorPaletteDefinition{SettingsColorPaletteBinding::HighlightColors, 5,
                                           settingsText("高亮颜色预设 %1")}};
}

SettingsItemDefinition shortcutHintOpacityItem() {
    return {
        QStringLiteral("interface.screenshot.shortcut-hint-opacity"),
        settingsText("快捷键提示不透明度"),
        settingsText("设置截图快捷键提示的整体不透明度"),
        {settingsText("快捷键提示不透明度")},
        QStringLiteral("screenshot_ui/shortcut_hint_opacity"),
        SettingsSliderDefinition{SettingsSliderBinding::ShortcutHintOpacity, settingsText("%")}};
}

SettingsItemDefinition screenshotAreaTypeHintItem() {
    return {QStringLiteral("interface.screenshot.area-type-hint"),
            settingsText("截图区域类型提示"),
            settingsText("在截图窗口顶部显示区域类型提示"),
            {},
            QStringLiteral("screenshot_ui/area_type_hint_enabled"),
            SettingsSwitchDefinition{SettingsSwitchBinding::ScreenshotAreaTypeHint}};
}

SettingsItemDefinition showGuidesByDefaultItem() {
    return {QStringLiteral("interface.screenshot.show-guides-by-default"),
            settingsText("默认显示辅助线"),
            settingsText("开始截图时显示辅助线"),
            {},
            QStringLiteral("screenshot_ui/show_guides_by_default"),
            SettingsSwitchDefinition{SettingsSwitchBinding::ShowGuidesByDefault}};
}

SettingsItemDefinition adaptiveGuideColorsItem() {
    return {QStringLiteral("interface.screenshot.adaptive-guide-colors"),
            settingsText("自适应辅助线颜色"),
            settingsText("辅助线颜色与采样的背景颜色相近时反转辅助线颜色"),
            {},
            QStringLiteral("screenshot_ui/adaptive_guide_colors"),
            SettingsSwitchDefinition{SettingsSwitchBinding::AdaptiveGuideColors}};
}

SettingsItemDefinition showEditSelectionToolbarItem() {
    return {QStringLiteral("interface.screenshot.show-edit-selection-toolbar"),
            settingsText("显示编辑选区工具栏"),
            settingsText("显示编辑选区工具的子工具栏"),
            {},
            QStringLiteral("screenshot_ui/show_edit_selection_toolbar"),
            SettingsSwitchDefinition{SettingsSwitchBinding::ShowEditSelectionToolbar}};
}

SettingsItemDefinition drawingToolbarEditorItem() {
    return {QStringLiteral("interface.toolbar.drawing-toolbar-editor"),
            settingsText("标注工具栏设置"),
            settingsText("拖动标注工具可重新排序，或将它们堆叠到同一工具栏位置"),
            {settingsText("工具位置"), settingsText("堆叠标注工具")},
            QStringLiteral("screenshot_toolbar/layout"),
            SettingsCustomDefinition{SettingsCustomRenderer::DrawingToolbarEditor}};
}

SettingsItemDefinition screenshotToolbarEditorItem() {
    return {
        QStringLiteral("interface.screenshot.screenshot-toolbar-editor"),
        settingsText("截图工具栏设置"),
        settingsText("拖动截图工具可重新排序，或将它们堆叠到同一工具栏位置"),
        {settingsText("自定义截图工具栏"), settingsText("工具位置"), settingsText("堆叠截图工具")},
        QStringLiteral("screenshot_toolbar/action_tools_layout"),
        SettingsCustomDefinition{SettingsCustomRenderer::ScreenshotToolbarEditor}};
}

SettingsItemDefinition recordingToolbarEditorItem() {
    return {
        QStringLiteral("interface.screen-recording.recording-toolbar-editor"),
        settingsText("屏幕录制工具栏设置"),
        settingsText("拖动录制工具，以在录制工具栏中调整顺序、堆叠或隐藏它们"),
        {settingsText("自定义录制工具栏"), settingsText("工具位置"), settingsText("隐藏的工具")},
        QStringLiteral("screen_recording/action_tools_layout"),
        SettingsCustomDefinition{SettingsCustomRenderer::RecordingToolbarEditor}};
}

SettingsItemDefinition trayEnabledItem() {
    return {QStringLiteral("interface.tray.enabled"),
            settingsText("启用托盘"),
            settingsText("在系统托盘中显示应用图标和菜单"),
            {settingsText("系统托盘")},
            QStringLiteral("tray/enabled"),
            SettingsSwitchDefinition{SettingsSwitchBinding::TrayEnabled}};
}

SettingsItemDefinition trayIconItem() {
    SettingsRadioDefinition payload;
    payload.options = {
        {QStringLiteral("default"), settingsText("默认"),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-default.png")},
        {QStringLiteral("light"), settingsText("浅色"),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-light.png")},
        {QStringLiteral("dark"), settingsText("深色"),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-dark.png")},
        {QStringLiteral("snow-default"), settingsText("雪花"),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-default.png")},
        {QStringLiteral("snow-light"), settingsText("雪花浅色"),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-light.png")},
        {QStringLiteral("snow-dark"), settingsText("雪花深色"),
         QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-snow-dark.png")},
    };
    return {QStringLiteral("interface.tray.icon"),
            settingsText("图标"),
            settingsText("选择系统托盘使用的内置图标"),
            {settingsText("托盘外观")},
            QStringLiteral("tray/icon"),
            payload};
}

#ifdef Q_OS_MACOS
SettingsItemDefinition trayUseSystemIconColorItem() {
    return {
        QStringLiteral("interface.tray.use-system-icon-color"),
        settingsText("让 macOS 控制托盘图标颜色"),
        settingsText("根据菜单栏背景自动调整图标颜色。使用图像的透明度确定形状，忽略其原始颜色"),
        {settingsText("托盘外观")},
        QStringLiteral("tray/use_system_icon_color"),
        SettingsSwitchDefinition{SettingsSwitchBinding::TrayUseSystemIconColor}};
}
#endif

SettingsItemDefinition trayCustomIconItem() {
    return {QStringLiteral("interface.tray.custom-icon"),
            settingsText("自定义图标"),
            settingsText("输入或浏览选择 PNG 或 ICO 文件；无效文件将使用所选内置图标"),
            {settingsText("托盘图标路径")},
            QStringLiteral("tray/custom_icon"),
            SettingsFilePathDefinition{
                SettingsFilePathBinding::TrayCustomIcon, settingsText("浏览"),
                settingsText("选择托盘图标"),
                settingsText("图像文件 (*.png *.ico);;PNG 图像 (*.png);;图标文件 (*.ico)")}};
}

SettingsItemDefinition trayDarkIconItem() {
    SettingsRadioDefinition payload = std::get<SettingsRadioDefinition>(trayIconItem().payload);
    payload.binding = SettingsRadioBinding::TrayDarkIcon;
    payload.options.prepend({QStringLiteral("inherit"), settingsText("沿用常规图标设置"),
                             QStringLiteral(":/snow-shot/app-icons/snow-shot-tray-default.png")});
    return {QStringLiteral("interface.tray.dark-icon"),
            settingsText("深色主题图标"),
            settingsText("选择深色主题使用的内置图标，或沿用常规图标设置"),
            {settingsText("托盘外观")},
            QStringLiteral("tray/dark_icon"),
            payload};
}

SettingsItemDefinition trayDarkCustomIconItem() {
    return {
        QStringLiteral("interface.tray.dark-custom-icon"),
        settingsText("深色主题自定义图标"),
        settingsText("输入或浏览选择深色主题使用的 PNG 或 ICO 文件；无效文件将使用所选内置图标"),
        {settingsText("托盘图标路径")},
        QStringLiteral("tray/dark_custom_icon"),
        SettingsFilePathDefinition{
            SettingsFilePathBinding::TrayDarkCustomIcon, settingsText("浏览"),
            settingsText("选择深色主题托盘图标"),
            settingsText("图像文件 (*.png *.ico);;PNG 图像 (*.png);;图标文件 (*.ico)")}};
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
        {QStringLiteral("auto"), settingsText("自动")},
        {QStringLiteral("dxgi"), settingsText("DXGI")},
        {QStringLiteral("wgc"), settingsText("WGC")},
        {QStringLiteral("gdi"), settingsText("GDI")},
    };
    return {
        QStringLiteral("screenshot.api-mode"),
        settingsText("截图捕获 API"),
        settingsText("选择截图和当前显示器捕获的首选 API；自动模式在 HDR 显示器上使用 "
                     "WGC，其他情况下使用 GDI"),
        {settingsText("截图 API"), settingsText("捕获后端")},
        QStringLiteral("screenshot/api_mode"),
        payload,
    };
}

SettingsItemDefinition windowElementApiItem() {
    SettingsSelectDefinition payload;
    payload.binding = SettingsSelectBinding::WindowElementApi;
    payload.options = {
        {QStringLiteral("msaa"), settingsText("MSAA")},
        {QStringLiteral("uia"), settingsText("UIA")},
    };
    return {
        QStringLiteral("screenshot.window-element-api"), settingsText("窗口元素 API"),
        settingsText("用于控制获取窗口子元素的 API"),    {settingsText("子元素")},
        QStringLiteral("screenshot/window_element_api"), payload,
    };
}

#endif

SettingsItemDefinition smartSelectionItem() {
    return {
        QStringLiteral("screenshot.smart-selection"),
        settingsText("智能选择"),
        settingsText("选择自动选取窗口或窗口子元素，或手动选择"),
        {settingsText("子元素"), settingsText("MSAA")},
        QStringLiteral("screenshot_selection/smart_selection"),
        SettingsSelectDefinition{
            SettingsSelectBinding::SmartSelection,
            SettingsSelectSource::Fixed,
            {{QStringLiteral("window_sub_element"), settingsText("窗口子元素")},
             {QStringLiteral("window"), settingsText("窗口")},
             {QStringLiteral("disabled"), settingsText("禁用")}}},
    };
}

#ifdef Q_OS_WIN
SettingsItemDefinition toggleWindowUnderCursorAlwaysOnTopItem() {
    return quickActionItem(QStringLiteral("quick.toggle-window-under-cursor-always-on-top"),
                           "切换鼠标指针所在窗口的置顶状态",
                           "切换鼠标指针所在窗口是否始终显示在其他窗口之上", {},
                           GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop,
                           []() { return custom_outlined_icons::WindowUnderCursorAlwaysOnTop(); });
}
#endif

SettingsItemDefinition toggleGlobalShortcutsItem() {
    return quickActionItem(
        QStringLiteral("quick.toggle-global-hotkeys"), "禁用/启用全局快捷键",
        "关闭或重新开启所有全局快捷键；即使全局快捷键已被禁用，此快捷键仍然有效",
        {settingsText("切换快捷键")}, GlobalShortcutAction::ToggleGlobalShortcuts,
        []() { return custom_outlined_icons::Disabled(); }, {"禁用全局快捷键", true});
}

SettingsItemDefinition toggleDisableOnFocusedFullscreenWindowItem() {
    return quickActionItem(
        QStringLiteral("quick.toggle-disable-on-focused-fullscreen-window"), "切换全屏自动禁用",
        "切换全屏时自动禁用所选输入功能。启用自动禁用后，此快捷键仍然有效",
        {settingsText("全屏抑制")}, GlobalShortcutAction::ToggleDisableOnFocusedFullscreenWindow,
        []() { return custom_outlined_icons::ScreenshotFullScreen(); }, {"全屏窗口自动禁用", true});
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
    return {
        id,
        settingsText(title),
        settingsText(description),
        {},
        key,
        SettingsDirectoryPathDefinition{binding, settingsText("浏览"), settingsText(dialogTitle)}};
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
    return fixedSelectItem(QStringLiteral("screenshot-output.image-format"), "图像格式",
                           "选择自动保存图像文件时使用的格式",
                           QStringLiteral("screenshot/image_format"),
                           SettingsSelectBinding::ScreenshotImageFormat,
                           {{QStringLiteral("png"), settingsText("PNG")},
                            {QStringLiteral("jpeg"), settingsText("JPEG")},
                            {QStringLiteral("bmp"), settingsText("BMP")},
                            {QStringLiteral("webp"), settingsText("WebP")},
                            {QStringLiteral("jxl"), settingsText("JPEG XL")},
                            {QStringLiteral("avif"), settingsText("AVIF")},
                            {QStringLiteral("tiff"), settingsText("TIFF")},
                            {QStringLiteral("pdf"), settingsText("PDF")}});
}

SettingsItemDefinition screenshotCompressionLevelItem() {
    return fixedSelectItem(QStringLiteral("screenshot-output.compression-level"), "压缩级别",
                           "选择图像输出使用的压缩级别",
                           QStringLiteral("screenshot/compression_level"),
                           SettingsSelectBinding::ScreenshotCompressionLevel,
                           {{QStringLiteral("low"), settingsText("低")},
                            {QStringLiteral("medium"), settingsText("中等")},
                            {QStringLiteral("high"), settingsText("高")}});
}

SettingsItemDefinition screenshotImageQualityItem() {
    return {
        QStringLiteral("screenshot-output.image-quality"),
        settingsText("图像质量"),
        settingsText("设置在 Snow Shot 对话框以外保存的图像文件质量"),
        {},
        QStringLiteral("screenshot/image_quality"),
        SettingsSliderDefinition{SettingsSliderBinding::ScreenshotImageQuality, settingsText("%")},
    };
}

SettingsItemDefinition screenshotSaveAsFileDialogItem() {
    return fixedSelectItem(QStringLiteral("screenshot.save-as-file-dialog"), "保存为文件对话框",
                           "选择手动保存图像时使用的对话框",
                           QStringLiteral("screenshot/save_as_file_dialog"),
                           SettingsSelectBinding::ScreenshotSaveAsFileDialog,
                           {{QStringLiteral("system"), settingsText("系统")},
                            {QStringLiteral("snow_shot"), settingsText("Snow Shot")}});
}

QVector<SettingsItemDefinition> exportTaskItems() {
    using storage::ExportTrigger;
    const auto item = [](ExportTrigger trigger, TranslatableText title,
                         TranslatableText description) {
        const auto& row = storage::exportTaskRow(trigger);
        SettingsMultiSelectDefinition payload;
        payload.binding = exportTaskBinding(trigger);
        payload.placeholder = settingsText("选择任务");
        for (const auto& option : storage::exportTaskOptions(trigger))
            payload.options.push_back({option.id.toString(), settingsText(option.label)});
        const QString key = row.key.toString();
        return SettingsItemDefinition{
            QString(key).replace(u'/', u'.'), title, description, {}, key, std::move(payload)};
    };
    return {
        item(ExportTrigger::ScreenshotCopy, settingsText("截图复制后执行"),
             settingsText("适用于普通截图、滚动截图、当前显示器截图和焦点窗口截图")),
        item(ExportTrigger::ScreenshotSave, settingsText("截图保存后执行"),
             settingsText("每次快速保存或另存为文件成功后执行")),
        item(ExportTrigger::ScreenshotPrint, settingsText("截图打印后执行"),
             settingsText("打印作业提交后执行")),
#ifdef Q_OS_MACOS
        item(ExportTrigger::ScreenshotAirDrop, settingsText("截图通过隔空投送分享后执行"),
             settingsText("在隔空投送确认分享成功后执行")),
#endif
    };
}

SettingsItemDefinition screenshotCopyFileItem() {
    return switchItem(QStringLiteral("screenshot.copy-image-file-to-clipboard"),
                      "将图像文件复制到剪贴板", "将图像及其导出的文件同时复制到剪贴板",
                      QStringLiteral("screenshot/copy_image_file_to_clipboard"),
                      SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard);
}

QVector<SettingsItemDefinition> screenshotOutputItems() {
    return {
        screenshotCopyFileItem(),
        screenshotSaveAsFileDialogItem(),
        switchItem(QStringLiteral("screenshot.show-save-result"), "显示保存结果",
                   "保存后保持 Snow Shot 保存对话框打开，以显示保存结果",
                   QStringLiteral("screenshot/show_save_result"),
                   SettingsSwitchBinding::ScreenshotShowSaveResult),
        directoryPathItem(QStringLiteral("screenshot-output.image-save-directory"), "图像保存目录",
                          "选择自动保存和复制文件操作写入图像的位置",
                          QStringLiteral("screenshot/image_save_directory"),
                          SettingsDirectoryPathBinding::ScreenshotImageDirectory,
                          "选择图像保存目录"),
        screenshotImageFormatItem(),
        screenshotCompressionLevelItem(),
        screenshotImageQualityItem(),
        fixedSelectItem(QStringLiteral("screenshot-output.pdf-page-size"), "PDF 页面大小",
                        "选择手动和自动保存 PDF 文件时使用的页面大小",
                        QStringLiteral("screenshot/pdf_page_size"),
                        SettingsSelectBinding::ScreenshotPdfPageSize,
                        {{QStringLiteral("image_size"), settingsText("图像大小")},
                         {QStringLiteral("a4_portrait"), settingsText("纵向 A4")},
                         {QStringLiteral("a4_landscape"), settingsText("横向 A4")}}),
        textFormatItem(QStringLiteral("screenshot-output.manual-filename-format"),
                       "手动保存图像文件名格式", "设置将图像保存为文件时生成的文件名",
                       QStringLiteral("screenshot/manual_save_filename_format"),
                       SettingsTextBinding::ScreenshotManualFilenameFormat),
        textFormatItem(QStringLiteral("screenshot-output.auto-filename-format"),
                       "自动保存图像文件名格式", "设置自动保存图像文件时生成的文件名",
                       QStringLiteral("screenshot/auto_save_filename_format"),
                       SettingsTextBinding::ScreenshotAutoFilenameFormat),
    };
}

QVector<SettingsItemDefinition> videoOutputItems() {
    return {
        directoryPathItem(
            QStringLiteral("screen-recording-output.video-save-directory"), "视频保存目录",
            "选择录制输出文件的保存位置", QStringLiteral("screen_recording/video_save_directory"),
            SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory, "选择视频保存目录"),
        textFormatItem(QStringLiteral("screen-recording-output.video-filename-format"),
                       "视频文件名格式", "设置录制输出文件使用的自动生成文件名",
                       QStringLiteral("screen_recording/video_filename_format"),
                       SettingsTextBinding::ScreenRecordingVideoFilenameFormat),
    };
}

SettingsItemDefinition quickSelectionModificationItem() {
    return switchItem(QStringLiteral("screenshot.quick-selection-modification"), "快速修改选区",
                      "启用非移动工具时，允许从选区边缘调整选区大小",
                      QStringLiteral("screenshot/quick_selection_modification"),
                      SettingsSwitchBinding::ScreenshotQuickSelectionModification);
}

SettingsItemDefinition hiDpiImageScalingItem() {
    return fixedSelectItem(QStringLiteral("screenshot.hidpi-image-scaling"), "HiDPI 图像缩放",
                           "根据显示器缩放自动缩小导出的截图。启用后将导致图像模糊，请谨慎启用",
                           QStringLiteral("screenshot/hidpi_image_scaling"),
                           SettingsSelectBinding::ScreenshotHiDpiImageScaling,
                           {
                               {QStringLiteral("disabled"), settingsText("禁用")},
                               {QStringLiteral("auto"), settingsText("自动")},
                               {QStringLiteral("125"), settingsText("缩小至 80% (125%)")},
                               {QStringLiteral("150"), settingsText("缩小至 66.7% (150%)")},
                               {QStringLiteral("175"), settingsText("缩小至 57.1% (175%)")},
                               {QStringLiteral("200"), settingsText("缩小至 50% (200%)")},
                               {QStringLiteral("225"), settingsText("缩小至 44.4% (225%)")},
                               {QStringLiteral("250"), settingsText("缩小至 40% (250%)")},
                               {QStringLiteral("275"), settingsText("缩小至 36.4% (275%)")},
                               {QStringLiteral("300"), settingsText("缩小至 33.3% (300%)")},
                               {QStringLiteral("325"), settingsText("缩小至 30.8% (325%)")},
                               {QStringLiteral("350"), settingsText("缩小至 28.6% (350%)")},
                           });
}

SettingsItemDefinition selectionResizeModeItem() {
    return fixedSelectItem(
        QStringLiteral("screenshot.selection-resize-mode"), "选区大小调整模式",
        "控制调整选区大小时拖动的边框如何跟随鼠标",
        QStringLiteral("screenshot/selection_resize_mode"),
        SettingsSelectBinding::ScreenshotSelectionResizeMode,
        {
            {QStringLiteral("follow_mouse_movement"), settingsText("跟随鼠标移动")},
            {QStringLiteral("follow_mouse_position"), settingsText("跟随鼠标位置")},
        });
}

#ifndef Q_OS_MACOS
SettingsItemDefinition screenshotRestoreOriginalScreenColorsItem() {
    return switchItem(QStringLiteral("screenshot.restore-original-screen-colors"),
                      "还原屏幕原始颜色", "在截图中还原受支持的全屏颜色滤镜效果",
                      QStringLiteral("screenshot/restore_original_screen_colors"),
                      SettingsSwitchBinding::ScreenshotRestoreOriginalScreenColors);
}

#endif

SettingsItemDefinition screenshotShowCursorItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::ScreenshotShowCursor;
    payload.placeholder = settingsText("选择场景");
    payload.options = {
        {QStringLiteral("normal_screenshot"), settingsText("普通截图")},
        {QStringLiteral("current_monitor"), settingsText("当前显示器")},
        {QStringLiteral("focused_window"), settingsText("焦点窗口")},
    };
    return {
        QStringLiteral("screenshot.capture-cursor"),      settingsText("显示光标"),
        settingsText("选择默认显示所捕获鼠标指针的场景"), {},
        QStringLiteral("screenshot/capture_cursor"),      std::move(payload),
    };
}

SettingsItemDefinition screenshotCaptureUiInScrollingScreenshotItem() {
    return switchItem(QStringLiteral("screenshot.capture-ui-in-scrolling-screenshot"),
                      "滚动截图时捕获界面", "在拼接后的滚动截图中包含截图窗口及其工具栏",
                      QStringLiteral("screenshot/capture_ui_in_scrolling_screenshot"),
                      SettingsSwitchBinding::ScreenshotCaptureUiInScrollingScreenshot);
}

SettingsItemDefinition screenshotShutterSoundNotificationItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::ScreenshotShutterSoundNotification;
    payload.placeholder = settingsText("选择场景");
    payload.options = {
        {QStringLiteral("direct_capture"), settingsText("焦点窗口和当前显示器")},
        {QStringLiteral("normal_screenshot"), settingsText("普通截图")},
    };
    return {
        QStringLiteral("screenshot.shutter-sound-notification"),
        settingsText("快门声音通知"),
        settingsText("选择在哪些截图场景播放快门声"),
        {},
        QStringLiteral("screenshot/shutter_sound_notification"),
        std::move(payload),
    };
}

SettingsItemDefinition screenshotPlayShutterSoundOnExportItem() {
    return switchItem(QStringLiteral("screenshot.play-shutter-sound-on-export"), "导出时播放快门声",
                      "选择“普通截图”时生效",
                      QStringLiteral("screenshot/play_shutter_sound_on_export"),
                      SettingsSwitchBinding::ScreenshotPlayShutterSoundOnExport);
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
SettingsItemDefinition screenshotAutoRecognizeQrCodeItem() {
    return switchItem(QStringLiteral("screenshot.auto-recognize-qr-code"), "自动识别二维码",
                      "确认截图选区后自动识别二维码",
                      QStringLiteral("screenshot/auto_recognize_qr_code"),
                      SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode);
}
#endif

SettingsItemDefinition screenshotConfirmBeforeExitingViaShortcutItem() {
    return switchItem(QStringLiteral("screenshot.confirm-before-exiting-via-shortcut"),
                      "使用快捷键退出截图前确认", "使用“取消截图”快捷键时请求确认",
                      QStringLiteral("screenshot/confirm_before_exiting_via_shortcut"),
                      SettingsSwitchBinding::ScreenshotConfirmBeforeExitingViaShortcut);
}

SettingsItemDefinition drawingAutomaticallySelectNewlyCreatedElementsItem() {
    return switchItem(QStringLiteral("drawing.automatically-select-newly-created-elements"),
                      "自动选中新创建的元素",
                      "选中每个新创建的元素，同时保持当前绘图工具处于启用状态",
                      QStringLiteral("drawing/automatically_select_newly_created_elements"),
                      SettingsSwitchBinding::DrawingAutomaticallySelectNewlyCreatedElements);
}

QVector<SettingsOptionDefinition> drawingSelectableToolOptions() {
    return {
        {QStringLiteral("shape"), settingsText("图形")},
        {QStringLiteral("speech-bubble"), settingsText("对话气泡")},
        {QStringLiteral("arrow"), settingsText("箭头")},
        {QStringLiteral("line"), settingsText("直线")},
        {QStringLiteral("distance"), settingsText("距离标注")},
        {QStringLiteral("angle"), settingsText("角度标注")},
        {QStringLiteral("bracket"), settingsText("符号标注")},
        {QStringLiteral("free-draw"), settingsText("画笔")},
        {QStringLiteral("rectangle-highlight"), settingsText("矩形高亮")},
        {QStringLiteral("pen-highlight"), settingsText("画笔高亮")},
        {QStringLiteral("spotlight"), settingsText("聚光灯")},
        {QStringLiteral("magnifier"), settingsText("放大镜")},
        {QStringLiteral("rectangle-filter"), settingsText("矩形马赛克")},
        {QStringLiteral("pen-filter"), settingsText("画笔马赛克")},
        {QStringLiteral("text"), settingsText("文本")},
        {QStringLiteral("serial-number"), settingsText("序号")},
    };
}

SettingsItemDefinition drawingAutomaticSelectionExcludedToolsItem() {
    SettingsMultiSelectDefinition payload;
    payload.binding = SettingsMultiSelectBinding::DrawingAutomaticSelectionExcludedTools;
    payload.options = drawingSelectableToolOptions();
    return {
        QStringLiteral("drawing.automatic-selection-excluded-tools"),
        settingsText("禁止自动选中元素的工具"),
        settingsText("不自动选中使用这些工具创建的元素"),
        {},
        QStringLiteral("drawing/automatic_selection_excluded_tools"),
        std::move(payload),
    };
}

SettingsItemDefinition drawingQuickSelectionItem() {
    SettingsMultiSelectDefinition payload;
    payload.options = drawingSelectableToolOptions();
    payload.options.append({QStringLiteral("eraser"), settingsText("橡皮擦")});
    payload.options.append({QStringLiteral("watermark"), settingsText("水印")});
    return {
        QStringLiteral("drawing.quick-selection-disabled-tools"),
        settingsText("禁止快速选择同类型元素的工具"),
        settingsText("使用这些工具时，禁止通过左键选择同类型元素"),
        {settingsText("快速选择")},
        QStringLiteral("drawing/quick_selection_disabled_tools"),
        std::move(payload),
    };
}

SettingsItemDefinition drawingDeleteTextAfterCursorItem() {
    return switchItem(QStringLiteral("drawing.delete-text-after-cursor"), "删除光标后的文字",
                      "编辑文字时，按 Delete 键删除选中的文字或光标后的字符",
                      QStringLiteral("drawing/delete_text_after_cursor"),
                      SettingsSwitchBinding::DrawingDeleteTextAfterCursor);
}

SettingsItemDefinition drawingRememberLastUsedToolItem() {
    return switchItem(QStringLiteral("drawing.remember-last-used-tool"), "记住上次使用的工具",
                      "开始新的截图会话时，自动启用上次使用的标注工具，而不是移动工具",
                      QStringLiteral("drawing/remember_last_used_tool"),
                      SettingsSwitchBinding::DrawingRememberLastUsedTool,
                      {settingsText("上次使用的工具")});
}

SettingsItemDefinition drawingAlwaysShowFirstToolbarGroupButtonItem() {
    return switchItem(QStringLiteral("drawing.always-show-first-toolbar-group-button"),
                      "保持显示分组主按钮",
                      "分组主按钮显示当前工具的图标和工具提示。分组内没有选中的工具时，主按钮显示弹"
                      "出面板中的第一项。",
                      QStringLiteral("drawing/always_show_first_toolbar_group_button"),
                      SettingsSwitchBinding::DrawingAlwaysShowFirstToolbarGroupButton,
                      {settingsText("上次使用的工具")});
}

QVector<SettingsItemDefinition> screenRecordingAnimationItems() {
    return {switchItem(QStringLiteral("screen-recording.loop-animated-images"), "循环播放动图",
                       "循环播放保存的 GIF、APNG 和 WebP 录制文件",
                       QStringLiteral("screen_recording/loop_animated_images"),
                       SettingsSwitchBinding::LoopAnimatedImages)};
}
SettingsItemDefinition fullscreenShortcutSuppressionItem() {
    return switchItem(QStringLiteral("global-hotkeys.disable-on-focused-fullscreen-window"),
                      "焦点窗口全屏时自动禁用",
                      "当前焦点窗口符合筛选条件且占据整个显示器时，暂停所选的输入功能",
                      QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window"),
                      SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen);
}

SettingsItemDefinition fullscreenWindowFilterItem() {
    return fixedSelectItem(QStringLiteral("global-hotkeys.window-filter-type"), "窗口筛选类型",
                           "选择哪些全屏窗口会触发自动禁用",
                           QStringLiteral("global_shortcuts/fullscreen_window_filter"),
                           SettingsSelectBinding::FullscreenWindowFilter,
                           {{QStringLiteral("all_windows"), settingsText("所有窗口")},
                            {QStringLiteral("game_windows"), settingsText("游戏窗口")}});
}

#ifndef Q_OS_MACOS
#endif
SettingsItemDefinition autoStartItem() {
    if (app::distribution::isStoreManaged())
        return switchItem(QStringLiteral("system.auto-start-at-boot"), "登录时启动",
                          "登录时在后台启动 Snow Shot", QStringLiteral("system/auto_start_at_boot"),
                          SettingsSwitchBinding::AutoStartAtBoot);
    return switchItem(QStringLiteral("system.auto-start-at-boot"), "开机时自动启动",
                      "Windows 启动时在后台启动 Snow Shot",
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
    const QString scopeName = screenshotShortcut ? QStringLiteral("screenshot")
                              : drawingShortcut  ? QStringLiteral("drawing")
                                                 : QStringLiteral("screen-recording");
    const QString configurationPrefix = screenshotShortcut ? QStringLiteral("screenshot_shortcuts/")
                                        : drawingShortcut
                                            ? QStringLiteral("drawing_shortcuts/")
                                            : QStringLiteral("screen_recording_shortcuts/");
    return {
        QStringLiteral("%1-shortcut.%2").arg(scopeName, shortcutId),
        settingsText(title),
        screenshotShortcut ? settingsText("为此截图操作设置最多两个快捷键")
        : drawingShortcut  ? settingsText("为此截图标注工具设置最多两个快捷键")
                           : settingsText("为此屏幕录制操作设置最多两个快捷键"),
        {settingsText(screenshotShortcut ? "截图快捷键"
                      : drawingShortcut  ? "标注快捷键"
                                         : "屏幕录制快捷键")},
        configurationPrefix + shortcutId,
        SettingsLocalShortcutDefinition{shortcutId, std::move(iconFactory), scope},
    };
}

QVector<SettingsItemDefinition> screenshotShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("move_tool"),
                          "编辑选区", []() { return custom_outlined_icons::ToolMove(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("move_cursor_up"),
                          "向上移动光标", []() { return outlined_icons::ArrowUp(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_cursor_down"), "向下移动光标",
                          []() { return outlined_icons::ArrowDown(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_cursor_left"), "向左移动光标",
                          []() { return outlined_icons::ArrowLeft(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_cursor_right"), "向右移动光标",
                          []() { return outlined_icons::ArrowRight(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("move_entire_selection"), "移动整个选区",
                          []() { return custom_outlined_icons::ToolMove(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("keep_selection_width_and_height_consistent"),
                          "保持选区宽高一致", []() { return outlined_icons::Control(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("selection_aspect_ratio_snap"), "选区宽高比吸附",
                          []() { return outlined_icons::Control(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("switch_selection_between_window_and_window_sub_element"),
                          "选择窗口/窗口子元素", []() { return outlined_icons::Function(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("next_selection_type"), "下一种选区类型",
                          []() { return outlined_icons::Swap(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("previous_selection_type"), "上一种选区类型",
                          []() { return outlined_icons::Swap(); }),
        localShortcutItem(
            SettingsLocalShortcutScope::Screenshot, QStringLiteral("duplicate_latest_region"),
            "在鼠标指针处复制最近添加的区域", []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("add_screenshot_region"), "添加截图区域",
                          []() { return custom_outlined_icons::ScreenshotRegionAdd(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("subtract_screenshot_region"), "减去截图区域",
                          []() { return custom_outlined_icons::ScreenshotRegionReduce(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("toggle_cursor_visibility"), "切换鼠标指针显示",
                          []() { return custom_outlined_icons::RecordingCursor(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("recapture"),
                          "重新截图", []() { return custom_outlined_icons::RefreshCapture(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("copy_color"),
                          "复制颜色", []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("toggle_coordinate_mode"), "切换全局/相对坐标",
                          []() { return outlined_icons::Swap(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("toggle_guides"),
                          "切换辅助线", []() { return outlined_icons::Swap(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("video_recording"),
                          "屏幕录制", []() { return custom_outlined_icons::RecordScreen(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("scrolling_screenshot"), "滚动截图",
                          []() { return custom_outlined_icons::ScrollingScreenshot(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("quick_save"),
                          "快速保存", []() { return custom_outlined_icons::QuickSave(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("print"), "打印",
                          []() { return outlined_icons::Printer(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("save_as_file"),
                          "保存为文件", []() { return custom_outlined_icons::Save(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("cancel_screenshot"), "取消截图",
                          []() { return outlined_icons::Close(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("copy_to_clipboard"), "复制到剪贴板",
                          []() { return outlined_icons::Copy(); }),
    };
}

#if SNOW_SHOT_ENABLE_QR_RECOGNITION
QVector<SettingsItemDefinition> screenshotOtherShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::Screenshot,
                          QStringLiteral("qr_code_recognition"), "条码识别",
                          []() { return outlined_icons::Qrcode(); }),
    };
}
#endif

QVector<SettingsItemDefinition> drawingShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("select"), "选择",
                          []() { return custom_outlined_icons::ToolSelect(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("shape"), "图形",
                          []() { return custom_outlined_icons::ToolRectangle(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("speech_bubble"),
                          "对话气泡", []() { return custom_outlined_icons::ToolSpeechBubble(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("arrow"), "箭头",
                          []() { return custom_outlined_icons::ToolArrow(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("distance"),
                          "距离标注", []() { return custom_outlined_icons::DistanceAnnotation(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("bracket"),
                          "符号标注", []() { return custom_outlined_icons::BracketAnnotation(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("angle"), "角度标注",
                          []() { return custom_outlined_icons::AngleAnnotation(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("line"), "直线",
                          []() { return custom_outlined_icons::ToolLine(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("brush"), "画笔",
                          []() { return custom_outlined_icons::ToolFreeDraw(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("highlight"), "高亮",
                          []() { return custom_outlined_icons::ToolHighlight(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("magnifier"),
                          "放大镜", []() { return custom_outlined_icons::ToolMagnifier(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("spotlight"),
                          "聚光灯", []() { return custom_outlined_icons::ToolSpotlight(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("text"), "文本",
                          []() { return custom_outlined_icons::ToolText(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("serial_number"),
                          "序号", []() { return custom_outlined_icons::ToolSerialNumber(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("filter"), "马赛克",
                          []() { return custom_outlined_icons::ToolFilter(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("eraser"), "橡皮擦",
                          []() { return custom_outlined_icons::ToolEraser(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("reset_canvas"),
                          "重置画布", []() { return outlined_icons::Reload(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing, QStringLiteral("watermark"), "水印",
                          []() { return custom_outlined_icons::ToolWatermark(); }),
        localShortcutItem(SettingsLocalShortcutScope::Drawing,
                          shortcuts::kCycleAnnotationToolOptions, "循环切换标注工具选项",
                          []() { return outlined_icons::Reload(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("undo"), "撤销",
                          []() { return outlined_icons::Undo(); }),
        localShortcutItem(SettingsLocalShortcutScope::Screenshot, QStringLiteral("redo"), "重做",
                          []() { return outlined_icons::Redo(); }),
    };
}

QVector<SettingsItemDefinition> screenRecordingShortcutItems() {
    return {
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording, QStringLiteral("export"),
                          "导出录制内容", []() { return outlined_icons::Export(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("toggle_recording"), "开始/暂停/继续屏幕录制",
                          []() { return outlined_icons::Pause(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("copy_to_clipboard"), "复制录制内容",
                          []() { return outlined_icons::Copy(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("end_recording"), "关闭录制窗口",
                          []() { return outlined_icons::Close(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("previous_recording_area"), "上一个录制区域",
                          []() { return outlined_icons::Left(); }),
        localShortcutItem(SettingsLocalShortcutScope::ScreenRecording,
                          QStringLiteral("next_recording_area"), "下一个录制区域",
                          []() { return outlined_icons::Right(); }),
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
        settingsText("存储状态"),
        settingsText("整个应用的存储用量明细、位置、模式和最近错误"),
        {settingsText("磁盘用量"), settingsText("存储位置"), settingsText("存储错误")},
        {},
        SettingsCustomDefinition{},
    };
}

SettingsItemDefinition exportLogsItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ExportLogs;
    payload.buttonText = settingsText("复制");
    payload.iconFactory = []() { return outlined_icons::Copy(); };
    payload.successMessage = settingsText("日志压缩包已复制到剪贴板");
    return {
        QStringLiteral("storage.export-logs"),
        settingsText("导出日志"),
        settingsText("将所有日志和崩溃报告打包为 ZIP 压缩包并复制到剪贴板"),
        {settingsText("诊断"), settingsText("崩溃报告")},
        {},
        payload,
    };
}

SettingsItemDefinition clearRecordingTempItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ClearRecordingTemp;
    payload.buttonText = settingsText("删除");
    payload.iconFactory = []() { return outlined_icons::IconDelete(); };
    payload.confirmation = {
        settingsText("删除屏幕录制临时文件？"),
        settingsText("已完成或中断的屏幕录制留下的工作文件将被删除"),
        settingsText("删除文件"),
        settingsText("取消"),
    };
    return {
        QStringLiteral("storage.clear-recording-temp"),
        settingsText("删除屏幕录制临时文件"),
        settingsText("删除不再需要的屏幕录制遗留工作文件"),
        {settingsText("屏幕录制临时文件")},
        {},
        payload,
    };
}

SettingsItemDefinition exportConfigurationItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ExportConfiguration;
    payload.buttonText = settingsText("导出");
    payload.iconFactory = []() { return custom_outlined_icons::ExportConfiguration(); };
    payload.successMessage = settingsText("配置已导出到剪贴板");
    payload.exportOptions = {
        settingsText("画布样式配置"),
        settingsText("在配置归档中包含已保存的标注样式"),
        settingsText("取消"),
    };
    return {
        QStringLiteral("configuration.export"),
        settingsText("导出配置"),
        settingsText("将应用设置以 zip 归档形式复制到剪贴板"),
        {settingsText("导出设置"), settingsText("备份设置")},
        {},
        payload,
    };
}

SettingsItemDefinition importConfigurationItem() {
    SettingsActionDefinition payload;
    payload.binding = SettingsActionBinding::ImportConfiguration;
    payload.buttonText = settingsText("导入");
    payload.iconFactory = []() { return custom_outlined_icons::ImportConfiguration(); };
    payload.confirmation = {
        settingsText("导入配置？"),
        settingsText("当前所有应用设置都将被压缩包中的值替换。部分更改将在应用重启后生效"),
        settingsText("导入"),
        settingsText("取消"),
    };
    payload.fileOpen = {
        settingsText("导入配置"),
        settingsText("Zip 压缩包 (*.zip);;所有文件 (*.*)"),
    };
    payload.successMessage = settingsText("配置已导入");
    return {
        QStringLiteral("configuration.import"),
        settingsText("导入配置"),
        settingsText("从配置压缩包恢复应用设置"),
        {settingsText("导入设置"), settingsText("恢复设置")},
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

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionBorderColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-border-color",
    .title = settingsText("选区边框颜色"),
    .description = settingsText("设置截图选区的边框颜色"),
    .key = u"screenshot_ui/selection_border_color",
    .binding = int(SettingsColorBinding::SelectionBorderColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionMaskColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-mask-color",
    .title = settingsText("选区遮罩颜色"),
    .description = settingsText("设置截图选区外区域的颜色和不透明度"),
    .key = u"screenshot_ui/selection_mask_color",
    .binding = int(SettingsColorBinding::SelectionMaskColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotCursorGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.cursor-guide-line-color",
    .title = settingsText("光标辅助线颜色"),
    .description = settingsText("启用辅助线时在鼠标指针处绘制虚线十字辅助线"),
    .key = u"screenshot_ui/cursor_guide_line_color",
    .binding = int(SettingsColorBinding::CursorGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionCenterGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-center-guide-line-color",
    .title = settingsText("选区中心辅助线颜色"),
    .description = settingsText("在截图选区中心绘制实线十字辅助线"),
    .key = u"screenshot_ui/selection_center_guide_line_color",
    .binding = int(SettingsColorBinding::SelectionCenterGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotSelectionGridGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.selection-grid-guide-line-color",
    .title = settingsText("选区网格辅助线颜色"),
    .description = settingsText("沿截图选区边缘绘制实线网格辅助线"),
    .key = u"screenshot_ui/selection_grid_guide_line_color",
    .binding = int(SettingsColorBinding::SelectionGridGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotMonitorCenterGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.monitor-center-guide-line-color",
    .title = settingsText("显示器中心辅助线颜色"),
    .description = settingsText("启用辅助线时在当前显示器中心绘制实线十字辅助线"),
    .key = u"screenshot_ui/monitor_center_guide_line_color",
    .binding = int(SettingsColorBinding::MonitorCenterGuideLineColor),
};

constexpr CatalogInlineItem catalogItemInterfaceScreenshotColorPickerCenterGuideLineColor{
    .kind = CatalogItemKind::Color,
    .id = u"interface.screenshot.color-picker-center-guide-line-color",
    .title = settingsText("颜色拾取器中心辅助线颜色"),
    .description = settingsText("在取样中心像素周围绘制四段辅助线"),
    .key = u"screenshot_ui/color_picker_center_guide_line_color",
    .binding = int(SettingsColorBinding::ColorPickerCenterGuideLineColor),
};

#if defined(Q_OS_MACOS)
constexpr CatalogInlineItem catalogItemScreenRecording{
    .kind = CatalogItemKind::Custom,
    .id = u"screen-recording",
    .title = settingsText("屏幕与系统音频录制"),
    .description = settingsText("截取屏幕，以及录制屏幕和系统音频"),
    .key = {},
    .binding = int(SettingsCustomRenderer::PermissionScreenRecording),
};

#endif
#if defined(Q_OS_MACOS)
constexpr CatalogInlineItem catalogItemAccessibility{
    .kind = CatalogItemKind::Custom,
    .id = u"accessibility",
    .title = settingsText("辅助功能"),
    .description = settingsText("在智能选择中单独选择窗口元素"),
    .key = {},
    .binding = int(SettingsCustomRenderer::PermissionAccessibility),
};

#endif
#if defined(Q_OS_MACOS)
constexpr CatalogInlineItem catalogItemMicrophone{
    .kind = CatalogItemKind::Custom,
    .id = u"microphone",
    .title = settingsText("麦克风"),
    .description = settingsText("可选。启用录制麦克风音频时，用于录制麦克风声音"),
    .key = {},
    .binding = int(SettingsCustomRenderer::PermissionMicrophone),
};

#endif
constexpr CatalogItemFactory catalogPageGlobalHotkeysSectionScreenshotItems[] = {
    {screenshotItem},
    {screenshotScrollingItem},
    {screenshotCopyItem},
    {screenshotSaveItem},
    {screenshotQuickSaveItem},
    {screenshotFullScreenItem},
    {screenshotFocusedWindowItem},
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
        .title = settingsText("截图"),
        .description = settingsText("截图快捷键和操作"),
        .reset = SettingsSectionReset::ScreenshotShortcuts,
        .items = catalogPageGlobalHotkeysSectionScreenshotItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screen-recording",
        .title = settingsText("屏幕录制"),
        .description = settingsText("屏幕录制快捷键和操作"),
        .reset = SettingsSectionReset::None,
        .items = catalogPageGlobalHotkeysSectionScreenRecordingItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"other",
        .title = settingsText("其它"),
        .description = settingsText("其它应用程序快捷键和操作"),
        .reset = SettingsSectionReset::OtherShortcuts,
        .items = catalogPageGlobalHotkeysSectionOtherItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"global-hotkeys",
        .title = settingsText("自动禁用"),
        .description = settingsText("全屏输入设置"),
        .reset = SettingsSectionReset::GlobalShortcuts,
        .items = catalogPageGlobalHotkeysSectionGlobalHotkeysItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogItemFactory catalogPageGeneralSectionSystemGeneralItems[] = {
    {autoStartItem},
};

constexpr CatalogSectionRecord catalogPageGeneralSections[] = {
    {
        .id = u"system-general",
        .title = settingsText("启动"),
        .description = settingsText("常规系统集成设置"),
        .reset = SettingsSectionReset::SystemGeneral,
        .items = catalogPageGeneralSectionSystemGeneralItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr TranslatableText catalogPageGeneralAliases[] = {
    settingsText("系统设置"),
    settingsText("开机自启"),
};

constexpr CatalogItemFactory catalogPageGeneralAppearanceSectionGeneralItems[] = {
    {themeItem},
    {themePrimaryColorItem},
};

constexpr CatalogSectionRecord catalogPageGeneralAppearanceSections[] = {
    {
        .id = u"general",
        .title = settingsText("主题配置"),
        .description = settingsText("主题与主色"),
        .reset = SettingsSectionReset::GeneralSettings,
        .items = catalogPageGeneralAppearanceSectionGeneralItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"skin",
        .title = settingsText("皮肤"),
        .description = settingsText("自定义主界面、工具栏和自定义托盘菜单"),
        .reset = SettingsSectionReset::Skin,
        .items = {},
        .factory = skinItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr TranslatableText catalogPageGeneralAppearanceAliases[] = {
    settingsText("界面设置"),
    settingsText("外观"),
};

constexpr CatalogItemFactory catalogPageScreenshotsSectionScreenshotSettingsItems[] = {
    {smartSelectionItem},
    {selectionResizeModeItem},
    {quickSelectionModificationItem},
    {hiDpiImageScalingItem},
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
        .title = settingsText("操作方式"),
        .description = settingsText("截图选择行为"),
        .reset = SettingsSectionReset::ScreenshotSettings,
        .items = catalogPageScreenshotsSectionScreenshotSettingsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"interface-screenshot",
        .title = settingsText("截图界面"),
        .description = settingsText("截图界面和视觉辅助设置"),
        .reset = SettingsSectionReset::ScreenshotInterfaceSettings,
        .items = catalogPageScreenshotsSectionInterfaceScreenshotItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screenshot-action-toolbar",
        .title = settingsText("操作工具栏"),
        .description = settingsText("自定义截图操作工具栏"),
        .reset = SettingsSectionReset::ScreenshotActionToolbar,
        .items = catalogPageScreenshotsSectionScreenshotActionToolbarItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"drawing-settings",
        .title = settingsText("标注工具"),
        .description = settingsText("配置标注工具和截图标注工具栏"),
        .reset = SettingsSectionReset::DrawingQuickSelection,
        .items = catalogPageScreenshotsSectionDrawingSettingsItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"drawing",
        .title = settingsText("标注工具栏"),
        .description = settingsText("配置标注工具和截图标注工具栏"),
        .reset = SettingsSectionReset::DrawingToolbar,
        .items = catalogPageScreenshotsSectionDrawingItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screenshot-capture",
        .title = settingsText("捕获内容"),
        .description = settingsText("在截图中包含鼠标指针和截图控件"),
        .reset = SettingsSectionReset::ScreenshotCaptureBehavior,
        .items = catalogPageScreenshotsSectionScreenshotCaptureItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
#if !defined(Q_OS_MACOS)
    {
        .id = u"capture-compatibility",
        .title = settingsText("高级捕获选项"),
        .description = settingsText("捕获接口、窗口检测与色彩兼容性"),
        .reset = SettingsSectionReset::ScreenshotCaptureCompatibility,
        .items = catalogPageScreenshotsSectionCaptureCompatibilityItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
#endif
};

constexpr CatalogRelatedLinkRecord catalogPageScreenshotsLinks[] = {
    {settingsText("图像导出"), u"files-history", u"screenshots", {}},
    {settingsText("截图快捷键"), u"shortcuts-mouse", u"screenshot-shortcuts", {}},
};

constexpr TranslatableText catalogPageScreenshotsAliases[] = {
    settingsText("功能设置"),
    settingsText("屏幕截图"),
    settingsText("截图与标注"),
};

constexpr CatalogItemFactory catalogPageScreenRecordingSectionScreenRecordingActionToolbarItems[] =
    {
        {recordingToolbarEditorItem},
};

constexpr CatalogSectionRecord catalogPageScreenRecordingSections[] = {
    {
        .id = u"animated-images",
        .title = settingsText("动图"),
        .description = settingsText("GIF、APNG 和 WebP 循环播放"),
        .reset = SettingsSectionReset::ScreenRecordingAnimation,
        .items = {},
        .factory = screenRecordingAnimationItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screen-recording-action-toolbar",
        .title = settingsText("操作工具栏"),
        .description = settingsText("自定义屏幕录制操作工具栏"),
        .reset = SettingsSectionReset::ScreenRecordingActionToolbar,
        .items = catalogPageScreenRecordingSectionScreenRecordingActionToolbarItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord catalogPageScreenRecordingLinks[] = {
    {settingsText("视频导出"), u"files-history", u"screen-recording-output", {}},
    {settingsText("屏幕录制快捷键"), u"shortcuts-mouse", u"screen-recording-shortcuts", {}},
};

constexpr TranslatableText catalogPageScreenRecordingAliases[] = {
    settingsText("GIF"),
    settingsText("录制视频"),
};

constexpr CatalogSectionRecord catalogPageShortcutsMouseSections[] = {
    {
        .id = u"screenshot-shortcuts",
        .title = settingsText("截图"),
        .description = settingsText("截图工具和鼠标指针移动的快捷键"),
        .reset = SettingsSectionReset::ScreenshotEditorShortcuts,
        .items = {},
        .factory = screenshotShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
    {
        .id = u"drawing-shortcuts",
        .title = settingsText("标注"),
        .description = settingsText("标注工具快捷键"),
        .reset = SettingsSectionReset::DrawingShortcuts,
        .items = {},
        .factory = drawingShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
    {
        .id = u"screen-recording-shortcuts",
        .title = settingsText("屏幕录制"),
        .description = settingsText("屏幕录制控制快捷键"),
        .reset = SettingsSectionReset::ScreenRecordingShortcuts,
        .items = {},
        .factory = screenRecordingShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    {
        .id = u"other-shortcuts",
        .title = settingsText("图像识别"),
        .description = settingsText("图像识别工具的快捷键"),
        .reset = SettingsSectionReset::ScreenshotOtherShortcuts,
        .items = {},
        .factory = screenshotOtherShortcutItems,
        .layout = SettingsSectionItemLayout::TwoColumnGrid,
        .collapsed = false,
    },
#endif
};

constexpr CatalogRelatedLinkRecord globalShortcutsLink{
    settingsText("全局快捷键"), u"global-hotkeys", {}, {}};
constexpr CatalogRelatedLinkRecord catalogPageShortcutsMouseLinks[] = {
    globalShortcutsLink,
};

constexpr TranslatableText catalogPageShortcutsMouseAliases[] = {
    settingsText("应用快捷键"),
    settingsText("键盘快捷键"),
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
        .title = settingsText("托盘"),
        .description = settingsText("系统托盘图标与外观"),
        .reset = SettingsSectionReset::Tray,
        .items = catalogPageDesktopToolsSectionTrayItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr CatalogRelatedLinkRecord catalogPageDesktopToolsLinks[] = {
    {settingsText("主题与皮肤"), u"general-appearance", {}, {}},
};

constexpr CatalogItemFactory catalogPageFilesHistorySectionStorageStatusItems[] = {
    {exportConfigurationItem}, {importConfigurationItem}, {storageStatusItem},
    {exportLogsItem},          {clearRecordingTempItem},
};

constexpr CatalogSectionRecord catalogPageFilesHistorySections[] = {
    {
        .id = u"screenshots",
        .title = settingsText("图像导出"),
        .description = settingsText("截图的图像导出设置"),
        .reset = SettingsSectionReset::ScreenshotOutput,
        .items = {},
        .factory = screenshotOutputItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"export-tasks",
        .title = settingsText("导出任务"),
        .description = settingsText("选择图像导出成功后执行的任务"),
        .reset = SettingsSectionReset::ExportTasks,
        .items = {},
        .factory = exportTaskItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"screen-recording-output",
        .title = settingsText("视频导出"),
        .description = settingsText("录制输出位置和文件名设置"),
        .reset = SettingsSectionReset::ScreenRecordingOutput,
        .items = {},
        .factory = videoOutputItems,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
    {
        .id = u"storage-status",
        .title = settingsText("数据存储"),
        .description = settingsText("整个应用的存储用量、位置、模式、错误与清理"),
        .reset = SettingsSectionReset::None,
        .items = catalogPageFilesHistorySectionStorageStatusItems,
        .factory = nullptr,
        .layout = SettingsSectionItemLayout::VerticalList,
        .collapsed = false,
    },
};

constexpr TranslatableText catalogPageFilesHistoryAliases[] = {
    settingsText("存储与隐私"),
    settingsText("保存位置"),
    settingsText("导出"),
    settingsText("备份"),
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
        .title = settingsText("应用权限"),
        .description = settingsText("权限状态与授权"),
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
        .title = settingsText("全局快捷键"),
        .description = settingsText("全局快捷键页面"),
        .sections = catalogPageGlobalHotkeysSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = {},
    },
    {
        .id = u"general",
        .route = u"/settings/general",
        .title = settingsText("常规"),
        .description = settingsText("启动与系统集成"),
        .sections = catalogPageGeneralSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = catalogPageGeneralAliases,
    },
    {
        .id = u"general-appearance",
        .route = u"/settings/general-appearance",
        .title = settingsText("外观"),
        .description = settingsText("主题、皮肤与工具栏布局"),
        .sections = catalogPageGeneralAppearanceSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = catalogPageGeneralAppearanceAliases,
    },
    {
        .id = u"screenshots",
        .route = u"/settings/screenshots",
        .title = settingsText("截图"),
        .description = settingsText("选区、截图辅助线与标注工具"),
        .sections = catalogPageScreenshotsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageScreenshotsLinks,
        .aliases = catalogPageScreenshotsAliases,
    },
    {
        .id = u"screen-recording",
        .route = u"/settings/screen-recording",
        .title = settingsText("屏幕录制"),
        .description = settingsText("视频、音频与动图录制偏好"),
        .sections = catalogPageScreenRecordingSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageScreenRecordingLinks,
        .aliases = catalogPageScreenRecordingAliases,
    },
    {
        .id = u"shortcuts-mouse",
        .route = u"/settings/shortcuts-mouse",
        .title = settingsText("应用快捷键"),
        .description = settingsText("Snow Shot 工具内使用的键盘快捷键"),
        .sections = catalogPageShortcutsMouseSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageShortcutsMouseLinks,
        .aliases = catalogPageShortcutsMouseAliases,
    },
    {
        .id = u"desktop-tools",
        .route = u"/settings/desktop-tools",
        .title = settingsText("托盘和辅助工具"),
        .description = settingsText("在桌面快速使用截图工具"),
        .sections = catalogPageDesktopToolsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = catalogPageDesktopToolsLinks,
        .aliases = {},
    },
    {
        .id = u"files-history",
        .route = u"/settings/files-history",
        .title = settingsText("导出与存储"),
        .description = settingsText("保存位置、剪贴板行为与清理"),
        .sections = catalogPageFilesHistorySections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = catalogPageFilesHistoryAliases,
    },
#if defined(Q_OS_MACOS)
    {
        .id = u"app-permissions",
        .route = u"/settings/appPermissions",
        .title = settingsText("应用权限"),
        .description = settingsText("管理 Snow Shot 的 macOS 权限"),
        .sections = catalogPageAppPermissionsSections,
        .kind = SettingsPageKind::GeneratedSettings,
        .links = {},
        .aliases = {},
    },
#endif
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
    settingsGroup.title = settingsText("设置");
    settingsGroup.iconFactory = []() { return outlined_icons::Setting(); };
    settingsGroup.pages = {
        {QStringLiteral("nav.general"), QStringLiteral("general"),
         []() { return outlined_icons::Setting(); }},
        {QStringLiteral("nav.general-appearance"), QStringLiteral("general-appearance"),
         []() { return outlined_icons::Control(); }},
        {QStringLiteral("nav.screenshots"), QStringLiteral("screenshots"),
         []() { return outlined_icons::Function(); }},
        {QStringLiteral("nav.screen-recording"), QStringLiteral("screen-recording"),
         []() { return custom_outlined_icons::RecordScreen(); }},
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
    return {globalShortcuts, settingsGroup};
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
        {QStringLiteral("tray.show-main-window"), settingsText("显示主界面"),
         SettingsTrayMenuOptionKind::ShowMainWindow, GlobalShortcutAction::Screenshot,
         []() { return custom_outlined_icons::Window(); }},
        {QStringLiteral("tray.restart-app"), settingsText("重启应用"),
         SettingsTrayMenuOptionKind::RestartApp, GlobalShortcutAction::Screenshot,
         []() { return custom_outlined_icons::Restart(); }},
        {QStringLiteral("tray.exit"), settingsText("退出"), SettingsTrayMenuOptionKind::Exit,
         GlobalShortcutAction::Screenshot, []() { return custom_outlined_icons::Exit(); }},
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
        return SettingsTrayMenuOptionDefinition{id,
                                                {title},
                                                SettingsTrayMenuOptionKind::QuickAction,
                                                action,
                                                std::move(iconFactory),
                                                checkable};
    };

    manifest.groups = {
        {QStringLiteral("screenshot"),
         {quick(QStringLiteral("quick.screenshot"), "截图", GlobalShortcutAction::Screenshot,
                []() { return custom_twotone_icons::ScreenshotFeature(); }),
          quick(QStringLiteral("quick.screenshot-scrolling"), "滚动截图",
                GlobalShortcutAction::ScreenshotScrolling,
                []() { return custom_outlined_icons::ScrollingScreenshot(); }),
          quick(QStringLiteral("quick.screenshot-copy"), "复制到剪贴板",
                GlobalShortcutAction::ScreenshotCopy,
                []() { return custom_outlined_icons::ScreenshotCopy(); }),
          quick(QStringLiteral("quick.screenshot-save"), "保存为文件",
                GlobalShortcutAction::ScreenshotSave,
                []() { return custom_outlined_icons::Save(); }),
          quick(QStringLiteral("quick.screenshot-quick-save"), "快速保存",
                GlobalShortcutAction::ScreenshotQuickSave,
                []() { return custom_outlined_icons::QuickSave(); }),
          quick(QStringLiteral("quick.screenshot-full-screen"), "当前显示器",
                GlobalShortcutAction::ScreenshotFullScreen,
                []() { return custom_outlined_icons::ScreenshotFullScreen(); }),
          quick(QStringLiteral("quick.screenshot-focused-window"), "焦点窗口",
                GlobalShortcutAction::ScreenshotFocusedWindow,
                []() { return custom_outlined_icons::ScreenshotFocusedWindow(); })}},
        {QStringLiteral("screen-recording"),
         {quick(QStringLiteral("quick.screen-record"), "屏幕录制",
                GlobalShortcutAction::ScreenRecord,
                []() { return custom_outlined_icons::RecordScreen(); }),
          quick(QStringLiteral("quick.screen-record-copy"), "录制/复制视频",
                GlobalShortcutAction::ScreenRecordCopy,
                []() { return custom_outlined_icons::ScreenshotCopy(); }),
          quick(QStringLiteral("quick.open-screen-recording-folder"), "屏幕录制文件夹",
                GlobalShortcutAction::OpenScreenRecordingFolder,
                []() { return custom_outlined_icons::RecordingFolder(); })}},
        {QStringLiteral("other"),
         {quick(QStringLiteral("quick.global-canvas"), "全屏画布（开启/关闭鼠标穿透）",
                GlobalShortcutAction::GlobalCanvas,
                []() { return custom_outlined_icons::FullScreenCanvas(); }),
#ifdef Q_OS_WIN
          quick(QStringLiteral("quick.toggle-window-under-cursor-always-on-top"),
                "切换鼠标指针所在窗口的置顶状态",
                GlobalShortcutAction::ToggleWindowUnderCursorAlwaysOnTop,
                []() { return custom_outlined_icons::WindowUnderCursorAlwaysOnTop(); }),
#endif
          quick(
              QStringLiteral("quick.toggle-global-hotkeys"), "禁用全局快捷键",
              GlobalShortcutAction::ToggleGlobalShortcuts,
              []() { return custom_outlined_icons::Disabled(); }, true),
          quick(
              QStringLiteral("quick.toggle-disable-on-focused-fullscreen-window"),
              "全屏窗口自动禁用", GlobalShortcutAction::ToggleDisableOnFocusedFullscreenWindow,
              []() { return custom_outlined_icons::ScreenshotFullScreen(); }, true)}},
        {QStringLiteral("system"),
         {{QStringLiteral("tray.show-main-window"),
           {"显示主界面"},
           SettingsTrayMenuOptionKind::ShowMainWindow,
           GlobalShortcutAction::Screenshot,
           []() { return custom_outlined_icons::Window(); }},
          {QStringLiteral("tray.restart-app"),
           {"重启应用"},
           SettingsTrayMenuOptionKind::RestartApp,
           GlobalShortcutAction::Screenshot,
           []() { return custom_outlined_icons::Restart(); }},
          {QStringLiteral("tray.exit"),
           {"退出"},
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
                    case SettingsSwitchBinding::ScreenshotShowSaveResult:
                        expectedKey = QStringLiteral("screenshot/show_save_result");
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
                    case SettingsIntegerBinding::None:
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
                             : QStringLiteral("screen_recording_shortcuts/")) +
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
        {QStringLiteral("screenshot.capture-cursor"), {settingsText("鼠标指针")}},
        {QStringLiteral("system.auto-start-at-boot"),
         {settingsText("开机自启"), settingsText("登录时启动")}},
        {QStringLiteral("screenshot-output.image-save-directory"),
         {settingsText("保存位置"), settingsText("截图文件夹")}},
        {QStringLiteral("screen-recording-output.video-save-directory"),
         {settingsText("保存位置"), settingsText("录制文件夹")}},
        {QStringLiteral("screen-recording.animated-image-frame-rate"), {settingsText("GIF 帧率")}},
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
