#include "settingspreviewdock_p.h"

#include "snow_shot/storage/screenshotexportvariables.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QLinearGradient>
#include <QLocale>
#include <QProgressBar>
#include <QSet>
#include <QShowEvent>
#include <QHideEvent>
#include <QSignalBlocker>
#include <QTime>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace snow_shot::presentation::settings_preview {
namespace {

using snow_shot::shortcuts::ShortcutPolicy;

QFont bFontPx(int px, QFont::Weight weight = QFont::Normal) {
    QFont f;
    f.setPixelSize(px);
    f.setWeight(weight);
    return f;
}

QStringList visibleToolbarItems(const snow_shot::storage::ScreenshotToolbarLayout& layout) {
    QStringList ids;
    for (const auto& group : layout.positions) {
        for (const auto& id : group) {
            if (!layout.hidden.contains(id)) {
                ids.append(id);
            }
        }
    }
    return ids;
}

QString formatBytes(qint64 bytes) {
    return QLocale().formattedDataSize(qBound<qint64>(0, bytes, qint64(100) * 1024 * 1024 * 1024));
}

} // namespace

// ══════════════════════════════════════════════════════════════
// 5. Screen recording HUD monitor
// ══════════════════════════════════════════════════════════════
class RecordingHudPreviewPanel final : public PreviewPanelBase {
  public:
    explicit RecordingHudPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewRecordingHudCard"));
        auto* topRow = new QHBoxLayout();
        topRow->setContentsMargins(0, 0, 0, 0);
        topRow->setSpacing(8);
        m_timeLabel = makeLabel(this, QStringLiteral("00:00:08.0"),
                                styles::opticsTelemetryColor(m_ctx->scheme),
                                styles::opticsMonoFont(17, true));
        m_timeLabel->setObjectName(QStringLiteral("previewRecordingTime"));
        m_stateLabel = makeLabel(this, QString(), m_ctx->scheme.map.colorTextSecondary, bFontPx(11));
        m_stateLabel->setObjectName(QStringLiteral("previewRecordingState"));
        topRow->addWidget(m_timeLabel, 0, Qt::AlignVCenter);
        topRow->addStretch(1);
        topRow->addWidget(m_stateLabel, 0, Qt::AlignVCenter);
        cardLayout->addLayout(topRow);

        m_canvas = new CallbackCanvas(this);
        m_canvas->setObjectName(QStringLiteral("previewRecordingCanvas"));
        m_canvas->setFixedHeight(160);
        m_canvas->onPaint = [this](QPainter& p) { paintStage(p); };
        cardLayout->addWidget(m_canvas);

        auto* btnRow = new QHBoxLayout();
        btnRow->setContentsMargins(0, 0, 0, 0);
        btnRow->setSpacing(6);
        m_startBtn = makePreviewButton(this, QString(), true, [this]() {
            m_running = true;
            m_paused = false;
            syncTimerState();
            syncButtons();
        });
        m_pauseBtn = makePreviewButton(this, QString(), false, [this]() {
            m_paused = !m_paused;
            m_running = true;
            syncTimerState();
            syncButtons();
        });
        m_resetBtn = makePreviewButton(this, QString(), false, [this]() {
            m_running = false;
            m_paused = false;
            m_elapsedMs = 0;
            m_clock.restart();
            syncTimerState();
            syncButtons();
            m_canvas->update();
        });
        btnRow->addWidget(m_startBtn, 0);
        btnRow->addWidget(m_pauseBtn, 0);
        btnRow->addWidget(m_resetBtn, 1);
        cardLayout->addLayout(btnRow);

        m_tele = addTelemetry(this, cardLayout);

