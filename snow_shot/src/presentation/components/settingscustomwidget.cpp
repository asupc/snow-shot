#include "snow_shot/app/distribution.h"
#include "toollayouteditor_p.h"
#include "snow_shot/presentation/components/settingscustomwidget.h"
#include "snow_shot/presentation/components/formfields.h"
#include "snow_shot/presentation/components/settingspageutils.h"
#include "snow_shot/app/edition.h"

#include "snow_shot/app/editionfeatures.h"

#include "snow_shot/presentation/components/toolbareditorsettingswidget.h"
#include "snow_shot/presentation/screenshottoolbarlayoutmodel.h"
#include "snow_shot/presentation/components/storagestatussettingswidget.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/settings/settingsregistry.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/presentation/styles/mainwindowcomponenttoken.h"

#include "theme/theme_manager.h"
#include "widgets/button.h"
#include "widgets/checkbox.h"
#include "widgets/divider.h"
#include "widgets/input_text_edit.h"
#include "widgets/modal.h"
#include "widgets/switch.h"
#include "widgets/tag.h"
#include "antd_icons.h"

#include <QApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QClipboard>
#include <QFontDatabase>
#include <QShowEvent>
#include <QStandardPaths>
#include <QTimer>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPointer>
#include <QSet>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <optional>
#include <utility>

