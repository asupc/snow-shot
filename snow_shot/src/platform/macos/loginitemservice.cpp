#include "snow_shot/platform/macos/loginitemservice.h"

#include <QCoreApplication>
#include <QPointer>
#include <QThread>
#include <utility>

namespace snow_shot::platform::macos {
namespace {
QString text(const char* source) {
    return QString::fromUtf8(source);
}
} // namespace
LoginItemService::LoginItemService(LoginItemOperations operations, QObject* parent)
    : QObject(parent), m_operations(std::move(operations)) {
    m_refreshTimer.setSingleShot(true);
    connect(&m_refreshTimer, &QTimer::timeout, this, &LoginItemService::start);
    refresh();
}
LoginItemService::~LoginItemService() {
    // A hung system service must not hold up shutdown. Workers own their inputs/results and
    // their finished connections are automatically disconnected when this receiver is destroyed.
    m_cancelled->store(true);
    if (m_pendingPromise)
        m_pendingPromise->set_value({false, {}});
}
void LoginItemService::refresh() {
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_pending || m_running) {
        // Retain one invalidation (including language changes) that arrives after work starts.
        m_refreshAgain = true;
        return;
    }
    if (!m_refreshTimer.isActive())
        m_refreshTimer.start(0);
}
QString LoginItemService::hint() const {
    if (!m_snapshot.error.isEmpty())
        return m_snapshot.error;
    if (m_snapshot.status == LoginItemStatus::ApprovalRequired)
        return text("需要批准。请在“系统设置 > 通用 > 登录项”中允许 Snow Shot");
    return {};
}
LoginItemResult LoginItemService::setEnabled(bool enabled, Completion completion) {
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_pending) {
        LoginItemResult result{
            false, text("正在更改登录时启动设置")};
        return result;
    }
    auto promise = std::make_shared<std::promise<LoginItemResult>>();
    m_pendingPromise = promise;
    m_completion = promise->get_future().share();
    m_request = Request{enabled, std::move(completion), std::move(promise)};
    m_pending = true;
    m_error.clear();
    m_refreshAgain = false;
    if (!m_running)
        m_refreshTimer.start(0);
    emit changed();
    return {};
}
void LoginItemService::start() {
    if (m_running)
        return;
    struct Outcome {
        LoginItemSnapshot snapshot;
        LoginItemResult result;
        bool savePreference = false;
    };
    auto request = std::exchange(m_request, std::nullopt);
    auto outcome = std::make_shared<Outcome>();
    const bool mutation = request.has_value();
    const bool enabled = mutation && request->enabled;
    m_running = true;
    m_refreshAgain = false;
    // Do not capture this or use the application-wide pool: its destructor waits for work,
    // including a potentially unbounded SMAppService XPC call.
    auto* worker = QThread::create(
        [operations = m_operations, cancelled = m_cancelled, outcome, mutation, enabled] {
            if (cancelled->load())
                return;
            outcome->snapshot = operations.query();
            if (!mutation || cancelled->load())
                return;
            if (outcome->snapshot.status == LoginItemStatus::Unavailable) {
                outcome->result = {false, outcome->snapshot.error};
                return;
            }
            if (cancelled->load())
                return;
            if (enabled != outcome->snapshot.requested()) {
                outcome->result = operations.setEnabled(enabled);
                if (cancelled->load())
                    return;
                outcome->snapshot = operations.query();
            }
            const bool available = outcome->snapshot.status != LoginItemStatus::Unavailable;
            if (outcome->result.success && (!available || enabled != outcome->snapshot.requested()))
                outcome->result = {
                    false, text("macOS 未应用登录时启动更改。请检查“系统设置”中的“登录项”")};
            outcome->savePreference = available;
        });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this,
            [this, outcome, request = std::move(request)]() mutable {
                const QPointer<LoginItemService> guard(this);
                const bool snapshotChanged = outcome->snapshot.status != m_snapshot.status ||
                                             outcome->snapshot.error != m_snapshot.error;
                m_snapshot = std::move(outcome->snapshot);
                if (outcome->savePreference) {
                    const auto savePreference = m_operations.savePreference;
                    const bool saved = savePreference(m_snapshot.requested());
                    if (!guard)
                        return;
                    if (!saved) {
                        if (!outcome->result.error.isEmpty())
                            outcome->result.error += QLatin1Char('\n');
                        outcome->result.success = false;
                        outcome->result.error += text("无法保存登录时启动偏好设置。显示的 macOS 状态仍为当前状态");
                    }
                }
                m_running = false;
                if (request) {
                    m_error = outcome->result.error;
                    m_pending = false;
                    request->promise->set_value(outcome->result);
                    m_pendingPromise.reset();
                }
                if (m_request || m_refreshAgain)
                    m_refreshTimer.start(0);
                if (snapshotChanged || request)
                    emit changed();
                if (!guard || !request)
                    return;
                if (request->completion)
                    request->completion(outcome->result);
            });
    worker->start();
}
QStringList loginItemLaunchArguments(QStringList arguments, bool nativeLoginLaunch) {
    if (nativeLoginLaunch && !arguments.contains(QStringLiteral("--autostart")))
        arguments.append(QStringLiteral("--autostart"));
    return arguments;
}
} // namespace snow_shot::platform::macos
