#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONWINDOW_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONWINDOW_H

#include "snow_shot/app/edition.h"
#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotselectiongeometry.h"

#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QRectF>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>
#include <memory>

class QEvent;
class QMouseEvent;
class QMimeData;
class QPaintEvent;
class QScreen;
class QStackedLayout;
class QTextBrowser;
class QUrl;
namespace adqt::widgets {
class AdButton;
}
namespace snow_shot::presentation {
class WindowShortcutManager;
}

struct ScreenshotRecognitionWindowActions {
    static void noAction() {}
    static void ignoreLink(const QUrl&) {}
    static ScreenshotSelectionDragMode noResizeHandle(const QPointF&) {
        return ScreenshotSelectionDragMode::None;
    }
    static bool declineResize(const QPointF&) {
        return false;
    }
    static void ignoreResize(const QPointF&) {}

    std::function<void()> handleCancel = noAction;
    std::function<void(const QUrl&)> handleLinkActivated = ignoreLink;
    std::function<ScreenshotSelectionDragMode(const QPointF&)>
        selectionResizeDragModeAtGlobalPosition = noResizeHandle;
    std::function<bool(const QPointF&)> beginSelectionResizeAtGlobalPosition = declineResize;
    std::function<void(const QPointF&)> updateSelectionResizeAtGlobalPosition = ignoreResize;
    std::function<void(const QPointF&)> finishSelectionResizeAtGlobalPosition = ignoreResize;
    std::function<void()> selectionResizeFinished = noAction;
    std::function<void()> resultCopied = noAction;
};

class ScreenshotRecognitionWindow final : public QWidget {
    Q_OBJECT

  public:
    struct Config {
        QScreen* screen = nullptr;
        QWidget* transientOwner = nullptr;
        QRect geometry;
        QRectF canvasSelection;
        bool takeFocus = true;
        QWidget* screenshotToolbar = nullptr;
    };

    explicit ScreenshotRecognitionWindow(
        ScreenshotRecognitionWindowActions actions, QWidget* parent = nullptr,
        snow_shot::presentation::WindowShortcutManager* shortcutManager = nullptr);
    ~ScreenshotRecognitionWindow() override;

    [[nodiscard]] bool present(const Config& config);
    [[nodiscard]] bool updateSelectionGeometry(const QRect& geometry,
                                               const QRectF& canvasSelection);

    void showQrContents(const QStringList& contents, bool detectLinks = true);
    void clearQrContents();
    void showRecognitionError(const QString& error);
    void clearRecognitionError();

    [[nodiscard]] bool copyVisibleContentToClipboard();
    [[nodiscard]] std::unique_ptr<QMimeData> previewClipboardMimeData() const;

  signals:
    void recognitionRetryRequested();

  protected:
    void changeEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void registerWindowShortcuts();
    void installSelectionResizeEventFilters(QWidget* widget);
    void showQrContextMenu(const QPoint& globalPosition);
    [[nodiscard]] ScreenshotSelectionDragMode
    selectionResizeDragModeAtLocalPoint(const QPointF& localPosition) const;
    [[nodiscard]] bool handleSelectionResizeEvent(QObject* watched, QEvent* event);
    void updateSelectionResizeCursor(const QPointF& localPosition);
    [[nodiscard]] static Qt::CursorShape
    cursorForSelectionResize(ScreenshotSelectionDragMode dragMode);
    [[nodiscard]] bool copyContent(bool notifyResultCopied);

    ScreenshotRecognitionWindowActions m_actions;
    ScreenshotClipboardCommitHandle m_previewCommit;
#ifdef Q_OS_WIN
    QPointer<QWidget> m_screenshotToolbar;
#endif
    std::unique_ptr<snow_shot::presentation::WindowShortcutManager> m_ownedShortcutManager;
    snow_shot::presentation::WindowShortcutManager* m_shortcutManager = nullptr;
    QWidget* m_contentContainer = nullptr;
    QWidget* m_emptyPage = nullptr;
    QWidget* m_recognitionErrorPage = nullptr;
    adqt::widgets::AdButton* m_recognitionRetry = nullptr;
    QStackedLayout* m_stack = nullptr;
#if SNOW_SHOT_ENABLE_QR_RECOGNITION
    QTextBrowser* m_qrBrowser = nullptr;
    QString m_qrSource;
    QVector<qsizetype> m_qrSourceOffsets;
    bool m_qrDetectLinks = true;
#else
    static constexpr QWidget* m_qrBrowser = nullptr;
#endif
    QRectF m_canvasSelection;
    bool m_selectionResizeActive = false;
};

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONWINDOW_H
