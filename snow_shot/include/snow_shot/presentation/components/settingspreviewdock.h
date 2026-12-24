#ifndef SNOW_SHOT_PRESENTATION_COMPONENTS_SETTINGSPREVIEWDOCK_H
#define SNOW_SHOT_PRESENTATION_COMPONENTS_SETTINGSPREVIEWDOCK_H

#include "snow_shot/presentation/styles/themecolorscheme.h"

#include <QFrame>
#include <QString>

#include <memory>

namespace snow_shot::presentation::settings {
class SettingsRegistry;
class SettingsRuntimeSession;
} // namespace snow_shot::presentation::settings

class SettingsPreviewDock final : public QFrame {
    Q_OBJECT

  public:
    SettingsPreviewDock(
        const snow_shot::presentation::settings::SettingsRegistry& registry,
        snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession,
        QWidget* parent = nullptr);
    ~SettingsPreviewDock() override;

    void setPageId(const QString& pageId);
    [[nodiscard]] QString pageId() const;
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

  private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

#endif // SNOW_SHOT_PRESENTATION_COMPONENTS_SETTINGSPREVIEWDOCK_H
