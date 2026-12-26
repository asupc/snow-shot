#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "snow_shot/platform/screenshotnative.h"
#include "snow_shot/presentation/windowshortcutmanager.h"
#include "snow_shot/shortcuts/shortcutresolver.h"

#include "antd_icons.h"
#include "theme/theme_manager.h"
#include "widgets/alert.h"
#include "widgets/button.h"
#include "widgets/context_menu.h"
#include "widgets/scroll_area.h"

#include <QApplication>
#include <QChildEvent>
#include <QClipboard>
#include <QEvent>
#include <QFrame>
#include <QKeyEvent>
#include <QLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSizePolicy>
#include <QStackedLayout>
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
#include <QTextBrowser>
#endif
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
QMargins adTextAreaContentMargins(const adqt::theme::ThemeMapToken& theme) {
    const int borderInset = std::max(1, qRound(theme.lineWidth));
    const int horizontalPadding = std::max(8, qRound(theme.sizeSM - theme.lineWidth));
    const double baseVerticalPadding =
        (theme.controlHeight - theme.fontSize * theme.lineHeight) / 2.0;
    const double roundedVerticalPadding = std::round(baseVerticalPadding * 10.0) / 10.0;
    const int verticalPadding = std::max(0, qRound(roundedVerticalPadding - theme.lineWidth));
    return QMargins(borderInset + horizontalPadding, borderInset + verticalPadding,
                    borderInset + horizontalPadding, borderInset + verticalPadding);
}

bool isHttpUrl(const QString& text, QUrl* result = nullptr) {
    const QUrl url(text, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    const bool valid = url.isValid() && !url.isRelative() && !url.host().isEmpty() &&
                       (scheme == QStringLiteral("http") || scheme == QStringLiteral("https"));
    if (valid && result != nullptr) {
        *result = url;
    }
    return valid;
}
#endif

bool focusInside(const QWidget* container, const QWidget* focus) {
    return container != nullptr && focus != nullptr &&
           (container == focus || container->isAncestorOf(focus));
}
} // namespace

