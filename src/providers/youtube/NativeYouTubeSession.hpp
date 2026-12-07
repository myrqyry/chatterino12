// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "providers/youtube/NativeYouTubeProtocol.hpp"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTimer>
#include <QSet>
#include <QQueue>
#include <functional>
namespace chatterino {
class NativeYouTubeSession final : public QObject
{
public:
    using Event=std::function<void(QJsonObject)>;
    using State=std::function<void(QString,QString)>;
    NativeYouTubeSession(QString room,Event event,State state);
    ~NativeYouTubeSession() override;
    void start();
    void stop();
    bool active() const {return active_;}
private:
    void request(QUrl url,QByteArray body,std::function<void(QByteArray)> done);
    void poll();
    void finish(QString reason);
    QString room_;
    Event event_;
    State state_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    QTimer pollTimer_,deadline_;
    std::optional<youtube::Page> page_;
    QSet<QString> seen_;
    QQueue<QString> order_;
    bool active_=false,first_=true;
};
}
