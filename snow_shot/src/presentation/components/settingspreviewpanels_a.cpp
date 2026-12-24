#include "settingspreviewdock_p.h"

#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QCheckBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace snow_shot::presentation::settings_preview {
namespace {

using snow_shot::shortcuts::ShortcutPolicy;

QFont fontPx(int px, QFont::Weight weight = QFont::Normal) {
    QFont f;
    f.setPixelSize(px);
    f.setWeight(weight);
    return f;
}

struct GlobalActionItem {
    QString id;
    GlobalShortcutAction action = GlobalShortcutAction::Screenshot;
    QString title;
};

QVector<GlobalActionItem> collectGlobalActions(PreviewContext* ctx) {
    QVector<GlobalActionItem> result;
    const auto* page = ctx->registry.catalog().page(QStringLiteral("global-hotkeys"));
    if (page == nullptr) {
        return result;
    }
    for (const auto& section : page->sections) {
        for (const auto& item : section.items) {
            if (const auto* payload =
                    std::get_if<settings::SettingsShortcutActionDefinition>(&item.payload)) {
                result.append({item.id, payload->shortcutAction, item.title.translated()});
            }
        }
    }
    return result;
}

QPointF anchorFraction(const QString& positionValue) {
    const bool left = positionValue.contains(QStringLiteral("left"));
    const bool right = positionValue.contains(QStringLiteral("right"));
    const bool top = positionValue.startsWith(QStringLiteral("top"));
    const bool bottom = positionValue.startsWith(QStringLiteral("bottom"));
    const qreal ax = left ? 0.0 : right ? 1.0 : 0.5;
    const qreal ay = top ? 0.0 : bottom ? 1.0 : 0.5;
    return QPointF(ax, ay);
}

QPixmap blurredPixmap(const QPixmap& source, int blurPx) {
    if (source.isNull() || blurPx <= 0) {
        return source;
    }
    const qreal factor = 1.0 / (1.0 + blurPx * 0.45);
    const int w = qMax(4, qRound(source.width() * factor));
    const int h = qMax(4, qRound(source.height() * factor));
    const QPixmap small = source.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return small.scaled(source.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

} // namespace

void drawSnowScene(QPainter& painter, const QRectF& rect, const QColor& accent) {
    Q_UNUSED(accent)
    painter.save();
    QLinearGradient sky(rect.topLeft(), QPointF(rect.left(), rect.bottom()));
    sky.setColorAt(0.0, QColor(QStringLiteral("#0D1F3C")));
    sky.setColorAt(0.40, QColor(QStringLiteral("#2B4F7D")));
    sky.setColorAt(0.72, QColor(QStringLiteral("#8FB4D6")));
    sky.setColorAt(0.86, QColor(QStringLiteral("#F2A68D")));
    painter.fillRect(rect, sky);

    const QPointF sunCenter(rect.left() + rect.width() * 0.76, rect.top() + rect.height() * 0.24);
    QRadialGradient glow(sunCenter, rect.height() * 0.36);
    glow.setColorAt(0.0, QColor(255, 214, 170, 210));
    glow.setColorAt(1.0, QColor(255, 180, 140, 0));
    painter.fillRect(rect, glow);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#FFE7C7")));
    const qreal sunR = rect.height() * 0.048;
    painter.drawEllipse(sunCenter, sunR, sunR);

    auto range = [&](qreal baseFrac, qreal ampFrac, const QColor& color, qreal phase) {
        QPainterPath path;
        path.moveTo(rect.left(), rect.bottom());
        for (qreal x = 0; x <= rect.width() + 2.0; x += 6.0) {
            const qreal y = rect.top() + rect.height() * baseFrac -
                            qAbs(std::sin(x * 0.006 + phase) * rect.height() * ampFrac +
                                 std::cos(x * 0.017 + phase * 2.0) * rect.height() * ampFrac * 0.32);
            path.lineTo(rect.left() + x, y);
        }
        path.lineTo(rect.right(), rect.bottom());
        path.closeSubpath();
        painter.fillPath(path, color);
    };
    range(0.68, 0.24, QColor(QStringLiteral("#4A6B93")), 1.2);
    range(0.74, 0.19, QColor(QStringLiteral("#2E496C")), 3.8);
    range(0.86, 0.13, QColor(QStringLiteral("#1A2C46")), 6.1);

    for (qreal x = 0; x < rect.width(); x += 5.0) {
        if (std::sin(x * 0.02) > 0.45) {
            const qreal y = rect.top() + rect.height() * 0.68 -
                            qAbs(std::sin(x * 0.006 + 1.2) * rect.height() * 0.24 +
                                 std::cos(x * 0.017 + 2.4) * rect.height() * 0.077);
            QPainterPath cap;
            cap.moveTo(rect.left() + x, y);
            cap.lineTo(rect.left() + x + 8.0, y + 11.0);
            cap.lineTo(rect.left() + x - 5.0, y + 9.0);
            cap.closeSubpath();
            painter.fillPath(cap, QColor(235, 245, 255, 185));
        }
    }
    painter.restore();
}

void drawTrayIconGlyph(QPainter& painter, const QRectF& rect, const QString& styleValue,
                       const QPixmap& customPixmap, bool customEnabled) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (customEnabled && !customPixmap.isNull()) {
        const qreal side = qMin(rect.width(), rect.height());
        const QRectF target(rect.center().x() - side / 2.0, rect.center().y() - side / 2.0, side, side);
        painter.drawPixmap(target, customPixmap, QRectF(customPixmap.rect()));
        painter.restore();
        return;
    }
    const bool lightIcon = styleValue == QStringLiteral("light") ||
                           styleValue == QStringLiteral("snow-light");
    const bool darkIcon = styleValue == QStringLiteral("dark") ||
                          styleValue == QStringLiteral("snow-dark");
    const bool snowVariant = styleValue.startsWith(QStringLiteral("snow"));
    QColor lineColor = lightIcon ? QColor(QStringLiteral("#F8FAFC"))
                                 : darkIcon ? QColor(QStringLiteral("#1E293B"))
                                            : QColor(QStringLiteral("#38BDF8"));
    if (!snowVariant) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(lineColor);
        painter.drawEllipse(rect.adjusted(1, 1, -1, -1));
        lineColor = (styleValue == QStringLiteral("light"))
                        ? QColor(QStringLiteral("#FF5C38"))
                        : QColor(QStringLiteral("#FFFFFF"));
        if (styleValue == QStringLiteral("default")) {
            lineColor = QColor(QStringLiteral("#FF5C38"));
        }
    }
    QPen pen(lineColor, 1.8, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    const QPointF c = rect.center();
    const qreal r = rect.width() * 0.40;
    painter.drawLine(QPointF(c.x(), c.y() - r), QPointF(c.x(), c.y() + r));
    painter.drawLine(QPointF(c.x() - r * 0.866, c.y() - r * 0.5),
                     QPointF(c.x() + r * 0.866, c.y() + r * 0.5));
    painter.drawLine(QPointF(c.x() - r * 0.866, c.y() + r * 0.5),
                     QPointF(c.x() + r * 0.866, c.y() - r * 0.5));
    painter.restore();
}

// ══════════════════════════════════════════════════════════════
// 1. Global hotkeys preview
// ══════════════════════════════════════════════════════════════
class HotkeyPadWidget final : public QFrame {
  public:
    explicit HotkeyPadWidget(QWidget* parent = nullptr) : QFrame(parent) {
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setMinimumHeight(96);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFrameShape(QFrame::NoFrame);
        setAutoFillBackground(false);
    }
    std::function<void(QKeyEvent*)> onKey;

  protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (onKey) {
            onKey(event);
        } else {
            QFrame::keyPressEvent(event);
        }
    }
    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event)
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const auto& scheme = styles::ThemeManager::instance().themeColorScheme();
        const bool focused = hasFocus();
        p.setBrush(styles::opticsControlSurfaceColor(scheme));
        p.setPen(QPen(focused ? scheme.map.colorPrimary : styles::opticsHairlineColor(scheme),
                      focused ? 2 : 1));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    }
};

class HotkeyPreviewPanel final : public PreviewPanelBase {
  public:
    explicit HotkeyPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewHotkeyMonitorCard"));
        m_hintLabel = addLabel(this, cardLayout, QString(), m_ctx->scheme.map.colorTextTertiary,
                               fontPx(11));

        m_pad = new HotkeyPadWidget(this);
        m_pad->setObjectName(QStringLiteral("previewHotkeyPad"));
        auto* padLayout = new QVBoxLayout(m_pad);
        padLayout->setContentsMargins(12, 12, 12, 12);
        padLayout->setSpacing(8);
        m_liveLabel = makeLabel(m_pad, QString(), styles::opticsTelemetryColor(m_ctx->scheme),
                                styles::opticsMonoFont(17, true));
        m_liveLabel->setObjectName(QStringLiteral("previewHotkeyLiveKeys"));
        m_matchLabel = makeLabel(m_pad, QString(), m_ctx->scheme.map.colorTextSecondary, fontPx(12));
        m_matchLabel->setObjectName(QStringLiteral("previewHotkeyMatchLabel"));
        padLayout->addWidget(m_liveLabel);
        padLayout->addWidget(m_matchLabel);
        cardLayout->addWidget(m_pad);

        m_screenCanvas = new CallbackCanvas(this);
        m_screenCanvas->setObjectName(QStringLiteral("previewHotkeySimScreen"));
        m_screenCanvas->setFixedHeight(112);
        m_screenCanvas->setCursor(Qt::PointingHandCursor);
        m_screenCanvas->onPaint = [this](QPainter& p) { paintSimScreen(p); };
        m_screenCanvas->onMousePress = [this](QMouseEvent*) {
            simulateAction(m_lastActionIndex >= 0 ? m_lastActionIndex : 0);
        };
        cardLayout->addWidget(m_screenCanvas);