        m_clock.start();
        m_timer = new QTimer(this);
        m_timer->setInterval(50);
        connect(m_timer, &QTimer::timeout, this, [this]() {
            if (!isVisible()) {
                return;
            }
            const qint64 dt = qBound(qint64(0), m_clock.restart(), qint64(250));
            if (m_running && !m_paused) {
                m_elapsedMs += dt;
                m_phase += dt * 0.006 * (1.0 + (m_elapsedMs % 1000) * 0.0001);
                m_timeLabel->setText(formatTime(m_elapsedMs));
            }
            m_canvas->update();
        });
        applyTheme();
        retranslate();
        refreshValues();
    }

    ~RecordingHudPreviewPanel() override { m_timer->stop(); }

    QString previewHeading() const override { return previewTr("Recording HUD monitor"); }

    void showEvent(QShowEvent* event) override {
        PreviewPanelBase::showEvent(event);
        m_clock.restart();
        syncTimerState();
    }

    void hideEvent(QHideEvent* event) override {
        PreviewPanelBase::hideEvent(event);
        m_timer->stop();
    }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        styleMonoValueLabel(m_timeLabel, m_ctx, true);
        refreshTelemetryFonts();
        syncButtons();
        m_canvas->update();
    }

    void retranslate() override {
        m_startBtn->setText(previewTr("Start recording"));
        m_resetBtn->setText(previewTr("Reset timer"));
        PreviewPanelBase::retranslate();
        refreshTelemetryFonts();
        refreshValues();
    }

    void refreshValues() override {
        m_loopText = m_ctx->session.switchValue(SettingsSwitchBinding::LoopAnimatedImages)
                         ? previewTr("Looping")
                         : previewTr("Single pass");
        syncButtons();
        refreshTelemetryFonts();

        QString recordShortcut = previewTr("Not set");
        const auto* hkPage = m_ctx->registry.catalog().page(QStringLiteral("global-hotkeys"));
        if (hkPage != nullptr) {
            for (const auto& section : hkPage->sections) {
                for (const auto& item : section.items) {
                    if (item.id == QStringLiteral("quick.screen-record")) {
                        if (const auto* payload =
                                std::get_if<settings::SettingsShortcutActionDefinition>(
                                    &item.payload)) {
                            const auto state = m_ctx->session.shortcutState(payload->shortcutAction);
                            if (!state.shortcuts.isEmpty()) {
                                recordShortcut = shortcutDisplayText(
                                    state.shortcuts.first(), ShortcutPolicy::Native);
                            }
                        }
                    }
                }
            }
        }
        const int visCount = static_cast<int>(visibleToolbarItems(
            m_ctx->session.toolbarLayout(
                snow_shot::storage::ScreenshotToolbarLayoutKind::RecordingActionTools)).size());
        const QString dir = m_ctx->session.directoryPathValue(
            SettingsDirectoryPathBinding::ScreenRecordingVideoDirectory);
        m_tele->setRows({
            {previewTr("Recording shortcut"), recordShortcut},
            {previewTr("Loop animated images"),
             m_ctx->session.switchValue(SettingsSwitchBinding::LoopAnimatedImages)
                 ? previewTr("On")
                 : previewTr("Off")},
            {previewTr("Toolbar items"), QString::number(visCount)},
            {previewTr("Video output folder"), dir},
        });
        m_canvas->update();
    }

  private:
    void syncTimerState() {
        const bool shouldRun = m_running && !m_paused && isVisible();
        if (shouldRun && !m_timer->isActive()) {
            m_clock.restart();
            m_timer->start();
        } else if (!shouldRun && m_timer->isActive()) {
            m_timer->stop();
        }
    }

    void syncButtons() {
        m_pauseBtn->setText(m_paused ? previewTr("Resume") : previewTr("Pause"));
        m_stateLabel->setText(m_running ? (m_paused ? previewTr("Paused")
                                                  : previewTr("Recording"))
                                        : previewTr("Idle"));
        QPalette sp = m_stateLabel->palette();
        sp.setColor(QPalette::WindowText,
                    m_running && !m_paused ? m_ctx->scheme.map.colorError
                                           : m_ctx->scheme.map.colorTextTertiary);
        m_stateLabel->setPalette(sp);
        m_timeLabel->setText(formatTime(m_elapsedMs));
    }

    static QString formatTime(qint64 ms) {
        const qint64 totalSec = ms / 1000;
        const qint64 hh = totalSec / 3600;
        const qint64 mm = (totalSec % 3600) / 60;
        const qint64 ss = totalSec % 60;
        const int tenths = static_cast<int>((ms % 1000) / 100);
        return QStringLiteral("%1:%2:%3.%4")
            .arg(hh, 2, 10, QLatin1Char('0'))
            .arg(mm, 2, 10, QLatin1Char('0'))
            .arg(ss, 2, 10, QLatin1Char('0'))
            .arg(tenths);
    }

    void paintStage(QPainter& p) {
        const qreal w = m_canvas->width(), h = m_canvas->height();
        QLinearGradient g(QPointF(0, 0), QPointF(w, h));
        g.setColorAt(0, QColor(QStringLiteral("#101C2E")));
        g.setColorAt(0.55, QColor(QStringLiteral("#1E2C46")));
        g.setColorAt(1, QColor(QStringLiteral("#2A1E3D")));
        p.fillRect(QRectF(0, 0, w, h), g);

        // Top-right loop badge
        p.setFont(styles::opticsMonoFont(9, true));
        const QFontMetrics fm(p.font());
        const int bw = fm.horizontalAdvance(m_loopText) + 16;
        p.setPen(QPen(QColor(255, 255, 255, 40), 1));
        p.setBrush(QColor(8, 12, 20, 190));
        p.drawRoundedRect(QRectF(w - bw - 10, 10, bw, 20), 3, 3);
        p.setPen(QColor(QStringLiteral("#EAF0F8")));
        p.drawText(QRectF(w - bw - 10, 10, bw, 20), Qt::AlignCenter, m_loopText);

        // Waveform bars
        const int bars = 38;
        const qreal bwBar = 4.0, gap = 4.0;
        const qreal startX = (w - bars * (bwBar + gap)) / 2.0;
        const bool active = m_running && !m_paused;
        p.setPen(Qt::NoPen);
        p.setBrush(m_ctx->scheme.map.colorPrimary);
        for (int i = 0; i < bars; ++i) {
            const qreal wave = active ? qAbs(std::sin(m_phase + i * 0.37) * std::cos(m_phase * 0.6 + i * 0.21))
                                      : 0.12;
            const qreal bh = qMax(4.0, 10.0 + wave * 36.0);
            p.setOpacity(active ? 0.88 : 0.35);
            p.drawRoundedRect(QRectF(startX + i * (bwBar + gap), h * 0.52 - bh / 2, bwBar, bh), 1.5, 1.5);
        }
        p.setOpacity(1.0);

        // Bottom simulated action toolbar slots
        const auto ids = visibleToolbarItems(
            m_ctx->session.toolbarLayout(
                snow_shot::storage::ScreenshotToolbarLayoutKind::RecordingActionTools));
        const int slotCount = qBound(1, static_cast<int>(ids.size()), 12);
        const qreal slotW = 26, slotH = 22, slotGap = 4;
        const qreal totalW = slotCount * slotW + (slotCount - 1) * slotGap + 12;
        const qreal tx = (w - totalW) / 2.0;
        const qreal ty = h - slotH - 10;
        p.setPen(QPen(QColor(255, 255, 255, 45), 1));
        p.setBrush(QColor(10, 16, 26, 225));
        p.drawRoundedRect(QRectF(tx, ty, totalW, slotH), 5, 5);
        for (int i = 0; i < slotCount; ++i) {
            const QRectF cell(tx + 6 + i * (slotW + slotGap), ty + 3, slotW, slotH - 6);
            p.setPen(Qt::NoPen);
            p.setBrush(i == 0 ? styles::opticsAlphaColor(m_ctx->scheme.map.colorPrimary, 0.3)
                              : QColor(255, 255, 255, 18));
            p.drawRoundedRect(cell, 3, 3);
            p.setBrush(QColor(QStringLiteral("#D6E0EE")));
            p.drawRoundedRect(QRectF(cell.center().x() - 4, cell.center().y() - 3, 8, 6), 1.5, 1.5);
        }
        p.setPen(QPen(styles::opticsHairlineColor(m_ctx->scheme), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(0.5, 0.5, w - 1, h - 1), 4, 4);
    }

    QLabel* m_timeLabel = nullptr;
    QLabel* m_stateLabel = nullptr;
    CallbackCanvas* m_canvas = nullptr;
    adqt::widgets::AdButton* m_startBtn = nullptr;
    adqt::widgets::AdButton* m_pauseBtn = nullptr;
    adqt::widgets::AdButton* m_resetBtn = nullptr;
    TelemetryBlock* m_tele = nullptr;
    QTimer* m_timer = nullptr;
    QElapsedTimer m_clock;
    qint64 m_elapsedMs = 8000;
    qreal m_phase = 0.0;
    bool m_running = true;
    bool m_paused = false;
    QString m_loopText;
};

