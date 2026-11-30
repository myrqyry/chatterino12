// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QNetworkAccessManager>
#include <QThread>

#include <memory>

namespace chatterino {

class NetworkData;

class NetworkManager : public QObject
{
    Q_OBJECT

public:
    static QThread *workerThread;
    static QNetworkAccessManager *accessManager;

    static void init();
    static void deinit();
    static void submit(std::shared_ptr<NetworkData> data);
};

}  // namespace chatterino
