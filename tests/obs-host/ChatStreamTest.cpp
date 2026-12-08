// SPDX-License-Identifier: GPL-3.0-or-later
#include "obs/ChatEventStream.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QThread>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
using namespace chatterino::obschat;
static bool until(auto condition)
{
    QElapsedTimer t;t.start();
    while(t.elapsed()<2000){QCoreApplication::processEvents();if(condition())return true;QThread::msleep(1);}
    return false;
}
int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    ChatEventStream stream;
    CHECK(stream.listen(0,"test-token"));
    CHECK(stream.address()==QHostAddress::LocalHost);
    QTcpSocket bad;
    QByteArray denied;
    bad.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return bad.state()==QAbstractSocket::ConnectedState;}));
    bad.write("GET /events?token=wrong HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{denied+=bad.readAll();return denied.contains("403");}));
    QTcpSocket evil;
    QByteArray rejected;
    evil.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return evil.state()==QAbstractSocket::ConnectedState;}));
    evil.write("GET /events?token=test-token HTTP/1.1\r\nHost: localhost\r\nOrigin: https://evil.invalid\r\n\r\n");
    CHECK(until([&]{rejected+=evil.readAll();return rejected.contains("403");}));
    QTcpSocket good;
    QByteArray received;
    good.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return good.state()==QAbstractSocket::ConnectedState;}));
    good.write("GET /events?token=test-token HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{received+=good.readAll();return received.contains("text/event-stream");}));
    CHECK(received.contains("Access-Control-Allow-Origin: http://localhost:5219"));
    stream.publish("{\"type\":\"message\",\"channelName\":\"room\"}");
    CHECK(until([&]{received+=good.readAll();return received.contains("data: {\"type\":\"message\"");}));
    QTcpSocket scoped;
    QByteArray scopedWire;
    scoped.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return scoped.state()==QAbstractSocket::ConnectedState;}));
    scoped.write("GET /events?token=test-token&channel=twitch%3Aroom HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("text/event-stream");}));
    stream.publish("{\"type\":\"message\",\"channelName\":\"other\"}","twitch:other");
    stream.publish("{\"type\":\"message\",\"channelName\":\"room\"}","twitch:room");
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("data:");}));
    CHECK(!scopedWire.contains("other") && scopedWire.contains("room"));
    // Named observations are not chat packets and must not escape room scope.
    QTcpSocket other;QByteArray otherWire;
    other.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return other.state()==QAbstractSocket::ConnectedState;}));
    other.write("GET /events?token=test-token&channel=kick%3Aroom HTTP/1.1\r\nHost: localhost\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{otherWire+=other.readAll();return otherWire.contains("text/event-stream");}));
    scopedWire.clear();received.clear();otherWire.clear();
    stream.publishAudience("twitch:room",QJsonObject{{"version",1},{"level",0.5}});
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("event: synapse-audience-v1");}));
    QCoreApplication::processEvents();
    received+=good.readAll();otherWire+=other.readAll();
    CHECK(!received.contains("synapse-audience")&&!otherWire.contains("synapse-audience"));
    auto request=[&](QByteArray target,QByteArray origin){
        QTcpSocket socket;QByteArray wire;
        socket.connectToHost(QHostAddress::LocalHost,stream.port());
        if(!until([&]{return socket.state()==QAbstractSocket::ConnectedState;}))return wire;
        socket.write("GET "+target+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(stream.port())+"\r\nOrigin: "+origin+"\r\n\r\n");
        until([&]{wire+=socket.readAll();return wire.contains("\r\n\r\n")&&(wire.contains("403")||wire.contains("text/event-stream")||wire.contains("chatterino7-v1"));});
        return wire;
    };
    CHECK(request("/discover?channel=twitch%3Aroom","https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover","https://myrqyry.github.io").contains("403"));
    stream.setDiscoveryChannels({"twitch:room"});
    auto catalog=request("/discover","https://myrqyry.github.io");
    CHECK(catalog.contains("chatterino7-v1") && !catalog.contains("twitch:room"));
    stream.setDiscoveryChannels({"twitch:room"},true);
    catalog=request("/discover","https://myrqyry.github.io");
    CHECK(catalog.contains("twitch:room")&&!catalog.contains("test-token")&&!catalog.contains("endpoint"));
    CHECK(request("/discover","https://evil.invalid").contains("403"));
    CHECK(request("/discover","null").contains("403"));
    CHECK(request("/discover?portable=1","https://myrqyry.github.io").contains("403"));

    CHECK(request("/discover?channel=twitch%3Aroom","https://evil.invalid").contains("403"));
    CHECK(request("/discover?channel=twitch%3Aroom","null").contains("403"));
    CHECK(request("/discover?channel=twitch%3Aother","https://myrqyry.github.io").contains("403"));
    auto discovered=request("/discover?channel=twitch%3Aroom","https://myrqyry.github.io");
    CHECK(discovered.contains("chatterino7-v1")&&!discovered.contains("test-token"));
    auto body=QJsonDocument::fromJson(discovered.mid(discovered.indexOf("\r\n\r\n")+4)).object();
    auto endpoint=QUrl(body["endpoint"].toString());
    auto target=endpoint.path(QUrl::FullyEncoded).toUtf8()+"?"+endpoint.query(QUrl::FullyEncoded).toUtf8()+"&channel=twitch%3Aroom";
    CHECK(request(target,"https://myrqyry.github.io").contains("text/event-stream"));
    CHECK(request(target,"null").contains("403"));
    CHECK(request(target.replace("twitch%3Aroom","twitch%3Aother"),"https://myrqyry.github.io").contains("403"));
    auto portable=request("/discover?channel=twitch%3Aroom&portable=1","https://myrqyry.github.io");
    auto pbody=QJsonDocument::fromJson(portable.mid(portable.indexOf("\r\n\r\n")+4)).object();
    auto pe=QUrl(pbody["endpoint"].toString());
    auto pt=pe.path(QUrl::FullyEncoded).toUtf8()+"?"+pe.query(QUrl::FullyEncoded).toUtf8()+"&channel=twitch%3Aroom";
    CHECK(request(pt,"null").contains("text/event-stream"));
    CHECK(request(pt,"http://absolute").contains("text/event-stream"));
    CHECK(request("/discover?channel=twitch%3Aroom","http://absolute").contains("403"));
    CHECK(request("/events?token=test-token&channel=twitch%3Aroom","http://absolute").contains("403"));
    CHECK(request(target,"http://absolute").contains("403"));

    CHECK(request(pt,"https://myrqyry.github.io").contains("403"));
    // Public-video IDs are case-sensitive. Existing catalog clients still
    // see the legacy provider list, but explicit shared-room grants work.
    stream.setDiscoveryChannels({"twitch:room","youtube:AbcdEF12_34","tiktok:room.name"},true);
    auto oldCatalog=request("/discover","https://myrqyry.github.io");
    const auto catalogBody=QJsonDocument::fromJson(oldCatalog.mid(oldCatalog.indexOf("\r\n\r\n")+4)).object();
    CHECK(catalogBody["channels"].toArray()==QJsonArray{"twitch:room"});
    CHECK(catalogBody["publicChannels"].toArray().contains("youtube:AbcdEF12_34"));
    CHECK(catalogBody["publicChannels"].toArray().contains("tiktok:room.name"));
    auto ytGrant=request("/discover?channel=youtube%3AAbcdEF12_34","https://myrqyry.github.io");
    auto ytBody=QJsonDocument::fromJson(ytGrant.mid(ytGrant.indexOf("\r\n\r\n")+4)).object();
    auto ytEndpoint=QUrl(ytBody["endpoint"].toString());
    CHECK(ytBody["channel"].toString()=="youtube:AbcdEF12_34");
    auto ytPath=ytEndpoint.path(QUrl::FullyEncoded).toUtf8()+"?"+ytEndpoint.query(QUrl::FullyEncoded).toUtf8()+"&channel=youtube%3AAbcdEF12_34";
    CHECK(request(ytPath,"https://myrqyry.github.io").contains("text/event-stream"));
    CHECK(request(QByteArray(ytPath).replace("AbcdEF12_34","abcdef12_34"),"https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover?channel=tiktok%3Aroom.name","https://myrqyry.github.io").contains("chatterino7-v1"));
    CHECK(request("/discover?channel=tiktok%3Aother","https://myrqyry.github.io").contains("403"));
    CHECK(request("/events?token=test-token&channel=tiktok%3Aroom.name","http://localhost:5219").contains("text/event-stream"));
    CHECK(request("/events?token=test-token&channel=youtube%3A%40creator.name","http://localhost:5219").contains("text/event-stream"));
    CHECK(request("/events?token=test-token&channel=youtube%3Ainvalid","http://localhost:5219").contains("403"));
    stream.stop();
    CHECK(until([&]{return good.state()==QAbstractSocket::UnconnectedState;}));
    std::cout<<"Loopback event stream: access control, event delivery, shutdown passed\n";
}
