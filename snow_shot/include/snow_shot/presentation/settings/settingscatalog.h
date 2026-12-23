#ifndef SNOW_SHOT_PRESENTATION_SETTINGS_SETTINGSCATALOG_H
#define SNOW_SHOT_PRESENTATION_SETTINGS_SETTINGSCATALOG_H

#include "icon_core.h"
#include "snow_shot/presentation/globalshortcuttypes.h"
#include "snow_shot/presentation/translatabletext.h"

#include "snow_shot/storage/exporttasks.h"
#include <QMetaType>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QVariant>

#include <functional>
#include <optional>
#include <variant>

namespace snow_shot::presentation::settings {

struct SettingsLocation {
    QString pageId;
    QString sectionId;
    QString itemId;

    [[nodiscard]] bool isEmpty() const;
    friend bool operator==(const SettingsLocation& first, const SettingsLocation& second) {
        return first.pageId == second.pageId && first.sectionId == second.sectionId &&
               first.itemId == second.itemId;
    }
    friend bool operator!=(const SettingsLocation& first, const SettingsLocation& second) {
        return !(first == second);
    }
};

enum class SettingsCommandKind {
    CaptureScreenshot,
    ExecuteQuickAction,
    Navigate,
};

struct SettingsCommand {
    SettingsCommandKind kind = SettingsCommandKind::Navigate;
    SettingsLocation location;
    // The action to dispatch when kind is ExecuteQuickAction.  Keeping this on
    // the command lets the settings surface use the same dispatcher as a
    // global shortcut activation without introducing one signal per action.
    GlobalShortcutAction shortcutAction = GlobalShortcutAction::Screenshot;
};

struct SettingsOptionDefinition {
    QVariant value;
    TranslatableText label;
};

enum class SettingsSelectSource {
    Fixed,
    LanguageCatalog,
    FontFamilies,
};

enum class SettingsSelectBinding {
    Theme,
    Language,
    PinTextFont,
    ScreenshotApiMode,
    WindowElementApi,
    SmartSelection,
    SelectionTransitionAnimation,
    OcrFillStyle,
    OcrDefaultFormatting,
    OcrDefaultPunctuation,
    ColorPickerDisplayMode,
    ScreenshotOcrAction,
    PinMouseWheelZoomMode,
    PinTextSelectionOnRecognitionResults,
    PinDuplicateContentAction,
    PinImageScalingEffect,
    ScreenshotImageFormat,
    ScreenshotCompressionLevel,
    ScreenshotPdfPageSize,
    ScreenshotSaveAsFileDialog,
    ScreenshotSelectionResizeMode,
    ScreenshotHiDpiImageScaling,
    SkinDisplayMode,
    SkinPosition,
    ToolbarSkinPosition,
    TrayMenuSkinPosition,
    FullscreenWindowFilter,
};

struct SettingsSelectDefinition {
    SettingsSelectBinding binding = SettingsSelectBinding::Theme;
    SettingsSelectSource source = SettingsSelectSource::Fixed;
    QVector<SettingsOptionDefinition> options;
};

enum class SettingsSwitchBinding {
    ScreenshotAreaTypeHint,
    ShowGuidesByDefault,
    AdaptiveGuideColors,
    ShowEditSelectionToolbar,
    TrayEnabled,
    TrayUseSystemIconColor,
    ScreenshotQuickSelectionModification,
    ScreenshotCaptureUiInScrollingScreenshot,
    ScreenshotPlayShutterSoundOnExport,
    ScreenshotConfirmBeforeExitingViaShortcut,
    ScreenshotAutoRecognizeQrCode,
    ScreenshotRestoreOriginalScreenColors,
    ScreenshotCopyImageFileToClipboard,
    ScreenshotKeepAnnotationsEditableAfterPinningToScreen,
    ScreenshotShowSaveResult,
    SaveRecognitionResultAsImage,
    ShowOriginalImagePreview,
    ShowTextHighlighting,
    PinAutomaticTextRecognition,
    PinRectangularTextSelectionWhenDisplayed,
    PinQuickAnnotationForSelectedText,
    PinAutoResizeWindow,
    PinShowWindowButtons,
    PinShakeWindowToHideOthers,
    PinShowBorderByDefault,
    PinShowShadowByDefault,
    PinExitAnnotationModeBeforeClosing,
    PinConfirmBeforeClosingWindow,
    PinConfirmBeforeDestroyingWindow,
    LoopAnimatedImages,
    DisableShortcutsOnFocusedFullscreen,
    AutoStartAtBoot,
    DrawingAutomaticallySelectNewlyCreatedElements,
    DrawingDeleteTextAfterCursor,
    DrawingRememberLastUsedTool,
    DrawingSyncToolColors,
    DrawingAlwaysShowFirstToolbarGroupButton,
};

struct SettingsSwitchDefinition {
    SettingsSwitchBinding binding = SettingsSwitchBinding::AutoStartAtBoot;
};

enum class SettingsIntegerBinding {
    PinTextMaximumWidth,
    PinTextFontSize,
};

enum class SettingsMultiSelectBinding {
    DrawingAutomaticSelectionExcludedTools,
    DrawingQuickSelectionDisabledTools,
    ScreenshotShowCursor,
    ScreenshotShutterSoundNotification,
    PinIgnoredExportImageProcessing,
    FirstExportTask,
    LastExportTask = static_cast<int>(FirstExportTask) +
        static_cast<int>(storage::exportTaskRows.size()) - 1,
};

constexpr SettingsMultiSelectBinding exportTaskBinding(storage::ExportTrigger trigger) {
    return static_cast<SettingsMultiSelectBinding>(
        int(SettingsMultiSelectBinding::FirstExportTask) + int(trigger));
}

constexpr std::optional<storage::ExportTrigger>
exportTriggerForBinding(SettingsMultiSelectBinding binding) {
    const int index = int(binding) - int(SettingsMultiSelectBinding::FirstExportTask);
    if (index < 0 || index >= int(storage::exportTaskRows.size()))
        return std::nullopt;
    return static_cast<storage::ExportTrigger>(index);
}

struct SettingsMultiSelectDefinition {
    SettingsMultiSelectBinding binding =
        SettingsMultiSelectBinding::DrawingQuickSelectionDisabledTools;
    QVector<SettingsOptionDefinition> options;
    TranslatableText placeholder = {};
    bool fitPopupToContents = false;
};

struct SettingsIntegerDefinition {
    SettingsIntegerBinding binding = SettingsIntegerBinding::PinTextMaximumWidth;
    TranslatableText suffix;
};

enum class SettingsSliderBinding {
    ShortcutHintOpacity,
    ScreenshotImageQuality,
    SkinOpacity,
    SkinBlurLevel,
    SkinMaskOpacity,
    PinMouseWheelOpacityStep,
    PinMouseWheelZoomStep,
    PinBorderWidth,
};

struct SettingsSliderDefinition {
    SettingsSliderBinding binding = SettingsSliderBinding::ShortcutHintOpacity;
    TranslatableText suffix;
};

enum class SettingsColorBinding {
    PinTextColor,
    PinTextBackgroundColor,
    ThemePrimaryColor,
    SelectionBorderColor,
    SelectionMaskColor,
    CursorGuideLineColor,
    SelectionCenterGuideLineColor,
    SelectionGridGuideLineColor,
    MonitorCenterGuideLineColor,
    ColorPickerCenterGuideLineColor,
    PinBorderColor,
    PinBorderActiveColor,
    PinLockedBorderColor,
    PinShadowColor,
    PinShadowActiveColor,
    PinLockedShadowColor,
};

struct SettingsColorDefinition {
    SettingsColorBinding binding = SettingsColorBinding::SelectionMaskColor;
    bool alphaChannelEnabled = true;
};

enum class SettingsColorPaletteBinding {
    StrokeColors,
    FillColors,
    HighlightColors,
};

struct SettingsColorPaletteDefinition {
    SettingsColorPaletteBinding binding = SettingsColorPaletteBinding::StrokeColors;
    int colorCount = 5;
    TranslatableText buttonLabel;
};

enum class SettingsRadioBinding {
    TrayIcon,
    TrayDarkIcon,
};

struct SettingsRadioOptionDefinition {
    QVariant value;
    TranslatableText label;
    QString iconResource;
};

struct SettingsRadioDefinition {
    SettingsRadioBinding binding = SettingsRadioBinding::TrayIcon;
    QVector<SettingsRadioOptionDefinition> options;
};

enum class SettingsFilePathBinding {
    TrayCustomIcon,
    TrayDarkCustomIcon,
    SkinPath,
    ToolbarSkinPath,
    TrayMenuSkinPath,
};

struct SettingsFilePathDefinition {
    SettingsFilePathBinding binding = SettingsFilePathBinding::TrayCustomIcon;
    TranslatableText buttonText;
    TranslatableText dialogTitle;
    TranslatableText fileFilter;
};

enum class SettingsDirectoryPathBinding {
    ScreenshotImageDirectory,
    ScreenRecordingVideoDirectory,
};

struct SettingsDirectoryPathDefinition {
    SettingsDirectoryPathBinding binding = SettingsDirectoryPathBinding::ScreenshotImageDirectory;
    TranslatableText buttonText;
    TranslatableText dialogTitle;
};

enum class SettingsTextBinding {
    ScreenshotManualFilenameFormat,
    ScreenshotAutoFilenameFormat,
    ScreenRecordingVideoFilenameFormat,
};

struct SettingsTextDefinition {
    SettingsTextBinding binding = SettingsTextBinding::ScreenshotManualFilenameFormat;
};

struct SettingsShortcutActionDefinition {
    GlobalShortcutAction shortcutAction = GlobalShortcutAction::Screenshot;
    SettingsCommand command;
    std::function<adqt::icons::IconRef()> iconFactory;
    // Overrides the item title on tray menu entries when valid, so the tray can
    // keep a historical label while the settings page shows a longer one.
    TranslatableText trayLabel;
    // Marks the tray menu entry as checkable so it can mirror runtime state.
    bool trayCheckable = false;
    bool showInTrayMenu = true;
};

struct ShortcutToolPresentation {
    TranslatableText label;
    std::function<adqt::icons::IconRef()> iconFactory;

