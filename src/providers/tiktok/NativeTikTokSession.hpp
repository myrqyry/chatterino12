// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "common/websockets/WebSocketPool.hpp"
#include "providers/tiktok/TikTokProtocol.hpp"
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QPointer>
#include <QTimer>
#include <QElapsedTimer>
#include <QSet>
#include <QQueue>
#include <QJsonObject>
#include <functional>
#include <memory>

class QNetworkReply;
namespace chatterino {
// A read-only native provider. No account access or external signing.
// Owns all HTTP requests, socket and delivery callbacks; never posts to qApp.
class NativeTikTokSession final : public QObject
{
public:
    using Event = std::function<void(QJsonObject)>;
    using State = std::function<void(QString,QString)>;
    NativeTikTokSession(QString room,Event event,State state);
    ~NativeTikTokSession() override;
    void start();
    void stop();
    bool active() const {return active_;}
private:
    friend class NativeTikTokListener;
    struct DeliveryGate;
    void request(QUrl url,QByteArray body,std::function<void(QByteArray,QNetworkReply*)> done);
    void resolve();
    void bootstrap(bool registration=false,QJsonObject migration={});
    void open();
    void opened();
    void receive(tiktok::Batch batch);
    void finish(QString reason);
    void emitEvent(const TikTokEvent &event);
    QString room_,roomID_;
    Event event_;
    State state_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    QByteArray cookie_;
    std::unique_ptr<WebSocketPool> pool_;
    std::shared_ptr<DeliveryGate> gate_;
    WebSocketHandle socket_;
    QTimer deadline_,heartbeat_;
    QElapsedTimer traffic_;
    QSet<QString> seen_;
    QQueue<QString> order_;
    bool active_=false,connected_=false;
};
}
