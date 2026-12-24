#include "snow_shot/presentation/components/maincontentheaderwidget.h"

#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/presentation/styles/opticslabtheme.h"

#include "widgets/button.h"
#include "widgets/tabs.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QPainter>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

MainContentHeaderWidget::MainContentHeaderWidget(
    const snow_shot::presentation::styles::ThemeAliasMetricToken& metric, QWidget* parent)
    : QFrame(parent), m_tabs(new adqt::widgets::AdTabs(this)) {
    setObjectName(QStringLiteral("mainContentHeader"));
    setFrameShape(QFrame::NoFrame);
    setAutoFillBackground(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setSpacing(0);

    m_routeLabel = new QLabel(this);
    m_routeLabel->setObjectName(QStringLiteral("headerPageRouteLabel"));
    m_routeLabel->setFont(snow_shot::presentation::styles::opticsMonoFont(11));

    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("headerPageTitle"));

    m_descriptionLabel = new QLabel(this);
    m_descriptionLabel->setObjectName(QStringLiteral("headerPageDescription"));

    m_previewToggleButton = new adqt::widgets::AdButton(this);
    m_previewToggleButton->setObjectName(QStringLiteral("previewDockToggleButton"));
    m_previewToggleButton->setButtonStyle(adqt::widgets::AdButton::ButtonStyle::Outline);
    m_previewToggleButton->setAccentRole(adqt::widgets::AdButton::AccentRole::Primary);
    m_previewToggleButton->setSizeClass(adqt::widgets::AdButton::SizeClass::Small);
    m_previewToggleButton->setCheckable(true);
    m_previewToggleButton->setChecked(true);

    auto* titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(metric.padding);
    titleRow->addWidget(m_titleLabel, 0, Qt::AlignVCenter);
    titleRow->addStretch(1);
    titleRow->addWidget(m_previewToggleButton, 0, Qt::AlignVCenter);

    rootLayout->addWidget(m_routeLabel, 0);
    rootLayout->addSpacing(2);
    rootLayout->addLayout(titleRow, 0);
    rootLayout->addWidget(m_descriptionLabel, 0);
    rootLayout->addSpacing(4);

    m_tabs->setObjectName(QStringLiteral("mainSectionTabs"));
    m_tabs->setType(adqt::widgets::AdTabs::Type::Line);
    m_tabs->setControlSize(adqt::widgets::AdTabs::ControlSize::Small);
    m_tabs->setTabPlacement(adqt::widgets::AdTabs::Placement::Top);
    m_tabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_tabs->hide();
    rootLayout->addWidget(m_tabs, 0);

    updateLayoutMargins(metric);
    retranslateUi();

    connect(m_tabs, &adqt::widgets::AdTabs::tabClicked, this,
            [this](const QString& sectionId) { emit sectionRequested(sectionId); });
    connect(m_previewToggleButton, &QAbstractButton::toggled, this,
            [this](bool checked) { emit previewDockToggled(checked); });

    const auto& themeManager = snow_shot::presentation::styles::ThemeManager::instance();
    connect(&themeManager, &snow_shot::presentation::styles::ThemeManager::themeChanged, this,
            &MainContentHeaderWidget::applyTheme);
    hide();
    applyTheme(themeManager.themeColorScheme());
}

QString MainContentHeaderWidget::currentSection() const {
    return m_tabs != nullptr ? m_tabs->currentKey() : QString();
}

void MainContentHeaderWidget::setSections(
    const QVector<snow_shot::presentation::settings::SettingsSectionSummary>& sections) {
    if (m_tabs == nullptr) {
        return;
    }

    const QSignalBlocker blocker(m_tabs);
    m_tabs->clear();
    m_sections = sections;
    for (const auto& section : m_sections) {
        if (section.id.trimmed().isEmpty()) {
            continue;
        }
        adqt::widgets::AdTabs::TabItem tab;
        tab.key = section.id;
        tab.label = section.label;
        tab.closable = false;
        m_tabs->addTab(tab);
    }
    if (m_tabs->count() > 0) {
        m_tabs->setCurrentIndex(0);
    }
    m_tabs->setVisible(m_tabs->count() > 0);
    setVisible(m_tabs->count() > 0);
    updateLayoutMargins(
        snow_shot::presentation::styles::ThemeManager::instance().themeColorScheme().metricAlias);
}

void MainContentHeaderWidget::setCurrentSection(const QString& sectionId) {
    if (m_tabs == nullptr || m_tabs->count() == 0) {
        return;
    }
    const int sectionIndex = m_tabs->indexOf(sectionId);
    const QSignalBlocker blocker(m_tabs);
    m_tabs->setCurrentIndex(sectionIndex >= 0 ? sectionIndex : 0);
}