namespace {
namespace toolbar_layout = snow_shot::presentation::toolbar_layout;

using snow_shot::presentation::components::kToolLayoutButtonSize;
using snow_shot::presentation::components::kToolLayoutRadius;
using snow_shot::presentation::components::kToolLayoutSpacing;
using snow_shot::presentation::components::kToolbarItemMimeType;
using snow_shot::presentation::components::kToolbarItemProperty;
using snow_shot::presentation::components::SettingsLayoutUpdate;
using snow_shot::presentation::components::ToolLayoutDragButton;
using snow_shot::presentation::components::ToolLayoutEditorView;
namespace storage = snow_shot::storage;

adqt::icons::IconRef editorToolbarIcon(const toolbar_layout::EditorDescriptor& descriptor) {
    return descriptor.iconOverride.isValid() ? descriptor.iconOverride
                                             : toolbar_layout::icon(descriptor.icon);
}

constexpr int kToolbarHorizontalMargin = 12;
constexpr int kToolbarVerticalMargin = 4;
constexpr int kToolbarStackSpacing = 4;
constexpr int kDropIndicatorThickness = 3;
[[maybe_unused]] constexpr const char* kDrawingEditorTranslations[] = {
    QT_TRANSLATE_NOOP(
        "DrawingToolbarEditorSettingsWidget",
        "Drop beside a tool to create a position. Drop above a tool to stack it. The bottom "
        "tool stays on the main toolbar row. Separator component occupies its own position"),
    QT_TRANSLATE_NOOP("DrawingToolbarEditorSettingsWidget", "Annotation toolbar preview"),
    QT_TRANSLATE_NOOP("DrawingToolbarEditorSettingsWidget", "Hidden tools"),
    QT_TRANSLATE_NOOP("DrawingToolbarEditorSettingsWidget",
                      "Drag tools here to hide them from the screenshot toolbar"),
    QT_TRANSLATE_NOOP("DrawingToolbarEditorSettingsWidget", "No hidden tools"),
    QT_TRANSLATE_NOOP("DrawingToolbarEditorSettingsWidget", "Hidden annotation toolbar tools"),
};

[[maybe_unused]] constexpr const char* kScreenshotEditorTranslations[] = {
    QT_TRANSLATE_NOOP(
        "ScreenshotToolbarEditorSettingsWidget",
        "Drop beside a tool to create a position. Drop above a tool to stack it. The bottom "
        "tool stays on the main toolbar row"),
    QT_TRANSLATE_NOOP("ScreenshotToolbarEditorSettingsWidget", "Screenshot toolbar preview"),
    QT_TRANSLATE_NOOP("ScreenshotToolbarEditorSettingsWidget", "Hidden tools"),
    QT_TRANSLATE_NOOP("ScreenshotToolbarEditorSettingsWidget",
                      "Drag tools here to hide them from the screenshot toolbar"),
    QT_TRANSLATE_NOOP("ScreenshotToolbarEditorSettingsWidget", "No hidden tools"),
    QT_TRANSLATE_NOOP("ScreenshotToolbarEditorSettingsWidget", "Hidden screenshot toolbar tools"),
};


[[maybe_unused]] constexpr const char* kPinnedEditorTranslations[] = {
    QT_TRANSLATE_NOOP(
        "PinnedToolbarEditorSettingsWidget",
        "Drop beside a tool to create a position. Drop above a tool to stack it. The bottom "
        "tool stays on the main toolbar row. Separator component occupies its own position"),
    QT_TRANSLATE_NOOP("PinnedToolbarEditorSettingsWidget", "Pin to screen toolbar preview"),
    QT_TRANSLATE_NOOP("PinnedToolbarEditorSettingsWidget", "Hidden tools"),
    QT_TRANSLATE_NOOP("PinnedToolbarEditorSettingsWidget",
                      "Drag tools here to hide them from the pinned toolbar"),
    QT_TRANSLATE_NOOP("PinnedToolbarEditorSettingsWidget", "No hidden tools"),
    QT_TRANSLATE_NOOP("PinnedToolbarEditorSettingsWidget", "Hidden pinned toolbar tools"),
};

[[maybe_unused]] constexpr const char* kRecordingEditorTranslations[] = {
    QT_TRANSLATE_NOOP(
        "RecordingToolbarEditorSettingsWidget",
        "Drop beside a tool to create a position. Drop above a tool to stack it. The bottom "
        "tool stays on the main toolbar row. Recording duration and separator component "
        "occupy their own positions"),
    QT_TRANSLATE_NOOP("RecordingToolbarEditorSettingsWidget", "Recording toolbar preview"),
    QT_TRANSLATE_NOOP("RecordingToolbarEditorSettingsWidget", "Hidden tools"),
    QT_TRANSLATE_NOOP("RecordingToolbarEditorSettingsWidget",
                      "Drag tools here to hide them from the recording toolbar"),
    QT_TRANSLATE_NOOP("RecordingToolbarEditorSettingsWidget", "No hidden tools"),
    QT_TRANSLATE_NOOP("RecordingToolbarEditorSettingsWidget", "Hidden recording toolbar tools"),
};

QString translatedToolbarText(const char* context, const char* sourceText) {
    return QApplication::translate(context, sourceText);
}

QString cssColor(const QColor& color) {
    if (color.alpha() == 255) {
        return color.name(QColor::HexRgb);
    }
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

class ToolbarPositionWidget final : public QWidget {
  public:
    explicit ToolbarPositionWidget(int index, const QString& objectNamePrefix, QWidget* parent)
        : QWidget(parent) {
        setObjectName(QStringLiteral("%1-position-%2").arg(objectNamePrefix).arg(index));
        setProperty("screenshotToolbarPosition", true);
        setProperty("screenshotToolbarPositionIndex", index);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(kToolbarStackSpacing);
        m_layout->setAlignment(Qt::AlignBottom | Qt::AlignHCenter);
        m_layout->setSizeConstraint(QLayout::SetFixedSize);
    }

    [[nodiscard]] QVBoxLayout* contentLayout() const {
        return m_layout;
    }

    [[nodiscard]] int insertionIndex(const QPoint& surfacePosition, const QWidget* surface) const {
        const QPoint localPosition = mapFrom(surface, surfacePosition);
        for (int index = 0; index < m_layout->count(); ++index) {
            QWidget* widget = m_layout->itemAt(index)->widget();
            if (widget != nullptr && localPosition.y() < widget->geometry().center().y()) {
                return index;
            }
        }
        return m_layout->count();
    }

  private:
    QVBoxLayout* m_layout = nullptr;
};

class ToolbarDropSurface final : public QFrame {
  public:
    enum class DropKind {
        NewPosition,
        Stack,
    };

    struct DropLocation {
        DropKind kind = DropKind::NewPosition;
        int positionIndex = 0;
        int itemIndex = 0;
    };

    using DropHandler = std::function<void(const QString&, const DropLocation&)>;

    explicit ToolbarDropSurface(DropHandler handler,
                                std::function<bool(const QString&)> itemValidator,
                                storage::ScreenshotToolbarLayoutKind layoutKind,
                                const QString& objectNamePrefix, QWidget* parent)
        : QFrame(parent), m_dropHandler(std::move(handler)),
          m_itemValidator(std::move(itemValidator)), m_layoutKind(layoutKind) {
        setObjectName(QStringLiteral("%1-surface").arg(objectNamePrefix));
        setAcceptDrops(true);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setMinimumSize(kToolLayoutButtonSize + kToolbarHorizontalMargin * 2,
                       kToolLayoutButtonSize + kToolbarVerticalMargin * 2);
        setAttribute(Qt::WA_StyledBackground, false);
        m_layout = new QHBoxLayout(this);
        m_layout->setContentsMargins(kToolbarHorizontalMargin, kToolbarVerticalMargin,
                                     kToolbarHorizontalMargin, kToolbarVerticalMargin);
        m_layout->setSpacing(kToolLayoutSpacing);
        m_layout->setAlignment(Qt::AlignLeft | Qt::AlignBottom);
        m_layout->setSizeConstraint(QLayout::SetFixedSize);

        m_positionIndicator = new QFrame(this);
        m_positionIndicator->setObjectName(
            QStringLiteral("%1-position-indicator").arg(objectNamePrefix));
        m_positionIndicator->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        m_positionIndicator->hide();
        m_stackIndicator = new QFrame(this);
        m_stackIndicator->setObjectName(QStringLiteral("%1-stack-indicator").arg(objectNamePrefix));
        m_stackIndicator->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        m_stackIndicator->hide();

        connect(&adqt::theme::ThemeManager::instance(), &adqt::theme::ThemeManager::themeChanged,
                this, [this] { update(); });
    }

    [[nodiscard]] QHBoxLayout* contentLayout() const {
        return m_layout;
    }

    void setPositions(const QVector<ToolbarPositionWidget*>& positions) {
        m_positions = positions;
        hideIndicators();
        m_layout->invalidate();
        m_layout->activate();
        updateGeometry();
    }

    void applyTheme(const QColor& surface, const QColor& accent) {
        m_surfaceColor = surface;
        m_accentColor = accent;
        const QString indicatorStyle =
            QStringLiteral("QFrame { background: %1; border: 0; border-radius: 1px; }")
                .arg(cssColor(accent));
        m_positionIndicator->setStyleSheet(indicatorStyle);
        m_stackIndicator->setStyleSheet(indicatorStyle);
        update();
    }

    void hideIndicators() {
        m_positionIndicator->hide();
        m_stackIndicator->hide();
    }

  protected:
    void dragEnterEvent(QDragEnterEvent* event) override {
        if (hasToolbarItem(event != nullptr ? event->mimeData() : nullptr)) {
            m_dragActive = true;
            updateIndicator(event->position().toPoint(),
                            QString::fromUtf8(event->mimeData()->data(kToolbarItemMimeType)));
            update();
            event->acceptProposedAction();
            return;
        }
        QFrame::dragEnterEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent* event) override {
        if (hasToolbarItem(event != nullptr ? event->mimeData() : nullptr)) {
            updateIndicator(event->position().toPoint(),
                            QString::fromUtf8(event->mimeData()->data(kToolbarItemMimeType)));
            event->acceptProposedAction();
            return;
        }
        QFrame::dragMoveEvent(event);
    }

    void dragLeaveEvent(QDragLeaveEvent* event) override {
        m_dragActive = false;
        hideIndicators();
        update();
        QFrame::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent* event) override {
        m_dragActive = false;
        hideIndicators();
        update();
        if (!hasToolbarItem(event != nullptr ? event->mimeData() : nullptr)) {
            QFrame::dropEvent(event);
            return;
        }
        const QString itemId = QString::fromUtf8(event->mimeData()->data(kToolbarItemMimeType));
        if (!m_itemValidator || !m_itemValidator(itemId)) {
            event->ignore();
            return;
        }
        if (m_dropHandler) {
            m_dropHandler(itemId, dropLocation(event->position().toPoint(), itemId));
        }
        event->setDropAction(Qt::MoveAction);
        event->accept();
    }

    void paintEvent(QPaintEvent* event) override {
        Q_UNUSED(event);

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor background = snow_shot::presentation::styles::mainWindowBackgroundColor(
            this, m_surfaceColor.isValid() ? m_surfaceColor : QColor(Qt::white));
        painter.setBrush(background);
        if (m_dragActive && m_accentColor.isValid()) {
            QColor outline = m_accentColor;
            outline.setAlpha(110);
            painter.setPen(QPen(outline, 1.0));
        } else {
            painter.setPen(Qt::NoPen);
        }
        const int bottomBarHeight = kToolLayoutButtonSize + kToolbarVerticalMargin * 2;
        const bool translucent = background.alpha() < 255;
        QPainterPath surfacePath;
        const QRectF bottomBarRect =
            QRectF(0, qMax(0, height() - bottomBarHeight), width(), bottomBarHeight)
                .adjusted(0.5, 0.5, -0.5, -0.5);
        if (translucent) {
            surfacePath.addRoundedRect(bottomBarRect, kToolLayoutRadius, kToolLayoutRadius);
        } else {
            painter.drawRoundedRect(bottomBarRect, kToolLayoutRadius, kToolLayoutRadius);
        }
        for (ToolbarPositionWidget* position : std::as_const(m_positions)) {
            if (position == nullptr || position->height() <= kToolLayoutButtonSize) {
                continue;
            }
            const QRect geometry = position->geometry();
            const int extensionTop = qMax(0, geometry.top() - kToolbarVerticalMargin);
            const QRectF extensionRect =
                QRectF(geometry.left() - kToolbarVerticalMargin, extensionTop,
                       geometry.width() + kToolbarVerticalMargin * 2, height() - extensionTop)
                    .adjusted(0.5, 0.5, -0.5, -0.5);
            if (translucent) {
                QPainterPath extension;
                extension.addRoundedRect(extensionRect, kToolLayoutRadius, kToolLayoutRadius);
                surfacePath = surfacePath.united(extension);
            } else {
                painter.drawRoundedRect(extensionRect, kToolLayoutRadius, kToolLayoutRadius);
            }
        }
        // Paint the joined surface once so stacked tool positions share one mask.
        if (translucent) {
            painter.drawPath(surfacePath);
        }
    }

  private:
    static bool hasToolbarItem(const QMimeData* mimeData) {
        return mimeData != nullptr && mimeData->hasFormat(kToolbarItemMimeType);
    }

    [[nodiscard]] DropLocation dropLocation(const QPoint& position, const QString& itemId) const {
        for (int index = 0; index < m_positions.size(); ++index) {
            ToolbarPositionWidget* toolbarPosition = m_positions.at(index);
            if (toolbarPosition == nullptr) {
                continue;
            }
            const QRect geometry = toolbarPosition->geometry();
            if (position.x() >= geometry.left() && position.x() <= geometry.right()) {
                if (toolbar_layout::requiresOwnPosition(itemId, m_layoutKind) ||
                    toolbarPosition->property("screenshotToolbarRequiresOwnPosition").toBool()) {
                    return {DropKind::NewPosition,
                            index + (position.x() > geometry.center().x() ? 1 : 0), 0};
                }
                return {DropKind::Stack, index, toolbarPosition->insertionIndex(position, this)};
            }
            if (position.x() < geometry.left()) {
                return {DropKind::NewPosition, index, 0};
            }
        }
        return {DropKind::NewPosition, static_cast<int>(m_positions.size()), 0};
    }

    void updateIndicator(const QPoint& position, const QString& itemId) {
        const DropLocation location = dropLocation(position, itemId);
        if (location.kind == DropKind::NewPosition) {
            int indicatorX = kToolbarHorizontalMargin;
            if (!m_positions.isEmpty()) {
                if (location.positionIndex <= 0) {
                    indicatorX =
                        (kToolbarHorizontalMargin + m_positions.constFirst()->geometry().left()) /
                        2;
                } else if (location.positionIndex >= m_positions.size()) {
                    indicatorX = (m_positions.constLast()->geometry().right() + width() -
                                  kToolbarHorizontalMargin) /
                                 2;
                } else {
                    indicatorX = (m_positions.at(location.positionIndex - 1)->geometry().right() +
                                  m_positions.at(location.positionIndex)->geometry().left()) /
                                 2;
                }
            }
            const int indicatorY = height() - kToolbarVerticalMargin - kToolLayoutButtonSize;
            m_positionIndicator->setGeometry(indicatorX - kDropIndicatorThickness / 2, indicatorY,
                                             kDropIndicatorThickness, kToolLayoutButtonSize);
            m_stackIndicator->hide();
            m_positionIndicator->show();
            m_positionIndicator->raise();
            return;
        }

        ToolbarPositionWidget* toolbarPosition = m_positions.value(location.positionIndex, nullptr);
        if (toolbarPosition == nullptr || toolbarPosition->contentLayout() == nullptr ||
            toolbarPosition->contentLayout()->count() == 0) {
            hideIndicators();
            return;
        }
        QVBoxLayout* positionLayout = toolbarPosition->contentLayout();
        int localY = 0;
        if (location.itemIndex <= 0) {
            localY = positionLayout->itemAt(0)->widget()->geometry().top() -
                     (kToolbarStackSpacing + kDropIndicatorThickness) / 2;
        } else if (location.itemIndex >= positionLayout->count()) {
            localY =
                positionLayout->itemAt(positionLayout->count() - 1)->widget()->geometry().bottom() +
                (kToolbarStackSpacing - kDropIndicatorThickness) / 2 + 1;
        } else {
            const QRect previousGeometry =
                positionLayout->itemAt(location.itemIndex - 1)->widget()->geometry();
            const QRect nextGeometry =
                positionLayout->itemAt(location.itemIndex)->widget()->geometry();
            localY =
                (previousGeometry.bottom() + nextGeometry.top() - kDropIndicatorThickness + 1) / 2;
        }
        const QPoint surfacePoint = toolbarPosition->mapTo(this, QPoint(0, localY));
        const int lineWidth = qMax(16, toolbarPosition->width() - 8);
        m_stackIndicator->setGeometry(toolbarPosition->geometry().center().x() - lineWidth / 2,
                                      surfacePoint.y(), lineWidth, kDropIndicatorThickness);
        m_positionIndicator->hide();
        m_stackIndicator->show();
        m_stackIndicator->raise();
    }

    DropHandler m_dropHandler;
    std::function<bool(const QString&)> m_itemValidator;
    storage::ScreenshotToolbarLayoutKind m_layoutKind;
    QHBoxLayout* m_layout = nullptr;
    QVector<ToolbarPositionWidget*> m_positions;
    QFrame* m_positionIndicator = nullptr;
    QFrame* m_stackIndicator = nullptr;
    QColor m_surfaceColor;
    QColor m_accentColor;
    bool m_dragActive = false;
};

void clearPosition(ToolbarPositionWidget* position) {
    if (position == nullptr || position->contentLayout() == nullptr) {
        return;
    }
    while (QLayoutItem* item = position->contentLayout()->takeAt(0)) {
        delete item;
    }
}
} // namespace

struct ToolbarEditorSettingsWidget::Private {
    Private(ToolbarEditorSettingsWidget& sourceOwner,
            snow_shot::presentation::settings::SettingsCustomRenderer sourceRenderer,
            storage::ScreenshotToolbarLayoutKind sourceLayoutKind,
            snow_shot::presentation::settings::SettingsRuntimeSession& sourceRuntimeBindings)
        : owner(sourceOwner), renderer(sourceRenderer), layoutKind(sourceLayoutKind),
          runtimeSession(sourceRuntimeBindings),
          colorScheme(snow_shot::presentation::styles::ThemeManager::instance().themeColorScheme()),
          descriptors(toolbar_layout::editorDescriptors(layoutKind)) {
        const bool drawing = layoutKind == storage::ScreenshotToolbarLayoutKind::DrawingTools;
        objectNamePrefix = drawing ? QStringLiteral("settings-drawing-toolbar")
                                   : QStringLiteral("settings-screenshot-toolbar");
        translationContext = drawing ? "DrawingToolbarEditorSettingsWidget"
                                     : "ScreenshotToolbarEditorSettingsWidget";
        if (layoutKind == storage::ScreenshotToolbarLayoutKind::PinnedActionTools) {
            objectNamePrefix = QStringLiteral("settings-pinned-toolbar");
            translationContext = "PinnedToolbarEditorSettingsWidget";
        }
        if (layoutKind == storage::ScreenshotToolbarLayoutKind::RecordingActionTools) {
            objectNamePrefix = QStringLiteral("settings-recording-toolbar");
            translationContext = "RecordingToolbarEditorSettingsWidget";
        }
    }