        auto* actionsHost = new QWidget(this);
        actionsHost->setAutoFillBackground(false);
        auto* actionsGrid = new QGridLayout(actionsHost);
        actionsGrid->setContentsMargins(0, 0, 0, 0);
        actionsGrid->setHorizontalSpacing(5);
        actionsGrid->setVerticalSpacing(5);
        m_actions = collectGlobalActions(m_ctx);
        const int buttonCount = qMin(10, static_cast<int>(m_actions.size()));
        for (int i = 0; i < buttonCount; ++i) {
            auto* btn = makePreviewButton(actionsHost, QString(), false,
                                          [this, i]() { simulateAction(i); });
            btn->setObjectName(QStringLiteral("previewHotkeyQuick_%1").arg(i));
            actionsGrid->addWidget(btn, i / 2, i % 2);
            m_quickButtons.push_back(btn);
        }
        cardLayout->addWidget(actionsHost);

        QVBoxLayout* fsLayout = nullptr;
        addCard(&fsLayout, QStringLiteral("previewHotkeyFullscreenCard"));
        m_fsCheck = new QCheckBox(this);
        m_fsCheck->setMinimumWidth(0);
        m_fsCheck->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        m_fsCheck->setObjectName(QStringLiteral("previewHotkeyFullscreenCheck"));
        fsLayout->addWidget(m_fsCheck);
        m_historyLabel = addLabel(this, fsLayout, QString(), m_ctx->scheme.map.colorTextTertiary,
                                  styles::opticsMonoFont(10));
        m_historyLabel->setObjectName(QStringLiteral("previewHotkeyHistory"));

        m_flashTimer = new QTimer(this);
        m_flashTimer->setInterval(33);
        connect(m_flashTimer, &QTimer::timeout, this, [this]() {
            if (!isVisible()) {
                return;
            }
            m_flashAlpha = qMax(0.0, m_flashAlpha - 0.12);
            m_screenCanvas->update();
            if (m_flashAlpha <= 0.0) {
                m_flashTimer->stop();
            }
        });

        m_pad->onKey = [this](QKeyEvent* event) { handleKeyEvent(event); };
        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Shortcut trigger bench"); }

