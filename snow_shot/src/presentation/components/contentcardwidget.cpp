#include "snow_shot/presentation/components/contentcardwidget.h"

#include "snow_shot/app/editionfeatures.h"

#include "snow_shot/presentation/components/aboutpagewidget.h"
#include "snow_shot/presentation/components/settingspagewidget.h"
#include "snow_shot/presentation/components/pinnedwindowmanagementpagewidget.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/styles/mainwindowcomponenttoken.h"
#include "snow_shot/presentation/styles/thememanager.h"

#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QEvent>
#include <QPainter>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

ContentCardWidget::ContentCardWidget(
    const snow_shot::presentation::settings::SettingsRegistry& registry,
    snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession, QWidget* parent)
    : QFrame(parent), m_registry(registry), m_runtimeSession(runtimeSession),
      m_colorScheme(snow_shot::presentation::styles::ThemeManager::instance().themeColorScheme()),
      m_backgroundBrush(m_colorScheme.map.colorBgContainer) {
    setFrameShape(QFrame::NoFrame);
    setLineWidth(0);
    setAutoFillBackground(false);

    auto* cardLayout = new QVBoxLayout(this);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);

    m_stack = new QStackedWidget(this);
    m_stack->setFrameShape(QFrame::NoFrame);
    m_stack->setLineWidth(0);
    m_stack->setAutoFillBackground(false);

    cardLayout->addWidget(m_stack, 1);
    navigateTo(m_registry.defaultLocation());
    const auto& themeManager = snow_shot::presentation::styles::ThemeManager::instance();
    connect(&themeManager, &snow_shot::presentation::styles::ThemeManager::themeChanged, this,
            &ContentCardWidget::applyTheme);
    applyTheme(m_colorScheme);
}

ContentCardWidget::~ContentCardWidget() {
}

QString ContentCardWidget::currentRoute() const {
    const auto& catalog = m_registry.catalog();
    const auto* page = catalog.page(m_currentLocation.pageId);
    if (page != nullptr) {
        return page->route;
    }
    const auto* defaultPage = catalog.page(m_registry.defaultLocation().pageId);
    return defaultPage != nullptr ? defaultPage->route : QStringLiteral("/");
}

snow_shot::presentation::settings::SettingsLocation ContentCardWidget::currentLocation() const {
    return m_currentLocation;
}

QVector<snow_shot::presentation::settings::SettingsSectionSummary>
ContentCardWidget::currentSections() const {
    return m_registry.catalog().sectionSummaries(m_currentLocation.pageId);
}

void ContentCardWidget::setCurrentRoute(const QString& route) {
    const auto* page = m_registry.catalog().pageForRoute(route);
    navigateTo(page != nullptr
                   ? snow_shot::presentation::settings::SettingsLocation{page->id, {}, {}}
                   : snow_shot::presentation::settings::SettingsLocation{});
}

void ContentCardWidget::activateSection(const QString& sectionId) {
    navigateTo({m_currentLocation.pageId, sectionId, {}});
}

void ContentCardWidget::navigateTo(
    const snow_shot::presentation::settings::SettingsLocation& requested) {
    auto resolved = m_registry.catalog().resolveLocation(requested);
    const auto* pageDefinition = m_registry.catalog().page(resolved.pageId);
    if (pageDefinition == nullptr || m_stack == nullptr) {
        return;
    }

    const QString previousRoute = currentRoute();
    const QString previousPageId = m_currentLocation.pageId;

    const bool sameActivePage = m_activePage != nullptr && m_activePageId == resolved.pageId;
    if (!sameActivePage) {
        destroyActivePage();
        QWidget* routeWidget = createPage(*pageDefinition);
        if (routeWidget == nullptr) {
            return;
        }
        m_activePage = routeWidget;
        m_activePageId = resolved.pageId;
        updatePinnedBatchExportActions();
        m_stack->addWidget(routeWidget);
        m_stack->setCurrentWidget(routeWidget);
    }

    m_currentLocation = resolved;
    if (auto* page = dynamic_cast<SettingsPageWidget*>(m_activePage.data()); page != nullptr) {
        // Keep page-level navigation distinct from an explicit request for the first section.
        // The canonical location selects that section for the header, but the page-level request
        // must leave any introductory content above it visible.
        page->reveal(requested.pageId == resolved.pageId ? requested : resolved);
    }

    if (previousPageId != resolved.pageId) {
        emit routeChanged(pageDefinition->route);
        emit sectionListChanged();
    } else if (previousRoute != pageDefinition->route) {
        emit routeChanged(pageDefinition->route);
    }
    emit locationChanged(m_currentLocation);
}

void ContentCardWidget::trackPinnedBatchExport(QObject& session) {
    m_pinnedBatchExport = &session;
    connect(&session, &QObject::destroyed, this,
            &ContentCardWidget::updatePinnedBatchExportActions);
    updatePinnedBatchExportActions();
}

void ContentCardWidget::updatePinnedBatchExportActions() {
    if (auto* pinnedPage =
            qobject_cast<PinnedWindowManagementPageWidget*>(m_activePage.data())) {
        pinnedPage->setBatchExportBusy(!m_pinnedBatchExport.isNull());
    }
}

