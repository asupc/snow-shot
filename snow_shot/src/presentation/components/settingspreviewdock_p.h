#ifndef SNOW_SHOT_PRESENTATION_COMPONENTS_SETTINGSPREVIEWDOCK_P_H
#define SNOW_SHOT_PRESENTATION_COMPONENTS_SETTINGSPREVIEWDOCK_P_H

#include "snow_shot/presentation/settings/settingscatalog.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/presentation/styles/opticslabtheme.h"
#include "snow_shot/shortcuts/shortcutdisplayservice.h"

#include "widgets/button.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHash>
#include <QLabel>
#include <QPainter>
#include <QPair>
#include <QString>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <vector>

namespace snow_shot::presentation::settings_preview {

using namespace snow_shot::presentation::settings;

inline QString previewTr(const char* source) {
    return QCoreApplication::translate("SettingsPreviewDock", source);
}

struct PreviewContext {
    const settings::SettingsRegistry& registry;
    settings::SettingsRuntimeSession& session;
    styles::ThemeColorScheme scheme;
};

// Shared mini illustration helpers used by multiple preview stages.
void drawSnowScene(QPainter& painter, const QRectF& rect, const QColor& accent);
void drawTrayIconGlyph(QPainter& painter, const QRectF& rect, const QString& styleValue,
                       const QPixmap& customPixmap, bool customEnabled);

// Lightweight card container painted with Optics Lab plate tokens.
class PreviewCard final : public QFrame {
  public:
    explicit PreviewCard(PreviewContext* ctx, QWidget* parent = nullptr)
        : QFrame(parent), m_ctx(ctx) {
        setFrameShape(QFrame::NoFrame);
        setAutoFillBackground(false);
        setAttribute(Qt::WA_StyledBackground, false);
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Maximum);
    }

    void refreshTheme() { update(); }

  protected:
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event)
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setPen(QPen(styles::opticsHairlineColor(m_ctx->scheme), 1));
        painter.setBrush(styles::opticsPlateColor(m_ctx->scheme));
        painter.drawRoundedRect(r, 4.0, 4.0);
    }

  private:
    PreviewContext* m_ctx;
};

// Generic canvas forwarding paint and input to callbacks.
class CallbackCanvas final : public QWidget {
  public:
    std::function<void(QPainter&)> onPaint;
    std::function<void(QMouseEvent*)> onMousePress;
    std::function<void(QMouseEvent*)> onMouseMove;
    std::function<void(QMouseEvent*)> onMouseRelease;
    std::function<void(QMouseEvent*)> onMouseDoubleClick;
    std::function<void(QKeyEvent*)> onKeyPress;
    std::function<void()> onLeave;
    std::function<int(int)> onHeightForWidth;

    explicit CallbackCanvas(QWidget* parent = nullptr, bool aspectTracking = false)
        : QWidget(parent), m_aspectTracking(aspectTracking) {
        setAutoFillBackground(false);
        setAttribute(Qt::WA_StyledBackground, false);
        setMouseTracking(true);
    }

    void setAspectTracking(bool enabled) {
        m_aspectTracking = enabled;
        updateGeometry();
    }

    [[nodiscard]] bool hasHeightForWidth() const override { return m_aspectTracking; }
    [[nodiscard]] int heightForWidth(int width) const override {
        return onHeightForWidth ? onHeightForWidth(width)
                                : qMax(1, qRound(static_cast<qreal>(width) * 0.64));
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (onPaint) {
            onPaint(painter);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (onMousePress) {
            onMousePress(event);
            return;
        }
        QWidget::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (onMouseMove) {
            onMouseMove(event);
        }
        QWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (onMouseRelease) {
            onMouseRelease(event);
        }
        QWidget::mouseReleaseEvent(event);
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (onMouseDoubleClick) {
            onMouseDoubleClick(event);
        }
        QWidget::mouseDoubleClickEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (onKeyPress) {
            onKeyPress(event);
            return;
        }
        QWidget::keyPressEvent(event);
    }
    void leaveEvent(QEvent* event) override {
        if (onLeave) {
            onLeave();
        }
        QWidget::leaveEvent(event);
    }

  private:
    bool m_aspectTracking = false;
};

class PreviewPanelBase : public QWidget {
  public:
    explicit PreviewPanelBase(PreviewContext* ctx, QWidget* parent = nullptr)
        : QWidget(parent), m_ctx(ctx) {
        setAutoFillBackground(false);
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Maximum);
    }
    ~PreviewPanelBase() override = default;