ScreenshotRecognitionWindow::ScreenshotRecognitionWindow(
    ScreenshotRecognitionWindowActions actions, QWidget* parent,
    snow_shot::presentation::WindowShortcutManager* shortcutManager)
    : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
      m_actions(std::move(actions)), m_contentContainer(new QWidget(this)),
      m_emptyPage(new QWidget(m_contentContainer)), m_stack(new QStackedLayout(m_contentContainer)) {
    if (shortcutManager == nullptr) {
        m_ownedShortcutManager = std::make_unique<snow_shot::presentation::WindowShortcutManager>();
        shortcutManager = m_ownedShortcutManager.get();
    }
    m_shortcutManager = shortcutManager;
    m_shortcutManager->addScopeWindow(this);
    setObjectName(QStringLiteral("screenshotRecognitionWindow"));
    setWindowFlag(Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    auto* outerLayout = new QStackedLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSizeConstraint(QLayout::SetNoConstraint);
    outerLayout->addWidget(m_contentContainer);
    m_contentContainer->setObjectName(QStringLiteral("screenshotRecognitionContent"));
    m_contentContainer->setMouseTracking(true);
    m_stack->setContentsMargins(0, 0, 0, 0);
    m_stack->setSizeConstraint(QLayout::SetNoConstraint);
    m_stack->setStackingMode(QStackedLayout::StackOne);
    m_emptyPage->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_stack->addWidget(m_emptyPage);

    registerWindowShortcuts();
    installEventFilter(this);
}

ScreenshotRecognitionWindow::~ScreenshotRecognitionWindow() {
    m_previewCommit.cancel();
}

void ScreenshotRecognitionWindow::installSelectionResizeEventFilters(QWidget* widget) {
    if (widget == nullptr) {
        return;
    }
    if (widget != this) {
        widget->installEventFilter(this);
    }
    const QList<QWidget*> children = widget->findChildren<QWidget*>();
    for (QWidget* child : children) {
        if (child != nullptr) {
            child->installEventFilter(this);
        }
    }
}

bool ScreenshotRecognitionWindow::present(const Config& config) {
    if (config.screen == nullptr || !config.geometry.isValid() || config.geometry.isEmpty() ||
        !config.canvasSelection.isValid() || config.canvasSelection.isEmpty()) {
        return false;
    }

    m_canvasSelection = config.canvasSelection.normalized();
#ifdef Q_OS_WIN
    m_screenshotToolbar = config.screenshotToolbar;
#endif
#ifdef Q_OS_MACOS
    snow_shot::platform::configureScreenshotRecognitionWindow(this);
#endif
    static_cast<void>(winId());
    if (QWindow* handle = windowHandle()) {
        handle->setScreen(config.screen);
        if (config.transientOwner != nullptr) {
            static_cast<void>(config.transientOwner->winId());
            handle->setTransientParent(config.transientOwner->windowHandle());
        }
    }
    setFixedSize(config.geometry.size());
    setGeometry(config.geometry);
    show();
    raise();
    activateWindow();
    if (config.takeFocus) {
        setFocus(Qt::OtherFocusReason);
    }
    installSelectionResizeEventFilters(this);
    return true;
}

bool ScreenshotRecognitionWindow::updateSelectionGeometry(const QRect& geometry,
                                                          const QRectF& canvasSelection) {
    if (!geometry.isValid() || geometry.isEmpty() || !canvasSelection.isValid() ||
        canvasSelection.isEmpty()) {
        return false;
    }
    m_canvasSelection = canvasSelection.normalized();
    setFixedSize(geometry.size());
    setGeometry(geometry);
    update();
    return true;
}

void ScreenshotRecognitionWindow::registerWindowShortcuts() {
    using ShortcutManager = snow_shot::presentation::WindowShortcutManager;

    ShortcutManager::Binding cancel;
    cancel.id = QStringLiteral("recognition.cancel");
    cancel.shortcuts = {
        snow_shot::shortcuts::resolveShortcut(QKeyCombination(Qt::NoModifier, Qt::Key_Escape))};
    cancel.priority = ShortcutManager::StandardPriority::WindowCommand;
    cancel.activationTrigger = ShortcutManager::Binding::ActivationTrigger::Release;
    cancel.canActivate = [this](const ShortcutManager::ActivationContext& context) {
        return context.scopeWindow == this && isVisible();
    };
    cancel.activate = [this](const auto&) {
        const auto callback = m_actions.handleCancel;
        callback();
        return true;
    };
    static_cast<void>(m_shortcutManager->addBinding(this, std::move(cancel)));

    const auto qrCommandsAllowed = [this](const ShortcutManager::ActivationContext& context) {
        return context.scopeWindow == this && isVisible() && m_qrBrowser != nullptr &&
               focusInside(m_qrBrowser, context.focusWidget);
    };

    ShortcutManager::Binding selectAll;
    selectAll.id = QStringLiteral("recognition.select_all");
    selectAll.shortcuts = snow_shot::shortcuts::standardShortcuts(QKeySequence::SelectAll);
    selectAll.allowedAdditionalModifiers = Qt::ShiftModifier | Qt::AltModifier | Qt::KeypadModifier;
    selectAll.priority = ShortcutManager::StandardPriority::WindowCommand;
    selectAll.canActivate = qrCommandsAllowed;
    selectAll.activate = [this](const auto&) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
        if (m_qrBrowser != nullptr) {
            m_qrBrowser->selectAll();
            return true;
        }
#endif
        return false;
    };
    static_cast<void>(m_shortcutManager->addBinding(this, std::move(selectAll)));

    ShortcutManager::Binding copy;
    copy.id = QStringLiteral("recognition.copy");
    copy.shortcuts = snow_shot::shortcuts::standardShortcuts(QKeySequence::Copy);
#ifdef Q_OS_WIN
    copy.shortcuts.append(snow_shot::shortcuts::resolveShortcut(
        QKeyCombination(Qt::ControlModifier | Qt::KeypadModifier, Qt::Key_Insert)));
#endif
    copy.allowedAdditionalModifiers = Qt::ShiftModifier | Qt::AltModifier | Qt::KeypadModifier;
    copy.priority = ShortcutManager::StandardPriority::WindowCommand;
    copy.canActivate = qrCommandsAllowed;
    copy.activate = [this]([[maybe_unused]] const ShortcutManager::ActivationContext& context) {
#ifdef Q_OS_WIN
        if (context.event != nullptr &&
            snow_shot::shortcuts::commandKey(*context.event) == Qt::Key_0) {
            return true;
        }
#endif
        static_cast<void>(copyContent(true));
        return true;
    };
    static_cast<void>(m_shortcutManager->addBinding(this, std::move(copy)));
}