void MainContentHeaderWidget::setPageInfo(const QString& title, const QString& description,
                                         const QString& route) {
    m_route = route;
    if (m_titleLabel != nullptr) {
        m_titleLabel->setText(title);
    }
    if (m_descriptionLabel != nullptr) {
        m_descriptionLabel->setText(description);
        m_descriptionLabel->setVisible(!description.isEmpty());
    }
    retranslateUi();
}

void MainContentHeaderWidget::setPreviewDockVisible(bool visible) {
    if (m_previewToggleButton == nullptr || m_previewToggleButton->isChecked() == visible) {
        return;
    }
    const QSignalBlocker blocker(m_previewToggleButton);
    m_previewToggleButton->setChecked(visible);
}

void MainContentHeaderWidget::applyTheme(
    const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
    m_surfaceColor = snow_shot::presentation::styles::opticsShellColor(scheme);
    updateSkinMask();
    updateLayoutMargins(scheme.metricAlias);

    if (m_routeLabel != nullptr) {
        QPalette p = m_routeLabel->palette();
        p.setColor(QPalette::WindowText, snow_shot::presentation::styles::opticsTelemetryColor(scheme));
        m_routeLabel->setPalette(p);
    }
    if (m_titleLabel != nullptr) {
        QPalette p = m_titleLabel->palette();
        p.setColor(QPalette::WindowText, scheme.map.colorText);
        m_titleLabel->setPalette(p);
        QFont font = m_titleLabel->font();
        font.setFamilies({QStringLiteral("Space Grotesk"), QStringLiteral("Segoe UI"),
                          QStringLiteral("Microsoft YaHei")});
        font.setPixelSize(24);
        font.setWeight(QFont::Bold);
        m_titleLabel->setFont(font);
    }
    if (m_descriptionLabel != nullptr) {
        QPalette p = m_descriptionLabel->palette();
        p.setColor(QPalette::WindowText, scheme.map.colorTextSecondary);
        m_descriptionLabel->setPalette(p);
        QFont font = m_descriptionLabel->font();
        font.setPixelSize(scheme.metricAlias.fontSizeSM);
        m_descriptionLabel->setFont(font);
    }
    if (m_tabs != nullptr) {
        adqt::widgets::AdTabs::ComponentTokens tokens;
        tokens.colors.itemColor = scheme.map.colorTextSecondary;
        tokens.colors.itemSelectedColor = scheme.map.colorText;
        tokens.colors.itemHoverColor = scheme.map.colorText;
        tokens.colors.inkBarColor = scheme.map.colorPrimary;
        tokens.colors.borderColor = scheme.map.colorBorderSecondary;
        tokens.metrics.indicatorThickness = 2;
        tokens.metrics.horizontalItemPadding = 10;
        m_tabs->setComponentTokens(tokens);
    }
    update();
}

void MainContentHeaderWidget::paintEvent(QPaintEvent* event) {
    QFrame::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(snow_shot::presentation::styles::opticsHairlineColor(
                            snow_shot::presentation::styles::ThemeManager::instance()
                                .themeColorScheme()),
                        1));
    painter.drawLine(0, height() - 1, width(), height() - 1);
}

void MainContentHeaderWidget::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void MainContentHeaderWidget::retranslateUi() {
    if (m_routeLabel != nullptr) {
        m_routeLabel->setText(QStringLiteral("+ ") + m_route);
    }
    if (m_previewToggleButton != nullptr) {
        m_previewToggleButton->setText(tr("Live preview"));
        m_previewToggleButton->setToolTip(tr("Show or hide the live preview panel"));
        m_previewToggleButton->setAccessibleName(m_previewToggleButton->text());
    }
}

void MainContentHeaderWidget::setSkinMaskOpacity(qreal opacity) {
    const qreal normalized = std::isfinite(opacity) ? std::clamp(opacity, 0.0, 1.0) : 1.0;
    if (m_skinMaskOpacity == normalized) {
        return;
    }
    m_skinMaskOpacity = normalized;
    updateSkinMask();
}

void MainContentHeaderWidget::updateSkinMask() {
    QPalette headerPalette = palette();
    QColor background = m_surfaceColor;
    if (m_skinMaskOpacity != 1.0) {
        background.setAlphaF(background.alphaF() * static_cast<float>(m_skinMaskOpacity));
    }
    headerPalette.setColor(QPalette::Window, background);
    setPalette(headerPalette);
    update();
}

void MainContentHeaderWidget::updateLayoutMargins(
    const snow_shot::presentation::styles::ThemeAliasMetricToken& metric) {
    if (layout() == nullptr) {
        return;
    }
    layout()->setContentsMargins(metric.padding + metric.paddingXXS, metric.paddingXS,
                                 metric.padding + metric.paddingXXS, 0);
}