// ══════════════════════════════════════════════════════════════
// 6. Shortcuts & mouse: local shortcuts + virtual keyboard matrix
// ══════════════════════════════════════════════════════════════
class KeyMatrixPreviewPanel final : public PreviewPanelBase {
  public:
    explicit KeyMatrixPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewKeyMatrixCard"));
        m_shortcutCombo = new QComboBox(this);
        m_shortcutCombo->setObjectName(QStringLiteral("previewLocalShortcutCombo"));
        m_shortcutCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        m_shortcutCombo->setMinimumWidth(0);
        cardLayout->addWidget(m_shortcutCombo);
        connect(m_shortcutCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int index) {
                    m_currentIndex = index;
                    refreshSelection();
                });

        m_kbCanvas = new CallbackCanvas(this);
        m_kbCanvas->setObjectName(QStringLiteral("previewVirtualKeyboard"));
        m_kbCanvas->setFixedHeight(154);
        m_kbCanvas->onPaint = [this](QPainter& p) { paintKeyboard(p); };
        m_kbCanvas->setCursor(Qt::PointingHandCursor);
        m_kbCanvas->onMousePress = [this](QMouseEvent* e) {
            const int qtKey = hitKey(e->pos());
            if (qtKey != 0) {
                m_pressedKeys.insert(qtKey);
                m_kbCanvas->update();
            }
        };
        m_kbCanvas->onMouseRelease = [this](QMouseEvent*) {
            m_pressedKeys.clear();
            m_kbCanvas->update();
        };
        cardLayout->addWidget(m_kbCanvas);

        m_selectedTitle = makeLabel(this, QString(), m_ctx->scheme.map.colorTextSecondary, bFontPx(11));
        m_selectedTitle->setObjectName(QStringLiteral("previewSelectedShortcutTitle"));
        m_selectedCombo = makeLabel(this, QString(), styles::opticsTelemetryColor(m_ctx->scheme),
                                    styles::opticsMonoFont(15, true));
        m_selectedCombo->setObjectName(QStringLiteral("previewSelectedLocalCombo"));
        cardLayout->addWidget(m_selectedTitle);
        cardLayout->addWidget(m_selectedCombo);

        m_typeInput = new QLineEdit(this);
        m_typeInput->setObjectName(QStringLiteral("previewKeyMatrixInput"));
        m_typeInput->setClearButtonEnabled(true);
        m_typeInput->setMinimumWidth(0);
        m_typeInput->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        m_typeInput->installEventFilter(this);
        cardLayout->addWidget(m_typeInput);

        populateEntries();
        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Virtual keyboard matrix"); }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == m_typeInput && event != nullptr) {
            if (event->type() == QEvent::KeyPress) {
                auto* ke = static_cast<QKeyEvent*>(event);
                m_pressedKeys.insert(ke->key());
                m_kbCanvas->update();
            } else if (event->type() == QEvent::KeyRelease) {
                auto* ke = static_cast<QKeyEvent*>(event);
                m_pressedKeys.remove(ke->key());
                m_kbCanvas->update();
            } else if (event->type() == QEvent::FocusOut) {
                m_pressedKeys.clear();
                m_kbCanvas->update();
            }
        }
        return PreviewPanelBase::eventFilter(watched, event);
    }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        QPalette cp = m_selectedCombo->palette();
        cp.setColor(QPalette::WindowText, styles::opticsTelemetryColor(m_ctx->scheme));
        m_selectedCombo->setPalette(cp);
        QPalette tp = m_selectedTitle->palette();
        tp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextSecondary);
        m_selectedTitle->setPalette(tp);
        m_kbCanvas->update();
    }

    void retranslate() override {
        m_typeInput->setPlaceholderText(previewTr("Type here to light up keys"));
        PreviewPanelBase::retranslate();
        refreshValues();
    }

    void refreshValues() override {
        populateEntries();
        refreshSelection();
    }

  private:
    struct LocalEntry {
        QString tag;
        QString title;
        settings::SettingsLocalShortcutScope scope =
            settings::SettingsLocalShortcutScope::Screenshot;
        QString shortcutId;
    };

    void populateEntries() {
        QVector<LocalEntry> entries;
        const auto* page = m_ctx->registry.catalog().page(QStringLiteral("shortcuts-mouse"));
        if (page != nullptr) {
            for (const auto& section : page->sections) {
                for (const auto& item : section.items) {
                    if (const auto* payload =
                            std::get_if<settings::SettingsLocalShortcutDefinition>(&item.payload)) {
                        entries.append({item.id, item.title.translated(), payload->scope,
                                        payload->shortcutId});
                    }
                }
            }
        }
        const QString currentTag = m_shortcutCombo->count() > 0 && m_shortcutCombo->currentData().isValid()
                                       ? m_shortcutCombo->currentData().toString()
                                       : (m_selectedTag.isEmpty() && !entries.isEmpty()
                                              ? entries.at(qMin(5, static_cast<int>(entries.size()) - 1)).tag
                                              : m_selectedTag);
        m_entries = entries;
        QSignalBlocker blocker(m_shortcutCombo);
        m_shortcutCombo->clear();
        for (int i = 0; i < m_entries.size(); ++i) {
            m_shortcutCombo->addItem(m_entries.at(i).title, m_entries.at(i).tag);
        }
        int idx = 0;
        for (int i = 0; i < m_entries.size(); ++i) {
            if (m_entries.at(i).tag == currentTag) {
                idx = i;
                break;
            }
        }
        m_currentIndex = idx;
        if (!m_entries.isEmpty()) {
            m_shortcutCombo->setCurrentIndex(idx);
            m_selectedTag = m_entries.at(idx).tag;
        }
    }

    void refreshSelection() {
        if (m_currentIndex < 0 || m_currentIndex >= m_entries.size()) {
            return;
        }
        const auto& e = m_entries.at(m_currentIndex);
        m_selectedTag = e.tag;
        const auto bindings = m_ctx->session.localShortcuts(e.scope, e.shortcutId);
        QString text = bindings.isEmpty()
                           ? previewTr("Not set")
                           : snow_shot::shortcuts::ShortcutDisplayService::instance().text(
                                 bindings, ShortcutPolicy::Application,
                                 snow_shot::shortcuts::ShortcutDisplayService::Purpose::Settings);
        if (text.isEmpty()) {
            text = previewTr("Not set");
        }
        m_selectedTitle->setText(e.title);
        m_selectedCombo->setText(text);
        m_selectedCombo->setProperty("shortcutText", text);

        m_comboKeys.clear();
        if (!bindings.isEmpty()) {
            const QString portable = bindings.first().portableText;
            const QKeySequence seq(portable);
            if (seq.count() > 0) {
                const QKeyCombination kc = seq[0];
                const Qt::KeyboardModifiers mods = kc.keyboardModifiers();
                if (mods.testFlag(Qt::ControlModifier)) {
                    m_comboKeys.insert(Qt::Key_Control);
                }
                if (mods.testFlag(Qt::AltModifier)) {
                    m_comboKeys.insert(Qt::Key_Alt);
                }
                if (mods.testFlag(Qt::ShiftModifier)) {
                    m_comboKeys.insert(Qt::Key_Shift);
                }
                if (mods.testFlag(Qt::MetaModifier)) {
                    m_comboKeys.insert(Qt::Key_Meta);
                }
                int mainKey = kc.key();
                if (mainKey == Qt::Key_Return) {
                    mainKey = Qt::Key_Enter;
                } else if (mainKey == Qt::Key_Plus) {
                    mainKey = Qt::Key_Equal;
                }
                if (mainKey != 0) {
                    m_comboKeys.insert(mainKey);
                }
            }
        }
        m_kbCanvas->update();
    }

    struct KeySpec {
        int qtKey;
        const char* label;
        qreal weight;
    };

    static const QVector<QVector<KeySpec>>& layoutSpec() {
        static const QVector<QVector<KeySpec>> rows = [] {
            QVector<QVector<KeySpec>> r;
            QVector<KeySpec> row0;
            static const char* fLabels[13] = {"Esc", "F1", "F2", "F3", "F4", "F5", "F6",
                                              "F7", "F8", "F9", "F10", "F11", "F12"};
            row0.push_back({Qt::Key_Escape, fLabels[0], 1.1});
            for (int i = 1; i <= 12; ++i) {
                row0.push_back({Qt::Key_F1 + (i - 1), fLabels[i], 1.0});
            }
            r.push_back(row0);

            r.push_back({{Qt::Key_1, "1", 1}, {Qt::Key_2, "2", 1}, {Qt::Key_3, "3", 1},
                         {Qt::Key_4, "4", 1}, {Qt::Key_5, "5", 1}, {Qt::Key_6, "6", 1},
                         {Qt::Key_7, "7", 1}, {Qt::Key_8, "8", 1}, {Qt::Key_9, "9", 1},
                         {Qt::Key_0, "0", 1}, {Qt::Key_Minus, "-", 1}, {Qt::Key_Equal, "=", 1},
                         {Qt::Key_Backspace, "<-", 1.5}});
            r.push_back({{Qt::Key_Tab, "Tab", 1.5}, {Qt::Key_Q, "Q", 1}, {Qt::Key_W, "W", 1},
                         {Qt::Key_E, "E", 1}, {Qt::Key_R, "R", 1}, {Qt::Key_T, "T", 1},
                         {Qt::Key_Y, "Y", 1}, {Qt::Key_U, "U", 1}, {Qt::Key_I, "I", 1},
                         {Qt::Key_O, "O", 1}, {Qt::Key_P, "P", 1}, {Qt::Key_BracketLeft, "[", 1},
                         {Qt::Key_BracketRight, "]", 1}});
            r.push_back({{Qt::Key_CapsLock, "Caps", 1.7}, {Qt::Key_A, "A", 1}, {Qt::Key_S, "S", 1},
                         {Qt::Key_D, "D", 1}, {Qt::Key_F, "F", 1}, {Qt::Key_G, "G", 1},
                         {Qt::Key_H, "H", 1}, {Qt::Key_J, "J", 1}, {Qt::Key_K, "K", 1},
                         {Qt::Key_L, "L", 1}, {Qt::Key_Semicolon, ";", 1}, {Qt::Key_Apostrophe, "'", 1},
                         {Qt::Key_Enter, "Enter", 1.6}});
            r.push_back({{Qt::Key_Shift, "Shift", 2.0}, {Qt::Key_Z, "Z", 1}, {Qt::Key_X, "X", 1},
                         {Qt::Key_C, "C", 1}, {Qt::Key_V, "V", 1}, {Qt::Key_B, "B", 1},
                         {Qt::Key_N, "N", 1}, {Qt::Key_M, "M", 1}, {Qt::Key_Comma, ",", 1},
                         {Qt::Key_Period, ".", 1}, {Qt::Key_Slash, "/", 1}, {Qt::Key_Shift, "Shift", 2.0}});
            r.push_back({{Qt::Key_Control, "Ctrl", 1.3}, {Qt::Key_Meta, "Win", 1.2}, {Qt::Key_Alt, "Alt", 1.2},
                         {Qt::Key_Space, "Space", 4.2}, {Qt::Key_Alt, "Alt", 1.2}, {Qt::Key_Control, "Ctrl", 1.2},
                         {Qt::Key_Left, "<", 1}, {Qt::Key_Up, "^", 1}, {Qt::Key_Down, "v", 1}, {Qt::Key_Right, ">", 1}});
            return r;
        }();
        return rows;
    }

    struct KeyRect {
        QRectF rect;
        int qtKey;
        QString label;
    };

    QVector<KeyRect> computeKeyRects() const {
        const qreal w = m_kbCanvas->width(), h = m_kbCanvas->height();
        const qreal pad = 6, gap = 3, vgap = 4;
        const qreal availH = h - pad * 2 - vgap * 5;
        const qreal keyH = availH / 6.0;
        const auto& rows = layoutSpec();
        QVector<KeyRect> out;
        for (int r = 0; r < rows.size(); ++r) {
            qreal totalWUnits = 0;
            for (const auto& k : rows.at(r)) {
                totalWUnits += k.weight;
            }
            const qreal availW = w - pad * 2 - gap * (rows.at(r).size() - 1);
            qreal x = pad;
            for (const auto& k : rows.at(r)) {
                const qreal kw = (availW / totalWUnits) * k.weight;
                out.push_back({QRectF(x, pad + r * (keyH + vgap), kw, keyH), k.qtKey,
                               QString::fromLatin1(k.label)});
                x += kw + gap;
            }
        }
        return out;
    }

    int hitKey(const QPointF& pos) const {
        const auto rects = computeKeyRects();
        for (const auto& kr : rects) {
            if (kr.rect.contains(pos)) {
                return kr.qtKey;
            }
        }
        return 0;
    }

    void paintKeyboard(QPainter& p) {
        p.fillRect(QRectF(0, 0, m_kbCanvas->width(), m_kbCanvas->height()),
                   styles::opticsControlSurfaceColor(m_ctx->scheme));
        const auto rects = computeKeyRects();
        for (const auto& kr : rects) {
            const bool combo = m_comboKeys.contains(kr.qtKey);
            const bool pressed = m_pressedKeys.contains(kr.qtKey);
            QColor bg = m_ctx->scheme.map.colorBgContainer;
            QColor fg = m_ctx->scheme.map.colorTextSecondary;
            QPen pen(styles::opticsHairlineColor(m_ctx->scheme), 1);
            if (combo) {
                bg = m_ctx->scheme.map.colorPrimary;
                fg = m_ctx->scheme.map.colorWhite;
                pen = QPen(m_ctx->scheme.map.colorPrimary, 1);
            }
            if (pressed) {
                bg = styles::opticsTelemetryColor(m_ctx->scheme);
                fg = QColor(QStringLiteral("#071B24"));
                pen = QPen(bg, 1);
            }
            p.setPen(pen);
            p.setBrush(bg);
            p.drawRoundedRect(kr.rect, 3, 3);
            p.setPen(fg);
            p.setFont(styles::opticsMonoFont(8));
            p.drawText(kr.rect, Qt::AlignCenter, kr.label);
        }
    }

    QComboBox* m_shortcutCombo = nullptr;
    CallbackCanvas* m_kbCanvas = nullptr;
    QLabel* m_selectedTitle = nullptr;
    QLabel* m_selectedCombo = nullptr;
    QLineEdit* m_typeInput = nullptr;
    QVector<LocalEntry> m_entries;
    QString m_selectedTag;
    int m_currentIndex = 0;
    QSet<int> m_comboKeys;
    QSet<int> m_pressedKeys;
};