    [[nodiscard]] QString title() const;
};

enum class SettingsLocalShortcutScope {
    Screenshot,
    Drawing,
    PinToScreen,
    ScreenRecording,
};

struct SettingsLocalShortcutDefinition {
    QString shortcutId;
    std::function<adqt::icons::IconRef()> iconFactory;
    SettingsLocalShortcutScope scope = SettingsLocalShortcutScope::Drawing;
    int maximumShortcutCount = 2;
};

enum class SettingsActionBinding {
    ClearRecordingTemp,
    ExportLogs,
    ExportConfiguration,
    ImportConfiguration,
};

enum class SettingsActionAccent {
    Neutral,
    Danger,
};

struct SettingsConfirmationDefinition {
    TranslatableText title;
    TranslatableText message;
    TranslatableText acceptText;
    TranslatableText rejectText;
};

struct SettingsActionFileOpenDefinition {
    TranslatableText dialogTitle;
    TranslatableText fileFilter;
};

struct SettingsActionExportOptionsDefinition {
    TranslatableText styleFieldLabel;
    TranslatableText styleFieldDescription;
    TranslatableText rejectText;
};

struct SettingsActionDefinition {
    SettingsActionBinding binding = SettingsActionBinding::ExportLogs;
    TranslatableText buttonText;
    SettingsActionAccent accent = SettingsActionAccent::Neutral;
    std::function<adqt::icons::IconRef()> iconFactory;
    std::optional<SettingsConfirmationDefinition> confirmation;
    std::optional<SettingsActionFileOpenDefinition> fileOpen;
    std::optional<TranslatableText> successMessage;
    std::optional<SettingsActionExportOptionsDefinition> exportOptions;
};

enum class SettingsCustomRenderer {
    PermissionScreenRecording,
    PermissionAccessibility,
    PermissionMicrophone,
    StorageStatus,
    DrawingToolbarEditor,
    ScreenshotToolbarEditor,
    RecordingToolbarEditor,
    PinnedToolbarEditor,
};

struct SettingsCustomDefinition {
    SettingsCustomRenderer renderer = SettingsCustomRenderer::StorageStatus;
};

enum class SettingsTrayMenuOptionKind {
    QuickAction,
    ShowMainWindow,
    RestartApp,
    Exit,
    WindowGrouping,
};

struct SettingsTrayMenuOptionDefinition {
    QString id;
    TranslatableText label;
    SettingsTrayMenuOptionKind kind = SettingsTrayMenuOptionKind::QuickAction;
    GlobalShortcutAction shortcutAction = GlobalShortcutAction::Screenshot;
    std::function<adqt::icons::IconRef()> iconFactory;
    bool checkable = false;
};

struct SettingsTrayMenuGroupDefinition {
    QString id;
    QVector<SettingsTrayMenuOptionDefinition> options;
};

// A compact projection of the quick actions used by the always-on tray.  It
// intentionally contains no page/section/item hierarchy, so tray startup does
// not have to construct the complete settings registry.
struct TrayCommandManifest {
    QVector<SettingsTrayMenuGroupDefinition> groups;