    virtual void refreshValues() {}
    virtual void retranslate() { refreshValues(); }
    virtual void applyTheme() {
        for (auto* card : std::as_const(m_cards)) {
            if (card != nullptr) {
                card->refreshTheme();
            }
        }
        update();
    }
    virtual QString previewHeading() const { return QString(); }

  private:
    QVector<PreviewCard*> m_cards;

  protected:
    PreviewCard* addCard(QVBoxLayout** outLayout = nullptr, const QString& objectName = {}) {
        auto* card = new PreviewCard(m_ctx, this);
        m_cards.append(card);
        if (!objectName.isEmpty()) {
            card->setObjectName(objectName);
        }
        auto* layout = new QVBoxLayout(card);
        layout->setContentsMargins(12, 11, 12, 11);
        layout->setSpacing(7);
        if (outLayout != nullptr) {
            *outLayout = layout;
        }
        auto* rootLayout = qobject_cast<QVBoxLayout*>(this->layout());
        if (rootLayout != nullptr) {
            rootLayout->addWidget(card);
        }
        return card;
    }

    QLabel* addLabel(QWidget* parent, QVBoxLayout* layout, const QString& text, const QColor& color,
                     const QFont& font, const QString& objectName = {}) {
        auto* label = new QLabel(text, parent);
        if (!objectName.isEmpty()) {
            label->setObjectName(objectName);
        }
        label->setWordWrap(true);
        label->setMinimumWidth(0);
        label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, color);
        label->setPalette(p);
        label->setFont(font);
        if (layout != nullptr) {
            layout->addWidget(label);
        }
        return label;
    }

    QLabel* makeLabel(QWidget* parent, const QString& text, const QColor& color,
                      const QFont& font) {
        auto* label = new QLabel(text, parent);
        label->setWordWrap(true);
        label->setMinimumWidth(0);
        label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, color);
        label->setPalette(p);
        label->setFont(font);
        return label;
    }

    static void styleMonoValueLabel(QLabel* label, PreviewContext* ctx, bool large = false) {
        label->setMinimumWidth(0);
        label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        QFont font = styles::opticsMonoFont(large ? 15 : 11, true);
        label->setFont(font);
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, styles::opticsTelemetryColor(ctx->scheme));
        label->setPalette(p);
    }

    // Small reusable telemetry rows block with stable label pairs.
    struct TelemetryBlock {
        QWidget* widget = nullptr;
        QGridLayout* grid = nullptr;
        QVector<QLabel*> labels;
        PreviewContext* ctx = nullptr;

        TelemetryBlock(PreviewContext* context, QWidget* parent, QVBoxLayout* parentLayout) {
            ctx = context;
            widget = new QWidget(parent);
            widget->setAutoFillBackground(false);
            widget->setMinimumWidth(0);
            widget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Maximum);
            grid = new QGridLayout(widget);
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setHorizontalSpacing(10);
            grid->setVerticalSpacing(5);
            grid->setColumnStretch(1, 1);
            parentLayout->addWidget(widget);
        }

        void setRows(const QVector<QPair<QString, QString>>& rows) {
            const int needed = static_cast<int>(rows.size()) * 2;
            while (labels.size() < needed) {
                auto* valueLabel = new QLabel(widget);
                valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                valueLabel->setWordWrap(true);
                valueLabel->setMinimumWidth(0);
                valueLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
                auto* keyLabel = new QLabel(widget);
                keyLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
                keyLabel->setMinimumWidth(0);
                keyLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
                QPalette keyPal = keyLabel->palette();
                keyPal.setColor(QPalette::WindowText, ctx->scheme.map.colorTextTertiary);
                keyLabel->setPalette(keyPal);
                keyLabel->setFont(styles::opticsMonoFont(10));
                QPalette valPal = valueLabel->palette();
                valPal.setColor(QPalette::WindowText, ctx->scheme.map.colorText);
                valueLabel->setPalette(valPal);
                valueLabel->setFont(styles::opticsMonoFont(10));
                labels.push_back(keyLabel);
                labels.push_back(valueLabel);
            }
            int rowIndex = 0;
            for (int i = 0; i < needed; i += 2, ++rowIndex) {
                auto* keyLabel = labels.at(i);
                auto* valueLabel = labels.at(i + 1);
                keyLabel->setText(rows.at(rowIndex).first);
                valueLabel->setText(rows.at(rowIndex).second);
                grid->addWidget(keyLabel, rowIndex, 0);
                grid->addWidget(valueLabel, rowIndex, 1);
                keyLabel->show();
                valueLabel->show();
            }
            for (int i = needed; i < labels.size(); ++i) {
                labels.at(i)->hide();
            }
        }
    };

    TelemetryBlock* addTelemetry(QWidget* parent, QVBoxLayout* layout) {
        auto* block = new TelemetryBlock(m_ctx, parent, layout);
        m_telemetryBlocks.push_back(block);
        return block;
    }

    void refreshTelemetryFonts() {
        for (auto* block : m_telemetryBlocks) {
            for (int i = 0; i + 1 < block->labels.size(); i += 2) {
                QPalette kp = block->labels.at(i)->palette();
                kp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
                block->labels.at(i)->setPalette(kp);
                QPalette vp = block->labels.at(i + 1)->palette();
                vp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorText);
                block->labels.at(i + 1)->setPalette(vp);
            }
        }
    }

    PreviewContext* m_ctx;

  private:
    QVector<TelemetryBlock*> m_telemetryBlocks;
};