// ══════════════════════════════════════════════════════════════
// 7. Desktop tools: taskbar tray simulator
// ══════════════════════════════════════════════════════════════
class TrayPreviewPanel final : public PreviewPanelBase {
  public:
    explicit TrayPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewTrayTaskbarCard"));
        auto* btnRow = new QHBoxLayout();
        btnRow->setContentsMargins(0, 0, 0, 0);
        btnRow->setSpacing(6);
        m_darkBtn = makePreviewButton(this, QString(), true, [this]() {
            m_darkTaskbar = true;
            syncButtons();
            m_canvas->update();
        });
        m_lightBtn = makePreviewButton(this, QString(), false, [this]() {
            m_darkTaskbar = false;
            syncButtons();
            m_canvas->update();
        });
        btnRow->addWidget(m_darkBtn, 0);
        btnRow->addWidget(m_lightBtn, 0);
        btnRow->addStretch(1);
        cardLayout->addLayout(btnRow);

        m_canvas = new CallbackCanvas(this);
        m_canvas->setObjectName(QStringLiteral("previewTrayTaskbarCanvas"));
        m_canvas->setFixedHeight(146);
        m_canvas->setCursor(Qt::PointingHandCursor);
        m_canvas->onPaint = [this](QPainter& p) { paintTaskbar(p); };
        m_canvas->onMousePress = [this](QMouseEvent*) {
            m_bubble = !m_bubble;
            m_canvas->update();
        };
        cardLayout->addWidget(m_canvas);

