// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "common/network/NetworkManager.hpp"

#include "common/network/NetworkTask.hpp"
#include "common/network/NetworkPrivate.hpp"

#include <QNetworkAccessManager>
#include <mutex>

namespace chatterino {

namespace {
std::mutex submissionMutex;
bool accepting = false;
}

QThread *NetworkManager::workerThread = nullptr;
QNetworkAccessManager *NetworkManager::accessManager = nullptr;

void NetworkManager::init()
{
    std::lock_guard lock(submissionMutex);
    assert(!workerThread && !accessManager);
    workerThread = new QThread;
    workerThread->setObjectName("NetworkWorker");
    accessManager = new QNetworkAccessManager;
    accessManager->moveToThread(workerThread);
    QObject::connect(workerThread, &QThread::finished, accessManager,
                     &QObject::deleteLater);
    workerThread->start();
    accepting = true;
}

void NetworkManager::submit(std::shared_ptr<NetworkData> data)
{
    std::lock_guard lock(submissionMutex);
    if (!accepting)
    {
        return;
    }
    auto *manager = accessManager;
    QMetaObject::invokeMethod(manager, [manager, data = std::move(data)]() mutable {
        auto *task = new network::detail::NetworkTask(std::move(data));
        task->setParent(manager);
        task->run();
    }, Qt::QueuedConnection);
}

void NetworkManager::deinit()
{
    {
        std::lock_guard lock(submissionMutex);
        if (!accepting)
        {
            return;
        }
        accepting = false;
    }
    // All accepted submissions precede this barrier. Delete tasks on their
    // own thread before the access manager destroys its outstanding replies.
    auto *manager = accessManager;
    QMetaObject::invokeMethod(manager, [manager] {
        const auto tasks = manager->findChildren<network::detail::NetworkTask *>(
            QString{}, Qt::FindDirectChildrenOnly);
        for (auto *task : tasks)
        {
            delete task;
        }
    }, Qt::BlockingQueuedConnection);
    workerThread->quit();
    workerThread->wait();
    delete workerThread;
    workerThread = nullptr;
    accessManager = nullptr;
}

}  // namespace chatterino