    [[nodiscard]] QString shortcutActionTitle(GlobalShortcutAction action) const;
};

using SettingsItemPayload = std::variant<
    SettingsSelectDefinition, SettingsSwitchDefinition, SettingsIntegerDefinition,
    SettingsMultiSelectDefinition, SettingsSliderDefinition, SettingsColorDefinition,
    SettingsColorPaletteDefinition, SettingsRadioDefinition, SettingsFilePathDefinition,
    SettingsDirectoryPathDefinition, SettingsTextDefinition, SettingsShortcutActionDefinition,
    SettingsLocalShortcutDefinition, SettingsActionDefinition, SettingsCustomDefinition>;

struct SettingsItemDefinition {
    // Item IDs are globally stable within a registry. They are used as the
    // runtime state key, search identity, generated object-name suffix, and
    // persistence descriptor identity, so two pages must not reuse one.
    QString id;
    TranslatableText title;
    TranslatableText description;
    QVector<TranslatableText> aliases;
    QString configurationKey;
    SettingsItemPayload payload;
};

enum class SettingsSectionReset {
    None,
    ScreenshotShortcuts,
    OtherShortcuts,
    GlobalPinToScreenShortcuts,
    GeneralSettings,
    Skin,
    ScreenshotSettings,
    ScreenshotOutput,
    ExportTasks,
    ScreenshotInterfaceSettings,
    TextRecognitionInterfaceSettings,
    TextRecognitionBehavior,
    DrawingToolbar,
    DrawingQuickSelection,
    ScreenshotEditorShortcuts,
    ScreenshotOtherShortcuts,
    DrawingShortcuts,
    PinToScreenShortcuts,
    ScreenRecordingShortcuts,
    PinToScreen,
    PinToScreenBehavior,
    PinTextStyle,
    PinImageRendering,
    Tray,
    ScreenRecordingOutput,
    GlobalShortcuts,
    SystemGeneral,
    ScreenshotCapture,
    ScreenshotCaptureBehavior,
    ScreenshotCaptureCompatibility,
    ScreenRecordingAnimation,
    Language,
    PinToScreenToolbar,
    ScreenshotActionToolbar,
    ScreenRecordingActionToolbar,
};

enum class SettingsSectionItemLayout {
    VerticalList,
    TwoColumnGrid,
    DividedList,
};

struct SettingsSectionDefinition {
    QString id;
    TranslatableText title;
    TranslatableText searchDescription;
    SettingsSectionReset reset = SettingsSectionReset::None;
    QVector<SettingsItemDefinition> items;
    SettingsSectionItemLayout itemLayout = SettingsSectionItemLayout::VerticalList;
    bool collapsedByDefault = false;
};

enum class SettingsPageKind {
    GeneratedSettings,
    PinnedWindowManagement,
    About,
};

// Links share the canonical destination instead of duplicating controls or state.
struct SettingsRelatedLink {
    TranslatableText title;
    SettingsLocation location;
};

struct SettingsPageDefinition {
    QString id;
    QString route;
    TranslatableText title;
    TranslatableText description;
    QVector<SettingsSectionDefinition> sections;
    SettingsPageKind kind = SettingsPageKind::GeneratedSettings;
    QVector<SettingsRelatedLink> relatedLinks = {};
    QVector<TranslatableText> aliases = {};
};

struct SettingsNavigationPageDefinition {
    QString id;
    QString pageId;
    std::function<adqt::icons::IconRef()> iconFactory;
    // Optional concise sidebar label; search keeps the full page title.
    TranslatableText title = {};
};

struct SettingsNavigationGroupDefinition {
    QString id;
    TranslatableText title;
    std::function<adqt::icons::IconRef()> iconFactory;
    QVector<SettingsNavigationPageDefinition> pages;
};

using SettingsNavigationNode =
    std::variant<SettingsNavigationPageDefinition, SettingsNavigationGroupDefinition>;

struct SettingsSectionSummary {
    QString id;
    QString label;
};

class SettingsCatalog final {
  public:
    SettingsCatalog() = default;
    SettingsCatalog(QVector<SettingsPageDefinition> pages,
                    QVector<SettingsNavigationNode> navigation, SettingsLocation defaultLocation);

