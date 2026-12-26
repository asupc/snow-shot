#include "snow_shot/presentation/components/sectionheaderwidget.h"

#include "snow_shot/presentation/components/themedheadericonbutton.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/presentation/styles/themecolorscheme.h"
#include "snow_shot/presentation/styles/opticslabtheme.h"

#include "antd_icons.h"
#include "widgets/button.h"
#include "widgets/popconfirm.h"

#include <QFont>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QSizePolicy>

namespace {
namespace outlined_icons = adqt::icons::antd::outlined;
} // namespace

SectionHeaderWidget::SectionHeaderWidget(
    const QString& title, const snow_shot::presentation::styles::ThemeAliasMetricToken& metric,
    QWidget* parent)
    : QFrame(parent), m_title(title), m_titleLabel(new QLabel(title, this)),
      m_resetButton(new ThemedHeaderIconButton(metric, outlined_icons::Reload(), this)),
      m_expandButton(new ThemedHeaderIconButton(metric, outlined_icons::Down(), this)),
      m_resetPopconfirm(new adqt::widgets::AdPopconfirm(this)) {
    setAutoFillBackground(false);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* headerLayout = new QHBoxLayout(this);
    headerLayout->setContentsMargins(16, 10, 16, 10);
    headerLayout->setSpacing(10);

    m_expandButton->setObjectName(QStringLiteral("sectionExpandButton"));
    m_expandButton->setCheckable(true);
    m_expandButton->setFocusPolicy(Qt::StrongFocus);
    m_expandButton->setChecked(true);
    m_expandButton->hide();
    headerLayout->addWidget(m_expandButton, 0, Qt::AlignVCenter);

    m_marker = new QFrame(this);
    m_marker->setObjectName(QStringLiteral("sectionAccentMarker"));
    m_marker->setFrameShape(QFrame::NoFrame);
    m_marker->setFixedSize(6, 6);
    m_marker->setAutoFillBackground(true);
    headerLayout->addWidget(m_marker, 0, Qt::AlignVCenter);

    auto* titleColumn = new QVBoxLayout();
    titleColumn->setContentsMargins(0, 0, 0, 0);
    titleColumn->setSpacing(2);
    m_titleLabel->setWordWrap(true);
    m_descriptionLabel = new QLabel(m_description, this);
    m_descriptionLabel->setObjectName(QStringLiteral("sectionDescriptionLabel"));
    m_descriptionLabel->setWordWrap(true);
    m_descriptionLabel->hide();
    titleColumn->addWidget(m_titleLabel);
    titleColumn->addWidget(m_descriptionLabel);
    headerLayout->addLayout(titleColumn, 1);
    headerLayout->addStretch(0);

    m_resetButton->setObjectName(QStringLiteral("sectionResetButton"));
    m_resetButton->setToolTip(QStringLiteral("重置"));
    m_resetButton->setAccessibleName(QStringLiteral("重置"));
    headerLayout->addWidget(m_resetButton);

    m_resetPopconfirm->setObjectName(QStringLiteral("sectionResetPopconfirm"));
    m_resetPopconfirm->setSourceWidget(m_resetButton);
    connect(m_resetPopconfirm, &adqt::widgets::AdPopconfirm::accepted, this,
            &SectionHeaderWidget::resetRequested);
    connect(m_resetButton, &QAbstractButton::clicked, this, [this] {
        if (m_trailingAction == TrailingAction::Refresh) {
            emit refreshRequested();
        }
    });
    connect(m_expandButton, &QAbstractButton::toggled, this, [this](bool expanded) {
        m_expandButton->setIconRef(expanded ? outlined_icons::Down() : outlined_icons::Right());
        retranslateUi();
        emit expandedChanged(expanded);
    });

    const auto& themeManager = snow_shot::presentation::styles::ThemeManager::instance();
    connect(&themeManager, &snow_shot::presentation::styles::ThemeManager::themeChanged, this,
            &SectionHeaderWidget::applyTheme);
    retranslateUi();
    applyTheme(themeManager.themeColorScheme());
}

