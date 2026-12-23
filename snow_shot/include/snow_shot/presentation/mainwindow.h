#ifndef SNOW_SHOT_PRESENTATION_MAINWINDOW_H
#define SNOW_SHOT_PRESENTATION_MAINWINDOW_H

#include <QByteArray>
#include <QMainWindow>
#include <QStringList>
#include <optional>

#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/globalshortcuttypes.h"
#include "snow_shot/presentation/pinnedwindowbatchexport.h"
#include "snow_shot/presentation/windowgeometrymemory.h"

class QCloseEvent;
class QEvent;
class QResizeEvent;
class QWidget;
class SidebarWidget;
class ContentCardWidget;
class MainContentHeaderWidget;
class TitleBarWidget;
namespace snow_shot::presentation::styles {
struct ThemeColorScheme;
}
namespace snow_shot::presentation {
class MainWindowSkinWidget;
}
namespace snow_shot::presentation::settings {
class SettingsRegistry;
class SettingsRuntimeSession;
} // namespace snow_shot::presentation::settings

class MainWindow : public QMainWindow {
    Q_OBJECT

  public:
    MainWindow(const snow_shot::presentation::settings::SettingsRegistry& registry,
               snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession,
               QWidget* parent = nullptr);

    void showAndActivate();
    void showGeneralSettings();
    void showScreenshotSettings();
    void showSettingsLocation(const QString& pageId, const QString& sectionId = {});
    void showAbout();
    void showAppPermissions(const QString& permissionId = {});
    void showPinToScreenManagement();
    void trackPinnedBatchExport(QObject& session);

  signals:
    void aboutToShowAndActivate();
    void screenshotRequested();
    void quickActionRequested(snow_shot::presentation::GlobalShortcutAction action);
    void imageDragRequested(QObject* gesture, const QStringList& recordIds);
    void pinnedWindowBatchExportRequested(
        const snow_shot::presentation::PinnedWindowBatchExportRequest& request);

  protected:
    bool event(QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
#endif

  private:
    void buildUi();
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme);
    void syncSkinBackground();
    void applySkinAppearance();
    void syncTitleBarBottomShadowGeometry();
    void setupDwmShadow();
#ifdef Q_OS_MACOS
    void setupNativeTitleBar();
#endif
    TitleBarWidget* m_titleBar = nullptr;
    SidebarWidget* m_sidebar = nullptr;
    MainContentHeaderWidget* m_contentHeader = nullptr;
    ContentCardWidget* m_contentCard = nullptr;
    const snow_shot::presentation::settings::SettingsRegistry& m_settingsRegistry;
    snow_shot::presentation::settings::SettingsRuntimeSession& m_runtimeSession;
    QWidget* m_titleBarBottomShadow = nullptr;
    snow_shot::presentation::MainWindowSkinWidget* m_skinBackground = nullptr;
    QWidget* m_body = nullptr;
    QWidget* m_contentShell = nullptr;
    QWidget* m_contentArea = nullptr;
    // Member (not a QObject child) so the destructor still runs while QWidget is
    // alive and can persist visible-space geometry on shutdown delete.
    snow_shot::presentation::WindowGeometryMemory m_geometryMemory;
    bool m_isApplyingTheme = false;
};

#endif // SNOW_SHOT_PRESENTATION_MAINWINDOW_H
