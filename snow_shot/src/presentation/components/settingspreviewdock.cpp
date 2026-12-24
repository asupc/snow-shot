#include "snow_shot/presentation/components/settingspreviewdock.h"

#include "settingspreviewdock_p.h"

#include "snow_shot/presentation/components/settingspageutils.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/shortcuts/shortcutdisplayservice.h"

#include "widgets/scroll_area.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>

#include <vector>

class SettingsPreviewDock::Impl {
  public:
    Impl(SettingsPreviewDock& owner,
         const snow_shot::presentation::settings::SettingsRegistry& registry,
         snow_shot::presentation::settings::SettingsRuntimeSession& session)
        : q(owner),
          ctx{registry, session, snow_shot::presentation::styles::ThemeManager::instance()
                                     .themeColorScheme()} {
        q.setObjectName(QStringLiteral("settingsPreviewDock"));
        q.setFrameShape(QFrame::NoFrame);
        q.setAutoFillBackground(false);
        q.setMinimumWidth(280);
        q.setMaximumWidth(540);
        q.setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

        auto* root = new QVBoxLayout(&q);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        auto* headerBar = new QWidget(&q);
        headerBar->setObjectName(QStringLiteral("previewDockHeader"));
        headerBar->setFixedHeight(42);
        headerBar->setAutoFillBackground(false);
        auto* headerLayout = new QHBoxLayout(headerBar);
        headerLayout->setContentsMargins(14, 0, 14, 0);
        headerLayout->setSpacing(8);
        m_dot = new QFrame(headerBar);
        m_dot->setFrameShape(QFrame::NoFrame);
        m_dot->setFixedSize(6, 6);
        m_dot->setAutoFillBackground(true);
        headerLayout->addWidget(m_dot, 0, Qt::AlignVCenter);
        m_titleLabel = new QLabel(headerBar);
        m_titleLabel->setObjectName(QStringLiteral("previewDockTitle"));
        headerLayout->addWidget(m_titleLabel, 1, Qt::AlignVCenter);
        m_tagLabel = new QLabel(headerBar);
        m_tagLabel->setObjectName(QStringLiteral("previewDockTag"));
        m_tagLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        headerLayout->addWidget(m_tagLabel, 0, Qt::AlignVCenter);
        root->addWidget(headerBar, 0);

        m_scroll = new adqt::widgets::AdScrollArea(&q);
        m_scroll->setObjectName(QStringLiteral("previewDockScroll"));
        snow_shot::presentation::components::configureSettingsScrollArea(
            m_scroll, ctx.scheme.metricAlias);
        m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* content = new QWidget();
        content->setObjectName(QStringLiteral("previewDockContent"));
        content->setAutoFillBackground(false);
        m_contentLayout = new QVBoxLayout(content);
        m_contentLayout->setContentsMargins(12, 12, 12, 12);
        m_contentLayout->setSpacing(10);
        m_scroll->setContentWidget(content);
        m_scroll->setFitToWidth(true);
        root->addWidget(m_scroll, 1);

        m_footerLabel = new QLabel(&q);
        m_footerLabel->setObjectName(QStringLiteral("previewDockFooter"));
        m_footerLabel->setFixedHeight(28);
        m_footerLabel->setContentsMargins(14, 0, 10, 0);
        m_footerLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        root->addWidget(m_footerLabel, 0);

        using namespace snow_shot::presentation::settings_preview;
        connect(&session, &snow_shot::presentation::settings::SettingsRuntimeSession::fieldChanged,
                &q, [this](const QString&, const auto&) { scheduleRefresh(); });
        connect(&session,
                &snow_shot::presentation::settings::SettingsRuntimeSession::shortcutStateChanged, &q,
                [this](auto, const auto&) { scheduleRefresh(); });
        connect(&session, &snow_shot::presentation::settings::SettingsRuntimeSession::storageStateChanged,
                &q, [this](const auto&) { scheduleRefresh(); });
        connect(&session, &snow_shot::presentation::settings::SettingsRuntimeSession::optionsChanged,
                &q, [this](const QString&, const auto&) { scheduleRefresh(); });
        connect(&session, &snow_shot::presentation::settings::SettingsRuntimeSession::refreshed, &q,
                [this]() { scheduleRefresh(); });
        connect(&snow_shot::presentation::LanguageManager::instance(),
                &snow_shot::presentation::LanguageManager::languageChanged, &q,
                [this](const QString&, const QLocale&) {
                    retranslateHeader();
                    if (m_currentPanel != nullptr) {
                        m_currentPanel->retranslate();
                    }
                });
        connect(&snow_shot::shortcuts::ShortcutDisplayService::instance(),
                &snow_shot::shortcuts::ShortcutDisplayService::displayChanged, &q,
                [this]() { scheduleRefresh(); });

        applyThemeInternal(ctx.scheme);
        setPageId(QStringLiteral("screenshots"));
    }