    void retranslate() override {
        m_hintLabel->setText(previewTr("Click the pad to focus, then press a key combination"));
        m_fsCheck->setText(previewTr("Simulate a focused fullscreen application"));
        for (int i = 0; i < m_quickButtons.size() && i < m_actions.size(); ++i) {
            m_quickButtons.at(i)->setText(m_actions.at(i).title);
        }
        if (m_lastActionIndex >= 0 && m_lastActionIndex < m_actions.size()) {
            m_simBanner = m_actions.at(m_lastActionIndex).title;
        }
        if (m_liveLabel->text().isEmpty()) {
            resetLivePlaceholder();
        }
        PreviewPanelBase::retranslate();
        if (m_history.isEmpty()) {
            m_historyLabel->setText(previewTr("Pad test events appear here"));
        }
        m_screenCanvas->update();
    }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        applyLabelColors();
        m_pad->update();
        m_screenCanvas->update();
    }

    void refreshValues() override { applyLabelColors(); }

  private:
    void resetLivePlaceholder() {
        m_liveLabel->setText(previewTr("Press a combination…"));
        QPalette lp = m_liveLabel->palette();
        lp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
        m_liveLabel->setPalette(lp);
    }

    void applyLabelColors() {
        QPalette hp = m_hintLabel->palette();
        hp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
        m_hintLabel->setPalette(hp);
        QPalette mp = m_matchLabel->palette();
        mp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextSecondary);
        m_matchLabel->setPalette(mp);
        QPalette cbPal = m_fsCheck->palette();
        cbPal.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextSecondary);
        m_fsCheck->setPalette(cbPal);
        QPalette histPal = m_historyLabel->palette();
        histPal.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
        m_historyLabel->setPalette(histPal);
    }

    void handleKeyEvent(QKeyEvent* event) {
        if (event->key() == Qt::Key_Control || event->key() == Qt::Key_Shift ||
            event->key() == Qt::Key_Alt || event->key() == Qt::Key_Meta) {
            event->accept();
            return;
        }
        event->accept();
        if (event->key() == Qt::Key_Escape) {
            resetLivePlaceholder();
            m_matchLabel->setText(QString());
            m_pad->clearFocus();
            return;
        }
        const snow_shot::shortcuts::ShortcutBinding pressed =
            snow_shot::shortcuts::recordNativeShortcut(*event);
        QString display = shortcutDisplayText(pressed, ShortcutPolicy::Native);
        if (display.isEmpty()) {
            display = QKeySequence(event->key() |
                                   static_cast<int>(event->modifiers())).toString();
        }
        m_liveLabel->setText(display);
        QPalette lp = m_liveLabel->palette();
        lp.setColor(QPalette::WindowText, styles::opticsTelemetryColor(m_ctx->scheme));
        m_liveLabel->setPalette(lp);

        QVector<int> matches;
        for (int i = 0; i < m_actions.size(); ++i) {
            const auto state = m_ctx->session.shortcutState(m_actions.at(i).action);
            for (const auto& binding : state.shortcuts) {
                if (binding.portableText == pressed.portableText) {
                    matches.push_back(i);
                    break;
                }
            }
        }
        const bool isToggleGlobal =
            std::any_of(matches.cbegin(), matches.cend(), [this](int idx) {
                return m_actions.at(idx).id == QStringLiteral("quick.toggle-global-hotkeys");
            });
        const bool suppressFullscreen =
            m_fsCheck->isChecked() &&
            m_ctx->session.switchValue(SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen);

        QPalette mp = m_matchLabel->palette();
        if (matches.size() > 1) {
            mp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorWarning);
            m_matchLabel->setText(previewTr("Conflict: multiple actions share this shortcut"));
            pushHistory(previewTr("Conflict: %1").arg(display));
        } else if (suppressFullscreen && !isToggleGlobal) {
            mp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorWarning);
            m_matchLabel->setText(
                previewTr("Suppressed while a fullscreen application is focused"));
            pushHistory(previewTr("Suppressed: %1").arg(display));
        } else if (!matches.isEmpty()) {
            mp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorSuccess);
            const QString title = m_actions.at(matches.first()).title;
            m_matchLabel->setText(previewTr("Triggered action: %1").arg(title));
            pushHistory(previewTr("Triggered: %1").arg(title));
            simulateAction(matches.first());
        } else {
            mp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
            m_matchLabel->setText(previewTr("No global action is bound to this combination"));
            pushHistory(previewTr("Unbound: %1").arg(display));
        }
        m_matchLabel->setPalette(mp);
    }

    void simulateAction(int actionIndex) {
        if (actionIndex < 0 || actionIndex >= m_actions.size()) {
            return;
        }
        m_lastActionIndex = actionIndex;
        const auto& entry = m_actions.at(actionIndex);
        m_simIsRecording = entry.id.contains(QStringLiteral("record"), Qt::CaseInsensitive) &&
                           !entry.id.contains(QStringLiteral("folder"), Qt::CaseInsensitive);
        m_simBanner = entry.title;
        m_simFlashRect =
            QRectF(m_screenCanvas->width() * 0.12, m_screenCanvas->height() * 0.16,
                   m_screenCanvas->width() * 0.56, m_screenCanvas->height() * 0.64);
        m_flashAlpha = m_simIsRecording ? 0.3 : 1.0;
        if (!m_flashTimer->isActive()) {
            m_flashTimer->start();
        }
        m_screenCanvas->update();
    }

    void pushHistory(const QString& line) {
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
        m_history.push_front(stamp + QStringLiteral("  ") + line);
        while (m_history.size() > 4) {
            m_history.removeLast();
        }
        m_historyLabel->setText(m_history.join(QLatin1Char('\n')));
    }

    void paintSimScreen(QPainter& p) {
        const QRectF r(0, 0, m_screenCanvas->width(), m_screenCanvas->height());
        drawSnowScene(p, r, m_ctx->scheme.map.colorPrimary);
        p.setPen(QPen(styles::opticsHairlineColor(m_ctx->scheme), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        if (m_simIsRecording && m_lastActionIndex >= 0) {
            p.setPen(QPen(m_ctx->scheme.map.colorError, 3));
            p.drawRect(r.adjusted(2, 2, -2, -2));
        }
        if (m_flashAlpha > 0.0) {
            p.fillRect(r, QColor(255, 255, 255, static_cast<int>(m_flashAlpha * 170.0)));
        }
        if (m_lastActionIndex >= 0) {
            if (!m_simIsRecording) {
                p.setPen(
                    QPen(m_ctx->session.colorValue(SettingsColorBinding::SelectionBorderColor), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRect(m_simFlashRect);
            }
            p.setFont(fontPx(11, QFont::DemiBold));
            const QString banner = m_simBanner.left(44);
            const QFontMetrics fm(p.font());
            const int w = fm.horizontalAdvance(banner) + 20;
            const QRectF box(r.center().x() - w / 2.0, r.center().y() - 13, w, 26);
            p.setPen(QPen(m_ctx->scheme.map.colorPrimary, 1));
            p.setBrush(QColor(11, 16, 24, 220));
            p.drawRoundedRect(box, 4, 4);
            p.setPen(QColor(QStringLiteral("#EAF0F8")));
            p.drawText(box, Qt::AlignCenter, banner);
        }
    }

    HotkeyPadWidget* m_pad = nullptr;
    QLabel* m_hintLabel = nullptr;
    QLabel* m_liveLabel = nullptr;
    QLabel* m_matchLabel = nullptr;
    CallbackCanvas* m_screenCanvas = nullptr;
    QCheckBox* m_fsCheck = nullptr;
    QLabel* m_historyLabel = nullptr;
    QVector<adqt::widgets::AdButton*> m_quickButtons;
    QVector<GlobalActionItem> m_actions;
    QStringList m_history;
    int m_lastActionIndex = -1;
    QString m_simBanner;
    QRectF m_simFlashRect;
    qreal m_flashAlpha = 0.0;
    bool m_simIsRecording = false;
    QTimer* m_flashTimer = nullptr;
};

// ══════════════════════════════════════════════════════════════
// 2. General preview (tray menu language + startup state)
// ══════════════════════════════════════════════════════════════
class GeneralPreviewPanel final : public PreviewPanelBase {
  public:
    explicit GeneralPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* menuOuter = nullptr;
        addCard(&menuOuter, QStringLiteral("previewGeneralTrayCard"));
        m_localeLabel = addLabel(this, menuOuter, QString(),
                                 styles::opticsTelemetryColor(m_ctx->scheme),
                                 styles::opticsMonoFont(10, true));
        m_menuBox = new QWidget(this);
        m_menuBox->setAutoFillBackground(false);
        m_menuBoxLayout = new QVBoxLayout(m_menuBox);
        m_menuBoxLayout->setContentsMargins(0, 0, 0, 0);
        m_menuBoxLayout->setSpacing(1);
        menuOuter->addWidget(m_menuBox);
        m_actionStatus = addLabel(this, menuOuter, QString(), m_ctx->scheme.map.colorTextTertiary,
                                  fontPx(11));

        QVBoxLayout* statusLayout = nullptr;
        addCard(&statusLayout, QStringLiteral("previewGeneralStatusCard"));
        m_status = addTelemetry(this, statusLayout);

        connect(&LanguageManager::instance(), &LanguageManager::languageChanged, this,
                [this](const QString&, const QLocale&) { retranslate(); });
        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Tray menu and startup"); }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        QPalette lp = m_localeLabel->palette();
        lp.setColor(QPalette::WindowText, styles::opticsTelemetryColor(m_ctx->scheme));
        m_localeLabel->setPalette(lp);
        QPalette ap = m_actionStatus->palette();
        ap.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
        m_actionStatus->setPalette(ap);
        refreshTelemetryFonts();
        m_menuSignature.clear();
        refreshValues();
    }

    void retranslate() override {
        m_actionStatus->setText(previewTr("Menu rows mirror the selected application language"));
        m_menuSignature.clear();
        PreviewPanelBase::retranslate();
        refreshTelemetryFonts();
    }

    void refreshValues() override {
        const QString lang = languageCode();
        const bool autoStart =
            m_ctx->session.switchValue(SettingsSwitchBinding::AutoStartAtBoot);
        const QString sig = lang + (autoStart ? QStringLiteral("|1") : QStringLiteral("|0")) +
                            QStringLiteral("|") + previewTr("Enabled");
        if (sig != m_menuSignature) {
            m_menuSignature = sig;
            rebuildMenu(lang, autoStart);
        }
        m_localeLabel->setText(localeTag(lang));
        m_status->setRows({
            {previewTr("Locale"), localeTag(lang)},
            {previewTr("Startup entry"), autoStart ? previewTr("Enabled") : previewTr("Disabled")},
            {previewTr("Theme mode"), themeModeLabel()},
        });
    }

  private:
    struct MenuText {
        QString capture;
        QString scrolling;
        QString recording;
        QString pin;
        QString folder;
        QString startup;
        QString settings;
        QString quit;
    };

    static MenuText menuText(const QString& lang) {
        if (lang.startsWith(QStringLiteral("zh_TW"))) {
            return {QStringLiteral("螢幕截圖"), QStringLiteral("捲動截圖"),
                    QStringLiteral("螢幕錄製"), QStringLiteral("釘選到螢幕"),
                    QStringLiteral("開啟圖片目錄"), QStringLiteral("開機自動啟動"),
                    QStringLiteral("設定…"), QStringLiteral("結束 Snow Shot")};
        }
        if (lang.startsWith(QStringLiteral("zh"))) {
            return {QStringLiteral("截图"), QStringLiteral("滚动截图"),
                    QStringLiteral("屏幕录制"), QStringLiteral("固定到屏幕"),
                    QStringLiteral("打开图像目录"), QStringLiteral("开机自动启动"),
                    QStringLiteral("设置…"), QStringLiteral("退出 Snow Shot")};
        }
        if (lang.startsWith(QStringLiteral("ru"))) {
            return {QStringLiteral("Снимок экрана"), QStringLiteral("Снимок с прокруткой"),
                    QStringLiteral("Запись экрана"), QStringLiteral("Закрепить на экране"),
                    QStringLiteral("Открыть папку снимков"),
                    QStringLiteral("Запускать при загрузке"), QStringLiteral("Настройки…"),
                    QStringLiteral("Выход из Snow Shot")};
        }
        return {QStringLiteral("Screenshot"), QStringLiteral("Scrolling screenshot"),
                QStringLiteral("Screen recording"), QStringLiteral("Pin to screen"),
                QStringLiteral("Open screenshots folder"), QStringLiteral("Launch at startup"),
                QStringLiteral("Settings…"), QStringLiteral("Quit Snow Shot")};
    }

    QString languageCode() const {
        QString lang = m_ctx->session.selectValue(SettingsSelectBinding::Language).toString();
        if (lang.isEmpty()) {
            lang = snow_shot::storage::InterfaceSettings().language();
        }
        if (lang.isEmpty() || lang == QStringLiteral("system")) {
            lang = LanguageManager::instance().currentLocale().name().left(5);
        }
        return lang;
    }

    static QString localeTag(const QString& lang) {
        if (lang.startsWith(QStringLiteral("zh_TW"))) {
            return QStringLiteral("zh-TW");
        }
        if (lang.startsWith(QStringLiteral("zh"))) {
            return QStringLiteral("zh-CN");
        }
        if (lang.startsWith(QStringLiteral("ru"))) {
            return QStringLiteral("ru-RU");
        }
        return QStringLiteral("en-US");
    }

    QString themeModeLabel() const {
        const QString mode = snow_shot::storage::InterfaceSettings().themeMode();
        if (mode == QStringLiteral("dark")) {
            return previewTr("Dark");
        }
        if (mode == QStringLiteral("light")) {
            return previewTr("Light");
        }
        return previewTr("Follow system");
    }

    class MenuRow final : public QFrame {
      public:
        explicit MenuRow(const QString& text, bool checked, bool accent, QWidget* parent,
                         std::function<void()> onClick)
            : QFrame(parent), m_text(text), m_checked(checked), m_accent(accent),
              m_onClick(std::move(onClick)) {
            setFixedHeight(28);
            setCursor(Qt::PointingHandCursor);
            setMouseTracking(true);
            setAutoFillBackground(false);
        }

      protected:
        void enterEvent(QEnterEvent* e) override {
            QFrame::enterEvent(e);
            update();
        }
        void leaveEvent(QEvent* e) override {
            QFrame::leaveEvent(e);
            update();
        }
        void mouseReleaseEvent(QMouseEvent* e) override {
            QFrame::mouseReleaseEvent(e);
            if (e->button() == Qt::LeftButton && m_onClick) {
                m_onClick();
            }
        }
        void paintEvent(QPaintEvent*) override {
            QPainter p(this);
            p.setRenderHint(QPainter::Antialiasing, true);
            const auto& scheme =
                styles::ThemeManager::instance().themeColorScheme();
            if (underMouse()) {
                p.setPen(Qt::NoPen);
                p.setBrush(scheme.map.colorFillSecondary);
                p.drawRoundedRect(rect(), 3, 3);
            }
            p.setFont(fontPx(12));
            p.setPen(m_accent ? scheme.map.colorText : scheme.map.colorTextSecondary);
            p.drawText(QRect(8, 0, width() - 34, height()),
                       Qt::AlignVCenter | Qt::AlignLeft, m_text);
            if (m_checked) {
                p.setPen(scheme.map.colorPrimary);
                p.drawText(QRect(width() - 28, 0, 22, height()),
                           Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("✓"));
            }
        }

      private:
        QString m_text;
        bool m_checked;
        bool m_accent;
        std::function<void()> m_onClick;
    };

    void rebuildMenu(const QString& lang, bool autoStart) {
        while (QLayoutItem* item = m_menuBoxLayout->takeAt(0)) {
            if (item->widget() != nullptr) {
                item->widget()->deleteLater();
            }
            delete item;
        }
        const auto t = menuText(lang);
        auto addRow = [&](const QString& text, bool checked, bool accent,
                          std::function<void()> onClick) {
            auto* row = new MenuRow(text, checked, accent, m_menuBox, std::move(onClick));
            m_menuBoxLayout->addWidget(row);
        };
        addRow(t.capture, false, true, [this, label = t.capture] {
            m_actionStatus->setText(previewTr("Menu preview: %1").arg(label));
        });
        addRow(t.scrolling, false, false, [this, label = t.scrolling] {
            m_actionStatus->setText(previewTr("Menu preview: %1").arg(label));
        });
        addRow(t.recording, false, false, [this, label = t.recording] {
            m_actionStatus->setText(previewTr("Menu preview: %1").arg(label));
        });
        addRow(t.pin, false, false, [this, label = t.pin] {
            m_actionStatus->setText(previewTr("Menu preview: %1").arg(label));
        });
        addRow(t.folder, false, false, [this, label = t.folder] {
            m_actionStatus->setText(previewTr("Menu preview: %1").arg(label));
        });
        addRow(t.startup, autoStart, true, [this, autoStart] {
            static_cast<void>(m_ctx->session.applySwitchValue(
                SettingsSwitchBinding::AutoStartAtBoot, !autoStart));
        });
        addRow(t.settings, false, false, [this] {
            m_actionStatus->setText(previewTr("You are already in settings"));
        });
        addRow(t.quit, false, false, [this] {
            m_actionStatus->setText(previewTr("Preview only — not triggered"));
        });
    }

    QString m_menuSignature;
    QLabel* m_localeLabel = nullptr;
    QLabel* m_actionStatus = nullptr;
    QWidget* m_menuBox = nullptr;
    QVBoxLayout* m_menuBoxLayout = nullptr;
    TelemetryBlock* m_status = nullptr;
};

// ══════════════════════════════════════════════════════════════
// 3. Appearance: window skin stage
// ══════════════════════════════════════════════════════════════
class SkinPreviewPanel final : public PreviewPanelBase {
  public:
    explicit SkinPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewSkinStageCard"));
        m_stage = new CallbackCanvas(this);
        m_stage->setObjectName(QStringLiteral("previewSkinCanvas"));
        m_stage->setFixedHeight(236);
        m_stage->onPaint = [this](QPainter& p) { paintStage(p); };
        cardLayout->addWidget(m_stage);

        m_sampleCheck = new QCheckBox(this);
        m_sampleCheck->setMinimumWidth(0);
        m_sampleCheck->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        m_sampleCheck->setObjectName(QStringLiteral("previewSkinSampleCheck"));
        m_sampleCheck->setChecked(true);
        cardLayout->addWidget(m_sampleCheck);
        connect(m_sampleCheck, &QCheckBox::toggled, this,
                [this](bool) { m_stage->update(); });

        m_tele = addTelemetry(this, cardLayout);
        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Window skin stage"); }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        QPalette cp = m_sampleCheck->palette();
        cp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextSecondary);
        m_sampleCheck->setPalette(cp);
        refreshTelemetryFonts();
        m_stage->update();
    }

    void retranslate() override {
        m_sampleCheck->setText(previewTr("Use sample backdrop when no skin path is set"));
        PreviewPanelBase::retranslate();
        refreshTelemetryFonts();
        refreshValues();
    }

    void refreshValues() override {
        const QString path = m_ctx->session.filePathValue(SettingsFilePathBinding::SkinPath);
        if (path != m_cachedPath) {
            m_cachedPath = path;
            m_cachedCustom = QPixmap(path);
        }
        const int opacity = m_ctx->session.sliderValue(SettingsSliderBinding::SkinOpacity);
        const int blur = m_ctx->session.sliderValue(SettingsSliderBinding::SkinBlurLevel);
        const int mask = m_ctx->session.sliderValue(SettingsSliderBinding::SkinMaskOpacity);
        const QString mode =
            m_ctx->session.selectValue(SettingsSelectBinding::SkinDisplayMode).toString();
        const QString pos =
            m_ctx->session.selectValue(SettingsSelectBinding::SkinPosition).toString();
        m_tele->setRows({
            {previewTr("Theme mode"), themeModeText()},
            {previewTr("Primary color"),
             m_ctx->session.colorValue(SettingsColorBinding::ThemePrimaryColor)
                 .name()
                 .toUpper()},
            {previewTr("Skin opacity"), QStringLiteral("%1%").arg(opacity)},
            {previewTr("Skin blur"), QStringLiteral("%1 px").arg(blur)},
            {previewTr("Mask opacity"), QStringLiteral("%1%").arg(mask)},
            {previewTr("Skin layout"), (mode.isEmpty() ? QStringLiteral("overlay") : mode) +
                                           QStringLiteral(" · ") +
                                           (pos.isEmpty() ? QStringLiteral("center") : pos)},
        });
        m_stage->update();
    }

  private:
    QString themeModeText() const {
        const QString mode = snow_shot::storage::InterfaceSettings().themeMode();
        const QString effective =
            m_ctx->scheme.appearance == styles::ThemeAppearance::Dark ? QStringLiteral("dark")
                                                                      : QStringLiteral("light");
        return (mode.isEmpty() ? QStringLiteral("system") : mode) + QStringLiteral(" → ") + effective;
    }

    QPixmap samplePixmap() {
        if (m_samplePixmap.isNull()) {
            QImage img(640, 400, QImage::Format_RGB32);
            QPainter p(&img);
            drawSnowScene(p, QRectF(0, 0, 640, 400), m_ctx->scheme.map.colorPrimary);
            p.end();
            m_samplePixmap = QPixmap::fromImage(img);
        }
        return m_samplePixmap;
    }

    void paintStage(QPainter& p) {
        const QRectF r(0, 0, m_stage->width(), m_stage->height());
        p.fillRect(r, m_ctx->scheme.map.colorBgLayout);
        p.save();
        p.setClipRect(r);

        const bool hasCustom = !m_cachedCustom.isNull();
        QPixmap base = hasCustom ? m_cachedCustom : samplePixmap();
        if (hasCustom || m_sampleCheck->isChecked()) {
            const int blur = m_ctx->session.sliderValue(SettingsSliderBinding::SkinBlurLevel);
            if (blur != m_lastBlur || m_blurredBase.isNull() || m_blurredCustom != hasCustom) {
                m_lastBlur = blur;
                m_blurredBase = blurredPixmap(base, blur);
                m_blurredCustom = hasCustom;
            }
            const QPixmap& img = m_blurredBase;
            const QString mode =
                m_ctx->session.selectValue(SettingsSelectBinding::SkinDisplayMode).toString();
            const QString pos =
                m_ctx->session.selectValue(SettingsSelectBinding::SkinPosition).toString();
            const QPointF anchor =
                anchorFraction(pos.isEmpty() ? QStringLiteral("center") : pos);
            const bool contain = mode == QStringLiteral("contain");
            const qreal scale = contain ? qMin(r.width() / img.width(), r.height() / img.height())
                                        : qMax(r.width() / img.width(), r.height() / img.height());
            const QSizeF scaledSize(img.width() * scale, img.height() * scale);
            const QPointF topLeft(r.left() + (r.width() - scaledSize.width()) * anchor.x(),
                                  r.top() + (r.height() - scaledSize.height()) * anchor.y());
            const int opacity =
                m_ctx->session.sliderValue(SettingsSliderBinding::SkinOpacity);
            p.setOpacity(qBound(0.0, opacity / 100.0, 1.0));
            p.drawPixmap(QRectF(topLeft, scaledSize), img, QRectF(img.rect()));
            p.setOpacity(1.0);
        }

        // Miniature Snow Shot window with theme background mask at MaskOpacity.
        const QRectF win(r.left() + r.width() * 0.07, r.top() + r.height() * 0.13, r.width() * 0.86,
                         r.height() * 0.76);
        p.setPen(QPen(styles::opticsHairlineColor(m_ctx->scheme), 1));
        p.setBrush(m_ctx->scheme.map.colorBgContainer);
        p.drawRoundedRect(win, 5, 5);

        const int maskPct =
            m_ctx->session.sliderValue(SettingsSliderBinding::SkinMaskOpacity);
        QColor maskColor = m_ctx->scheme.map.colorBgLayout;
        maskColor.setAlphaF(qBound(0.0, maskPct / 100.0, 1.0));
        p.save();
        p.setClipRect(win);
        p.fillRect(win, maskColor);

        // Mini titlebar
        p.fillRect(QRectF(win.left(), win.top(), win.width(), 22), m_ctx->scheme.map.colorBgLayout);
        p.setPen(Qt::NoPen);
        p.setBrush(m_ctx->scheme.map.colorPrimary);
        p.drawRoundedRect(QRectF(win.left() + 9, win.top() + 8, 6, 6), 1, 1);
        p.setPen(m_ctx->scheme.map.colorText);
        p.setFont(fontPx(9, QFont::DemiBold));
        p.drawText(QRectF(win.left() + 21, win.top(), win.width() - 30, 22), Qt::AlignVCenter,
                   QStringLiteral("Snow Shot"));

        // Mini sidebar + active item accent
        const qreal sbW = win.width() * 0.24;
        p.fillRect(QRectF(win.left(), win.top() + 22, sbW, win.height() - 22),
                   styles::opticsChassisColor(m_ctx->scheme));
        for (int i = 0; i < 4; ++i) {
            const QRectF pill(win.left() + 7, win.top() + 32 + i * 19, sbW - 14, 11);
            p.setPen(Qt::NoPen);
            p.setBrush(i == 1 ? m_ctx->scheme.map.colorPrimary
                              : m_ctx->scheme.map.colorFillSecondary);
            p.drawRoundedRect(pill, 2, 2);
        }
        // Mini setting rows with accent switches
        const qreal contentLeft = win.left() + sbW + 12;
        const qreal contentW = win.width() - sbW - 24;
        for (int i = 0; i < 3; ++i) {
            const QRectF rowRect(contentLeft, win.top() + 34 + i * 32, contentW, 25);
            p.setPen(QPen(styles::opticsHairlineColor(m_ctx->scheme), 1));
            p.setBrush(m_ctx->scheme.map.colorBgContainer);
            p.drawRoundedRect(rowRect, 3, 3);
            p.setPen(Qt::NoPen);
            p.setBrush(m_ctx->scheme.map.colorFillSecondary);
            p.drawRoundedRect(QRectF(rowRect.left() + 7, rowRect.center().y() - 3, 38, 6), 2, 2);
            const bool on = i != 1;
            QRectF track(rowRect.right() - 28, rowRect.center().y() - 6, 20, 12);
            p.setBrush(on ? m_ctx->scheme.map.colorPrimary : m_ctx->scheme.map.colorBorder);
            p.drawRoundedRect(track, 3, 3);
            p.setBrush(m_ctx->scheme.map.colorWhite);
            p.drawRoundedRect(QRectF(track.left() + (on ? 10 : 2), track.top() + 2, 8, 8), 1, 1);
        }
        p.restore();
        p.restore();
    }

    CallbackCanvas* m_stage = nullptr;
    QCheckBox* m_sampleCheck = nullptr;
    TelemetryBlock* m_tele = nullptr;
    QPixmap m_samplePixmap;
    QPixmap m_cachedCustom;
    QString m_cachedPath;
    QPixmap m_blurredBase;
    int m_lastBlur = -1;
    bool m_blurredCustom = false;
};