void ScreenshotRecognitionWindow::showQrContents(const QStringList& contents, bool detectLinks) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (!snow_shot::app::edition::qrRecognition) {
        Q_UNUSED(contents)
        Q_UNUSED(detectLinks)
        return;
    }
    clearRecognitionError();
    if (m_qrBrowser == nullptr) {
        m_qrBrowser = new QTextBrowser(this);
        m_qrBrowser->setObjectName(QStringLiteral("screenshotQrContents"));
        m_qrBrowser->setFrameStyle(QFrame::NoFrame);
        m_qrBrowser->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_qrBrowser->setContentsMargins(0, 0, 0, 0);
        m_qrBrowser->setLineWrapMode(QTextEdit::WidgetWidth);
        m_qrBrowser->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_qrBrowser->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_qrBrowser->setVerticalScrollBar(
            new adqt::widgets::AdScrollBar(Qt::Vertical, m_qrBrowser));
        m_qrBrowser->setOpenLinks(false);
        m_qrBrowser->setOpenExternalLinks(false);
        m_qrBrowser->setTextInteractionFlags(Qt::TextBrowserInteraction);
        m_qrBrowser->setContextMenuPolicy(Qt::CustomContextMenu);
        m_stack->addWidget(m_qrBrowser);
        installSelectionResizeEventFilters(m_qrBrowser);
        connect(m_qrBrowser, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
            const auto callback = m_actions.handleLinkActivated;
            const QUrl payload = url;
            callback(payload);
        });
        connect(m_qrBrowser, &QWidget::customContextMenuRequested, this,
                [this](const QPoint& position) {
                    showQrContextMenu(m_qrBrowser->viewport()->mapToGlobal(position));
                });
    }

    const adqt::theme::ThemeMapToken theme =
        adqt::theme::ThemeManager::instance().resolveTheme(m_qrBrowser);
    const QMargins contentMargins = adTextAreaContentMargins(theme);
    m_qrBrowser->setStyleSheet(
        QStringLiteral("QTextBrowser#screenshotQrContents { border: none; border-radius: 0; "
                       "padding: %1px %2px; background-color: palette(base); }")
            .arg(contentMargins.top())
            .arg(contentMargins.left()));

    m_qrDetectLinks = detectLinks;
    m_qrBrowser->setAccessibleName(QStringLiteral("条码识别结果"));
    QTextDocument* document = m_qrBrowser->document();
    document->clear();
    m_qrSource = contents.join(QLatin1Char('\n'));
    m_qrSourceOffsets = {0};
    document->setDocumentMargin(0.0);
    QFont browserFont = theme.appFont.family().isEmpty() ? m_qrBrowser->font() : theme.appFont;
    browserFont.setPixelSize(qRound(theme.fontSize));
    m_qrBrowser->setFont(browserFont);
    document->setDefaultFont(browserFont);

    QTextCursor cursor(document);
    QTextCharFormat plainFormat;
    plainFormat.setFont(browserFont);
    QTextCharFormat linkFormat = plainFormat;
    linkFormat.setAnchor(true);
    linkFormat.setFontUnderline(true);
    linkFormat.setForeground(theme.colorLink);

    for (qsizetype index = 0; index < contents.size(); ++index) {
        if (index > 0) {
            cursor.insertBlock();
            m_qrSourceOffsets.append(m_qrSourceOffsets.constLast() + 1);
        }
        const QString content = contents.at(index);
        const qsizetype sourceOffset = m_qrSourceOffsets.constLast();
        for (qsizetype position = 0; position < content.size(); ++position) {
            if (content.at(position) == QLatin1Char('\r') && position + 1 < content.size() &&
                content.at(position + 1) == QLatin1Char('\n'))
                ++position;
            m_qrSourceOffsets.append(sourceOffset + position + 1);
        }
        const QString trimmed = content.trimmed();
        QUrl url;
        if (detectLinks && !trimmed.isEmpty() && isHttpUrl(trimmed, &url)) {
            const qsizetype start = content.indexOf(trimmed);
            cursor.insertText(content.left(start), plainFormat);
            linkFormat.setAnchorHref(url.toString(QUrl::FullyEncoded));
            cursor.insertText(trimmed, linkFormat);
            cursor.insertText(content.mid(start + trimmed.size()), plainFormat);
        } else {
            cursor.insertText(content, plainFormat);
        }
    }
    cursor.movePosition(QTextCursor::Start);
    m_qrBrowser->setTextCursor(cursor);
    m_qrBrowser->selectAll();
    m_stack->setCurrentWidget(m_qrBrowser);
    m_qrBrowser->setFocus(Qt::OtherFocusReason);