    static QString panelKeyForPage(const QString& pageId) {
        using namespace snow_shot::presentation::settings_preview;
        static const QVector<QString> keys{
            QStringLiteral("global-hotkeys"),      QStringLiteral("general"),
            QStringLiteral("general-appearance"),  QStringLiteral("screenshots"),
            QStringLiteral("screen-recording"),    QStringLiteral("shortcuts-mouse"),
            QStringLiteral("desktop-tools"),       QStringLiteral("files-history")};
        return keys.contains(pageId) ? pageId : QStringLiteral("general");
    }

    snow_shot::presentation::settings_preview::PreviewPanelBase* ensurePanel(
        const QString& key) {
        using namespace snow_shot::presentation::settings_preview;
        if (auto* existing = m_panels.value(key, nullptr)) {
            return existing;
        }
        PreviewPanelBase* panel = nullptr;
        if (key == QStringLiteral("global-hotkeys")) {
            panel = createHotkeyPreviewPanel(&ctx, m_scroll->widget());
        } else if (key == QStringLiteral("general")) {
            panel = createGeneralPreviewPanel(&ctx, m_scroll->widget());
        } else if (key == QStringLiteral("general-appearance")) {
            panel = createSkinPreviewPanel(&ctx, m_scroll->widget());
        } else if (key == QStringLiteral("screenshots")) {
            panel = createViewfinderPreviewPanel(&ctx, m_scroll->widget());
        } else if (key == QStringLiteral("screen-recording")) {
            panel = createRecordingPreviewPanel(&ctx, m_scroll->widget());
        } else if (key == QStringLiteral("shortcuts-mouse")) {
            panel = createKeyMatrixPreviewPanel(&ctx, m_scroll->widget());
        } else if (key == QStringLiteral("desktop-tools")) {
            panel = createTrayPreviewPanel(&ctx, m_scroll->widget());
        } else {
            panel = createOutputPreviewPanel(&ctx, m_scroll->widget());
        }
        panel->setObjectName(QStringLiteral("previewPanel_%1").arg(key));
        panel->setVisible(false);
        m_contentLayout->addWidget(panel);
        m_panels.insert(key, panel);
        return panel;
    }

    void setPageId(const QString& pageId) {
        const QString key = panelKeyForPage(pageId);
        m_pageId = pageId;
        m_panelKey = key;
        auto* panel = ensurePanel(key);
        m_currentPanel = panel;
        for (auto it = m_panels.begin(); it != m_panels.end(); ++it) {
            it.value()->setVisible(it.key() == key);
        }
        panel->retranslate();
        panel->refreshValues();
        m_contentLayout->activate();
        retranslateHeader();
    }

    void scheduleRefresh() {
        if (m_refreshPending) {
            return;
        }
        m_refreshPending = true;
        QTimer::singleShot(0, &q, [this]() {
            m_refreshPending = false;
            if (m_currentPanel != nullptr) {
                m_currentPanel->refreshValues();
            }
            m_tagLabel->update();
        });
    }

    void retranslateHeader() {
        using namespace snow_shot::presentation::settings_preview;
        m_titleLabel->setText(m_currentPanel != nullptr ? m_currentPanel->previewHeading()
                                                        : previewTr("Live preview"));
        m_tagLabel->setText(m_panelKey.toUpper());
        m_footerLabel->setText(previewTr("Live preview · follows current settings"));
    }