// ══════════════════════════════════════════════════════════════
// 4. Screenshots: interactive viewfinder with pixel loupe
// ══════════════════════════════════════════════════════════════
class ViewfinderPreviewPanel final : public PreviewPanelBase {
  public:
    explicit ViewfinderPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewViewfinderCard"));
        m_canvas = new CallbackCanvas(this, true);
        m_canvas->setObjectName(QStringLiteral("previewViewfinderCanvas"));
        m_canvas->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        m_canvas->setMinimumHeight(170);
        m_canvas->setCursor(Qt::CrossCursor);
        m_canvas->setFocusPolicy(Qt::StrongFocus);
        m_canvas->onHeightForWidth = [](int w) { return qRound(w * 0.62); };
        m_canvas->onPaint = [this](QPainter& p) { paintViewfinder(p); };
        m_canvas->onMousePress = [this](QMouseEvent* e) { onPress(e); };
        m_canvas->onMouseMove = [this](QMouseEvent* e) { onMove(e); };
        m_canvas->onMouseRelease = [this](QMouseEvent* e) { onRelease(e); };
        m_canvas->onMouseDoubleClick = [this](QMouseEvent* e) {
            Q_UNUSED(e)
            triggerShutter();
        };
        m_canvas->onLeave = [this]() {
            if (!m_dragMode) {
                m_cursorInside = false;
            }
        };
        m_canvas->onKeyPress = [this](QKeyEvent* e) {
            if (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return ||
                e->key() == Qt::Key_Enter) {
                triggerShutter();
                e->accept();
            } else if (e->key() == Qt::Key_G) {
                m_guidesOn = !m_guidesOn;
                m_guideBtn->setText(m_guidesOn ? previewTr("Guides: on") : previewTr("Guides: off"));
                e->accept();
            } else {
                e->ignore();
            }
        };
        cardLayout->addWidget(m_canvas);