QWidget* ContentCardWidget::createPage(
    const snow_shot::presentation::settings::SettingsPageDefinition& definition) {
    QWidget* page = nullptr;
    if (definition.kind ==
        snow_shot::presentation::settings::SettingsPageKind::PinnedWindowManagement) {
        auto* pinnedPage = new PinnedWindowManagementPageWidget(m_stack);
        connect(pinnedPage, &PinnedWindowManagementPageWidget::imageDragRequested, this,
                &ContentCardWidget::imageDragRequested);
        connect(pinnedPage, &PinnedWindowManagementPageWidget::batchExportRequested, this,
                &ContentCardWidget::pinnedWindowBatchExportRequested);
        page = pinnedPage;
    } else if (definition.kind == snow_shot::presentation::settings::SettingsPageKind::About) {
        page = new AboutPageWidget(m_stack);
    } else {
        auto* settingsPage =
            new SettingsPageWidget(m_registry, definition.id, m_runtimeSession, m_stack);
        QPointer<SettingsPageWidget> pageGuard(settingsPage);
        connect(settingsPage, &SettingsPageWidget::commandRequested, this,
                &ContentCardWidget::handleCommand);
        connect(settingsPage, &SettingsPageWidget::visibleSectionChanged, this,
                [this, pageGuard](const QString& sectionId) {
                    if (pageGuard == nullptr || sectionId.isEmpty() || m_stack == nullptr ||
                        m_activePage != pageGuard || m_stack->currentWidget() != pageGuard ||
                        m_currentLocation.pageId != pageGuard->pageId() ||
                        (m_currentLocation.sectionId == sectionId &&
                         m_currentLocation.itemId.isEmpty())) {
                        return;
                    }
                    m_currentLocation.sectionId = sectionId;
                    m_currentLocation.itemId.clear();
                    emit locationChanged(m_currentLocation);
                });
        page = settingsPage;
    }
    return page;
}

void ContentCardWidget::destroyActivePage() {
    QWidget* page = m_activePage.data();
    if (page == nullptr) {
        m_activePageId.clear();
        return;
    }

    if (m_stack != nullptr && m_stack->indexOf(page) >= 0) {
        m_stack->removeWidget(page);
    }
    // Detach the page from services immediately. Avoid QObject::disconnect()
    // without an explicit receiver: Qt treats that wildcard form specially
    // for destroyed(), and emits a warning while the page leaves the object
    // tree. The page and all generated descendants use these known receivers.
    QObject::disconnect(page, nullptr, this, nullptr);
    QObject::disconnect(&m_runtimeSession, nullptr, page, nullptr);
    QObject::disconnect(&snow_shot::presentation::styles::ThemeManager::instance(), nullptr, page,
                        nullptr);
    const QList<QObject*> descendants = page->findChildren<QObject*>();
    for (QObject* object : descendants) {
        QObject::disconnect(object, nullptr, this, nullptr);
        QObject::disconnect(object, nullptr, page, nullptr);
        QObject::disconnect(&m_runtimeSession, nullptr, object, nullptr);
        QObject::disconnect(&snow_shot::presentation::styles::ThemeManager::instance(), nullptr,
                            object, nullptr);
    }
    m_activePage.clear();
    m_activePageId.clear();
    page->setParent(nullptr);
    page->deleteLater();
}

void ContentCardWidget::showScreenshotSettings() {
    navigateTo({QStringLiteral("screenshots"), QStringLiteral("screenshot-settings"), {}});
}

void ContentCardWidget::showGeneralSettings() {
    navigateTo({QStringLiteral("general"), QStringLiteral("language"), {}});
}

void ContentCardWidget::handleCommand(
    const snow_shot::presentation::settings::SettingsCommand& command) {
    switch (command.kind) {
    case snow_shot::presentation::settings::SettingsCommandKind::CaptureScreenshot:
        emit screenshotRequested();
        break;
    case snow_shot::presentation::settings::SettingsCommandKind::ExecuteQuickAction:
        emit quickActionRequested(command.shortcutAction);
        break;
    case snow_shot::presentation::settings::SettingsCommandKind::Navigate:
        navigateTo(command.location);
        break;
    }
}

void ContentCardWidget::applyTheme(
    const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
    m_colorScheme = scheme;
    updateBackgroundBrush();
    // Generated settings pages subscribe to the theme themselves, including when
    // used outside this card. Do not deliver a second full-page theme pass.
    if (auto* pinnedPage =
            dynamic_cast<PinnedWindowManagementPageWidget*>(m_activePage.data());
        pinnedPage != nullptr) {
        pinnedPage->applyTheme(scheme);
    }
    update();
}

void ContentCardWidget::retranslateUi() {
    // SettingsPageWidget handles its own LanguageChange event.
    if (auto* pinnedPage =
            dynamic_cast<PinnedWindowManagementPageWidget*>(m_activePage.data());
        pinnedPage != nullptr) {
        pinnedPage->retranslateUi();
    }
    emit sectionListChanged();
}

void ContentCardWidget::setSkinMaskOpacity(qreal opacity) {
    const qreal normalized = std::isfinite(opacity) ? std::clamp(opacity, 0.0, 1.0) : 1.0;
    if (m_skinMaskOpacity == normalized) {
        return;
    }
    m_skinMaskOpacity = normalized;
    updateBackgroundBrush();
    update();
}

void ContentCardWidget::updateBackgroundBrush() {
    QColor background = m_colorScheme.map.colorBgContainer;
    if (m_skinMaskOpacity != 1.0) {
        background.setAlphaF(background.alphaF() * static_cast<float>(m_skinMaskOpacity));
    }
    m_backgroundBrush = QBrush(background);
}

void ContentCardWidget::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

void ContentCardWidget::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event)
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const auto mainWindowMetric =
        snow_shot::presentation::styles::buildMainWindowComponentMetricToken(m_colorScheme);
    const QRectF cardRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_backgroundBrush);
    painter.drawRoundedRect(cardRect, static_cast<qreal>(mainWindowMetric.cardRadius),
                            static_cast<qreal>(mainWindowMetric.cardRadius));
}
