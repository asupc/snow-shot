#ifndef SNOW_SHOT_PRESENTATION_COMPONENTS_SHORTCUTKEYROW_H
#define SNOW_SHOT_PRESENTATION_COMPONENTS_SHORTCUTKEYROW_H

#include "icon_core.h"
#include "snow_shot/presentation/globalshortcuttypes.h"
#include "snow_shot/presentation/components/actionrow.h"
#include "snow_shot/shortcuts/shortcutbinding.h"

#include <QString>
#include <QStringList>

#include <functional>

#include "snow_shot/presentation/styles/themecolorscheme.h"

class QWidget;
class InfoTooltipIcon;
class QLabel;
class QColor;
class QEvent;
class QPaintEvent;
class QObject;
namespace snow_shot::presentation::styles {
struct MainWindowComponentMetricToken;
struct ThemeAliasMetricToken;
} // namespace snow_shot::presentation::styles
struct ShortcutKeyRowConfig {
    using ConflictClearer =
        std::function<bool(const snow_shot::presentation::ShortcutConflictOwner&,
                           const snow_shot::shortcuts::ShortcutBinding&)>;

    enum class Presentation {
        ActionCard,
        CompactFormField,
    };

    enum class ValidationScope {
        GlobalShortcut,
        ScreenshotShortcut,
        DrawingShortcut,
        PinnedWindowShortcut,
        RecordingShortcut,
    };

    QString title;
    adqt::icons::IconRef iconRef;
    snow_shot::shortcuts::ShortcutBindingList shortcuts;
    snow_shot::presentation::GlobalShortcutRegistrationState registrationState;
    QString rowState;
    bool useStableBorder = false;
    int maxShortcutCount = 2;
    std::function<snow_shot::presentation::GlobalShortcutValidationResult(
        const snow_shot::shortcuts::ShortcutBinding&)>
        shortcutValidator;
    std::function<QString(const snow_shot::presentation::ShortcutConflictOwner&)> conflictTitle;
    ConflictClearer clearConflict;
    std::function<quint64()> suspendGlobalShortcuts;
    std::function<void(quint64)> resumeGlobalShortcuts;
    bool showRegistrationStatus = true;
    ValidationScope validationScope = ValidationScope::GlobalShortcut;
    bool allowModifierOnlyAlt = false;
    Presentation presentation = Presentation::ActionCard;
};

class ShortcutKeyRow : public ActionRow {
    Q_OBJECT

  public:
    explicit ShortcutKeyRow(
        const ShortcutKeyRowConfig& config,
        const snow_shot::presentation::styles::ThemeAliasMetricToken& metric,
        const snow_shot::presentation::styles::MainWindowComponentMetricToken& mainWindowMetric,
        QWidget* parent = nullptr);
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme) override;
    void setTitle(const QString& title);
    void retranslateUi();
    void
    setRegistrationState(const snow_shot::presentation::GlobalShortcutRegistrationState& state);
  signals:
    void shortcutsChanged(const snow_shot::shortcuts::ShortcutBindingList& shortcuts);

  protected:
    bool event(QEvent* event) override;

  private:
    void openShortcutConfigDialog();
    void syncRegistrationStatus();
    [[nodiscard]] QString registrationTooltipText(bool withLinks = false) const;
    void syncRegistrationConflictActions(InfoTooltipIcon& trigger);

    adqt::widgets::AdButton* m_shortcutButton = nullptr;
    snow_shot::presentation::GlobalShortcutRegistrationState m_registrationState;
    bool m_showRegistrationStatus = true;
    ShortcutKeyRowConfig::ValidationScope m_validationScope =
        ShortcutKeyRowConfig::ValidationScope::GlobalShortcut;
    bool m_allowModifierOnlyAlt = false;
    int m_maxShortcutCount = 2;
    std::function<snow_shot::presentation::GlobalShortcutValidationResult(
        const snow_shot::shortcuts::ShortcutBinding&)>
        m_shortcutValidator;
    std::function<QString(const snow_shot::presentation::ShortcutConflictOwner&)> m_conflictTitle;
    ShortcutKeyRowConfig::ConflictClearer m_clearConflict;
    std::function<quint64()> m_suspendGlobalShortcuts;
    std::function<void(quint64)> m_resumeGlobalShortcuts;
};

#endif // SNOW_SHOT_PRESENTATION_COMPONENTS_SHORTCUTKEYROW_H