        // Readout grid (X / Y / W / H)
        auto* roHost = new QWidget(this);
        roHost->setAutoFillBackground(false);
        auto* roGrid = new QGridLayout(roHost);
        roGrid->setContentsMargins(0, 0, 0, 0);
        roGrid->setHorizontalSpacing(6);
        roGrid->setVerticalSpacing(0);
        const char* names[4] = {"X", "Y", "W", "H"};
        for (int i = 0; i < 4; ++i) {
            auto* cell = new QWidget(roHost);
            cell->setAutoFillBackground(false);
            auto* v = new QVBoxLayout(cell);
            v->setContentsMargins(5, 4, 5, 4);
            v->setSpacing(2);
            auto* key = new QLabel(QString::fromLatin1(names[i]), cell);
            key->setFont(styles::opticsMonoFont(9));
            QPalette kp = key->palette();
            kp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
            key->setPalette(kp);
            m_roValues[i] = new QLabel(QStringLiteral("—"), cell);
            styleMonoValueLabel(m_roValues[i], m_ctx);
            v->addWidget(key);
            v->addWidget(m_roValues[i]);
            roGrid->addWidget(cell, 0, i);
            m_roFrames.push_back(cell);
        }
        cardLayout->addWidget(roHost);

        auto* hexRow = new QHBoxLayout();
        hexRow->setContentsMargins(4, 2, 4, 2);
        hexRow->setSpacing(8);
        m_hexSwatch = new QFrame(this);
        m_hexSwatch->setFixedSize(14, 14);
        m_hexSwatch->setFrameShape(QFrame::NoFrame);
        m_hexSwatch->setAutoFillBackground(true);
        m_hexLabel = makeLabel(this, QStringLiteral("#000000"), styles::opticsTelemetryColor(m_ctx->scheme),
                               styles::opticsMonoFont(11, true));
        m_hexLabel->setObjectName(QStringLiteral("previewViewfinderHex"));
        m_rgbLabel = makeLabel(this, QString(), m_ctx->scheme.map.colorTextTertiary,
                               styles::opticsMonoFont(9));
        hexRow->addWidget(m_hexSwatch, 0, Qt::AlignVCenter);
        hexRow->addWidget(m_hexLabel, 0, Qt::AlignVCenter);
        hexRow->addStretch(1);
        hexRow->addWidget(m_rgbLabel, 0, Qt::AlignVCenter);
        cardLayout->addLayout(hexRow);

        auto* btnRow = new QHBoxLayout();
        btnRow->setContentsMargins(0, 0, 0, 0);
        btnRow->setSpacing(6);
        m_snapBtn = makePreviewButton(this, QString(), true, [this]() { triggerShutter(); });
        m_snapBtn->setObjectName(QStringLiteral("previewShutterButton"));
        m_resetSelBtn = makePreviewButton(this, QString(), false, [this]() {
            animateSelectionTo(defaultSelection());
        });
        m_resetSelBtn->setObjectName(QStringLiteral("previewResetSelectionButton"));
        m_guideBtn = makePreviewButton(this, QString(), false, [this]() {
            m_guidesOn = !m_guidesOn;
            m_guideBtn->setText(m_guidesOn ? previewTr("Guides: on")
                                          : previewTr("Guides: off"));
            m_canvas->update();
        });
        m_guideBtn->setObjectName(QStringLiteral("previewToggleGuidesButton"));
        btnRow->addWidget(m_snapBtn, 1);
        btnRow->addWidget(m_resetSelBtn, 1);
        btnRow->addWidget(m_guideBtn, 1);
        cardLayout->addLayout(btnRow);

        m_statusLabel = addLabel(this, cardLayout, QString(), m_ctx->scheme.map.colorTextTertiary,
                                 fontPx(11));
        m_statusLabel->setObjectName(QStringLiteral("previewViewfinderStatus"));

        QVBoxLayout* pipeLayout = nullptr;
        addCard(&pipeLayout, QStringLiteral("previewCapturePipelineCard"));
        m_pipeline = addTelemetry(this, pipeLayout);

        buildScene();
        m_tickTimer = new QTimer(this);
        m_tickTimer->setInterval(16);
        connect(m_tickTimer, &QTimer::timeout, this, [this]() { onTick(); });

        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Live viewfinder"); }