    void initialize() {
        constexpr bool floating = false;
        owner.setObjectName(QStringLiteral("%1-editor").arg(objectNamePrefix));
        editorView = std::make_unique<ToolLayoutEditorView>(
            owner, objectNamePrefix, false,
            [](const QMimeData& mime) { return mime.hasFormat(kToolbarItemMimeType); },
            [this](const QMimeData& mime, int index) {
                const auto id = QString::fromUtf8(mime.data(kToolbarItemMimeType));
                if (!buttons.contains(id))
                    return false;
                applyHiddenDrop(id, index);
                return true;
            });
        toolbarSurface = new ToolbarDropSurface(
            [this](const QString& itemId, const ToolbarDropSurface::DropLocation& location) {
                applyDrop(itemId, location);
            },
            [this](const QString& itemId) { return buttons.contains(itemId); }, layoutKind,
            objectNamePrefix, editorView->previewStage());
        auto* shadow = new QGraphicsDropShadowEffect(toolbarSurface);
        shadow->setBlurRadius(18.0);
        shadow->setOffset(0.0, 3.0);
        shadow->setColor(QColor(0, 0, 0, 90));
        toolbarSurface->setGraphicsEffect(shadow);
        editorView->setPreview(toolbarSurface, floating);

        for (const toolbar_layout::EditorDescriptor& descriptor : descriptors) {
            const QString itemId = QString::fromLatin1(descriptor.id);
            auto* button = new ToolLayoutDragButton(itemId, objectNamePrefix, &owner);
            if (toolbar_layout::isSeparator(itemId))
                button->setText(QStringLiteral("│"));
            else
                button->setIconRef(editorToolbarIcon(descriptor));
            buttons.insert(itemId, button);
        }

        QObject::connect(
            &runtimeSession,
            &snow_shot::presentation::settings::SettingsRuntimeSession::fieldChanged, &owner,
            [this](const QString& fieldId,
                   const snow_shot::presentation::settings::SettingsFieldState&) {
                const auto* descriptor = runtimeSession.registry().fieldForCustom(renderer);
                if (descriptor != nullptr && descriptor->id == fieldId) {
                    syncFromRuntime();
                }
            });

        layout =
            toolbar_layout::normalizedLayout(runtimeSession.toolbarLayout(layoutKind), layoutKind);
        owner.retranslateUi();
        owner.applyTheme(colorScheme);
        rebuild();
    }