    [[nodiscard]] const QVector<SettingsPageDefinition>& pages() const;
    [[nodiscard]] const QVector<SettingsNavigationNode>& navigation() const;
    [[nodiscard]] const SettingsLocation& defaultLocation() const;
    [[nodiscard]] const SettingsPageDefinition* page(const QString& pageId) const;
    [[nodiscard]] const SettingsPageDefinition* pageForRoute(const QString& route) const;
    [[nodiscard]] const SettingsSectionDefinition* section(const QString& pageId,
                                                           const QString& sectionId) const;
    [[nodiscard]] const SettingsItemDefinition* item(const SettingsLocation& location) const;
    [[nodiscard]] const SettingsItemDefinition* itemForShortcut(GlobalShortcutAction action) const;
    [[nodiscard]] QString shortcutActionTitle(GlobalShortcutAction action) const;
    [[nodiscard]] std::optional<SettingsCommand>
    commandForShortcut(GlobalShortcutAction action) const;
    [[nodiscard]] QVector<SettingsTrayMenuGroupDefinition> trayMenuGroups() const;
    [[nodiscard]] SettingsLocation resolveLocation(const SettingsLocation& requested) const;
    [[nodiscard]] QVector<SettingsSectionSummary> sectionSummaries(const QString& pageId) const;
    [[nodiscard]] QStringList validationErrors() const;

