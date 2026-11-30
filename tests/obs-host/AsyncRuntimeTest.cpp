// SPDX-License-Identifier: MIT
#include "util/AsyncRuntime.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QSemaphore>
#include <QThreadPool>
#include <QTimer>
#include <atomic>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
using namespace chatterino;
int main(int argc, char **argv)
{
    QCoreApplication host(argc, argv);
    AsyncRuntime::beginEmbedded();
    int callbacks = 0;
    AsyncRuntime::post([&] { ++callbacks; });
    CHECK(callbacks == 1);
    auto marker = std::make_shared<int>(7);
    std::weak_ptr<int> weak = marker;
    AsyncRuntime::post([marker, &callbacks] { ++callbacks; }, Qt::QueuedConnection);
    AsyncRuntime::schedule(std::chrono::milliseconds(100), [marker, &callbacks] { ++callbacks; });
    marker.reset();
    QSemaphore started, hostRelease, hostStarted;
    std::atomic<bool> completed{false};
    QThreadPool::globalInstance()->start([&] { hostStarted.release(); hostRelease.acquire(); });
    hostStarted.acquire();
    AsyncRuntime::background([&] { started.release(); QThread::msleep(30); completed = true; });
    started.acquire();
    AsyncRuntime::shutdownEmbedded();
    const bool released = weak.expired();
    const bool drained = completed.load();
    AsyncRuntime::post([&] { ++callbacks; });
    AsyncRuntime::schedule(std::chrono::milliseconds(1), [&] { ++callbacks; });
    QEventLoop loop;
    QTimer::singleShot(150, &loop, &QEventLoop::quit);
    loop.exec();
    const bool suppressed = callbacks == 1;
    hostRelease.release();
    QThreadPool::globalInstance()->waitForDone();
    CHECK(released && drained && suppressed);
    std::cout << "Embedded work cancelled/drained without waiting on host pool\n";
}
