#ifndef SNOW_SHOT_PRESENTATION_COMPONENTS_SECTIONHEADERWIDGET_H
#define SNOW_SHOT_PRESENTATION_COMPONENTS_SECTIONHEADERWIDGET_H

#include <QFrame>
#include <QString>

class QString;
class QWidget;
class QLabel;
class QEvent;
class QPaintEvent;
namespace adqt::widgets {
class AdButton;
class AdPopconfirm;
} // namespace adqt::widgets
namespace snow_shot::presentation::styles {
struct ThemeAliasMetricToken;
struct ThemeColorScheme;
} // namespace snow_shot::presentation::styles

class SectionHeaderWidget : public QFrame {
    Q_OBJECT

  public:
    enum class TrailingAction { None, Reset, Refresh };

    explicit SectionHeaderWidget(
        const QString& title, const snow_shot::presentation::styles::ThemeAliasMetricToken& metric,
        QWidget* parent = nullptr);
    void setTitle(const QString& title);
    void setDescription(const QString& description);
    void setTrailingAction(TrailingAction action);
    void setResetVisible(bool visible);
    void setResetEnabled(bool enabled);
    void setCollapsible(bool collapsible);
    void setExpanded(bool expanded);
    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme);

  signals:
    void resetRequested();
    void refreshRequested();
    void expandedChanged(bool expanded);

  protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

  private:
    void retranslateUi();
    void updateResetConfirmationText();

    QString m_title;
    QString m_description;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_descriptionLabel = nullptr;
    QFrame* m_marker = nullptr;
    adqt::widgets::AdButton* m_resetButton = nullptr;
    adqt::widgets::AdButton* m_expandButton = nullptr;
    adqt::widgets::AdPopconfirm* m_resetPopconfirm = nullptr;
    TrailingAction m_trailingAction = TrailingAction::Reset;
};

#endif // SNOW_SHOT_PRESENTATION_COMPONENTS_SECTIONHEADERWIDGET_H