#else
    Q_UNUSED(contents)
    Q_UNUSED(detectLinks)
#endif
}

void ScreenshotRecognitionWindow::clearQrContents() {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrBrowser == nullptr) {
        return;
    }
    m_stack->removeWidget(m_qrBrowser);
    delete m_qrBrowser;
    m_qrBrowser = nullptr;
    m_qrSource.clear();
    m_qrSourceOffsets.clear();
    m_stack->setCurrentWidget(m_emptyPage);
#endif
}

void ScreenshotRecognitionWindow::showRecognitionError(const QString& error) {
    clearRecognitionError();
    m_recognitionErrorPage = new QWidget(m_contentContainer);
    m_recognitionErrorPage->setObjectName(QStringLiteral("screenshotRecognitionError"));
    auto* layout = new QVBoxLayout(m_recognitionErrorPage);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->addStretch();
    auto* alert = new adqt::widgets::AdAlert(m_recognitionErrorPage);
    alert->setSeverity(adqt::widgets::AdAlert::Severity::Error);
    alert->setText(error);
    m_recognitionRetry = new adqt::widgets::AdButton(alert);
    m_recognitionRetry->setObjectName(QStringLiteral("screenshotRecognitionRetry"));
    m_recognitionRetry->setText(QStringLiteral("重试"));
    m_recognitionRetry->setAccessibleName(QStringLiteral("重试识别"));
    alert->setActionsWidget(m_recognitionRetry);
    connect(m_recognitionRetry, &adqt::widgets::AdButton::clicked, this,
            &ScreenshotRecognitionWindow::recognitionRetryRequested);
    layout->addWidget(alert);
    layout->addStretch();
    m_stack->addWidget(m_recognitionErrorPage);
    m_stack->setCurrentWidget(m_recognitionErrorPage);
}

void ScreenshotRecognitionWindow::clearRecognitionError() {
    if (!m_recognitionErrorPage)
        return;
    m_stack->removeWidget(m_recognitionErrorPage);
    m_recognitionErrorPage->hide();
    m_recognitionErrorPage->deleteLater();
    m_recognitionErrorPage = nullptr;
    m_recognitionRetry = nullptr;
    m_stack->setCurrentWidget(m_emptyPage);
}

bool ScreenshotRecognitionWindow::copyVisibleContentToClipboard() {
    return copyContent(false);
}

bool ScreenshotRecognitionWindow::copyContent(bool notifyResultCopied) {
    if (m_recognitionErrorPage)
        return false;
    auto* clipboard = QApplication::clipboard();
    if (!clipboard)
        return false;
    const auto publication = ScreenshotClipboardService::reservePublication(clipboard);
    m_previewCommit.cancel();
    std::unique_ptr<QMimeData> mime = previewClipboardMimeData();
    if (!mime)
        return false;
    const QPointer<ScreenshotRecognitionWindow> self(this);
    auto handle = ScreenshotClipboardService::publishMimeData(
        clipboard, this, std::move(mime), publication, [self, notifyResultCopied](const auto& r) {
            if (notifyResultCopied && r.published() && self) {
                const auto completed = self->m_actions.resultCopied;
                completed();
            }
        });
    if (self && !ScreenshotClipboardService::publicationSuperseded(publication))
        m_previewCommit = std::move(handle);
    else
        handle.cancel();
    return true;
}

