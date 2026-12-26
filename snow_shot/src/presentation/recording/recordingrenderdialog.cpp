#include "recordingrenderdialog.h"
#include "snow_shot/presentation/components/modalwindow.h"
#ifdef Q_OS_MACOS
#include "snow_shot/platform/screenshotnative.h"
#endif
#include "widgets/button.h"
#include "widgets/progress.h"
#include <QCoreApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <cmath>

namespace {
using Phase = RecordingExportState::Phase;
using Action = RecordingExportState::Action;
constexpr auto renderWindowProperty = "snowRecordingRenderWindow";

QString renderText(const char* source) {
    return QString::fromUtf8(source);
}
} // namespace

RecordingRenderDialog::RecordingRenderDialog(RecordingExportTask& task, QScreen* screen,
                                             const QRect& anchorGeometry)
    : QObject(&task), m_task(task) {
    using namespace adqt::widgets;
    modal = snow_shot::presentation::modal_window::create(this, nullptr,
                                                          {.windowModality = Qt::NonModal});
    connect(modal, &AdModal::openChanged, this, [this](bool open) {
        if (open)
            modal->contentWidget()->window()->setProperty(renderWindowProperty, true);
    });
    modal->setWindowAlwaysOnTop(true);
    modal->setWindowTaskbarVisible(true);
    modal->setWindowMinimizeButtonVisible(true);
#ifdef Q_OS_MACOS
    connect(modal, &AdModal::openChanged, this, [this](bool open) {
        if (open)
            snow_shot::platform::configureScreenRecordingRenderWindow(
                modal->contentWidget()->window());
    });
#endif
    modal->setObjectName(QStringLiteral("screenRecordingRenderModal"));
    modal->setWindowScreen(screen);
    modal->setWindowAnchorGeometry(anchorGeometry);
    modal->setPreferredWidth(500);
    modal->setClosePolicy(AdModal::ClosePolicy::Manual);
    modal->setStandardButtons(AdModal::StandardButton::NoButton);
    auto* body = new QWidget;
    body->installEventFilter(this);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    status = new QLabel(body);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    progress = new AdProgress(body);
    progress->setObjectName(QStringLiteral("screenRecordingRenderProgress"));
    progress->setType(AdProgress::Type::Line);
    progress->setAnimationEnabled(false);
    layout->addWidget(progress);
    details = new QLabel(body);
    details->setTextFormat(Qt::PlainText);
    details->setWordWrap(true);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(details);
    modal->setContentWidget(body);
    auto* footer = new QWidget;
    auto* actions = new QHBoxLayout(footer);
    actions->setContentsMargins(0, 0, 0, 0);
    actions->addStretch();
    minimizeButton = new AdButton(footer);
    minimizeButton->setObjectName(QStringLiteral("screenRecordingRenderMinimize"));
    minimizeButton->setButtonStyle(AdButton::ButtonStyle::Solid);
    minimizeButton->setAccentRole(AdButton::AccentRole::Primary);
    cancelButton = new AdButton(footer);
    retryButton = new AdButton(footer);
    keepButton = new AdButton(footer);
    discardButton = new AdButton(footer);
    discardButton->setAccentRole(AdButton::AccentRole::Danger);
    cancelButton->setObjectName(QStringLiteral("screenRecordingRenderCancel"));
    retryButton->setObjectName(QStringLiteral("screenRecordingRenderRetry"));
    keepButton->setObjectName(QStringLiteral("screenRecordingRenderKeepSource"));
    discardButton->setObjectName(QStringLiteral("screenRecordingRenderDiscard"));
    retryButton->setButtonStyle(AdButton::ButtonStyle::Solid);
    retryButton->setAccentRole(AdButton::AccentRole::Primary);
    for (auto* button : {cancelButton, minimizeButton, retryButton, keepButton, discardButton})
        actions->addWidget(button);
    modal->setFooterWidget(footer);

    const auto minimize = [this] { modal->contentWidget()->window()->showMinimized(); };
    connect(minimizeButton, &AdButton::clicked, this, minimize);
    connect(cancelButton, &AdButton::clicked, this, [this] { m_task.control(Action::Cancel); });
    connect(retryButton, &AdButton::clicked, this, [this] { m_task.control(Action::Retry); });
    connect(keepButton, &AdButton::clicked, this, [this] {
        m_task.control(m_task.state().actions.testFlag(Action::Original) ? Action::Original
                                                                         : Action::Keep);
    });
    connect(discardButton, &AdButton::clicked, this, [this] { m_task.control(Action::Discard); });
    connect(modal, &AdModal::closeRequested, this, [this, minimize](AdModal::CloseReason) {
        if (m_task.state().phase == Phase::Retained)
            m_task.control(Action::Keep);
        else
            minimize();
    });
    refresh();
}

const char* RecordingRenderDialog::presetExportFailedMessage() {
    return "无法使用所选预设导出录屏";
}

const char* RecordingRenderDialog::sourceChangedMessage() {
    return "原始录制文件已更改或无法访问";
}

bool RecordingRenderDialog::isRenderWindow(const QWidget* window) {
    return window && window->property(renderWindowProperty).toBool();
}

void RecordingRenderDialog::refresh() {
    using adqt::widgets::AdProgress;
    const auto state = m_task.state();
    const bool retained = state.phase == Phase::Retained;
    const bool originalAvailable = state.actions.testFlag(Action::Original);
    const auto& error = state.error;
    modal->setWindowTitle(
        renderText("渲染录制内容"));
    progress->setAccessibleName(
        renderText("渲染进度"));
    progress->setPercent(std::floor(state.percent));
    progress->setStatus(retained && !error.isEmpty()      ? AdProgress::Status::Exception
                        : state.phase == Phase::Succeeded ? AdProgress::Status::Success
                                                          : AdProgress::Status::Active);
    const char* text =
        retained
            ? (error.isEmpty() ? "渲染已取消"
                               : "渲染失败")
        : state.phase == Phase::Queued
            ? "等待渲染..."
        : state.phase == Phase::Cancelling
            ? "正在取消渲染..."
        : state.phase == Phase::Preparing
            ? "正在准备录制导出..."
        : state.phase == Phase::Finalizing
            ? "正在完成录制导出..."
            : "正在渲染视频...";
    status->setText(renderText(text));
    details->setVisible(retained);
    details->setText(
        (error.isEmpty() ? QString() : error + QStringLiteral("\n\n")) +
        renderText(
            originalAvailable
                ? "原始录制文件：\n%1"
                : "源文件已保留在：\n%1")
            .arg(state.sourcePath));
    minimizeButton->setText(renderText("最小化"));
    minimizeButton->setVisible(!retained);
    cancelButton->setText(renderText("取消"));
    retryButton->setText(renderText("重试"));
    keepButton->setText(renderText(
        originalAvailable ? "使用原始录制文件"
                          : "保留源文件"));
    discardButton->setText(renderText("丢弃"));
    cancelButton->setVisible(!retained);
    cancelButton->setEnabled(state.actions.testFlag(Action::Cancel));
    retryButton->setVisible(retained);
    retryButton->setEnabled(state.actions.testFlag(Action::Retry));
    keepButton->setVisible(retained);
    keepButton->setEnabled(originalAvailable || state.actions.testFlag(Action::Keep));
    discardButton->setVisible(state.actions.testFlag(Action::Discard));
    modal->setInitialFocusWidget(retained ? retryButton : minimizeButton);
}

bool RecordingRenderDialog::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::LanguageChange) {
        refresh();
        if (m_task.changed)
            m_task.changed();
    }
    return QObject::eventFilter(watched, event);
}
