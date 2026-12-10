// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatScope.hpp"
#include <QHash>
#include <QMessageAuthenticationCode>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QHostAddress>
#include <QSet>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <functional>
#include <deque>
#include <algorithm>
#include <QElapsedTimer>
#include <QUuid>

namespace chatterino::obschat {
struct NamedGrant {
    QString id,name,scope;
    QByteArray audience;
    bool operator==(const NamedGrant &) const = default;
};
// A read-only, loopback-only server-sent event stream. No external web
// server dependency and no access to the account, settings, or chat actions.
class ChatEventStream final : public QObject
{
public:
    explicit ChatEventStream(QObject *parent=nullptr):QObject(parent)
    {
        server_.setMaxPendingConnections(16);
        connect(&server_,&QTcpServer::newConnection,this,[this] {
            while(auto *socket=server_.nextPendingConnection())
            {
                if(clients_.size()>=16) {socket->abort();socket->deleteLater();continue;}
                socket->setReadBufferSize(8193);
                clients_.insert(socket,{});
                connect(socket,&QTcpSocket::disconnected,this,[this,socket] {
                    const auto client=clients_.value(socket);
                    const bool wasReady=client.ready;
                    clients_.remove(socket);socket->deleteLater();
                    if(wasReady&&replayEnabled_)
                    {
                        for(const auto &scope:client.channel.split(','))
                        {
                            if(recentScopes_.size()>=33&&!recentScopes_.contains(scope))
                            {
                                recentScopes_.remove(recentScopes_.key(*std::min_element(recentScopes_.begin(),recentScopes_.end())));
                                // An evicted scope may miss subsequent moderation.
                                resetReplay();
                            }
                            recentScopes_[scope]=clock_.elapsed()+15000;
                        }
                        if(!replayTimer_.isActive())replayTimer_.start();
                    }
                    if(wasReady)notifySubscribersChanged();
                });
                connect(socket,&QTcpSocket::readyRead,this,[this,socket]{read(socket);});
                QTimer::singleShot(5000,socket,[this,socket] {
                    if(clients_.contains(socket) && !clients_[socket].ready)
                        socket->abort();
                });
                if(socket->bytesAvailable()) read(socket);
            }
        });
        connect(&heartbeat_,&QTimer::timeout,this,[this] {broadcast(": heartbeat\n\n");});
        heartbeat_.setInterval(15000);
        clock_.start();
        replayTimer_.setInterval(1000);
        connect(&replayTimer_,&QTimer::timeout,this,[this]{
            pruneReplay();
            const auto now=clock_.elapsed();
            const auto expired=recentScopes_.removeIf([&](auto it){return it.value()<=now;});
            if(expired)notifySubscribersChanged();
            if(recentScopes_.isEmpty()&&replay_.empty())replayTimer_.stop();
        });
    }
    ~ChatEventStream() override {subscribersChanged={};stop();}
    bool listen(quint16 port,const QByteArray &token)
    {
        stop();
        if(token.isEmpty() || token.size()>128) return false;
        token_=token;
        if(!server_.listen(QHostAddress::LocalHost,port)) {token_.clear();return false;}
        return true;
    }
    void stop()
    {
        const bool hadSubscribers=hasSubscribers();
        heartbeat_.stop();replayTimer_.stop();server_.close();
        replayEnabled_=false;recentScopes_.clear();resetReplay();
        const auto clients=clients_.keys();
        clients_.clear();
        for(auto *socket:clients)
        {
            QObject::disconnect(socket,nullptr,this,nullptr);
            socket->abort();
            delete socket;
        }
        while(auto *socket=server_.nextPendingConnection()) delete socket;
        token_.clear();namedGrants_.clear();discoveryChannels_.clear();discoveryEnabled_=false;catalogEnabled_=false;
        if(hadSubscribers)notifySubscribersChanged();
    }
    void setDiscoveryChannels(QSet<QString> channels,bool catalog=false){discoveryChannels_=std::move(channels);discoveryEnabled_=true;catalogEnabled_=catalog;}
    QString discoveryGrantEndpoint(const QString &requested,const QByteArray &origin,bool portable=false) const
    {
        if(!listening()||!discoveryEnabled_||!discoveryOrigin(origin))return {};
        const bool multi=requested.contains(',');
        const auto scope=multi?canonicalGrant(requested):requested;
        if(scope.isEmpty()||(!multi&&(!validScope(scope)||!discoveryChannels_.contains(scope))))return {};
        const auto audience=portable?QByteArray("portable"):origin;
        const auto grant=multi?compositeToken(scope,audience):scopedToken(scope,audience);
        auto endpoint=QString("http://127.0.0.1:%1/events?token=%2").arg(port()).arg(QString::fromLatin1(grant));
        if(multi)endpoint+="&channels="+QString::fromLatin1(QUrl::toPercentEncoding(scope));
        return endpoint;
    }
    static QString validateNamedScope(const QString &requested,const QSet<QString> &shared)
    {
        auto scopes=requested.split(',');
        if(scopes.isEmpty()||scopes.size()>8)return {};
        QSet<QString> seen;
        for(const auto &scope:scopes)
        {
            if(!validScope(scope)||!shared.contains(scope)||seen.contains(scope))return {};
            seen.insert(scope);
        }
        scopes.sort();return scopes.join(',');
    }
    static bool validNamedGrant(const NamedGrant &grant,const QSet<QString> &shared)
    {
        static const QRegularExpression idPattern("^[a-f0-9]{32}$");
        return idPattern.match(grant.id).hasMatch()&&!grant.name.trimmed().isEmpty()&&grant.name.size()<=64&&
            !grant.name.contains(QRegularExpression("[\\x00-\\x1f\\x7f]"))&&
            (grant.audience=="portable"||discoveryOrigin(grant.audience))&&
            !grant.scope.isEmpty()&&validateNamedScope(grant.scope,shared)==grant.scope;
    }
    void setNamedGrants(const QSet<QString> &shared,const QList<NamedGrant> &grants)
    {
        QHash<QString,NamedGrant> next;
        for(const auto &grant:grants)
        {
            if(next.size()>=16)break;
            if(validNamedGrant(grant,shared)&&!next.contains(grant.id))next.insert(grant.id,grant);
        }
        const auto previous=std::move(namedGrants_);
        namedGrants_=std::move(next);
        bool disconnected=false;
        for(auto *socket:clients_.keys())
        {
            auto it=clients_.find(socket);
            if(it==clients_.end()||it->grantId.isEmpty())continue;
            if(namedGrants_.contains(it->grantId)&&previous.value(it->grantId)==namedGrants_.value(it->grantId))continue;
            // Suppress reconnect grace for a revoked connection.
            it->ready=false;socket->abort();disconnected=true;
        }
        if(disconnected)notifySubscribersChanged();
    }
    QString namedGrantEndpoint(const QString &id) const
    {
        if(!listening()||!namedGrants_.contains(id))return {};
        const auto grant=namedGrants_.value(id);
        auto endpoint=QString("http://127.0.0.1:%1/events?token=%2").arg(port()).arg(QString::fromLatin1(namedToken(grant)));
        if(grant.scope.contains(','))endpoint+="&channels="+QString::fromLatin1(QUrl::toPercentEncoding(grant.scope));
        return endpoint;
    }
    quint16 port() const {return server_.serverPort();}
    QHostAddress address() const {return server_.serverAddress();}
    bool listening() const {return server_.isListening();}
    // Only authenticated GET /events connections count as subscribers.
    bool hasSubscribers() const
    {
        for(const auto &client:clients_)if(client.ready)return true;
        return false;
    }
    bool hasSubscribersFor(const QString &channel) const
    {
        for(const auto &client:clients_)
            if(client.ready&&includesScope(client.channel,channel))return true;
        return false;
    }
    void setReplayEnabled(bool enabled)
    {
        replayEnabled_=enabled;
        if(!enabled){recentScopes_.clear();replayTimer_.stop();resetReplay();}
    }
    bool hasDemandFor(const QString &scope) const
    {
        if(hasSubscribersFor(scope))return true;
        if(!replayEnabled_)return false;
        const auto now=clock_.elapsed();
        return recentScopes_.value(QString(),-1)>now||recentScopes_.value(scope,-1)>now;
    }
    void resetReplay()
    {
        replay_.clear();replayBytes_=0;replaySequence_=0;replayFloor_=0;
        epoch_=QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    }
    template<class Predicate> void purgeReplay(const QString &scope,Predicate predicate)
    {
        std::erase_if(replay_,[&](const auto &row){
            if(row.scope!=scope||!predicate(QJsonDocument::fromJson(row.json).object()))return false;
            replayBytes_-=row.json.size();return true;
        });
    }
    std::function<void()> subscribersChanged;
    // Snapshot delivery is separate from live events and replay cursors.
    std::function<QJsonArray(const QString &)> stateSnapshot;
    void publishState(const QJsonObject &event,const QString &scope)
    {
        const auto packet=stateFrame(event);
        if(packet.isEmpty())return;
        for(auto *socket:clients_.keys())
        {
            const auto it=clients_.constFind(socket);
            if(it==clients_.constEnd()||!it->ready||!includesScope(it->channel,scope))continue;
            writeBounded(socket,packet);
        }
    }
    void publish(const QByteArray &json,const QString &channel={})
    {
        if(!hasDemandFor(channel))return;
        if(json.size()>65536 || json.contains('\n') || json.contains('\r')) return;
        if(!replayEnabled_){broadcast("data: "+json+"\n\n",channel);return;}
        const auto seq=++replaySequence_,now=clock_.elapsed();
        const auto event=QJsonDocument::fromJson(json).object();
        const auto type=event["type"].toString(),kind=event["data"].toObject()["kind"].toString();
        // Retain only ordinary chat and removal controls. Never refire
        // subscriptions, cheers, rewards or other alert side effects.
        if(type=="message"||type=="message-delete"||type=="user-timeout"||type=="user-ban"||
            (type=="system"&&(kind=="chat-clear"||kind=="chat-clear-user"||kind=="overlay-clear")))
        {
            replay_.push_back({seq,now,channel,json,type=="message"});replayBytes_+=json.size();
            pruneReplay();
            if(!replayTimer_.isActive())replayTimer_.start();
        }
        for(auto *socket:clients_.keys())
        {
            const auto it=clients_.constFind(socket);
            if(it==clients_.constEnd()||!it->ready||!includesScope(it->channel,channel))continue;
            const auto packet=frame(json,seq,now,it->channel,false,it->grantId);
            if(socket->bytesToWrite()+packet.size()>256*1024)socket->abort();
            else socket->write(packet);
        }
    }
    // Observations are delivered ONLY to an explicitly scoped authenticated
    // client. Unscoped master-token streams never receive them.
    std::function<bool(const QString &)> audienceAllowed;
    void publishAudience(const QString &channel,const QJsonObject &value)
    {
        if(channel.isEmpty()||!audienceAllowed||!audienceAllowed(channel))return;
        const auto json=QJsonDocument(value).toJson(QJsonDocument::Compact);
        if(json.size()>1024)return;
        const auto packet="event: synapse-audience-v1\ndata: "+json+"\n\n";
        for(auto *s:clients_.keys())
        {
            const auto it=clients_.constFind(s);
            if(it==clients_.constEnd()||!it->ready||it->channel!=channel)continue;
            if(s->bytesToWrite()+packet.size()>256*1024){s->abort();continue;}
            s->write(packet);
        }
    }
    QSet<QString> audienceScopes() const
    {
        QSet<QString> scopes;
        for(const auto &client:clients_)
            if(client.ready&&!client.channel.isEmpty()&&!client.channel.contains(',')&&
                audienceAllowed&&audienceAllowed(client.channel))scopes.insert(client.channel);
        return scopes;
    }
private:
    static bool includesScope(const QString &selection,const QString &channel)
    {
        return selection.isEmpty()||selection==channel||selection.split(',').contains(channel);
    }
    static bool validScope(const QString &value)
    {
        return canonicalScope(value);
    }
    // Exact canonical set, at most eight rooms, no duplicate or empty entry.
    QString canonicalGrant(const QString &value) const
    {
        auto scopes=value.split(',');
        if(scopes.size()<2||scopes.size()>8)return {};
        QSet<QString> seen;
        for(const auto &scope:scopes)
        {
            if(!validScope(scope)||seen.contains(scope)||!discoveryChannels_.contains(scope))return {};
            seen.insert(scope);
        }
        scopes.sort();return scopes.join(',');
    }
    QByteArray namedToken(const NamedGrant &grant) const
    {
        return QMessageAuthenticationCode::hash("overlay-kit-named-v1:"+grant.id.toUtf8()+":"+grant.audience+":"+grant.scope.toUtf8(),
            token_,QCryptographicHash::Sha256).toHex();
    }
    QByteArray compositeToken(const QString &scope,const QByteArray &origin) const
    {
        return QMessageAuthenticationCode::hash("overlay-kit-composite-v1:"+origin+":"+scope.toUtf8(),
            token_,QCryptographicHash::Sha256).toHex();
    }
    static bool equalToken(const QByteArray &a,const QByteArray &b)
    {
        if(a.size()!=b.size())return false;
        unsigned char diff=0;
        for(qsizetype i=0;i<a.size();++i)diff|=static_cast<unsigned char>(a[i]^b[i]);
        return diff==0;
    }
    static QByteArray stateFrame(const QJsonObject &event)
    {
        const auto json=QJsonDocument(event).toJson(QJsonDocument::Compact);
        if(event.isEmpty()||json.size()>4096)return {};
        return "event: bridge-state\ndata: "+json+"\n\n";
    }
    static bool writeBounded(QTcpSocket *socket,const QByteArray &packet)
    {
        if(socket->bytesToWrite()+packet.size()>256*1024){socket->abort();return false;}
        socket->write(packet);return true;
    }
    struct Client {QByteArray headers;bool ready=false;QString channel,grantId;};
    QTcpServer server_;
    QTimer heartbeat_;
    QTimer replayTimer_;
    QElapsedTimer clock_;
    bool replayEnabled_=false;
    QByteArray epoch_;
    qint64 replaySequence_=0,replayFloor_=0;
    qsizetype replayBytes_=0;
    QHash<QString,qint64> recentScopes_;
    struct ReplayRow {qint64 sequence,at;QString scope;QByteArray json;bool chat;};
    std::deque<ReplayRow> replay_;
    void pruneReplay()
    {
        while(!replay_.empty()&&(replay_.size()>128||replayBytes_>192*1024||
               clock_.elapsed()-replay_.front().at>15000))
        {
            replayFloor_=qMax(replayFloor_,replay_.front().sequence);
            replayBytes_-=replay_.front().json.size();replay_.pop_front();
        }
    }
    QByteArray cursor(qint64 sequence,qint64 at,const QString &scope,const QString &grantId={}) const
    {
        const auto prefix=epoch_+":"+QByteArray::number(sequence)+":"+QByteArray::number(at);
        return prefix+":"+QMessageAuthenticationCode::hash(prefix+":"+scope.toUtf8()+":"+grantId.toUtf8(),token_,QCryptographicHash::Sha256).toHex();
    }
    QByteArray frame(const QByteArray &json,qint64 sequence,qint64 at,const QString &scope,bool replayChat=false,const QString &grantId={}) const
    {
        // Old consumers ignore the named recovery event instead of treating
        // recovered chat as new commands. Removal controls retain normal data.
        return "id: "+cursor(sequence,at,scope,grantId)+(replayChat?"\nevent: bridge-replay":"")+"\ndata: "+json+"\n\n";
    }
    void resume(QTcpSocket *socket,const QString &scope,const QByteArray &last,const QString &grantId)
    {
        pruneReplay();
        const auto parts=last.split(':');
        bool seqOk=false,timeOk=false;
        const auto sequence=parts.value(1).toLongLong(&seqOk),at=parts.value(2).toLongLong(&timeOk);
        if(parts.size()!=4||!seqOk||!timeOk||sequence<replayFloor_||sequence>replaySequence_||
            at<0||at>clock_.elapsed()||clock_.elapsed()-at>15000||!equalToken(last,cursor(sequence,at,scope,grantId)))
        {
            socket->write("id:\nevent: bridge-gap\ndata: {}\n\n");return;
        }
        QByteArray packets;
        for(const auto &row:replay_)
            if(row.sequence>sequence&&includesScope(scope,row.scope))
                packets+=frame(row.json,row.sequence,row.at,scope,row.chat,grantId);
        // A resumed backlog must fit the existing socket write budget.
        if(socket->bytesToWrite()+packets.size()>256*1024)
            socket->write("id:\nevent: bridge-gap\ndata: {}\n\n");
        else socket->write(packets);
    }
    QHash<QTcpSocket *,Client> clients_;
    QByteArray token_;
    QHash<QString,NamedGrant> namedGrants_;
    QSet<QString> discoveryChannels_;
    bool discoveryEnabled_=false;
    bool catalogEnabled_=false;
    void notifySubscribersChanged()
    {
        if(hasSubscribers())
        {
            if(!heartbeat_.isActive())heartbeat_.start();
        }
        else heartbeat_.stop();
        if(subscribersChanged)subscribersChanged();
    }
    static bool discoveryOrigin(const QByteArray &origin)
    {
        return origin=="https://myrqyry.github.io" ||
               origin=="http://127.0.0.1:5219" || origin=="http://localhost:5219";
    }
    static bool portableOrigin(const QByteArray &origin)
    {
        // OBS CEF serves Local File sources under its virtual http://absolute
        // origin. Normal Chromium file:// pages use an opaque null origin.
        return origin=="null"||origin=="http://absolute";
    }
    QByteArray scopedToken(const QString &scope,const QByteArray &origin) const
    {
        return QMessageAuthenticationCode::hash("overlay-kit-discovery-v1:"+origin+":"+scope.toUtf8(),
            token_,QCryptographicHash::Sha256).toHex();
    }
    static void preflight(QTcpSocket *s,const QByteArray &cors)
    {
        s->write("HTTP/1.1 204 No Content\r\n"+cors+
            "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
            "Access-Control-Allow-Headers: Last-Event-ID\r\n"
            "Access-Control-Allow-Private-Network: true\r\n"
            "Content-Length: 0\r\nConnection: close\r\n\r\n");
        s->disconnectFromHost();
    }

