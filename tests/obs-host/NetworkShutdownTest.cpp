// SPDX-License-Identifier: MIT
#include "common/network/NetworkManager.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QPointer>
#include <QThread>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
using namespace chatterino;
int main(int argc, char **argv)
{
    QCoreApplication host(argc, argv);
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost));
    auto url = QUrl(QString("http://127.0.0.1:%1/hang").arg(server.serverPort()));
    NetworkManager::init();
    QPointer<QThread> thread(NetworkManager::workerThread);
    auto marker = std::make_shared<int>(42);
    std::weak_ptr<int> weak = marker;
    int callbacks = 0;
    NetworkRequest(url).onSuccess([marker, &callbacks](NetworkResult) { ++callbacks; })
        .onError([marker, &callbacks](NetworkResult) { ++callbacks; }).execute();
    marker.reset();
    QElapsedTimer timer;
    timer.start();
    while (!server.hasPendingConnections() && timer.elapsed() < 3000)
    {
        host.processEvents();
        QThread::msleep(5);
    }
    CHECK(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    CHECK(socket);
    CHECK(!weak.expired());
    NetworkManager::deinit();
    CHECK(weak.expired());
    CHECK(thread.isNull());
    host.processEvents();
    CHECK(callbacks == 0);
    std::cout << "Pending HTTP request and worker fully released\n";
}