    void rebuild() {
        QPointer<QWidget> focused = QApplication::focusWidget();
        if (focused != nullptr && !owner.isAncestorOf(focused)) {
            focused.clear();
        }
        auto* hiddenZone = editorView->hiddenZone();
        {
            const SettingsLayoutUpdate update(owner);
            toolbarSurface->hideIndicators();
            hiddenZone->releaseButtons();
            QHash<QString, ToolbarPositionWidget*> existingPositions;
            for (ToolbarPositionWidget* position : std::as_const(positionWidgets)) {
                QVBoxLayout* contents = position->contentLayout();
                if (contents->count() > 0) {
                    existingPositions.insert(contents->itemAt(contents->count() - 1)
                                                 ->widget()
                                                 ->property(kToolbarItemProperty)
                                                 .toString(),
                                             position);
                }
                clearPosition(position);
                toolbarSurface->contentLayout()->removeWidget(position);
            }
            const auto previousPositions = positionWidgets;
            positionWidgets.clear();

            for (ToolLayoutDragButton* button : std::as_const(buttons)) {
                button->setProperty("screenshotToolbarMainButton", false);
            }
            for (int positionIndex = 0; positionIndex < layout.positions.size(); ++positionIndex) {
                const QStringList& itemIds = layout.positions.at(positionIndex);
                // The bottom tool identifies a position. Reordering positions keeps
                // their widgets, button parents and keyboard focus intact.
                auto* position = existingPositions.take(itemIds.constLast());
                if (position == nullptr) {
                    position =
                        new ToolbarPositionWidget(positionIndex, objectNamePrefix, toolbarSurface);
                }
                position->setObjectName(
                    QStringLiteral("%1-position-%2").arg(objectNamePrefix).arg(positionIndex));
                position->setProperty("screenshotToolbarPositionIndex", positionIndex);
                position->setProperty(
                    "screenshotToolbarRequiresOwnPosition",
                    std::any_of(itemIds.cbegin(), itemIds.cend(), [this](const QString& itemId) {
                        return toolbar_layout::requiresOwnPosition(itemId, layoutKind);
                    }));
                for (const QString& itemId : itemIds) {
                    ToolLayoutDragButton* button = buttons.value(itemId);
                    if (button == nullptr) {
                        continue;
                    }
                    if (focused == button && button->parentWidget() != position) {
                        // Reparenting a focused button otherwise traverses the next
                        // controls and lets QScrollArea scroll to each one in turn.
                        button->clearFocus();
                    }
                    position->contentLayout()->addWidget(button, 0, Qt::AlignHCenter);
                }
                if (position->contentLayout()->count() == 0) {
                    delete position;
                    continue;
                }
                if (QWidget* mainButton = position->contentLayout()
                                              ->itemAt(position->contentLayout()->count() - 1)
                                              ->widget()) {
                    mainButton->setProperty("screenshotToolbarMainButton", true);
                }
                positionWidgets.push_back(position);
                toolbarSurface->contentLayout()->addWidget(position, 0,
                                                           Qt::AlignBottom | Qt::AlignHCenter);
            }
            toolbarSurface->setPositions(positionWidgets);
            QVector<ToolLayoutDragButton*> hiddenButtons;
            hiddenButtons.reserve(layout.hidden.size());
            for (const QString& itemId : layout.hidden) {
                if (ToolLayoutDragButton* button = buttons.value(itemId)) {
                    if (focused == button && button->parentWidget() != hiddenZone) {
                        button->clearFocus();
                    }
                    hiddenButtons.push_back(button);
                }
            }
            hiddenZone->setButtons(hiddenButtons);
            for (ToolbarPositionWidget* position : std::as_const(positionWidgets)) {
                for (int i = 0; i < position->contentLayout()->count(); ++i) {
                    position->contentLayout()->itemAt(i)->widget()->show();
                }
                // Newly created positions must be visible and sized before the
                // surface commits; addWidget() alone queues their show for later.
                position->show();
                if (position->contentLayout()->isEnabled()) {
                    position->contentLayout()->activate();
                }
            }
            for (ToolbarPositionWidget* position : previousPositions) {
                if (!positionWidgets.contains(position)) {
                    delete position;
                }
            }
            editorView->previewStage()->updateGeometry();
            owner.updateGeometry();
        }
        editorView->updatePreviewScrollHeight();
        if (focused != nullptr && focused->isVisibleTo(&owner) && !focused->hasFocus()) {
            focused->setFocus(Qt::OtherFocusReason);
        }
    }