    void retranslate() override {
        m_snapBtn->setText(previewTr("Trigger shutter"));
        m_resetSelBtn->setText(previewTr("Reset selection"));
        m_guideBtn->setText(m_guidesOn ? previewTr("Guides: on") : previewTr("Guides: off"));
        PreviewPanelBase::retranslate();
        refreshTelemetryFonts();
        refreshValues();
    }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        for (auto* ro : m_roFrames) {
            QPalette rp = ro->palette();
            rp.setColor(QPalette::Window, m_ctx->scheme.map.colorBgLayout);
            ro->setAutoFillBackground(true);
            ro->setPalette(rp);
            const auto labels = ro->findChildren<QLabel*>();
            for (auto* l : labels) {
                if (l != m_roValues[0] && l != m_roValues[1] && l != m_roValues[2] &&
                    l != m_roValues[3]) {
                    QPalette kp = l->palette();
                    kp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
                    l->setPalette(kp);
                }
            }
        }
        for (int i = 0; i < 4; ++i) {
            styleMonoValueLabel(m_roValues[i], m_ctx);
        }
        QPalette hexPal = m_hexLabel->palette();
        hexPal.setColor(QPalette::WindowText, styles::opticsTelemetryColor(m_ctx->scheme));
        m_hexLabel->setPalette(hexPal);
        QPalette stPal = m_statusLabel->palette();
        stPal.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
        m_statusLabel->setPalette(stPal);
        refreshTelemetryFonts();
        m_canvas->update();
    }

    void refreshValues() override {
        const bool guideSetting = m_ctx->session.switchValue(SettingsSwitchBinding::ShowGuidesByDefault);
        if (guideSetting != m_lastGuideSetting) {
            m_lastGuideSetting = guideSetting;
            m_guidesOn = guideSetting;
        }
        m_guideBtn->setText(m_guidesOn ? previewTr("Guides: on") : previewTr("Guides: off"));
        refreshPipeline();
        updateReadouts();
        m_canvas->update();
    }

  private:
    struct SceneRegion {
        QRectF frac;
        bool subElement = false;
        QString properName;
    };

    static QVector<SceneRegion> regions() {
        return {
            {QRectF(0.07, 0.09, 0.50, 0.62), false, QStringLiteral("Visual Studio Code")},
            {QRectF(0.40, 0.22, 0.52, 0.57), false, QStringLiteral("Snow Shot")},
            {QRectF(0.40, 0.22, 0.52, 0.07), true, QString()},
            {QRectF(0.43, 0.32, 0.46, 0.08), true, QString()},
            {QRectF(0.43, 0.68, 0.16, 0.10), true, QString()},
            {QRectF(0.09, 0.62, 0.45, 0.09), true, QString()},
        };
    }

    QRectF toWidgetRect(const QRectF& frac) const {
        return QRectF(frac.x() * m_canvas->width(), frac.y() * m_canvas->height(),
                      frac.width() * m_canvas->width(), frac.height() * m_canvas->height());
    }

    QRectF findCandidate(const QPointF& pt, bool* windowRegion) const {
        const QString smart =
            m_ctx->session.selectValue(SettingsSelectBinding::SmartSelection).toString();
        if (smart == QStringLiteral("disabled")) {
            return {};
        }
        const auto regs = regions();
        if (smart != QStringLiteral("window")) {
            for (int i = static_cast<int>(regs.size()) - 1; i >= 2; --i) {
                const QRectF r = toWidgetRect(regs.at(i).frac);
                if (r.contains(pt)) {
                    if (windowRegion != nullptr) {
                        *windowRegion = false;
                    }
                    return r;
                }
            }
        }
        for (int i = 1; i >= 0; --i) {
            const QRectF r = toWidgetRect(regs.at(i).frac);
            if (r.contains(pt)) {
                if (windowRegion != nullptr) {
                    *windowRegion = true;
                }
                return r;
            }
        }
        return {};
    }

    QRectF defaultSelection() const {
        return QRectF(m_canvas->width() * 0.20, m_canvas->height() * 0.18,
                      m_canvas->width() * 0.58, m_canvas->height() * 0.56);
    }

    void buildScene() {
        const int SW = 840, SH = 540;
        m_scene = QImage(SW, SH, QImage::Format_RGB32);
        QPainter p(&m_scene);
        drawSnowScene(p, QRectF(0, 0, SW, SH), m_ctx->scheme.map.colorPrimary);
        p.setRenderHint(QPainter::Antialiasing, true);

        const auto fracRect = [SW, SH](const QRectF& f) {
            return QRectF(f.x() * SW, f.y() * SH, f.width() * SW, f.height() * SH);
        };
        // Editor window matching regions().at(0)
        const QRectF editor = fracRect(regions().at(0).frac);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(QStringLiteral("#141B27")));
        p.drawRoundedRect(editor, 8, 8);
        p.setBrush(QColor(QStringLiteral("#1E293B")));
        p.drawRect(QRectF(editor.left(), editor.top(), editor.width(), 26));
        const QColor dotCols[3] = {QColor(QStringLiteral("#F87171")),
                                   QColor(QStringLiteral("#FBBF24")),
                                   QColor(QStringLiteral("#34D399"))};
        for (int i = 0; i < 3; ++i) {
            p.setBrush(dotCols[i]);
            p.drawEllipse(QPointF(editor.left() + 15 + i * 13, editor.top() + 13), 3.5, 3.5);
        }
        p.setBrush(QColor(QStringLiteral("#0F1622")));
        p.drawRect(QRectF(editor.left(), editor.top() + 26, 28, editor.height() - 26));
        const QColor codeCols[5] = {QColor(QStringLiteral("#67E8F9")),
                                    QColor(QStringLiteral("#C084FC")),
                                    QColor(QStringLiteral("#F59E0B")),
                                    QColor(QStringLiteral("#34D399")),
                                    QColor(QStringLiteral("#93C5FD"))};
        for (int r = 0; r < 18; ++r) {
            qreal x = editor.left() + 38 + (r % 3) * 12;
            const qreal y = editor.top() + 38 + r * 11.5;
            for (int seg = 0; seg < 4; ++seg) {
                const qreal len = 20 + ((r * 17 + seg * 29) % 48);
                if (x + len > editor.right() - 12) {
                    break;
                }
                p.setBrush(codeCols[(r + seg) % 5]);
                p.drawRoundedRect(QRectF(x, y - 6, len, 5.5), 1.5, 1.5);
                x += len + 8;
            }
        }
        p.fillRect(QRectF(editor.left() + 28, editor.bottom() - 44, editor.width() - 28, 44),
                   QColor(12, 20, 32, 235));
        p.fillRect(QRectF(editor.left(), editor.bottom() - 3, editor.width(), 3),
                   QColor(QStringLiteral("#38BDF8")));

        // Browser window matching regions().at(1)
        const QRectF browser = fracRect(regions().at(1).frac);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(QStringLiteral("#F4F7FB")));
        p.drawRoundedRect(browser, 8, 8);
        p.setBrush(QColor(QStringLiteral("#E2E8F0")));
        p.drawRect(QRectF(browser.left(), browser.top(), browser.width(), 28));
        p.setBrush(QColor(QStringLiteral("#FFFFFF")));
        p.drawRoundedRect(QRectF(browser.left() + 20, browser.top() + 36, browser.width() - 40, 24),
                          12, 12);
        QLinearGradient hg(browser.topLeft(), QPointF(browser.right(), browser.center().y()));
        hg.setColorAt(0, QColor(QStringLiteral("#1E3A8A")));
        hg.setColorAt(1, QColor(QStringLiteral("#38BDF8")));
        p.setBrush(hg);
        p.drawRoundedRect(QRectF(browser.left() + 20, browser.top() + 70, browser.width() - 40, 46),
                          6, 6);
        for (int r = 0; r < 3; ++r) {
            p.setBrush(QColor(QStringLiteral("#CBD5E1")));
            p.drawRoundedRect(QRectF(browser.left() + 22, browser.top() + 128 + r * 14,
                                     browser.width() - 70 - r * 24, 6),
                              3, 3);
        }
        p.setBrush(m_ctx->scheme.map.colorPrimary);
        p.drawRoundedRect(QRectF(browser.left() + 24, browser.top() + 182, 84, 26), 5, 5);

        // Taskbar
        p.fillRect(QRectF(0, SH - 30, SW, 30), QColor(14, 22, 36, 230));
        for (int i = 0; i < 7; ++i) {
            p.setBrush(codeCols[i % 5]);
            p.drawRoundedRect(QRectF(SW / 2 - 90 + i * 26, SH - 23, 16, 16), 4, 4);
        }
        p.end();
    }

    QPointF cursorScenePos() const {
        const qreal w = qMax(1, m_canvas->width());
        const qreal h = qMax(1, m_canvas->height());
        return QPointF(qBound(0.0, m_cursor.x() / w * 840.0, 839.0),
                       qBound(0.0, m_cursor.y() / h * 540.0, 539.0));
    }

    QColor sampleColor() const {
        const QPointF sp = cursorScenePos();
        return m_scene.pixelColor(qRound(sp.x()), qRound(sp.y()));
    }

    bool pickerVisible() const {
        const QString mode =
            m_ctx->session.selectValue(SettingsSelectBinding::ColorPickerDisplayMode).toString();
        if (mode == QStringLiteral("always_show")) {
            return true;
        }
        if (mode == QStringLiteral("always_hide")) {
            return false;
        }
        if (mode == QStringLiteral("hide_outside_selection")) {
            return m_cursorInside && m_selection.contains(m_cursor);
        }
        return m_guidesOn;
    }

    struct ToolHit {
        QRectF rect;
        QString action;
    };

    QVector<ToolHit> toolbarHits() const {
        QVector<ToolHit> hits;
        if (!m_ctx->session.switchValue(SettingsSwitchBinding::ShowEditSelectionToolbar)) {
            return hits;
        }
        const int pillCount = 8; // 6 tools + close + confirm
        const qreal pw = 34, gap = 4, pad = 6, h = 26;
        const qreal totalW = pillCount * pw + (pillCount - 1) * gap + pad * 2;
        qreal x = m_selection.center().x() - totalW / 2.0;
        x = qBound(6.0, x, qMax(6.0, m_canvas->width() - totalW - 6.0));
        qreal y = m_selection.bottom() + 9;
        if (y + h > m_canvas->height() - 28) {
            y = m_selection.top() - h - 9;
        }
        y = qMax(6.0, y);
        for (int i = 0; i < pillCount; ++i) {
            const QString action = i < 6 ? QStringLiteral("tool") : (i == 6 ? QStringLiteral("cancel")
                                                                          : QStringLiteral("confirm"));
            hits.push_back({QRectF(x + i * (pw + gap) + pad, y + pad - 2, pw, h - 4), action});
        }
        return hits;
    }

    void drawToolbar(QPainter& p) {
        const auto hits = toolbarHits();
        if (hits.isEmpty()) {
            return;
        }
        const qreal left = hits.first().rect.left() - 6;
        const qreal top = hits.first().rect.top() - 2;
        const qreal right = hits.last().rect.right() + 6;
        const qreal bottom = hits.last().rect.bottom() + 2;
        p.save();
        const int hintOpacity =
            m_ctx->session.sliderValue(SettingsSliderBinding::ShortcutHintOpacity);
        p.setOpacity(qBound(0.06, hintOpacity / 100.0, 1.0));
        p.setPen(QPen(m_ctx->scheme.map.colorBorder, 1));
        p.setBrush(QColor(19, 28, 41, 245));
        p.drawRoundedRect(QRectF(left, top, right - left, bottom - top), 5, 5);
        for (int i = 0; i < hits.size(); ++i) {
            const QRectF r = hits.at(i).rect;
            const bool confirm = hits.at(i).action == QStringLiteral("confirm");
            const bool cancel = hits.at(i).action == QStringLiteral("cancel");
            if (confirm) {
                p.setBrush(m_ctx->scheme.map.colorPrimary);
            } else if (i == m_activeTool) {
                p.setBrush(m_ctx->scheme.map.colorPrimaryBg);
            } else {
                p.setBrush(Qt::NoBrush);
            }
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r, 3, 3);
            const QPointF c = r.center();
            if (cancel) {
                p.setPen(QPen(QColor(QStringLiteral("#CBD5E1")), 1.6));
                p.drawLine(c + QPointF(-4, -4), c + QPointF(4, 4));
                p.drawLine(c + QPointF(4, -4), c + QPointF(-4, 4));
            } else if (confirm) {
                p.setPen(QPen(m_ctx->scheme.map.colorWhite, 1.8, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(c + QPointF(-4, 0), c + QPointF(-1, 3.5));
                p.drawLine(c + QPointF(-1, 3.5), c + QPointF(5, -4));
            } else {
                // Simple geometric tool glyphs
                p.setPen(QPen(m_ctx->scheme.map.colorText, 1.3));
                p.setBrush(Qt::NoBrush);
                if (i == 0) {
                    p.drawRect(QRectF(c.x() - 5, c.y() - 4, 10, 8));
                } else if (i == 1) {
                    p.drawEllipse(c, 5, 4);
                } else if (i == 2) {
                    p.drawLine(c + QPointF(-5, 4), c + QPointF(5, -4));
                    p.drawLine(c + QPointF(5, -4), c + QPointF(1, -4));
                    p.drawLine(c + QPointF(5, -4), c + QPointF(5, 0));
                } else if (i == 3) {
                    p.drawLine(c + QPointF(-5, 4), c + QPointF(3, -4));
                    p.drawLine(c + QPointF(-3, 5), c + QPointF(5, -3));
                } else if (i == 4) {
                    p.setFont(fontPx(10, QFont::Bold));
                    p.drawText(r, Qt::AlignCenter, QStringLiteral("T"));
                } else {
                    p.fillRect(QRectF(c.x() - 5, c.y() - 5, 4, 4), m_ctx->scheme.map.colorText);
                    p.fillRect(QRectF(c.x() + 1, c.y() - 5, 4, 4), m_ctx->scheme.map.colorText);
                    p.fillRect(QRectF(c.x() - 5, c.y() + 1, 4, 4), m_ctx->scheme.map.colorText);
                    p.fillRect(QRectF(c.x() + 1, c.y() + 1, 4, 4), m_ctx->scheme.map.colorText);
                }
            }
        }
        p.restore();
    }

    void drawLoupe(QPainter& p) {
        const qreal inner = qMin(108.0, m_canvas->width() * 0.27);
        const qreal barH = 22;
        const qreal totalH = inner + barH + 6;
        qreal lx = m_cursor.x() + 26;
        if (lx + inner + 6 > m_canvas->width() - 6) {
            lx = m_cursor.x() - inner - 26;
        }
        qreal ly = m_cursor.y() + 24;
        if (ly + totalH > m_canvas->height() - 28) {
            ly = m_cursor.y() - totalH - 24;
        }
        lx = qBound(6.0, lx, qMax(6.0, m_canvas->width() - inner - 12.0));
        ly = qMax(6.0, ly);

        p.save();
        p.setPen(QPen(m_ctx->scheme.map.colorPrimary, 1.5));
        p.setBrush(QColor(13, 21, 34, 245));
        p.drawRoundedRect(QRectF(lx - 3, ly - 3, inner + 6, totalH), 6, 6);

        p.save();
        p.setClipRect(QRectF(lx, ly, inner, inner));
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        const QPointF sp = cursorScenePos();
        const qreal srcSpan = 8.0 * 840.0 / qMax(200, m_canvas->width());
        QRectF src(sp.x() - srcSpan / 2.0, sp.y() - srcSpan / 2.0, srcSpan, srcSpan);
        src.moveLeft(qBound(0.0, src.left(), 840.0 - srcSpan));
        src.moveTop(qBound(0.0, src.top(), 540.0 - srcSpan));
        p.drawImage(QRectF(lx, ly, inner, inner), m_scene, src);

        const qreal step = inner / 8.0;
        p.setPen(QPen(QColor(255, 255, 255, 35), 1));
        for (int i = 1; i < 8; ++i) {
            p.drawLine(QPointF(lx + i * step, ly), QPointF(lx + i * step, ly + inner));
            p.drawLine(QPointF(lx, ly + i * step), QPointF(lx + inner, ly + i * step));
        }
        // Center pixel guide segments
        const qreal cx = lx + inner / 2.0, cy = ly + inner / 2.0;
        const qreal half = step * 0.5, seg = 9.0;
        const QColor guideCol =
            m_ctx->session.colorValue(SettingsColorBinding::ColorPickerCenterGuideLineColor);
        p.setPen(QPen(guideCol, 1.8));
        p.drawLine(QPointF(cx - half - seg, cy), QPointF(cx - half, cy));
        p.drawLine(QPointF(cx + half, cy), QPointF(cx + half + seg, cy));
        p.drawLine(QPointF(cx, cy - half - seg), QPointF(cx, cy - half));
        p.drawLine(QPointF(cx, cy + half), QPointF(cx, cy + half + seg));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(cx - half, cy - half, half * 2, half * 2));
        p.restore();

        const QColor sampled = sampleColor();
        p.setPen(Qt::NoPen);
        p.setBrush(sampled);
        p.drawRoundedRect(QRectF(lx + 4, ly + inner + 6, 14, 14), 2, 2);
        p.setPen(QColor(QStringLiteral("#EAF0F8")));
        p.setFont(styles::opticsMonoFont(10, true));
        p.drawText(QRectF(lx + 24, ly + inner + 4, inner - 24, barH), Qt::AlignVCenter,
                   sampled.name().toUpper());
        p.restore();
    }

    void paintBadges(QPainter& p) {
        const qreal w = m_canvas->width(), h = m_canvas->height();
        auto drawPill = [&](const QString& text, qreal x, qreal y, bool accentBg) {
            p.setFont(fontPx(10, QFont::DemiBold));
            const QFontMetrics fm(p.font());
            const qreal bw = fm.horizontalAdvance(text) + 14;
            const qreal bx = qBound(5.0, x, qMax(5.0, w - bw - 5.0));
            const QRectF box(bx, y, bw, 20);
            p.setPen(Qt::NoPen);
            p.setBrush(accentBg ? m_ctx->scheme.map.colorPrimary : QColor(11, 18, 30, 225));
            p.drawRoundedRect(box, 3, 3);
            p.setPen(accentBg ? m_ctx->scheme.map.colorWhite
                              : styles::opticsTelemetryColor(m_ctx->scheme));
            p.drawText(box, Qt::AlignCenter, text);
            return bw;
        };
        const qreal scaleX = 840.0 / qMax(1.0, w), scaleY = 540.0 / qMax(1.0, h);
        const QString sizeText = QStringLiteral("%1 × %2")
                                     .arg(qRound(m_selection.width() * scaleX))
                                     .arg(qRound(m_selection.height() * scaleY));
        const qreal sizeW = drawPill(sizeText, m_selection.left(), m_selection.top() - 26, false);
        if (m_ctx->session.switchValue(SettingsSwitchBinding::ScreenshotAreaTypeHint)) {
            bool isWindow = false;
            const QRectF cand = findCandidate(m_selection.center(), &isWindow);
            const bool snapped = !cand.isNull() &&
                                 qAbs(cand.width() - m_selection.width()) < 2.0 &&
                                 qAbs(cand.height() - m_selection.height()) < 2.0;
            QString kind = previewTr("Selection");
            if (snapped) {
                kind = isWindow ? previewTr("Window") : previewTr("Window element");
            }
            drawPill(kind, m_selection.left() + sizeW + 6, m_selection.top() - 26, true);
        }
        Q_UNUSED(h)
    }

    void paintViewfinder(QPainter& p) {
        ensureSelection();
        const QRectF bounds(0, 0, m_canvas->width(), m_canvas->height());
        p.save();
        p.setRenderHint(QPainter::Antialiasing, false);
        p.drawImage(bounds, m_scene, QRectF(m_scene.rect()));
        p.restore();

        // Smart hover candidate outline
        if (!m_dragMode && m_cursorInside &&
            m_ctx->session.selectValue(SettingsSelectBinding::SmartSelection).toString() !=
                QStringLiteral("disabled")) {
            const QRectF cand = findCandidate(m_cursor, nullptr);
            if (!cand.isNull()) {
                p.save();
                p.setPen(QPen(m_ctx->scheme.map.colorPrimary, 1.5, Qt::DashLine));
                p.setBrush(styles::opticsAlphaColor(m_ctx->scheme.map.colorPrimary, 0.06));
                p.drawRect(cand);
                p.restore();
            }
        }

        const QColor border =
            m_ctx->session.colorValue(SettingsColorBinding::SelectionBorderColor);
        const QColor mask =
            m_ctx->session.colorValue(SettingsColorBinding::SelectionMaskColor);
        if (m_selection.width() > 1 && m_selection.height() > 1) {
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(mask);
            p.drawRect(QRectF(0, 0, wSafe(), m_selection.top()));
            p.drawRect(QRectF(0, m_selection.bottom(), wSafe(),
                              qMax(0.0, hSafe() - m_selection.bottom())));
            p.drawRect(QRectF(0, m_selection.top(), qMax(0.0, m_selection.left()),
                              m_selection.height()));
            p.drawRect(QRectF(m_selection.right(), m_selection.top(),
                              qMax(0.0, wSafe() - m_selection.right()), m_selection.height()));
            p.restore();
        }

        // Grid guide lines inside selection
        if (m_selection.width() > 24 && m_selection.height() > 24) {
            p.save();
            QColor gc =
                m_ctx->session.colorValue(SettingsColorBinding::SelectionGridGuideLineColor);
            gc.setAlphaF(0.55f);
            p.setPen(QPen(gc, 1));
            for (int i = 1; i <= 2; ++i) {
                const qreal gx = m_selection.left() + m_selection.width() * i / 3.0;
                const qreal gy = m_selection.top() + m_selection.height() * i / 3.0;
                p.drawLine(QPointF(gx, m_selection.top()), QPointF(gx, m_selection.bottom()));
                p.drawLine(QPointF(m_selection.left(), gy), QPointF(m_selection.right(), gy));
            }
            p.restore();
        }

        // Selection border & handles
        if (m_selection.width() > 1) {
            p.save();
            p.setPen(QPen(border, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRect(m_selection);
            const qreal hw = 5;
            const QPointF c = m_selection.center();
            const QPointF pts[8] = {
                m_selection.topLeft(), QPointF(c.x(), m_selection.top()), m_selection.topRight(),
                QPointF(m_selection.left(), c.y()), QPointF(m_selection.right(), c.y()),
                m_selection.bottomLeft(), QPointF(c.x(), m_selection.bottom()),
                m_selection.bottomRight()};
            p.setBrush(Qt::white);
            for (const auto& pt : pts) {
                p.drawRect(QRectF(pt.x() - hw / 2, pt.y() - hw / 2, hw, hw));
            }
            // Selection center crosshair
            p.setPen(QPen(m_ctx->session.colorValue(SettingsColorBinding::SelectionCenterGuideLineColor),
                          1.5));
            p.drawLine(c + QPointF(-12, 0), c + QPointF(12, 0));
            p.drawLine(c + QPointF(0, -12), c + QPointF(0, 12));
            p.restore();
        }

        // Monitor center guide lines
        if (m_guidesOn) {
            p.save();
            QColor mc = m_ctx->session.colorValue(SettingsColorBinding::MonitorCenterGuideLineColor);
            mc.setAlphaF(0.7f);
            p.setPen(QPen(mc, 1, Qt::DashLine));
            p.drawLine(QPointF(wSafe() / 2, 0), QPointF(wSafe() / 2, hSafe()));
            p.drawLine(QPointF(0, hSafe() / 2), QPointF(wSafe(), hSafe() / 2));
            p.restore();
        }

        // Cursor crosshair lines
        if (m_guidesOn && m_cursorInside) {
            QColor cc = m_ctx->session.colorValue(SettingsColorBinding::CursorGuideLineColor);
            if (m_ctx->session.switchValue(SettingsSwitchBinding::AdaptiveGuideColors)) {
                const QColor bg = sampleColor();
                const qreal lum = 0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue();
                cc = lum > 140 ? QColor(QStringLiteral("#0F172A")) : Qt::white;
            }
            drawCrosshair(p, cc);
        }

        drawToolbar(p);
        paintBadges(p);

        if (m_cursorInside && pickerVisible()) {
            drawLoupe(p);
        }
        if (m_cursorInside) {
            p.setPen(QPen(Qt::white, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(m_cursor, 3, 3);
            if (!m_ctx->session.multiSelectValue(SettingsMultiSelectBinding::ScreenshotShowCursor)
                     .isEmpty()) {
                drawCursorArrow(p, m_cursor + QPointF(8, 8));
            }
        }
        if (m_flashAlpha > 0.0) {
            p.fillRect(bounds, QColor(255, 255, 255, static_cast<int>(m_flashAlpha * 230.0)));
        }
    }

    qreal wSafe() const { return qMax(1, m_canvas->width()); }
    qreal hSafe() const { return qMax(1, m_canvas->height()); }

    void drawCrosshair(QPainter& p, const QColor& color) {
        p.save();
        p.setPen(QPen(color, 1.2, Qt::DashLine));
        p.drawLine(QPointF(0, m_cursor.y()), QPointF(wSafe(), m_cursor.y()));
        p.drawLine(QPointF(m_cursor.x(), 0), QPointF(m_cursor.x(), hSafe()));
        p.restore();
    }

    void drawCursorArrow(QPainter& p, const QPointF& origin) {
        QPainterPath path;
        path.moveTo(origin);
        path.lineTo(origin + QPointF(0, 17));
        path.lineTo(origin + QPointF(4.5, 13));
        path.lineTo(origin + QPointF(7.5, 20));
        path.lineTo(origin + QPointF(10.5, 18.5));
        path.lineTo(origin + QPointF(7.5, 12));
        path.lineTo(origin + QPointF(13, 12));
        path.closeSubpath();
        p.save();
        p.setPen(QPen(QColor(QStringLiteral("#0F172A")), 1.4));
        p.setBrush(Qt::white);
        p.drawPath(path);
        p.restore();
    }

    void ensureSelection() {
        if (!m_selInit && m_canvas->width() > 180 && m_canvas->height() > 120) {
            m_selection = defaultSelection();
            m_target = m_selection;
            m_cursor = m_selection.center();
            m_selInit = true;
            updateReadouts();
        }
    }

    void onPress(QMouseEvent* event) {
        ensureSelection();
        const QPointF pt = event->pos();
        m_cursor = pt;
        m_cursorInside = true;
        const auto hits = toolbarHits();
        for (int i = 0; i < hits.size(); ++i) {
            if (hits.at(i).rect.contains(pt)) {
                if (hits.at(i).action == QStringLiteral("confirm")) {
                    triggerShutter();
                } else if (hits.at(i).action == QStringLiteral("cancel")) {
                    animateSelectionTo(defaultSelection());
                } else {
                    m_activeTool = i;
                    m_canvas->update();
                }
                updateReadouts();
                return;
            }
        }
        if (event->button() == Qt::LeftButton) {
            if (m_selection.width() > 12 &&
                m_selection.adjusted(6, 6, -6, -6).contains(pt)) {
                m_dragMode = 2;
                m_dragOffset = m_selection.topLeft() - pt;
            } else {
                m_dragMode = 1;
                m_dragStart = pt;
            }
        }
        updateReadouts();
        m_canvas->update();
    }

    void onMove(QMouseEvent* event) {
        const QPointF pt = event->pos();
        m_cursor = QPointF(qBound(0.0, pt.x(), wSafe()), qBound(0.0, pt.y(), hSafe()));
        m_cursorInside = true;
        if (m_dragMode == 1) {
            m_animating = false;
            m_selection = QRectF(m_dragStart, m_cursor).normalized();
            m_target = m_selection;
        } else if (m_dragMode == 2) {
            m_animating = false;
            QPointF topLeft = m_cursor + m_dragOffset;
            topLeft.setX(qBound(0.0, topLeft.x(), qMax(0.0, wSafe() - m_selection.width())));
            topLeft.setY(qBound(0.0, topLeft.y(), qMax(0.0, hSafe() - m_selection.height())));
            m_selection.moveTopLeft(topLeft);
            m_target = m_selection;
        }
        updateReadouts();
        m_canvas->update();
    }

    void onRelease(QMouseEvent* event) {
        Q_UNUSED(event)
        if (m_dragMode == 1) {
            if (m_selection.width() < 6 && m_selection.height() < 6) {
                bool isWin = false;
                const QRectF cand = findCandidate(m_cursor, &isWin);
                Q_UNUSED(isWin)
                if (!cand.isNull()) {
                    animateSelectionTo(cand);
                } else {
                    animateSelectionTo(QRectF(m_cursor.x() - 100, m_cursor.y() - 65, 200, 130));
                }
            }
        }
        m_dragMode = 0;
        updateReadouts();
        m_canvas->update();
    }

    void animateSelectionTo(const QRectF& target) {
        m_target = target;
        const QVariant v =
            m_ctx->session.selectValue(SettingsSelectBinding::SelectionTransitionAnimation);
        const int modeVal = v.isValid() ? v.toInt() : 32;
        m_animDuration = modeVal == 72 ? 150.0 : (modeVal == 0 ? 0.0 : 340.0);
        if (m_animDuration <= 0.0 || m_selection.width() < 1) {
            m_selection = target;
            m_animating = false;
            updateReadouts();
            m_canvas->update();
            return;
        }
        m_animFrom = m_selection;
        m_animClock.restart();
        m_animating = true;
        if (!m_tickTimer->isActive()) {
            m_tickTimer->start();
        }
    }

    void triggerShutter() {
        m_flashAlpha = 1.0;
        ++m_shutterCount;
        if (!m_tickTimer->isActive()) {
            m_tickTimer->start();
        }
        const qreal sx = 840.0 / wSafe(), sy = 540.0 / hSafe();
        const QString fmt =
            m_ctx->session.selectValue(SettingsSelectBinding::ScreenshotImageFormat).toString();
        m_statusLabel->setText(
            previewTr("Preview capture #%1 · %2 × %3 px · %4")
                .arg(m_shutterCount)
                .arg(qRound(m_selection.width() * sx))
                .arg(qRound(m_selection.height() * sy))
                .arg(fmt.toUpper()));
        m_canvas->update();
    }

    void onTick() {
        if (m_animating) {
            const qreal t = qBound(0.0, m_animClock.elapsed() / m_animDuration, 1.0);
            const qreal k = 1.0 - std::pow(1.0 - t, 3.0);
            m_selection = QRectF(m_animFrom.x() + (m_target.x() - m_animFrom.x()) * k,
                                 m_animFrom.y() + (m_target.y() - m_animFrom.y()) * k,
                                 m_animFrom.width() + (m_target.width() - m_animFrom.width()) * k,
                                 m_animFrom.height() + (m_target.height() - m_animFrom.height()) * k);
            if (t >= 1.0) {
                m_animating = false;
            }
            updateReadouts();
        }
        if (m_flashAlpha > 0.0) {
            m_flashAlpha = qMax(0.0, m_flashAlpha - 0.1);
        }
        if (!m_animating && m_flashAlpha <= 0.0) {
            m_tickTimer->stop();
        }
        m_canvas->update();
    }

    void updateReadouts() {
        ensureSelection();
        const qreal sx = 840.0 / wSafe(), sy = 540.0 / hSafe();
        m_roValues[0]->setText(QString::number(qRound(m_cursor.x() * sx)));
        m_roValues[1]->setText(QString::number(qRound(m_cursor.y() * sy)));
        m_roValues[2]->setText(QString::number(qRound(m_selection.width() * sx)));
        m_roValues[3]->setText(QString::number(qRound(m_selection.height() * sy)));
        const QColor c = sampleColor();
        m_hexLabel->setText(c.name().toUpper());
        QPalette sp = m_hexSwatch->palette();
        sp.setColor(QPalette::Window, c);
        m_hexSwatch->setPalette(sp);
        m_hexSwatch->update();
        m_rgbLabel->setText(QStringLiteral("R%1 G%2 B%3").arg(c.red()).arg(c.green()).arg(c.blue()));
        m_canvas->setProperty("selectionWidth", qRound(m_selection.width() * sx));
        m_canvas->setProperty("hexUnderCursor", c.name().toUpper());
    }

    void refreshPipeline() {
        const QString api = m_ctx->session.selectValue(SettingsSelectBinding::ScreenshotApiMode)
                                .toString()
                                .toUpper();
        const QString winApi =
            m_ctx->session.selectValue(SettingsSelectBinding::WindowElementApi).toString().toUpper();
        const QString hidpi =
            m_ctx->session.selectValue(SettingsSelectBinding::ScreenshotHiDpiImageScaling)
                .toString();
        m_pipeline->setRows({
            {previewTr("Capture API"), api.isEmpty() ? QStringLiteral("AUTO") : api},
            {previewTr("Window API"), winApi},
            {previewTr("HiDPI scaling"), hidpi},
            {previewTr("QR recognition"),
             m_ctx->session.switchValue(SettingsSwitchBinding::ScreenshotAutoRecognizeQrCode)
                 ? previewTr("On")
                 : previewTr("Off")},
        });
    }

    CallbackCanvas* m_canvas = nullptr;
    QLabel* m_roValues[4] = {nullptr, nullptr, nullptr, nullptr};
    QVector<QWidget*> m_roFrames;
    QFrame* m_hexSwatch = nullptr;
    QLabel* m_hexLabel = nullptr;
    QLabel* m_rgbLabel = nullptr;
    adqt::widgets::AdButton* m_snapBtn = nullptr;
    adqt::widgets::AdButton* m_resetSelBtn = nullptr;
    adqt::widgets::AdButton* m_guideBtn = nullptr;
    QLabel* m_statusLabel = nullptr;
    TelemetryBlock* m_pipeline = nullptr;

    QImage m_scene;
    QRectF m_selection;
    QRectF m_target;
    QRectF m_animFrom;
    QPointF m_cursor{300, 200};
    QPointF m_dragStart;
    QPointF m_dragOffset;
    QElapsedTimer m_animClock;
    QTimer* m_tickTimer = nullptr;
    qreal m_animDuration = 0.0;
    qreal m_flashAlpha = 0.0;
    int m_dragMode = 0; // 0 none, 1 new rect, 2 move existing
    int m_activeTool = 0;
    int m_shutterCount = 0;
    bool m_selInit = false;
    bool m_cursorInside = false;
    bool m_guidesOn = true;
    bool m_lastGuideSetting = true;
    bool m_animating = false;
};

PreviewPanelBase* createHotkeyPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new HotkeyPreviewPanel(ctx, parent);
}
PreviewPanelBase* createGeneralPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new GeneralPreviewPanel(ctx, parent);
}
PreviewPanelBase* createSkinPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new SkinPreviewPanel(ctx, parent);
}
PreviewPanelBase* createViewfinderPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new ViewfinderPreviewPanel(ctx, parent);
}

} // namespace snow_shot::presentation::settings_preview