        m_statusLabel = addLabel(this, cardLayout, QString(), m_ctx->scheme.map.colorTextSecondary,
                                 bFontPx(11));
        m_statusLabel->setObjectName(QStringLiteral("previewTrayStatus"));
        m_tele = addTelemetry(this, cardLayout);

        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Taskbar tray preview"); }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        QPalette sp = m_statusLabel->palette();
        sp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextSecondary);
        m_statusLabel->setPalette(sp);
        refreshTelemetryFonts();
        m_canvas->update();
    }

    void retranslate() override {
        PreviewPanelBase::retranslate();
        refreshTelemetryFonts();
        syncButtons();
        refreshValues();
    }

    void refreshValues() override {
        syncButtons();
        refreshTelemetryFonts();
        const bool enabled = m_ctx->session.switchValue(SettingsSwitchBinding::TrayEnabled);
        m_statusLabel->setText(enabled
                                  ? previewTr("Click the taskbar preview to toggle the tray tooltip")
                                  : previewTr("System tray is disabled — enable it to show the icon"));
        const QString customPath =
            m_ctx->session.filePathValue(SettingsFilePathBinding::TrayCustomIcon);
        m_tele->setRows({
            {previewTr("Regular icon"),
             m_ctx->session.radioValue(SettingsRadioBinding::TrayIcon).toString()},
            {previewTr("Dark taskbar icon"),
             m_ctx->session.radioValue(SettingsRadioBinding::TrayDarkIcon).toString()},
            {previewTr("Custom icon"),
             customPath.isEmpty() ? previewTr("Bundled icon") : previewTr("Custom icon set")},
        });
        m_canvas->update();
    }

  private:
    void syncButtons() {
        m_darkBtn->setAccentRole(m_darkTaskbar ? adqt::widgets::AdButton::AccentRole::Primary
                                               : adqt::widgets::AdButton::AccentRole::Neutral);
        m_lightBtn->setAccentRole(!m_darkTaskbar ? adqt::widgets::AdButton::AccentRole::Primary
                                                 : adqt::widgets::AdButton::AccentRole::Neutral);
        m_darkBtn->setText(previewTr("Dark taskbar"));
        m_lightBtn->setText(previewTr("Light taskbar"));
    }

    QString iconResourceForStyle(const QString& style) const {
        const auto* page = m_ctx->registry.catalog().page(QStringLiteral("desktop-tools"));
        if (page != nullptr) {
            for (const auto& section : page->sections) {
                for (const auto& item : section.items) {
                    if (const auto* payload =
                            std::get_if<settings::SettingsRadioDefinition>(&item.payload)) {
                        if (payload->binding == SettingsRadioBinding::TrayIcon) {
                            for (const auto& opt : payload->options) {
                                if (opt.value.toString() == style) {
                                    return opt.iconResource;
                                }
                            }
                        }
                    }
                }
            }
        }
        return QString();
    }

    QRectF trayIconRect() const {
        const qreal w = m_canvas->width(), h = m_canvas->height();
        return QRectF(w - 128, h - 44 + 10, 24, 24);
    }

    void paintTaskbar(QPainter& p) {
        const qreal w = m_canvas->width(), h = m_canvas->height();
        drawSnowScene(p, QRectF(0, 0, w, h - 44), m_ctx->scheme.map.colorPrimary);

        // Tooltip bubble
        const bool enabled = m_ctx->session.switchValue(SettingsSwitchBinding::TrayEnabled);
        const QRectF iconR = trayIconRect();
        if (m_bubble && enabled) {
            const QString line1 = QStringLiteral("Snow Shot");
            const QString line2 = previewTr("Ready");
            const QRectF bubble(iconR.center().x() - 68, h - 44 - 46, 136, 40);
            p.setPen(QPen(m_ctx->scheme.map.colorBorder, 1));
            p.setBrush(m_ctx->scheme.map.colorBgElevated);
            p.drawRoundedRect(bubble, 4, 4);
            p.setPen(m_ctx->scheme.map.colorText);
            p.setFont(bFontPx(10, QFont::DemiBold));
            p.drawText(QRectF(bubble.left() + 8, bubble.top() + 2, bubble.width() - 16, 18),
                       Qt::AlignVCenter, line1);
            p.setPen(m_ctx->scheme.map.colorTextTertiary);
            p.setFont(bFontPx(9));
            p.drawText(QRectF(bubble.left() + 8, bubble.top() + 18, bubble.width() - 16, 16),
                       Qt::AlignVCenter, line2);
        }

        // Taskbar bar
        const QRectF bar(0, h - 44, w, 44);
        p.fillRect(bar, m_darkTaskbar ? QColor(QStringLiteral("#161B24"))
                                      : QColor(QStringLiteral("#EEF2F7")));
        const QColor ink = m_darkTaskbar ? QColor(QStringLiteral("#E5E7EB"))
                                         : QColor(QStringLiteral("#1F2937"));
        // Start-like square at left
        p.setPen(QPen(ink, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(14, h - 30, 14, 14), 3, 3);
        p.drawLine(QPointF(21, h - 30), QPointF(21, h - 16));
        p.drawLine(QPointF(14, h - 23), QPointF(28, h - 23));

        // Right tray widgets
        p.setPen(ink);
        p.setFont(styles::opticsMonoFont(10, true));
        p.drawText(QRectF(iconR.left() - 34, h - 44, 24, 44), Qt::AlignCenter, QStringLiteral("^"));
        p.drawLine(QPointF(iconR.right() + 12, h - 23), QPointF(iconR.right() + 18, h - 23));
        p.drawLine(QPointF(iconR.right() + 12, h - 19), QPointF(iconR.right() + 21, h - 19));

        const QString clock = QTime::currentTime().toString(QStringLiteral("HH:mm"));
        p.setFont(styles::opticsMonoFont(9));
        p.drawText(QRectF(w - 58, h - 44, 52, 44), Qt::AlignRight | Qt::AlignVCenter, clock);

        if (enabled) {
            QString style = m_darkTaskbar
                                ? m_ctx->session.radioValue(SettingsRadioBinding::TrayDarkIcon)
                                      .toString()
                                : m_ctx->session.radioValue(SettingsRadioBinding::TrayIcon)
                                      .toString();
            if (style.isEmpty()) {
                style = QStringLiteral("default");
            }
            const QString customPath =
                m_ctx->session.filePathValue(SettingsFilePathBinding::TrayCustomIcon);
            if (customPath != m_customPath) {
                m_customPath = customPath;
                m_customPixmap = QPixmap(customPath);
            }
            const QString resource = iconResourceForStyle(style);
            if (resource != m_cachedResource || m_resourcePixmap.isNull()) {
                m_cachedResource = resource;
                m_resourcePixmap = QPixmap(resource);
            }
            if (!m_customPixmap.isNull()) {
                p.drawPixmap(iconR, m_customPixmap, QRectF(m_customPixmap.rect()));
            } else if (!m_resourcePixmap.isNull()) {
                p.drawPixmap(iconR, m_resourcePixmap, QRectF(m_resourcePixmap.rect()));
            } else {
                drawTrayIconGlyph(p, iconR, style, QPixmap(), false);
            }
        }
    }

    adqt::widgets::AdButton* m_darkBtn = nullptr;
    adqt::widgets::AdButton* m_lightBtn = nullptr;
    CallbackCanvas* m_canvas = nullptr;
    QLabel* m_statusLabel = nullptr;
    TelemetryBlock* m_tele = nullptr;
    bool m_darkTaskbar = true;
    bool m_bubble = true;
    QString m_customPath;
    QPixmap m_customPixmap;
    QString m_cachedResource;
    QPixmap m_resourcePixmap;
};