std::unique_ptr<QMimeData> ScreenshotRecognitionWindow::previewClipboardMimeData() const {
    if (m_recognitionErrorPage)
        return {};
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrBrowser != nullptr && m_stack->currentWidget() == m_qrBrowser) {
        auto mime = std::make_unique<QMimeData>();
        const auto cursor = m_qrBrowser->textCursor();
        if (cursor.hasSelection()) {
            const qsizetype start = m_qrSourceOffsets.at(cursor.selectionStart());
            const qsizetype end = m_qrSourceOffsets.at(cursor.selectionEnd());
            mime->setText(m_qrSource.mid(start, end - start));
        } else {
            mime->setText(m_qrSource);
        }
        return mime;
    }
#endif
    return {};
}

void ScreenshotRecognitionWindow::showQrContextMenu(const QPoint& globalPosition) {
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (m_qrBrowser == nullptr) {
        return;
    }
    auto* menu = new adqt::widgets::AdContextMenu(this);
    menu->setDeleteOnHide();
    menu->setObjectName(QStringLiteral("screenshotQrContextMenu"));
    QAction* copy = menu->addItem(QStringLiteral("复制"), adqt::icons::antd::outlined::Copy());
    QAction* selectAll = menu->addItem(QStringLiteral("全选"), adqt::icons::antd::outlined::Select());
    selectAll->setEnabled(!m_qrBrowser->document()->isEmpty());
    connect(copy, &QAction::triggered, this, [this] {
        static_cast<void>(copyVisibleContentToClipboard());
    });
    connect(selectAll, &QAction::triggered, m_qrBrowser, &QTextBrowser::selectAll);
    menu->popupAt(globalPosition);
#else
    Q_UNUSED(globalPosition)
#endif
}

ScreenshotSelectionDragMode ScreenshotRecognitionWindow::selectionResizeDragModeAtLocalPoint(
    const QPointF& localPosition) const {
    const auto callback = m_actions.selectionResizeDragModeAtGlobalPosition;
    return callback(mapToGlobal(localPosition));
}

Qt::CursorShape
ScreenshotRecognitionWindow::cursorForSelectionResize(ScreenshotSelectionDragMode dragMode) {
    switch (dragMode) {
    case ScreenshotSelectionDragMode::TopLeft:
    case ScreenshotSelectionDragMode::BottomRight:
        return Qt::SizeFDiagCursor;
    case ScreenshotSelectionDragMode::TopRight:
    case ScreenshotSelectionDragMode::BottomLeft:
        return Qt::SizeBDiagCursor;
    case ScreenshotSelectionDragMode::Top:
    case ScreenshotSelectionDragMode::Bottom:
        return Qt::SizeVerCursor;
    case ScreenshotSelectionDragMode::Right:
    case ScreenshotSelectionDragMode::Left:
        return Qt::SizeHorCursor;
    case ScreenshotSelectionDragMode::All:
        return Qt::SizeAllCursor;
    case ScreenshotSelectionDragMode::None:
    case ScreenshotSelectionDragMode::Marquee:
    default:
        return Qt::ArrowCursor;
    }
}

void ScreenshotRecognitionWindow::updateSelectionResizeCursor(const QPointF& localPosition) {
    const QPointer<ScreenshotRecognitionWindow> lifetime(this);
    const ScreenshotSelectionDragMode dragMode = selectionResizeDragModeAtLocalPoint(localPosition);
    if (!lifetime)
        return;
    if (dragMode != ScreenshotSelectionDragMode::None) {
        setCursor(cursorForSelectionResize(dragMode));
        return;
    }
    unsetCursor();
}