    void applyThemeInternal(const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
        ctx.scheme = scheme;
        q.setPalette(paletteForSurface(scheme));

        QPalette titlePal = m_titleLabel->palette();
        titlePal.setColor(QPalette::WindowText, scheme.map.colorText);
        m_titleLabel->setPalette(titlePal);
        m_titleLabel->setFont(snow_shot::presentation::styles::opticsMonoFont(11, true));

        QPalette tagPal = m_tagLabel->palette();
        tagPal.setColor(QPalette::WindowText, snow_shot::presentation::styles::opticsTelemetryColor(scheme));
        m_tagLabel->setPalette(tagPal);
        m_tagLabel->setFont(snow_shot::presentation::styles::opticsMonoFont(10, true));

        QPalette footerPal = m_footerLabel->palette();
        footerPal.setColor(QPalette::WindowText, scheme.map.colorTextTertiary);
        m_footerLabel->setPalette(footerPal);
        m_footerLabel->setFont(snow_shot::presentation::styles::opticsMonoFont(10));

        QPalette dotPal = m_dot->palette();
        dotPal.setColor(QPalette::Window, scheme.map.colorSuccess);
        m_dot->setPalette(dotPal);

        for (auto* panel : m_panels) {
            panel->applyTheme();
        }
        q.update();
    }

    static QPalette paletteForSurface(
        const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
        QPalette p;
        const QColor chassis = snow_shot::presentation::styles::opticsChassisColor(scheme);
        p.setColor(QPalette::Window, chassis);
        p.setColor(QPalette::Base, chassis);
        p.setColor(QPalette::WindowText, scheme.map.colorText);
        return p;
    }

    SettingsPreviewDock& q;
    snow_shot::presentation::settings_preview::PreviewContext ctx;
    QFrame* m_dot = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_tagLabel = nullptr;
    adqt::widgets::AdScrollArea* m_scroll = nullptr;
    QVBoxLayout* m_contentLayout = nullptr;
    QLabel* m_footerLabel = nullptr;
    QHash<QString, snow_shot::presentation::settings_preview::PreviewPanelBase*> m_panels;
    snow_shot::presentation::settings_preview::PreviewPanelBase* m_currentPanel = nullptr;
    QString m_pageId;
    QString m_panelKey;
    bool m_refreshPending = false;
};

SettingsPreviewDock::SettingsPreviewDock(
    const snow_shot::presentation::settings::SettingsRegistry& registry,
    snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession, QWidget* parent)
    : QFrame(parent), m_impl(std::make_unique<Impl>(*this, registry, runtimeSession)) {
    connect(&snow_shot::presentation::styles::ThemeManager::instance(),
            &snow_shot::presentation::styles::ThemeManager::themeChanged, this,
            [this](const auto& scheme) { applyTheme(scheme); });
    applyTheme(m_impl->ctx.scheme);
}

SettingsPreviewDock::~SettingsPreviewDock() = default;

void SettingsPreviewDock::setPageId(const QString& pageId) {
    if (m_impl->m_pageId == pageId && m_impl->m_currentPanel != nullptr) {
        return;
    }
    m_impl->setPageId(pageId);
}

QString SettingsPreviewDock::pageId() const {
    return m_impl->m_pageId;
}

void SettingsPreviewDock::applyTheme(
    const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
    m_impl->applyThemeInternal(scheme);
}

void SettingsPreviewDock::paintEvent(QPaintEvent* event) {
    QFrame::paintEvent(event);
    const auto& scheme = m_impl->ctx.scheme;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(rect(), snow_shot::presentation::styles::opticsChassisColor(scheme));
    const QColor line = snow_shot::presentation::styles::opticsHairlineColor(scheme);
    painter.setPen(QPen(line, 1));
    painter.drawLine(0, 0, 0, height());
    painter.drawLine(0, 41, width(), 41);
    painter.drawLine(0, height() - 29, width(), height() - 29);
}

void SettingsPreviewDock::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        m_impl->retranslateHeader();
        if (m_impl->m_currentPanel != nullptr) {
            m_impl->m_currentPanel->retranslate();
        }
    }
}