    void syncFromRuntime() {
        const storage::ScreenshotToolbarLayout synchronized =
            toolbar_layout::normalizedLayout(runtimeSession.toolbarLayout(layoutKind), layoutKind);
        if (synchronized != layout) {
            layout = synchronized;
            rebuild();
        }
    }

    void applyDrop(const QString& itemId, const ToolbarDropSurface::DropLocation& dropLocation) {
        if (!buttons.contains(itemId)) {
            return;
        }
        storage::ScreenshotToolbarLayout candidate;
        if (dropLocation.kind == ToolbarDropSurface::DropKind::NewPosition) {
            candidate = toolbar_layout::moveItemToPosition(layout, layoutKind, itemId,
                                                           dropLocation.positionIndex);
        } else {
            candidate = toolbar_layout::stackItemInPosition(
                layout, layoutKind, itemId, dropLocation.positionIndex, dropLocation.itemIndex);
        }
        submitLayout(candidate);
    }

    void applyHiddenDrop(const QString& itemId, int targetIndex) {
        if (!buttons.contains(itemId)) {
            return;
        }
        submitLayout(toolbar_layout::moveItemToHidden(layout, layoutKind, itemId, targetIndex));
    }

    void submitLayout(storage::ScreenshotToolbarLayout candidate) {
        candidate = toolbar_layout::normalizedLayout(candidate, layoutKind);

        if (candidate == layout) {
            return;
        }
        const bool accepted = runtimeSession.applyToolbarLayout(layoutKind, candidate);
        if (!accepted || layout != candidate) {
            syncFromRuntime();
        }
    }