bool ScreenshotRecognitionWindow::handleSelectionResizeEvent(QObject* watched, QEvent* event) {
    if (event == nullptr ||
        (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseMove &&
         event->type() != QEvent::MouseButtonRelease)) {
        return false;
    }

    auto* mouseEvent = static_cast<QMouseEvent*>(event);
    const QPointF globalPosition = mouseEvent->globalPosition();
    const QPointF localPosition = mapFromGlobal(globalPosition);
    const QPointer<ScreenshotRecognitionWindow> lifetime(this);
    const QPointer<QObject> watchedLifetime(watched);
    const bool wasAccepted = mouseEvent->isAccepted();
    mouseEvent->accept();
    const auto survived = [&] { return lifetime && (watched == nullptr || watchedLifetime); };

    if (event->type() == QEvent::MouseButtonPress && mouseEvent->button() == Qt::LeftButton) {
        const auto hitTest = m_actions.selectionResizeDragModeAtGlobalPosition;
        const ScreenshotSelectionDragMode dragMode = hitTest(globalPosition);
        if (!survived())
            return true;
        if (dragMode == ScreenshotSelectionDragMode::None) {
            mouseEvent->setAccepted(wasAccepted);
            return false;
        }
        const auto callback = m_actions.beginSelectionResizeAtGlobalPosition;
        grabMouse();
        const bool started = callback(globalPosition);
        if (!lifetime)
            return true;
        if (!started) {
            releaseMouse();
            if (!survived())
                return true;
            mouseEvent->setAccepted(wasAccepted);
            return false;
        }
        m_selectionResizeActive = true;
        setCursor(cursorForSelectionResize(dragMode));
        mouseEvent->accept();
        return true;
    }

    if (event->type() == QEvent::MouseMove) {
        if (m_selectionResizeActive) {
            const auto callback = m_actions.updateSelectionResizeAtGlobalPosition;
            callback(globalPosition);
            return true;
        }
        updateSelectionResizeCursor(localPosition);
        if (!survived())
            return true;
        const auto dragMode = selectionResizeDragModeAtLocalPoint(localPosition);
        if (!survived())
            return true;
        if (dragMode != ScreenshotSelectionDragMode::None) {
            return true;
        }
        mouseEvent->setAccepted(wasAccepted);
        return false;
    }

    if (event->type() == QEvent::MouseButtonRelease && mouseEvent->button() == Qt::LeftButton &&
        m_selectionResizeActive) {
        m_selectionResizeActive = false;
        releaseMouse();
        unsetCursor();
        const auto finishSelectionResize = m_actions.finishSelectionResizeAtGlobalPosition;
        const auto selectionResizeFinished = m_actions.selectionResizeFinished;
        mouseEvent->accept();
        finishSelectionResize(globalPosition);
        selectionResizeFinished();
        return true;
    }
    mouseEvent->setAccepted(wasAccepted);
    return false;
}

bool ScreenshotRecognitionWindow::eventFilter(QObject* watched, QEvent* event) {
#ifdef Q_OS_WIN
    if (watched == this && event && m_screenshotToolbar &&
        (event->type() == QEvent::WindowActivate || event->type() == QEvent::ZOrderChange)) {
        QTimer::singleShot(0, this, [this] {
            if (isVisible() && m_screenshotToolbar && m_screenshotToolbar->isVisible())
                m_screenshotToolbar->raise();
        });
    }
#endif
    if (event != nullptr && event->type() == QEvent::ChildAdded) {
        const auto* childEvent = static_cast<const QChildEvent*>(event);
        if (auto* childWidget = qobject_cast<QWidget*>(childEvent->child());
            childWidget != nullptr) {
            installSelectionResizeEventFilters(childWidget);
        }
    }
    if (handleSelectionResizeEvent(watched, event)) {
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void ScreenshotRecognitionWindow::mousePressEvent(QMouseEvent* event) {
    if (handleSelectionResizeEvent(this, event)) {
        return;
    }
    QWidget::mousePressEvent(event);
}

void ScreenshotRecognitionWindow::mouseMoveEvent(QMouseEvent* event) {
    if (handleSelectionResizeEvent(this, event)) {
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void ScreenshotRecognitionWindow::mouseReleaseEvent(QMouseEvent* event) {
    if (handleSelectionResizeEvent(this, event)) {
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void ScreenshotRecognitionWindow::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    // Windows excludes fully zero-alpha layered pixels from mouse hit testing.
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), QColor(0, 0, 0, 2));
}

void ScreenshotRecognitionWindow::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange && m_recognitionRetry) {
        m_recognitionRetry->setText(QStringLiteral("重试"));
        m_recognitionRetry->setAccessibleName(QStringLiteral("重试识别"));
    }
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    if (event->type() == QEvent::LanguageChange && m_qrBrowser) {
        m_qrBrowser->setAccessibleName(QStringLiteral("条码识别结果"));
    }
#endif
}
