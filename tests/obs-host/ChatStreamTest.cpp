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
    int subscriberChanges=0;
    stream.subscribersChanged=[&]{++subscriberChanges;};
    CHECK(!stream.hasSubscribers());
    CHECK(!stream.hasSubscribersFor("twitch:room"));
    QTcpSocket bad;
    QByteArray denied;
    bad.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return bad.state()==QAbstractSocket::ConnectedState;}));
    bad.write("GET /events?token=wrong HTTP/1.1\r\nHost: localhost:"+QByteArray::number(stream.port())+"\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{denied+=bad.readAll();return denied.contains("403");}));
    QTcpSocket evil;
    QByteArray rejected;
    evil.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return evil.state()==QAbstractSocket::ConnectedState;}));
    evil.write("GET /events?token=test-token HTTP/1.1\r\nHost: localhost:"+QByteArray::number(stream.port())+"\r\nOrigin: https://evil.invalid\r\n\r\n");
    CHECK(until([&]{rejected+=evil.readAll();return rejected.contains("403");}));
    CHECK(!stream.hasSubscribers());
    CHECK(subscriberChanges==0);
    QTcpSocket good;
    QByteArray received;
    good.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return good.state()==QAbstractSocket::ConnectedState;}));
    good.write("GET /events?token=test-token HTTP/1.1\r\nHost: localhost:"+QByteArray::number(stream.port())+"\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{received+=good.readAll();return received.contains("text/event-stream");}));
    CHECK(received.contains("Access-Control-Allow-Origin: http://localhost:5219"));
    CHECK(stream.hasSubscribersFor("twitch:room"));
    CHECK(stream.hasSubscribersFor("kick:room"));
    stream.publish("{\"type\":\"message\",\"channelName\":\"room\"}");
    CHECK(until([&]{received+=good.readAll();return received.contains("data: {\"type\":\"message\"");}));
    QTcpSocket scoped;
    QByteArray scopedWire;
    scoped.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return scoped.state()==QAbstractSocket::ConnectedState;}));
    scoped.write("GET /events?token=test-token&channel=twitch%3Aroom HTTP/1.1\r\nHost: localhost:"+QByteArray::number(stream.port())+"\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("text/event-stream");}));
    stream.publish("{\"type\":\"message\",\"channelName\":\"other\"}","twitch:other");
    stream.publish("{\"type\":\"message\",\"channelName\":\"room\"}","twitch:room");
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("data:");}));
    CHECK(!scopedWire.contains("other") && scopedWire.contains("room"));
    // Named observations are not chat packets and must not escape room scope.
    // No audience observation is eligible until the bridge supplies a policy.
    CHECK(stream.audienceScopes().isEmpty());
    bool audiencePaused=false;
    stream.audienceAllowed=[&](const QString &scope){return scope=="twitch:room"&&!audiencePaused;};
    CHECK(stream.audienceScopes()==QSet<QString>{"twitch:room"});
    QTcpSocket other;QByteArray otherAudienceWire;
    other.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return other.state()==QAbstractSocket::ConnectedState;}));
    other.write("GET /events?token=test-token&channel=kick%3Aroom HTTP/1.1\r\nHost: localhost:"+QByteArray::number(stream.port())+"\r\nOrigin: http://localhost:5219\r\n\r\n");
    CHECK(until([&]{otherAudienceWire+=other.readAll();return otherAudienceWire.contains("text/event-stream");}));
    scopedWire.clear();received.clear();otherAudienceWire.clear();
    stream.publishAudience("twitch:room",QJsonObject{{"version",1},{"level",0.5}});
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("event: synapse-audience-v1");}));
    QCoreApplication::processEvents();
    received+=good.readAll();
    otherAudienceWire+=other.readAll();
    CHECK(!received.contains("synapse-audience")&&!otherAudienceWire.contains("synapse-audience"));
    audiencePaused=true;
    CHECK(stream.audienceScopes().isEmpty());
    scopedWire.clear();
    stream.publishAudience("twitch:room",QJsonObject{{"version",1},{"level",0.7}});
    QElapsedTimer pauseWait;pauseWait.start();
    while(pauseWait.elapsed()<100){QCoreApplication::processEvents();QThread::msleep(1);}
    scopedWire+=scoped.readAll();
    CHECK(!scopedWire.contains("synapse-audience"));
    audiencePaused=false;
    CHECK(stream.audienceScopes()==QSet<QString>{"twitch:room"});
    stream.publishAudience("twitch:room",QJsonObject{{"version",1},{"level",0.8}});
    CHECK(until([&]{scopedWire+=scoped.readAll();return scopedWire.contains("synapse-audience-v1");}));
    other.disconnectFromHost();
    CHECK(until([&]{return other.state()==QAbstractSocket::UnconnectedState;}));
    good.disconnectFromHost();
    CHECK(until([&]{return !stream.hasSubscribersFor("kick:room");}));
    CHECK(stream.hasSubscribersFor("twitch:room"));
    CHECK(subscriberChanges==5);
    // A listening socket without a complete authenticated request cannot
    // create demand, nor can discovery or preflight.
    QTcpSocket pending;
    pending.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return pending.state()==QAbstractSocket::ConnectedState;}));
    CHECK(!stream.hasSubscribersFor("kick:room"));
    CHECK(subscriberChanges==5);
    scoped.disconnectFromHost();
    CHECK(until([&]{return !stream.hasSubscribers();}));
    CHECK(subscriberChanges==6);

    auto request=[&](QByteArray target,QByteArray origin,QByteArray host=QByteArray(),QByteArray method="GET",bool includeHost=true){
        QTcpSocket socket;QByteArray wire;
        socket.connectToHost(QHostAddress::LocalHost,stream.port());
        if(!until([&]{return socket.state()==QAbstractSocket::ConnectedState;}))return wire;
        socket.write(method+" "+target+" HTTP/1.1\r\n"+(includeHost?"Host: "+(host.isNull()?"127.0.0.1:"+QByteArray::number(stream.port()):host)+"\r\n":QByteArray())+"Origin: "+origin+"\r\n\r\n");
        until([&]{wire+=socket.readAll();return wire.contains("\r\n\r\n")&&(wire.contains("403")||wire.contains("204")||wire.contains("text/event-stream")||wire.contains("chatterino7-v1"));});
        return wire;
    };
    CHECK(request("/events?token=test-token","https://myrqyry.github.io","evil.invalid").contains("403"));
    CHECK(request("/events?token=test-token","https://myrqyry.github.io",QByteArray("")).contains("403"));
    CHECK(request("/events?token=test-token","https://myrqyry.github.io",QByteArray(),"GET",false).contains("403"));
    CHECK(request("/events?token=test-token","https://myrqyry.github.io","evil.invalid","OPTIONS").contains("403"));
    CHECK(request("/events?token=test-token","https://myrqyry.github.io",QByteArray(),"OPTIONS").contains("204"));
    CHECK(!stream.hasSubscribers());
    CHECK(subscriberChanges==6);
    CHECK(request("/events?token=test-token","https://myrqyry.github.io","127.0.0.1:1").contains("403"));
    CHECK(request("/events?token=test-token","https://myrqyry.github.io","localhost:"+QByteArray::number(stream.port())).contains("text/event-stream"));
    CHECK(request("/discover?channel=twitch%3Aroom","https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover","https://myrqyry.github.io").contains("403"));
    stream.setDiscoveryChannels({"twitch:room"});
    auto catalog=request("/discover","https://myrqyry.github.io");
    CHECK(catalog.contains("chatterino7-v1") && !catalog.contains("twitch:room"));
    stream.setDiscoveryChannels({"twitch:room"},true);
    catalog=request("/discover","https://myrqyry.github.io");
    CHECK(catalog.contains("twitch:room")&&!catalog.contains("test-token")&&!catalog.contains("endpoint"));
    CHECK(until([&]{return !stream.hasSubscribers();}));
    CHECK(subscriberChanges==8);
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
    CHECK(request(pt,"http://absolute","evil.invalid").contains("403"));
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
    CHECK(until([&]{return pending.state()==QAbstractSocket::UnconnectedState;}));
    CHECK(!stream.hasSubscribers());
    // Replay is opt-in, scoped and bound to a particular listening epoch.
    CHECK(stream.listen(0,"test-token"));
    stream.setReplayEnabled(true);
    stream.setDiscoveryChannels({"twitch:room","kick:room"});
    auto subscribe=[&](QTcpSocket &socket,QByteArray &wire,QByteArray scope,QByteArray cursor={}){
        socket.connectToHost(QHostAddress::LocalHost,stream.port());
        if(!until([&]{return socket.state()==QAbstractSocket::ConnectedState;}))return false;
        socket.write("GET /events?token=test-token&channel="+scope+
            " HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(stream.port())+
            "\r\n"+(cursor.isEmpty()?QByteArray():"Last-Event-ID: "+cursor+"\r\n")+"\r\n");
        return until([&]{wire+=socket.readAll();return wire.contains("text/event-stream");});
    };
    QTcpSocket original;QByteArray firstWire;
    CHECK(subscribe(original,firstWire,"twitch%3Aroom"));
    auto row=[](QByteArray id){
        return "{\"type\":\"message\",\"platform\":\"twitch\",\"channelName\":\"room\",\"message\":{\"id\":\""+id+"\",\"user\":{\"username\":\"viewer\"}}}";
    };
    stream.publish(row("first"),"twitch:room");
    CHECK(until([&]{firstWire+=original.readAll();return firstWire.contains("data: ");}));
    const auto idStart=firstWire.indexOf("id: ");
    CHECK(idStart>=0);
    const auto cursor=firstWire.mid(idStart+4,firstWire.indexOf('\n',idStart)-idStart-4);
    original.disconnectFromHost();
    CHECK(until([&]{return !stream.hasSubscribers();}));
    CHECK(stream.hasDemandFor("twitch:room"));
    CHECK(!stream.hasDemandFor("kick:room"));
    stream.publish(row("removed"),"twitch:room");
    stream.publish(row("survived"),"twitch:room");
    stream.publish("{\"type\":\"reward-redemption\",\"id\":\"no-repeat-alert\"}","twitch:room");
    stream.publish("{\"type\":\"message\",\"message\":{\"id\":\"other-scope\"}}","kick:room");
    stream.purgeReplay("twitch:room",[](const auto &event){
        return event["message"].toObject()["id"]=="removed";
    });
    stream.publish("{\"type\":\"message-delete\",\"data\":{\"messageId\":\"removed\"}}","twitch:room");
    QTcpSocket resumed;QByteArray replayed;
    CHECK(subscribe(resumed,replayed,"twitch%3Aroom",cursor));
    CHECK(until([&]{replayed+=resumed.readAll();return replayed.contains("message-delete");}));
    CHECK(replayed.contains("survived"));
    CHECK(replayed.contains("event: bridge-replay"));
    CHECK(!replayed.contains("no-repeat-alert"));
    CHECK(!replayed.contains("\"id\":\"removed\""));
    CHECK(!replayed.contains("other-scope"));
    QTcpSocket foreign;QByteArray foreignWire;
    CHECK(subscribe(foreign,foreignWire,"kick%3Aroom",cursor));
    CHECK(until([&]{foreignWire+=foreign.readAll();return foreignWire.contains("event: bridge-gap");}));
    CHECK(!foreignWire.contains("survived"));
    // Exceed the count cap while disconnected: a cursor older than the
    // retained window must not silently return a partial history.
    resumed.disconnectFromHost();
    CHECK(until([&]{return !stream.hasSubscribersFor("twitch:room");}));
    for(int i=0;i<130;++i)stream.publish(row("overflow-"+QByteArray::number(i)),"twitch:room");
    QTcpSocket gap;QByteArray gapWire;
    CHECK(subscribe(gap,gapWire,"twitch%3Aroom",cursor));
    CHECK(until([&]{gapWire+=gap.readAll();return gapWire.contains("event: bridge-gap");}));
    CHECK(!gapWire.contains("overflow-"));
    stream.stop();
    CHECK(stream.listen(0,"test-token"));stream.setReplayEnabled(true);
    QTcpSocket stale;QByteArray staleWire;
    CHECK(subscribe(stale,staleWire,"twitch%3Aroom",cursor));
    CHECK(until([&]{staleWire+=stale.readAll();return staleWire.contains("event: bridge-gap");}));
    stream.stop();
    CHECK(stream.listen(0,"test-token"));
    stream.stateSnapshot=[](const QString &scope){
        QJsonArray rows;
        if(scope.isEmpty()||scope=="twitch:room")
            rows.append(QJsonObject{{"type","stream-online"},{"platform","twitch"},{"channelName","room"},{"data",QJsonObject{{"title","known-live"}}}});
        return rows;
    };
    QTcpSocket stateClient;QByteArray stateWire;
    CHECK(subscribe(stateClient,stateWire,"twitch%3Aroom"));
    CHECK(until([&]{stateWire+=stateClient.readAll();return stateWire.contains("known-live");}));
    CHECK(stateWire.contains("event: bridge-state"));
    CHECK(!stateWire.contains("id: "));
    QTcpSocket otherState;QByteArray otherWire;
    CHECK(subscribe(otherState,otherWire,"kick%3Aroom"));
    stream.publishState(QJsonObject{{"type","room-state"},{"platform","twitch"},{"channelName","room"},{"data",QJsonObject{{"kind","chat-settings"},{"slow",3}}}},"twitch:room");
    CHECK(until([&]{stateWire+=stateClient.readAll();otherWire+=otherState.readAll();return stateWire.contains("chat-settings");}));
    CHECK(!otherWire.contains("known-live")&&!otherWire.contains("chat-settings"));
    stream.stop();
    CHECK(stream.listen(0,"test-token"));
    stream.setDiscoveryChannels({"twitch:room","kick:room","twitch:private"});
    auto composite=request("/discover?channels=twitch%3Aroom%2Ckick%3Aroom","https://myrqyry.github.io");
    CHECK(composite.contains("200 OK")&&!composite.contains("test-token"));
    auto grantBody=QJsonDocument::fromJson(composite.mid(composite.indexOf("\r\n\r\n")+4)).object();
    CHECK(grantBody["channels"].toArray()==QJsonArray({"kick:room","twitch:room"}));
    QUrl grantUrl(grantBody["endpoint"].toString());
    auto grant=grantUrl.path(QUrl::FullyEncoded).toUtf8()+"?"+grantUrl.query(QUrl::FullyEncoded).toUtf8();
    CHECK(request(grant+"&channel=twitch%3Aroom","https://myrqyry.github.io").contains("text/event-stream"));
    CHECK(request(grant+"&channel=kick%3Aroom","https://myrqyry.github.io").contains("text/event-stream"));
    CHECK(request(grant+"&channel=twitch%3Aprivate","https://myrqyry.github.io").contains("403"));
    CHECK(request(grant,"http://localhost:5219").contains("403"));
    CHECK(request(grant,"null").contains("403"));
    CHECK(request("/events?token=test-token","null").contains("403"));
    CHECK(grantBody["endpoint"].toString()==stream.discoveryGrantEndpoint("kick:room,twitch:room","https://myrqyry.github.io"));
    auto portableMulti=request("/discover?channels=kick%3Aroom%2Ctwitch%3Aroom&portable=1","https://myrqyry.github.io");
    auto portableBody=QJsonDocument::fromJson(portableMulti.mid(portableMulti.indexOf("\r\n\r\n")+4)).object();
    QUrl portableUrl(portableBody["endpoint"].toString());
    auto portableGrant=portableUrl.path(QUrl::FullyEncoded).toUtf8()+"?"+portableUrl.query(QUrl::FullyEncoded).toUtf8();
    CHECK(request(portableGrant,"null").contains("text/event-stream"));
    CHECK(request(portableGrant,"http://absolute").contains("text/event-stream"));
    CHECK(request(portableGrant,"https://myrqyry.github.io").contains("403"));
    CHECK(request(grant+"&channels=twitch%3Aprivate","https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover?channels=twitch%3Aroom%2Ctwitch%3Aroom","https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover?channels=twitch%3Aroom%2Ckick%3Aunknown","https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover?channel=twitch%3Aroom&channels=kick%3Aroom","https://myrqyry.github.io").contains("403"));
    CHECK(until([&]{return !stream.hasSubscribers();}));
    stream.setReplayEnabled(true);
    QTcpSocket multi;QByteArray multiWire;
    multi.connectToHost(QHostAddress::LocalHost,stream.port());
    CHECK(until([&]{return multi.state()==QAbstractSocket::ConnectedState;}));
    multi.write("GET "+grant+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(stream.port())+"\r\nOrigin: https://myrqyry.github.io\r\n\r\n");
    CHECK(until([&]{multiWire+=multi.readAll();return multiWire.contains("text/event-stream");}));
    CHECK(stream.hasSubscribersFor("twitch:room")&&stream.hasSubscribersFor("kick:room"));
    CHECK(!stream.hasSubscribersFor("twitch:private"));
    stream.publish(row("allowed-twitch"),"twitch:room");
    stream.publish(row("allowed-kick"),"kick:room");
    stream.publish(row("private-row"),"twitch:private");
    CHECK(until([&]{multiWire+=multi.readAll();return multiWire.contains("allowed-kick");}));
    CHECK(multiWire.contains("allowed-twitch")&&!multiWire.contains("private-row"));
    CHECK(multiWire.contains("known-live"));
    const auto cursorPos=multiWire.lastIndexOf("id: ");
    CHECK(cursorPos>=0);
    const auto multiCursor=multiWire.mid(cursorPos+4,multiWire.indexOf('\n',cursorPos)-cursorPos-4);
    multi.disconnectFromHost();
    CHECK(until([&]{return !stream.hasSubscribers();}));
    CHECK(stream.hasDemandFor("twitch:room")&&stream.hasDemandFor("kick:room"));
    CHECK(!stream.hasDemandFor("twitch:private"));
    stream.publish(row("missed-twitch"),"twitch:room");
    stream.publish(row("missed-kick"),"kick:room");
    stream.publish(row("missed-private"),"twitch:private");
    auto resumeGrant=[&](QTcpSocket &socket,QByteArray &wire,QByteArray suffix){
        socket.connectToHost(QHostAddress::LocalHost,stream.port());
        if(!until([&]{return socket.state()==QAbstractSocket::ConnectedState;}))return false;
        socket.write("GET "+grant+suffix+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(stream.port())+
            "\r\nOrigin: https://myrqyry.github.io\r\nLast-Event-ID: "+multiCursor+"\r\n\r\n");
        return until([&]{wire+=socket.readAll();return wire.contains("text/event-stream");});
    };
    QTcpSocket resumedMulti;QByteArray resumedWire;
    CHECK(resumeGrant(resumedMulti,resumedWire,{}));
    CHECK(until([&]{resumedWire+=resumedMulti.readAll();return resumedWire.contains("missed-kick");}));
    CHECK(resumedWire.contains("missed-twitch")&&!resumedWire.contains("missed-private"));
    QTcpSocket narrowed;QByteArray narrowedWire;
    CHECK(resumeGrant(narrowed,narrowedWire,"&channel=twitch%3Aroom"));
    CHECK(until([&]{narrowedWire+=narrowed.readAll();return narrowedWire.contains("event: bridge-gap");}));
    CHECK(!narrowedWire.contains("missed-kick"));
    stream.stop();
    CHECK(stream.listen(0,"test-token"));stream.setDiscoveryChannels({"twitch:room"});
    CHECK(request(grant,"https://myrqyry.github.io").contains("403"));
    stream.stop();
    CHECK(stream.listen(0,"test-token"));
    const NamedGrant first{"11111111111111111111111111111111","Overlay A","twitch:room","https://myrqyry.github.io"};
    const NamedGrant second{"22222222222222222222222222222222","Overlay B","twitch:room","https://myrqyry.github.io"};
    const NamedGrant multiNamed{"33333333333333333333333333333333","Local","kick:room,twitch:room","portable"};
    stream.setNamedGrants({"twitch:room","kick:room"},{first,second,multiNamed});
    auto namedTarget=[](const QString &endpoint){
        QUrl url(endpoint);return url.path(QUrl::FullyEncoded).toUtf8()+"?"+url.query(QUrl::FullyEncoded).toUtf8();
    };
    const auto aLink=namedTarget(stream.namedGrantEndpoint(first.id)),bLink=namedTarget(stream.namedGrantEndpoint(second.id));
    CHECK(aLink!=bLink&&!aLink.contains("test-token"));
    CHECK(request(aLink+"&channel=kick%3Aroom","https://myrqyry.github.io").contains("403"));
    CHECK(request(aLink,"null").contains("403"));
    const auto localLink=namedTarget(stream.namedGrantEndpoint(multiNamed.id));
    CHECK(request(localLink,"http://absolute").contains("text/event-stream"));
    CHECK(request(localLink,"https://myrqyry.github.io").contains("403"));
    CHECK(request("/discover?channel=twitch%3Aroom","https://myrqyry.github.io").contains("403"));
    CHECK(until([&]{return !stream.hasSubscribers();}));
    stream.setReplayEnabled(true);
    auto connectNamed=[&](QTcpSocket &socket,QByteArray &wire,const QByteArray &link,QByteArray last={}){
        socket.connectToHost(QHostAddress::LocalHost,stream.port());
        if(!until([&]{return socket.state()==QAbstractSocket::ConnectedState;}))return false;
        socket.write("GET "+link+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(stream.port())+
            "\r\nOrigin: https://myrqyry.github.io\r\n"+(last.isEmpty()?QByteArray():"Last-Event-ID: "+last+"\r\n")+"\r\n");
        return until([&]{wire+=socket.readAll();return wire.contains("text/event-stream");});
    };
    QTcpSocket aClient,bClient;QByteArray aWire,bWire;
    CHECK(connectNamed(aClient,aWire,aLink));CHECK(connectNamed(bClient,bWire,bLink));
    stream.publish(row("named-before"),"twitch:room");
    CHECK(until([&]{aWire+=aClient.readAll();bWire+=bClient.readAll();return aWire.contains("named-before")&&bWire.contains("named-before");}));
    const auto namedPos=aWire.lastIndexOf("id: ");
    CHECK(namedPos>=0);
    const auto namedCursor=aWire.mid(namedPos+4,aWire.indexOf('\n',namedPos)-namedPos-4);
    QTcpSocket wrongGrant;QByteArray wrongWire;
    CHECK(connectNamed(wrongGrant,wrongWire,bLink,namedCursor));
    CHECK(until([&]{wrongWire+=wrongGrant.readAll();return wrongWire.contains("bridge-gap");}));
    stream.setNamedGrants({"twitch:room","kick:room"},{second,multiNamed});
    CHECK(until([&]{return aClient.state()==QAbstractSocket::UnconnectedState;}));
    CHECK(bClient.state()==QAbstractSocket::ConnectedState);
    CHECK(request(aLink,"https://myrqyry.github.io").contains("403"));
    stream.publish(row("named-after"),"twitch:room");
    CHECK(until([&]{bWire+=bClient.readAll();return bWire.contains("named-after");}));
    CHECK(!aClient.readAll().contains("named-after"));
    stream.stop();
    CHECK(stream.listen(0,"test-token"));
    stream.setNamedGrants({"twitch:room","kick:room"},{second,multiNamed});
    CHECK(request(aLink,"https://myrqyry.github.io").contains("403"));
    CHECK(request(bLink,"https://myrqyry.github.io").contains("text/event-stream"));
    stream.stop();
    std::cout<<"Loopback event stream: access control, event delivery, shutdown passed\n";
}