    void applyTheme(const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
        colorScheme = scheme;
        const QColor surface =
            scheme.map.colorBgContainer.isValid() ? scheme.map.colorBgContainer : QColor(Qt::white);
        const QColor activeBorder = scheme.map.colorPrimary.isValid()
                                        ? scheme.map.colorPrimary
                                        : QColor(QStringLiteral("#1677FF"));
        toolbarSurface->applyTheme(surface, activeBorder);
        editorView->applyTheme(scheme);
        owner.update();
    }

    void retranslateUi() {
        const auto translated = [this](const char* text) {
            return translatedToolbarText(translationContext, text);
        };
        editorView->setText({
            .instruction = translated(
                layoutKind == storage::ScreenshotToolbarLayoutKind::RecordingActionTools
                    ? "Drop beside a tool to create a position. Drop above a tool to stack it. The "
                      "bottom tool stays on the main toolbar row. Recording duration and separator "
                      "component occupy their own positions"
                : layoutKind == storage::ScreenshotToolbarLayoutKind::DrawingTools ||
                        layoutKind == storage::ScreenshotToolbarLayoutKind::PinnedActionTools
                    ? "Drop beside a tool to create a position. Drop above a tool to stack it. The "
                      "bottom tool stays on the main toolbar row. Separator component occupies its "
                      "own position"
                    : "Drop beside a tool to create a position. Drop above a tool to stack it. The "
                      "bottom tool stays on the main toolbar row"),
            .previewName = translated(
                layoutKind == storage::ScreenshotToolbarLayoutKind::DrawingTools
                    ? "Annotation toolbar preview"
                : layoutKind == storage::ScreenshotToolbarLayoutKind::PinnedActionTools
                    ? "Pin to screen toolbar preview"
                : layoutKind == storage::ScreenshotToolbarLayoutKind::RecordingActionTools
                    ? "Recording toolbar preview"
                    : "Screenshot toolbar preview"),
            .hiddenTitle = translated("Hidden tools"),
            .hiddenDescription = translated(
                layoutKind == storage::ScreenshotToolbarLayoutKind::PinnedActionTools
                    ? "Drag tools here to hide them from the pinned toolbar"
                : layoutKind == storage::ScreenshotToolbarLayoutKind::RecordingActionTools
                    ? "Drag tools here to hide them from the recording toolbar"
                    : "Drag tools here to hide them from the screenshot toolbar"),
            .emptyText = translated("No hidden tools"),
            .hiddenZoneName = translated(
                layoutKind == storage::ScreenshotToolbarLayoutKind::DrawingTools
                    ? "Hidden annotation toolbar tools"
                : layoutKind == storage::ScreenshotToolbarLayoutKind::PinnedActionTools
                    ? "Hidden pinned toolbar tools"
                : layoutKind == storage::ScreenshotToolbarLayoutKind::RecordingActionTools
                    ? "Hidden recording toolbar tools"
                    : "Hidden screenshot toolbar tools"),
        });
        for (const toolbar_layout::EditorDescriptor& descriptor : descriptors) {
            ToolLayoutDragButton* button = buttons.value(QString::fromLatin1(descriptor.id));
            if (button != nullptr) {
                const QString label =
                    translatedToolbarText(descriptor.translationContext, descriptor.label);
                button->setToolTip(label);
                button->setAccessibleName(label);
            }
        }
    }

