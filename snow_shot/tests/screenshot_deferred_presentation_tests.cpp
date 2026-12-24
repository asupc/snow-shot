// SPDX-License-Identifier: GPL-3.0-or-later
#include "presentation/services/screenshotdeferredpresentation_p.h"

#include <QCoreApplication>
#include <QEventLoop>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
void dispatch() {
    for (int i = 0; i != 12; ++i)
        QCoreApplication::processEvents(QEventLoop::AllEvents);
}

void queuedWorkWaitsForResume() {
    QObject context;
    std::vector<int> calls;
    ScreenshotDeferredPresentation work(
        context, ScreenshotDeferredPresentation::Actions{[&] { calls.push_back(1); }});
    work.requestPrewarm();
    work.requestPrewarm();
    require(calls.empty(), "prewarm work is asynchronous and coalesced");
    work.setSuspended(true);
    dispatch();
    require(calls.empty(), "suspension acquired after enqueue closes delayed presentation");
    work.requestPrewarm();
    dispatch();
    require(calls.empty(), "requests while suspended retain intent without executing");
    work.setSuspended(false);
    work.setSuspended(false);
    dispatch();
    require(calls == std::vector<int>{1},
            "resume runs coalesced prewarm intent once without repeating delivered work");
    work.requestPrewarm();
    dispatch();
    require(calls == std::vector<int>({1, 1}),
            "a later prewarm request is a new request after the prior one completed");
}

void reentrantPauseRetainsOnlyUnconsumedWork() {
    QObject context;
    std::vector<int> calls;
    std::unique_ptr<ScreenshotDeferredPresentation> work;
    work = std::make_unique<ScreenshotDeferredPresentation>(
        context, ScreenshotDeferredPresentation::Actions{[&] {
            calls.push_back(1);
            if (calls.size() == 1) {
                work->requestPrewarm();
                work->setSuspended(true);
                dispatch();
                require(calls == std::vector<int>{1},
                        "nested events cannot overlap a running prewarm step");
            }
        }});
    work->requestPrewarm();
    dispatch();
    require(calls == std::vector<int>{1},
            "suspending inside prewarm defers the pending prewarm request");
    work->setSuspended(false);
    dispatch();
    require(calls == std::vector<int>({1, 1}),
            "resume delivers the deferred prewarm intent once");
}

void terminalAndOwnerLossCancelWork() {
    QObject context;
    int calls = 0;
    ScreenshotDeferredPresentation stopped(
        context, ScreenshotDeferredPresentation::Actions{[&] { ++calls; }});
    stopped.requestPrewarm();
    stopped.stop();
    stopped.setSuspended(false);
    stopped.requestPrewarm();
    dispatch();
    require(calls == 0, "terminal stop cannot be reopened by resume or new requests");

    std::unique_ptr<ScreenshotDeferredPresentation> work;
    work = std::make_unique<ScreenshotDeferredPresentation>(
        context, ScreenshotDeferredPresentation::Actions{[&] {
            ++calls;
            work.reset();
        }});
    work->requestPrewarm();
    dispatch();
    require(!work && calls == 1, "callback owner loss stops the controller without running again");

    auto transient = std::make_unique<QObject>();
    ScreenshotDeferredPresentation orphaned(
        *transient, ScreenshotDeferredPresentation::Actions{[&] { ++calls; }});
    orphaned.requestPrewarm();
    transient.reset();
    dispatch();
    orphaned.setSuspended(false);
    require(calls == 1, "Qt context destruction prevents delivery to expired presentation state");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    queuedWorkWaitsForResume();
    reentrantPauseRetainsOnlyUnconsumedWork();
    terminalAndOwnerLossCancelWork();
    return EXIT_SUCCESS;
}