inline QString shortcutDisplayText(
    const snow_shot::shortcuts::ShortcutBinding& binding,
    snow_shot::shortcuts::ShortcutPolicy policy = snow_shot::shortcuts::ShortcutPolicy::Native) {
    return snow_shot::shortcuts::ShortcutDisplayService::instance().text(
        binding, policy, snow_shot::shortcuts::ShortcutDisplayService::Purpose::Settings);
}

inline adqt::widgets::AdButton* makePreviewButton(QWidget* parent, const QString& text, bool solid,
                                                  std::function<void()> onClick) {
    auto* button = new adqt::widgets::AdButton(parent);
    button->setButtonStyle(solid ? adqt::widgets::AdButton::ButtonStyle::Solid
                                 : adqt::widgets::AdButton::ButtonStyle::Outline);
    button->setAccentRole(solid ? adqt::widgets::AdButton::AccentRole::Primary
                                : adqt::widgets::AdButton::AccentRole::Neutral);
    button->setSizeClass(adqt::widgets::AdButton::SizeClass::Small);
    button->setMinimumWidth(0);
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    button->setText(text);
    button->setCursor(Qt::PointingHandCursor);
    if (onClick) {
        QObject::connect(button, &QAbstractButton::clicked, button,
                         [onClick](bool) { onClick(); });
    }
    return button;
}

PreviewPanelBase* createHotkeyPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createGeneralPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createSkinPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createViewfinderPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createRecordingPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createKeyMatrixPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createTrayPreviewPanel(PreviewContext* ctx, QWidget* parent);
PreviewPanelBase* createOutputPreviewPanel(PreviewContext* ctx, QWidget* parent);


} // namespace snow_shot::presentation::settings_preview

#endif // SNOW_SHOT_PRESENTATION_COMPONENTS_SETTINGSPREVIEWDOCK_P_H