    ToolbarEditorSettingsWidget& owner;
    snow_shot::presentation::settings::SettingsCustomRenderer renderer;
    storage::ScreenshotToolbarLayoutKind layoutKind;
    snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession;
    snow_shot::presentation::styles::ThemeColorScheme colorScheme;
    storage::ScreenshotToolbarLayout layout;
    std::unique_ptr<ToolLayoutEditorView> editorView;
    ToolbarDropSurface* toolbarSurface = nullptr;
    QVector<ToolbarPositionWidget*> positionWidgets;
    QHash<QString, ToolLayoutDragButton*> buttons;
    QString objectNamePrefix;
    const char* translationContext = nullptr;
    QVector<toolbar_layout::EditorDescriptor> descriptors;
};

ToolbarEditorSettingsWidget::ToolbarEditorSettingsWidget(
    snow_shot::presentation::settings::SettingsCustomRenderer renderer,
    storage::ScreenshotToolbarLayoutKind layoutKind,
    snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession, QWidget* parent)
    : SettingsCustomWidget(parent),
      m_private(std::make_unique<Private>(*this, renderer, layoutKind, runtimeSession)) {
    m_private->initialize();
}

ToolbarEditorSettingsWidget::~ToolbarEditorSettingsWidget() = default;

void ToolbarEditorSettingsWidget::applyTheme(
    const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
    m_private->applyTheme(scheme);
}

void ToolbarEditorSettingsWidget::retranslateUi() {
    m_private->retranslateUi();
}

void ToolbarEditorSettingsWidget::changeEvent(QEvent* event) {
    SettingsCustomWidget::changeEvent(event);
    if (event != nullptr && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
}

SettingsCustomWidget* createSettingsCustomWidget(
    snow_shot::presentation::settings::SettingsCustomRenderer renderer,
    const snow_shot::presentation::settings::SettingsRegistry& registry,
    const snow_shot::presentation::settings::SettingsItemDefinition& definition,
    snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession, QWidget* parent) {
    using snow_shot::presentation::settings::SettingsCustomRenderer;
    Q_UNUSED(registry);
    Q_UNUSED(definition);
    switch (renderer) {
    case SettingsCustomRenderer::StorageStatus:
        return new StorageStatusSettingsWidget(runtimeSession, parent);
    case SettingsCustomRenderer::DrawingToolbarEditor:
        return new ToolbarEditorSettingsWidget(
            renderer, storage::ScreenshotToolbarLayoutKind::DrawingTools, runtimeSession, parent);
    case SettingsCustomRenderer::PinnedToolbarEditor:
        return new ToolbarEditorSettingsWidget(
            renderer, storage::ScreenshotToolbarLayoutKind::PinnedActionTools, runtimeSession,
            parent);
    case SettingsCustomRenderer::ScreenshotToolbarEditor:
        return new ToolbarEditorSettingsWidget(
            renderer, storage::ScreenshotToolbarLayoutKind::ActionTools, runtimeSession, parent);
    case SettingsCustomRenderer::RecordingToolbarEditor:
        return new ToolbarEditorSettingsWidget(
            renderer, storage::ScreenshotToolbarLayoutKind::RecordingActionTools, runtimeSession,
            parent);
    case SettingsCustomRenderer::PermissionScreenRecording:
    case SettingsCustomRenderer::PermissionAccessibility:
    case SettingsCustomRenderer::PermissionMicrophone:
        return nullptr;
    }
    return nullptr;
}