// ══════════════════════════════════════════════════════════════
// 8. Files & storage: filename expansion, output size and storage meter
// ══════════════════════════════════════════════════════════════
class OutputLabPreviewPanel final : public PreviewPanelBase {
  public:
    explicit OutputLabPreviewPanel(PreviewContext* ctx, QWidget* parent = nullptr)
        : PreviewPanelBase(ctx, parent) {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(10);

        QVBoxLayout* cardLayout = nullptr;
        addCard(&cardLayout, QStringLiteral("previewOutputCard"));
        m_thumb = new CallbackCanvas(this);
        m_thumb->setFixedHeight(98);
        m_thumb->onPaint = [this](QPainter& p) {
            const qreal w = m_thumb->width(), h = m_thumb->height();
            drawSnowScene(p, QRectF(0, 0, w, h), m_ctx->scheme.map.colorPrimary);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(248, 250, 252, 238));
            p.drawRoundedRect(QRectF(w * 0.16, h * 0.14, w * 0.68, h * 0.72), 6, 6);
            p.setBrush(QColor(QStringLiteral("#1E293B")));
            p.drawRect(QRectF(w * 0.16, h * 0.14, w * 0.68, 14));
            p.setPen(QPen(m_ctx->session.colorValue(SettingsColorBinding::SelectionBorderColor), 3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(w * 0.38, h * 0.38, w * 0.3, h * 0.32), 4, 4);
        };
        cardLayout->addWidget(m_thumb);

        m_templateLabel = makeLabel(this, QString(), m_ctx->scheme.map.colorTextSecondary,
                                    styles::opticsMonoFont(10));
        m_templateLabel->setObjectName(QStringLiteral("previewTemplateFormat"));
        cardLayout->addWidget(m_templateLabel);

        // Variable chip buttons append tokens to the real filename template setting.
        auto* chipRow = new QHBoxLayout();
        chipRow->setContentsMargins(0, 0, 0, 0);
        chipRow->setSpacing(5);
        const QStringList tokens{QStringLiteral("{YYYY-MM-DD}"), QStringLiteral("{AN}"),
                                 QStringLiteral("{SCREEN}")};
        for (const QString& token : tokens) {
            auto* chip = makePreviewButton(this, token, false, [this, token]() {
                const QString current =
                    m_ctx->session.textValue(SettingsTextBinding::ScreenshotAutoFilenameFormat);
                const QString next = current.isEmpty()
                                         ? token
                                         : current + QLatin1Char('_') + token;
                static_cast<void>(m_ctx->session.applyTextValue(
                    SettingsTextBinding::ScreenshotAutoFilenameFormat, next));
            });
            chip->setToolTip(previewTr("Append this variable to the auto-save filename template"));
            chipRow->addWidget(chip, 0);
        }
        chipRow->addStretch(1);
        cardLayout->addLayout(chipRow);

        m_pathBox = new QFrame(this);
        m_pathBox->setFrameShape(QFrame::NoFrame);
        m_pathBox->setAutoFillBackground(true);
        auto* pathLay = new QVBoxLayout(m_pathBox);
        pathLay->setContentsMargins(8, 7, 8, 7);
        m_pathLabel = new QLabel(m_pathBox);
        m_pathLabel->setWordWrap(true);
        m_pathLabel->setObjectName(QStringLiteral("previewOutputPath"));
        styleMonoValueLabel(m_pathLabel, m_ctx, false);
        m_pathLabel->setFont(styles::opticsMonoFont(10));
        pathLay->addWidget(m_pathLabel);
        cardLayout->addWidget(m_pathBox);

        auto* sizeRow = new QHBoxLayout();
        sizeRow->setContentsMargins(0, 2, 0, 0);
        m_sizeLabel = makeLabel(this, QString(), styles::opticsTelemetryColor(m_ctx->scheme),
                                styles::opticsMonoFont(16, true));
        m_sizeLabel->setObjectName(QStringLiteral("previewOutputSize"));
        m_sizeMeta = makeLabel(this, QString(), m_ctx->scheme.map.colorTextTertiary,
                               styles::opticsMonoFont(9));
        sizeRow->addWidget(m_sizeLabel, 0);
        sizeRow->addStretch(1);
        sizeRow->addWidget(m_sizeMeta, 0);
        cardLayout->addLayout(sizeRow);

        m_sizeBar = new QProgressBar(this);
        m_sizeBar->setMinimumWidth(0);
        m_sizeBar->setRange(0, 100);
        m_sizeBar->setTextVisible(false);
        m_sizeBar->setFixedHeight(6);
        cardLayout->addWidget(m_sizeBar);

        m_formatTele = addTelemetry(this, cardLayout);

        QVBoxLayout* taskLayout = nullptr;
        addCard(&taskLayout, QStringLiteral("previewExportTasksCard"));
        m_taskTele = addTelemetry(this, taskLayout);

        QVBoxLayout* storageLayout = nullptr;
        addCard(&storageLayout, QStringLiteral("previewStorageMeterCard"));
        m_storageBar = new CallbackCanvas(this);
        m_storageBar->setFixedHeight(9);
        m_storageBar->onPaint = [this](QPainter& p) { paintStorageBar(p); };
        storageLayout->addWidget(m_storageBar);
        m_storageTele = addTelemetry(this, storageLayout);
        auto* refreshBtn = makePreviewButton(this, QString(), false, [this]() {
            m_ctx->session.refreshStorageStatus();
        });
        m_refreshBtn = refreshBtn;
        storageLayout->addWidget(refreshBtn, 0, Qt::AlignLeft);

        applyTheme();
        retranslate();
        refreshValues();
    }

