#ifndef SNOW_SHOT_PRESENTATION_COMPONENTS_CONTENTCARDWIDGET_H
#define SNOW_SHOT_PRESENTATION_COMPONENTS_CONTENTCARDWIDGET_H

#include "snow_shot/presentation/pinnedwindowbatchexport.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/styles/themecolorscheme.h"

#include <QFrame>
#include <QPointer>
#include <QBrush>
#include <QStringList>

#include <memory>

class QEvent;
class QPaintEvent;
class QStackedWidget;
class SettingsPageWidget;
class QWidget;
namespace snow_shot::presentation::settings {
class SettingsRuntimeSession;
}

class ContentCardWidget final : public QFrame {
    Q_OBJECT

  public:
    ContentCardWidget(const snow_shot::presentation::settings::SettingsRegistry& registry,
                      snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession,
                      QWidget* parent = nullptr);
    ~ContentCardWidget() override;

    [[nodiscard]] QString currentRoute() const;
    [[nodiscard]] snow_shot::presentation::settings::SettingsLocation currentLocation() const;
    [[nodiscard]] QVector<snow_shot::presentation::settings::SettingsSectionSummary>
    currentSections() const;
    void setCurrentRoute(const QString& route);
    void activateSection(const QString& sectionId);
    void navigateTo(const snow_shot::presentation::settings::SettingsLocation& location);
    void showGeneralSettings();
    void showScreenshotSettings();
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme);
    void setSkinMaskOpacity(qreal opacity);
    void trackPinnedBatchExport(QObject& session);
    void retranslateUi();

  signals:
    void closeWindowRequested();
    void routeChanged(const QString& route);
    void sectionListChanged();
    void locationChanged(const snow_shot::presentation::settings::SettingsLocation& location);
    void screenshotRequested();
    void quickActionRequested(snow_shot::presentation::GlobalShortcutAction action);
    void imageDragRequested(QObject* gesture, const QStringList& recordIds);
    void pinnedWindowBatchExportRequested(
        const snow_shot::presentation::PinnedWindowBatchExportRequest& request);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

  private:
    QWidget*
    createPage(const snow_shot::presentation::settings::SettingsPageDefinition& definition);
    void destroyActivePage();
    void handleCommand(const snow_shot::presentation::settings::SettingsCommand& command);
    void updateBackgroundBrush();
    void updatePinnedBatchExportActions();

    const snow_shot::presentation::settings::SettingsRegistry& m_registry;
    snow_shot::presentation::settings::SettingsRuntimeSession& m_runtimeSession;
    QStackedWidget* m_stack = nullptr;
    QPointer<QWidget> m_activePage;
    QPointer<QObject> m_pinnedBatchExport;
    QString m_activePageId;
    snow_shot::presentation::settings::SettingsLocation m_currentLocation;
    snow_shot::presentation::styles::ThemeColorScheme m_colorScheme;
    QBrush m_backgroundBrush;
    qreal m_skinMaskOpacity = 1.0;
};

#endif // SNOW_SHOT_PRESENTATION_COMPONENTS_CONTENTCARDWIDGET_H
