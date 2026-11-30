// SPDX-License-Identifier: MIT
#include "util/AsyncRuntime.hpp"
#include "debug/AssertInGuiThread.hpp"
#include <QCoreApplication>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace chatterino {
namespace {
std::mutex mutex;
enum class Mode { Standalone, Running, Stopped };
Mode mode = Mode::Standalone;
std::unique_ptr<QObject> context;
std::unique_ptr<QThreadPool> pool;
}

void AsyncRuntime::beginEmbedded()
{
    assertInGuiThread();
    std::lock_guard lock(mutex);
    if (mode != Mode::Standalone)
        throw std::logic_error("Embedded runtime can only be started once");
    context = std::make_unique<QObject>();
    pool = std::make_unique<QThreadPool>();
    pool->setMaxThreadCount(4);
    mode = Mode::Running;
}

void AsyncRuntime::shutdownEmbedded()
{
    assertInGuiThread();
    std::unique_ptr<QObject> oldContext;
    std::unique_ptr<QThreadPool> oldPool;
    {
        std::lock_guard lock(mutex);
        if (mode != Mode::Running)
            return;
        mode = Mode::Stopped;
        oldContext = std::move(context);
        oldPool = std::move(pool);
    }
    // Do not hold the mutex while destructors or workers might submit work.
    oldPool->waitForDone();
    oldContext.reset();
}

void AsyncRuntime::post(std::function<void()> work, Qt::ConnectionType type)
{
    std::unique_lock lock(mutex);
    if (mode == Mode::Stopped)
        return;
    auto *receiver = mode == Mode::Running ? context.get() : QCoreApplication::instance();
    if (!receiver)
        return;
    if (type == Qt::AutoConnection && receiver->thread() == QThread::currentThread())
    {
        lock.unlock();
        work();
        return;
    }
    // Only auto and queued are supported by our callers.
    QMetaObject::invokeMethod(receiver, std::move(work), Qt::QueuedConnection);
}

void AsyncRuntime::schedule(std::chrono::milliseconds delay,
                            std::function<void()> work)
{
    post([delay, work = std::move(work)]() mutable {
        std::lock_guard lock(mutex);
        if (mode == Mode::Stopped)
            return;
        if (mode == Mode::Standalone)
        {
            QTimer::singleShot(delay, QCoreApplication::instance(), std::move(work));
            return;
        }
        // QTimer::singleShot with a context suppresses callbacks on context
        // destruction, but can retain functor storage until its deadline.
        // Own the actual timer to release captured objects immediately.
        auto *timer = new QTimer(context.get());
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, context.get(),
                         [timer, work = std::move(work)] {
                             timer->deleteLater();
                             work();
                         });
        timer->start(delay);
    });
}

void AsyncRuntime::background(std::function<void()> work)
{
    std::lock_guard lock(mutex);
    if (mode == Mode::Stopped)
        return;
    auto *workerPool = mode == Mode::Running ? pool.get() : QThreadPool::globalInstance();
    if (workerPool)
        workerPool->start(std::move(work));
}

}  // namespace chatterino