    static void replyJson(QTcpSocket *s,const QByteArray &cors,const QJsonObject &value)
    {
        auto body=QJsonDocument(value).toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"+
            cors+"Content-Length: "+QByteArray::number(body.size())+"\r\nConnection: close\r\n\r\n"+body);
        s->disconnectFromHost();
    }
    static bool allowedOrigin(const QByteArray &origin)
    {
        // Explicitly trust only the local Overlay Kit editor, portable
        // local files (opaque origin), and the project's static Pages site.
        return origin.isEmpty() ||
            origin=="http://127.0.0.1:5219" || origin=="http://localhost:5219" ||
            origin=="https://myrqyry.github.io";
    }
    static void reject(QTcpSocket *s,int status)
    {
        s->write(status==403?"HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n":
                              "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
        s->disconnectFromHost();
    }
    void read(QTcpSocket *s)
    {
        auto it=clients_.find(s);
        if(it==clients_.end())return;
        if(it->ready){s->abort();return;}
        it->headers+=s->readAll();
        auto &header=it->headers;
        if(header.size()>8192){reject(s,400);return;}
        const auto end=header.indexOf("\r\n\r\n");
        if(end<0)return;
        if(end+4!=header.size()){reject(s,400);return;}
        const auto lines=header.left(end).split('\n');
        const auto first=lines.value(0).trimmed().split(' ');
        if(first.size()!=3 || first[2]!="HTTP/1.1" ||
            (first[0]!="GET" && first[0]!="OPTIONS"))
        {reject(s,400);return;}
        QByteArray origin,host,lastEventId;
        bool seenLastEventId=false;
        bool seenHost=false;
        bool seenOrigin=false;
        for(qsizetype i=1;i<lines.size();++i)
        {
            const auto line=lines[i].trimmed();
            const auto colon=line.indexOf(':');
            if(colon<=0){reject(s,400);return;}
            const auto name=line.left(colon).toLower();
            const auto value=line.mid(colon+1).trimmed();
            if(name=="host"){
                if(seenHost){reject(s,400);return;}
                seenHost=true;host=value;
            }
            if(name=="last-event-id")
            {
                if(seenLastEventId||value.size()>160){reject(s,400);return;}
                seenLastEventId=true;lastEventId=value;
            }
            if(name=="origin")
            {
                if(seenOrigin){reject(s,400);return;}
                seenOrigin=true;origin=value;
            }
            if((name=="content-length" && value!="0") || name=="transfer-encoding")
            {reject(s,400);return;}
        }
        // Require the actual loopback authority on every endpoint, including
        // preflights. A DNS-rebound hostname must not reach an authenticated stream.
        const auto portSuffix=":"+QByteArray::number(port());
        const auto loopbackHost="127.0.0.1"+portSuffix;
        if(!seenHost || (host!=loopbackHost && host.toLower()!="localhost"+portSuffix))
        {reject(s,403);return;}
        const auto url=QUrl::fromEncoded(first[1],QUrl::StrictMode);
        const auto query=QUrlQuery(url).queryItems(QUrl::FullyDecoded);
        if(!url.isValid()||!url.isRelative()||!url.host().isEmpty()||url.hasFragment()||(!allowedOrigin(origin)&&!portableOrigin(origin)))
        {reject(s,403);return;}
        QByteArray cors;
        if(seenOrigin)cors="Access-Control-Allow-Origin: "+origin+"\r\nVary: Origin\r\n";
        if(url.path()=="/discover")
        {
            // Discovery is opt-in. A separate consent permits listing only
            // explicitly shared rooms, never accounts or unshared channels.
            if(!discoveryEnabled_||!discoveryOrigin(origin)||host!=loopbackHost)
            {reject(s,403);return;}
            if(query.isEmpty())
            {
                if(first[0]=="OPTIONS"){preflight(s,cors);return;}
                QJsonArray channels,publicChannels;
                if(catalogEnabled_)
                {
                    auto sorted=QStringList(discoveryChannels_.values());sorted.sort();
                    for(const auto &channel:sorted)
                        if(channel.startsWith("twitch:")||channel.startsWith("kick:"))channels.append(channel);
                        else if(canonicalScope(channel))publicChannels.append(channel);
                }
                replyJson(s,cors,QJsonObject{{"service","chatterino7-v1"},{"version",1},
                    {"transport","sse"},{"readOnly",true},{"channels",channels},{"publicChannels",publicChannels},{"catalogEnabled",catalogEnabled_}});
                return;
            }
            QString scope;bool portable=false,hasScope=false,multi=false;
            for(const auto &[key,value]:query){
                if((key=="channel"||key=="channels")&&!hasScope)
                {hasScope=true;multi=key=="channels";scope=value;}
                else if(key=="portable"&&!portable&&value=="1")portable=true;
                else{reject(s,403);return;}
            }
            if(multi)scope=canonicalGrant(scope);
            if(scope.isEmpty()||(!multi&&!discoveryChannels_.contains(scope))){reject(s,403);return;}
            if(first[0]=="OPTIONS"){preflight(s,cors);return;}
            const auto endpoint=discoveryGrantEndpoint(scope,origin,portable);
            if(endpoint.isEmpty()){reject(s,403);return;}
            QJsonObject response{{"service","chatterino7-v1"},{"version",1},
                {"endpoint",endpoint},{"transport","sse"},{"readOnly",true}};
            if(multi)
            {
                QJsonArray channels;
                for(const auto &room:scope.split(','))channels.append(room);
                response["channels"]=channels;

            }
            else response["channel"]=scope;
            replyJson(s,cors,response);
            return;
        }
        QString selected,grantScope;
        QByteArray suppliedToken;
        bool hasToken=false,hasChannel=false,hasGrant=false;
        for(const auto &[key,value]:query)
        {
            if(key=="token" && !hasToken){hasToken=true;suppliedToken=value.toUtf8();}
            else if(key=="channel" && !hasChannel)
            {
                if(!canonicalScope(value)){reject(s,403);return;}
                selected=value;hasChannel=true;
            }
            else if(key=="channels"&&!hasGrant)
            {
                hasGrant=true;
                auto scopes=value.split(',');
                QSet<QString> unique;
                if(scopes.size()<2||scopes.size()>8){reject(s,403);return;}
                for(const auto &scope:scopes)
                {
                    if(!validScope(scope)||unique.contains(scope)){reject(s,403);return;}
                    unique.insert(scope);
                }
                scopes.sort();grantScope=scopes.join(',');
                if(grantScope.isEmpty()){reject(s,403);return;}
            }
            else {reject(s,403);return;}
        }
        if(!url.isValid() || !url.isRelative() || !url.host().isEmpty() ||
           url.path()!="/events" || url.hasFragment() ||
           !hasToken || (!allowedOrigin(origin)&&!portableOrigin(origin)))
        {reject(s,403);return;}
        const auto audience=portableOrigin(origin)?QByteArray("portable"):origin;
        const bool trustedAudience=discoveryOrigin(origin)||portableOrigin(origin);
        QString namedId;
        if(trustedAudience)
        {
            for(const auto &grant:namedGrants_)
                if(grant.audience==audience&&equalToken(suppliedToken,namedToken(grant)))namedId=grant.id;
        }
        if(!namedId.isEmpty())
        {
            const auto grant=namedGrants_.value(namedId);
            if((grant.scope.contains(',')?(!hasGrant||grantScope!=grant.scope):hasGrant)||
               (hasChannel&&!includesScope(grant.scope,selected))){reject(s,403);return;}
            if(!hasChannel)selected=grant.scope;
        }
        else if(hasGrant)
        {
            if(!discoveryEnabled_||canonicalGrant(grantScope)!=grantScope||!trustedAudience||!equalToken(suppliedToken,compositeToken(grantScope,audience))||
                (hasChannel&&!includesScope(grantScope,selected))){reject(s,403);return;}
            if(!hasChannel)selected=grantScope;
        }
        else
        {
            const bool scoped=hasChannel&&discoveryChannels_.contains(selected)&&trustedAudience&&
                equalToken(suppliedToken,scopedToken(selected,audience));
            if((!equalToken(suppliedToken,token_)||!allowedOrigin(origin))&&!scoped){reject(s,403);return;}
        }
        if(first[0]=="OPTIONS")
        {
            preflight(s,cors);return;
        }
        it->ready=true;it->channel=selected;it->grantId=namedId;header.clear();
        s->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                 "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                 "Connection: close\r\n"+cors+"\r\n: chatterino7-v1\n\n");
        if(!lastEventId.isEmpty())
        {
            if(replayEnabled_)resume(s,selected,lastEventId,namedId);
            else s->write("id:\nevent: bridge-gap\ndata: {}\n\n");
        }
        if(replayEnabled_)for(const auto &scope:selected.split(','))recentScopes_.remove(scope);
        if(stateSnapshot)
        {
            for(const auto &scope:selected.split(','))
            {
                for(const auto &row:stateSnapshot(scope))
                {
                    const auto packet=stateFrame(row.toObject());
                    if(!packet.isEmpty()&&!writeBounded(s,packet))return;
                }
            }
        }
        notifySubscribersChanged();
    }
    void broadcast(const QByteArray &packet,const QString &channel={})
    {
        for(auto *s:clients_.keys())
        {
            const auto it=clients_.constFind(s);
            if(it==clients_.constEnd() || !it->ready)continue;
            if(packet.startsWith("data:")&&!includesScope(it->channel,channel))continue;
            if(s->bytesToWrite()+packet.size()>256*1024){s->abort();continue;}
            s->write(packet);
        }
    }
};
} // namespace chatterino::obschat