void SectionHeaderWidget::setTitle(const QString& title) {
    m_title = title;
    if (m_titleLabel != nullptr) {
        m_titleLabel->setText(m_title);
    }
    retranslateUi();
}

void SectionHeaderWidget::setDescription(const QString& description) {
    m_description = description;
    if (m_descriptionLabel != nullptr) {
        m_descriptionLabel->setText(m_description);
        m_descriptionLabel->setVisible(!m_description.isEmpty());
    }
}

void SectionHeaderWidget::setCollapsible(bool collapsible) {
    m_expandButton->setVisible(collapsible);
}

void SectionHeaderWidget::setExpanded(bool expanded) {
    m_expandButton->setChecked(expanded);
}

void SectionHeaderWidget::setTrailingAction(TrailingAction action) {
    m_trailingAction = action;
    m_resetButton->setVisible(action != TrailingAction::None);
    m_resetButton->setObjectName(action == TrailingAction::Refresh
                                     ? QStringLiteral("sectionRefreshButton")
                                     : QStringLiteral("sectionResetButton"));
    m_resetPopconfirm->setEnabled(action == TrailingAction::Reset && m_resetButton->isEnabled());
    retranslateUi();
}

void SectionHeaderWidget::setResetVisible(bool visible) {
    setTrailingAction(visible ? TrailingAction::Reset : TrailingAction::None);
}

void SectionHeaderWidget::setResetEnabled(bool enabled) {
    m_resetButton->setEnabled(enabled);
    m_resetPopconfirm->setEnabled(m_trailingAction == TrailingAction::Reset && enabled);
}

void SectionHeaderWidget::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void SectionHeaderWidget::retranslateUi() {
    const QString actionText =
        m_trailingAction == TrailingAction::Refresh ? QStringLiteral("刷新") : QStringLiteral("重置");
    m_resetButton->setToolTip(actionText);
    m_resetButton->setAccessibleName(actionText);
    const QString expansionText =
        m_expandButton->isChecked() ? QStringLiteral("收起%1").arg(m_title) : QStringLiteral("展开%1").arg(m_title);
    m_expandButton->setAccessibleName(expansionText);
    m_expandButton->setToolTip(expansionText);
    updateResetConfirmationText();
}

void SectionHeaderWidget::updateResetConfirmationText() {
    m_resetPopconfirm->setText(QStringLiteral("确定重置\"%1\"为默认设置吗？").arg(m_title));
}

void SectionHeaderWidget::paintEvent(QPaintEvent* event) {
    QFrame::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(QPen(snow_shot::presentation::styles::opticsHairlineColor(
                            snow_shot::presentation::styles::ThemeManager::instance()
                                .themeColorScheme()),
                        1));
    painter.drawLine(0, height() - 1, width(), height() - 1);
}

void SectionHeaderWidget::applyTheme(
    const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
    QPalette palette = this->palette();
    palette.setColor(QPalette::Window, Qt::transparent);
    setPalette(palette);

    QPalette labelPalette = m_titleLabel->palette();
    labelPalette.setColor(QPalette::WindowText, scheme.map.colorText);
    m_titleLabel->setPalette(labelPalette);

    QFont titleFont = m_titleLabel->font();
    titleFont.setPixelSize(scheme.metricAlias.fontSize);
    titleFont.setWeight(QFont::DemiBold);
    m_titleLabel->setFont(titleFont);

    if (m_descriptionLabel != nullptr) {
        QPalette descriptionPalette = m_descriptionLabel->palette();
        descriptionPalette.setColor(QPalette::WindowText, scheme.map.colorTextTertiary);
        m_descriptionLabel->setPalette(descriptionPalette);
        QFont descriptionFont = m_descriptionLabel->font();
        descriptionFont.setPixelSize(scheme.metricAlias.fontSizeSM);
        descriptionFont.setWeight(QFont::Normal);
        m_descriptionLabel->setFont(descriptionFont);
    }
    if (m_marker != nullptr) {
        QPalette markerPalette = m_marker->palette();
        markerPalette.setColor(QPalette::Window, scheme.map.colorPrimary);
        m_marker->setPalette(markerPalette);
    }

    update();
}