  private:
    QVector<SettingsPageDefinition> m_pages;
    QVector<SettingsNavigationNode> m_navigation;
    SettingsLocation m_defaultLocation;
    QHash<QString, int> m_pageIndexById;
    QHash<QString, int> m_pageIndexByRoute;
    QHash<QString, int> m_sectionIndexByLocation;
    QHash<QString, int> m_itemIndexByLocation;
    QHash<int, QString> m_shortcutItemByAction;
};

[[nodiscard]] SettingsCatalog buildBuiltInSettingsCatalog();
[[nodiscard]] TrayCommandManifest buildBuiltInTrayCommandManifest();
[[nodiscard]] const TrayCommandManifest& builtInTrayCommandManifest();
[[nodiscard]] const ShortcutToolPresentation* builtInShortcutTool(GlobalShortcutAction action);
[[nodiscard]] QString generatedObjectName(const QString& prefix, const QString& stableId);

} // namespace snow_shot::presentation::settings

Q_DECLARE_METATYPE(snow_shot::presentation::settings::SettingsLocation)
Q_DECLARE_METATYPE(snow_shot::presentation::settings::SettingsCommand)
Q_DECLARE_METATYPE(snow_shot::presentation::settings::SettingsCommandKind)

#endif // SNOW_SHOT_PRESENTATION_SETTINGS_SETTINGSCATALOG_H