    QString previewHeading() const override { return previewTr("Output and storage preview"); }

    void applyTheme() override {
        PreviewPanelBase::applyTheme();
        QPalette bp = m_pathBox->palette();
        bp.setColor(QPalette::Window, styles::opticsControlSurfaceColor(m_ctx->scheme));
        m_pathBox->setPalette(bp);
        styleMonoValueLabel(m_pathLabel, m_ctx, false);
        m_pathLabel->setFont(styles::opticsMonoFont(10));
        styleMonoValueLabel(m_sizeLabel, m_ctx, true);
        QPalette mp = m_sizeMeta->palette();
        mp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextTertiary);
        m_sizeMeta->setPalette(mp);
        QPalette tp = m_templateLabel->palette();
        tp.setColor(QPalette::WindowText, m_ctx->scheme.map.colorTextSecondary);
        m_templateLabel->setPalette(tp);
        refreshTelemetryFonts();
        refreshValues();
    }

    void retranslate() override {
        m_refreshBtn->setText(previewTr("Refresh storage usage"));
        PreviewPanelBase::retranslate();
        refreshTelemetryFonts();
        refreshValues();
    }

    void refreshValues() override {
        const auto now = QDateTime::currentDateTime();
        snow_shot::storage::ScreenshotExportContext expCtx;
        expCtx.applicationName = QStringLiteral("Code");
        expCtx.windowName = QStringLiteral("mainwindow.cpp");
        expCtx.screen = QStringLiteral("Display-1");

        const QString tpl =
            m_ctx->session.textValue(SettingsTextBinding::ScreenshotAutoFilenameFormat);
        m_templateLabel->setText(previewTr("Template: %1").arg(tpl));
        const QString base =
            snow_shot::storage::expandScreenshotExportVariables(tpl, now, expCtx);
        const QString dir = snow_shot::storage::expandScreenshotExportDirectory(
            m_ctx->session.directoryPathValue(SettingsDirectoryPathBinding::ScreenshotImageDirectory),
            now, expCtx);

        const QString fmt = m_ctx->session.selectValue(SettingsSelectBinding::ScreenshotImageFormat)
                                .toString()
                                .toLower();
        const QString ext = fmt == QStringLiteral("jpeg") ? QStringLiteral("jpg") : fmt;
        const QString safeBase = base.isEmpty() ? QStringLiteral("Screenshot") : base;
        const QString fullPath = QDir(dir.isEmpty() ? QStringLiteral(".") : dir)
                                     .filePath(safeBase + QLatin1Char('.') + ext);
        m_pathLabel->setText(fullPath);
        m_pathLabel->setProperty("fullPath", fullPath);

        const QString fmtLabel = formatDisplayName(fmt);
        const int quality = m_ctx->session.sliderValue(SettingsSliderBinding::ScreenshotImageQuality);
        const QString compression =
            m_ctx->session.selectValue(SettingsSelectBinding::ScreenshotCompressionLevel).toString();
        const QString pageSize =
            m_ctx->session.selectValue(SettingsSelectBinding::ScreenshotPdfPageSize).toString();
        const double kb = estimateKb(fmt, quality, compression, pageSize);
        m_sizeLabel->setText(kb >= 1024 ? QStringLiteral("%1 MB").arg(kb / 1024.0, 0, 'f', 2)
                                        : QStringLiteral("%1 KB").arg(qRound(kb)));
        const bool lossy = fmt == QStringLiteral("jpeg") || fmt == QStringLiteral("webp") ||
                           fmt == QStringLiteral("avif") || fmt == QStringLiteral("jxl");
        m_sizeMeta->setText(lossy ? QStringLiteral("%1%").arg(quality)
                                  : (fmt == QStringLiteral("pdf") ? pageSize : compression));
        m_sizeBar->setValue(qBound(1, qRound(kb / 55.0), 100));

        m_formatTele->setRows({
            {previewTr("Image format"), fmtLabel},
            {previewTr("Compression"), compression},
            {previewTr("PDF page size"), pageSize},
        });
        const bool showResult =
            m_ctx->session.switchValue(SettingsSwitchBinding::ScreenshotShowSaveResult);
        const bool copyFile = m_ctx->session.switchValue(SettingsSwitchBinding::ScreenshotCopyImageFileToClipboard);
        const int taskCount = static_cast<int>(
            m_ctx->session.multiSelectValue(SettingsMultiSelectBinding::FirstExportTask).size());
        m_taskTele->setRows({
            {previewTr("Show save result"), showResult ? previewTr("On") : previewTr("Off")},
            {previewTr("Copy file to clipboard"), copyFile ? previewTr("On") : previewTr("Off")},
            {previewTr("Export options selected"), QString::number(taskCount)},
        });

        const auto usage = m_ctx->session.storageStatus().appUsage;
        m_storageTele->setRows({
            {previewTr("Recording temp"), formatBytes(usage.recordingTempBytes)},
            {previewTr("Other data"), formatBytes(usage.otherBytes)},
            {previewTr("Diagnostics"), formatBytes(usage.diagnosticsBytes)},
            {previewTr("Total storage"), formatBytes(usage.totalBytes())},
        });
        m_storageBar->update();
        m_thumb->update();
    }

  private:
    static QString formatDisplayName(const QString& fmt) {
        static const QMap<QString, QString> names{
            {QStringLiteral("png"), QStringLiteral("PNG")},
            {QStringLiteral("jpeg"), QStringLiteral("JPEG")},
            {QStringLiteral("bmp"), QStringLiteral("BMP")},
            {QStringLiteral("webp"), QStringLiteral("WebP")},
            {QStringLiteral("jxl"), QStringLiteral("JPEG XL")},
            {QStringLiteral("avif"), QStringLiteral("AVIF")},
            {QStringLiteral("tiff"), QStringLiteral("TIFF")},
            {QStringLiteral("pdf"), QStringLiteral("PDF")},
        };
        return names.value(fmt, fmt.toUpper());
    }

    static double estimateKb(const QString& fmt, int quality, const QString& compression,
                             const QString& pageSize) {
        if (fmt == QStringLiteral("bmp")) {
            return 5400.0;
        }
        if (fmt == QStringLiteral("tiff")) {
            return 4200.0;
        }
        if (fmt == QStringLiteral("pdf")) {
            return pageSize == QStringLiteral("image_size") ? 640.0 : 780.0;
        }
        if (fmt == QStringLiteral("png")) {
            const double factor = compression == QStringLiteral("low")
                                      ? 1.22
                                      : (compression == QStringLiteral("high") ? 0.84 : 1.0);
            return 1220.0 * factor;
        }
        const double base = fmt == QStringLiteral("jpeg") ? 620.0
                            : fmt == QStringLiteral("webp") ? 430.0
                            : fmt == QStringLiteral("avif") ? 270.0
                                                            : 340.0;
        return base * std::pow(qBound(5, quality, 100) / 70.0, 1.85);
    }

    void paintStorageBar(QPainter& p) {
        const auto usage = m_ctx->session.storageStatus().appUsage;
        const qreal w = m_storageBar->width(), h = m_storageBar->height();
        const double total = static_cast<double>(qMax<qint64>(1, usage.totalBytes()));
        const qreal wOther = static_cast<qreal>(usage.otherBytes / total) * w;
        const qreal wTemp = static_cast<qreal>(usage.recordingTempBytes / total) * w;
        const qreal wDiag = static_cast<qreal>(usage.diagnosticsBytes / total) * w;
        p.setPen(Qt::NoPen);
        p.setBrush(styles::opticsTelemetryColor(m_ctx->scheme));
        p.drawRoundedRect(QRectF(0, 0, wOther, h), 2, 2);
        p.setBrush(m_ctx->scheme.map.colorPrimary);
        p.drawRect(QRectF(wOther, 0, wTemp, h));
        p.setBrush(m_ctx->scheme.map.colorTextTertiary);
        p.drawRect(QRectF(wOther + wTemp, 0, wDiag, h));
        p.setBrush(m_ctx->scheme.map.colorFillSecondary);
        p.drawRoundedRect(QRectF(wOther + wTemp + wDiag, 0, qMax(0.0, w - wOther - wTemp - wDiag), h), 2, 2);
    }

    CallbackCanvas* m_thumb = nullptr;
    CallbackCanvas* m_storageBar = nullptr;
    QLabel* m_templateLabel = nullptr;
    QFrame* m_pathBox = nullptr;
    QLabel* m_pathLabel = nullptr;
    QLabel* m_sizeLabel = nullptr;
    QLabel* m_sizeMeta = nullptr;
    QProgressBar* m_sizeBar = nullptr;
    adqt::widgets::AdButton* m_refreshBtn = nullptr;
    TelemetryBlock* m_formatTele = nullptr;
    TelemetryBlock* m_taskTele = nullptr;
    TelemetryBlock* m_storageTele = nullptr;
};

PreviewPanelBase* createRecordingPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new RecordingHudPreviewPanel(ctx, parent);
}
PreviewPanelBase* createKeyMatrixPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new KeyMatrixPreviewPanel(ctx, parent);
}
PreviewPanelBase* createTrayPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new TrayPreviewPanel(ctx, parent);
}
PreviewPanelBase* createOutputPreviewPanel(PreviewContext* ctx, QWidget* parent) {
    return new OutputLabPreviewPanel(ctx, parent);
}

} // namespace snow_shot::presentation::settings_preview
