// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <memory>
#include <utility>

// Retain only idle presentation intent, never captured pixels or worker reservations.
// The controller closes this admission together with capture admission, before notifying
// observers. Each step rechecks suspension at dispatch; resume retries only pending work.
// All calls and non-throwing actions execute on the context's thread.
class ScreenshotDeferredPresentation final {
  public:
    using Action = std::function<void()>;
    struct Actions {
        Action prewarmCapture;
    };
    ScreenshotDeferredPresentation(QObject& context, Actions actions)
        : m_state(std::make_shared<State>()) {
        m_state->context = &context;
        m_state->action = std::move(actions.prewarmCapture);
    }
    ScreenshotDeferredPresentation(const ScreenshotDeferredPresentation&) = delete;
    ScreenshotDeferredPresentation& operator=(const ScreenshotDeferredPresentation&) = delete;
    ~ScreenshotDeferredPresentation() {
        stop();
    }
    void requestPrewarm() {
        if (m_state->stopped)
            return;
        m_state->pending = true;
        schedule(m_state);
    }
    void setSuspended(bool suspended) {
        m_state->suspended = suspended;
        if (!suspended)
            schedule(m_state);
    }
    void stop() {
        m_state->stopped = true;
        m_state->pending = false;
        m_state->action = {};
    }

  private:
    struct State {
        QPointer<QObject> context;
        Action action;
        bool pending = false;
        bool suspended = false;
        bool stopped = false;
        bool scheduled = false;
        bool executing = false;
    };
    static void schedule(const std::shared_ptr<State>& state) {
        if (state->stopped || state->suspended || state->scheduled || state->executing ||
            !state->context || !state->pending)
            return;
        state->scheduled = true;
        QTimer::singleShot(0, state->context, [weak = std::weak_ptr<State>(state)] {
            const auto current = weak.lock();
            if (!current)
                return;
            current->scheduled = false;
            if (current->stopped || current->suspended || !current->context ||
                !std::exchange(current->pending, false))
                return;
            current->executing = true;
            const auto action = current->action;
            if (action)
                action();
            // The callback can destroy the controller or this owner, suspend it, or
            // process nested events. No owner access follows external code.
            current->executing = false;
            schedule(current);
        });
    }
    std::shared_ptr<State> m_state;
};
