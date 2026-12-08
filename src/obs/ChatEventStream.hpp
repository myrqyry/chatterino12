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

namespace chatterino::obschat {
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
                    clients_.remove(socket);socket->deleteLater();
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
    }
    ~ChatEventStream() override {stop();}
    bool listen(quint16 port,const QByteArray &token)
    {
        stop();
        if(token.isEmpty() || token.size()>128) return false;
        token_=token;
        if(!server_.listen(QHostAddress::LocalHost,port)) {token_.clear();return false;}
        heartbeat_.start();
        return true;
    }
    void stop()
    {
        heartbeat_.stop();server_.close();
        const auto clients=clients_.keys();
        clients_.clear();
        for(auto *socket:clients)
        {
            QObject::disconnect(socket,nullptr,this,nullptr);
            socket->abort();
            delete socket;
        }
        while(auto *socket=server_.nextPendingConnection()) delete socket;
        token_.clear();discoveryChannels_.clear();discoveryEnabled_=false;catalogEnabled_=false;
    }
    void setDiscoveryChannels(QSet<QString> channels,bool catalog=false){discoveryChannels_=std::move(channels);discoveryEnabled_=true;catalogEnabled_=catalog;}
    quint16 port() const {return server_.serverPort();}
    QHostAddress address() const {return server_.serverAddress();}
    bool listening() const {return server_.isListening();}
    void publish(const QByteArray &json,const QString &channel={})
    {
        if(json.size()>65536 || json.contains('\n') || json.contains('\r')) return;
        broadcast("data: "+json+"\n\n",channel);
    }
    // Observations are delivered ONLY to an explicitly scoped authenticated
    // client. Unscoped master-token streams never receive them.
    void publishAudience(const QString &channel,const QJsonObject &value)
    {
        if(channel.isEmpty())return;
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
        for(const auto &client:clients_)if(client.ready&&!client.channel.isEmpty())scopes.insert(client.channel);
        return scopes;
    }
private:
    struct Client {QByteArray headers;bool ready=false;QString channel;};
    QTcpServer server_;
    QTimer heartbeat_;
    QHash<QTcpSocket *,Client> clients_;
    QByteArray token_;
    QSet<QString> discoveryChannels_;
    bool discoveryEnabled_=false;
    bool catalogEnabled_=false;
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
        return origin.isEmpty() || origin=="null" ||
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
        QByteArray origin,host;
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
            if(name=="origin")
            {
                if(seenOrigin){reject(s,400);return;}
                seenOrigin=true;origin=value;
            }
            if((name=="content-length" && value!="0") || name=="transfer-encoding")
            {reject(s,400);return;}
        }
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
            if(!discoveryEnabled_||!discoveryOrigin(origin)||host!="127.0.0.1:"+QByteArray::number(port()))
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
            QString scope;bool portable=false;
            for(const auto &[key,value]:query){
                if(key=="channel"&&scope.isEmpty())scope=value;
                else if(key=="portable"&&!portable&&value=="1")portable=true;
                else{reject(s,403);return;}
            }
            if(!discoveryChannels_.contains(scope)){reject(s,403);return;}
            if(first[0]=="OPTIONS"){preflight(s,cors);return;}
            auto grant=scopedToken(scope,portable?QByteArray("portable"):origin);
            replyJson(s,cors,QJsonObject{{"service","chatterino7-v1"},{"version",1},
                {"channel",scope},{"endpoint",QString("http://127.0.0.1:%1/events?token=%2").arg(port()).arg(QString::fromLatin1(grant))},
                {"transport","sse"},{"readOnly",true}});
            return;
        }
        QString selected;
        QByteArray suppliedToken;
        bool hasToken=false,hasChannel=false;
        for(const auto &[key,value]:query)
        {
            if(key=="token" && !hasToken){hasToken=true;suppliedToken=value.toUtf8();}
            else if(key=="channel" && !hasChannel)
            {
                if(!canonicalScope(value)){reject(s,403);return;}
                selected=value;hasChannel=true;
            }
            else {reject(s,403);return;}
        }
        if(!url.isValid() || !url.isRelative() || !url.host().isEmpty() ||
           url.path()!="/events" || url.hasFragment() ||
           !hasToken || (!allowedOrigin(origin)&&!portableOrigin(origin)))
        {reject(s,403);return;}
        const bool scoped=hasChannel&&discoveryChannels_.contains(selected)&&
            (discoveryOrigin(origin)||portableOrigin(origin))&&suppliedToken==scopedToken(selected,portableOrigin(origin)?QByteArray("portable"):origin);
        if((suppliedToken!=token_||!allowedOrigin(origin))&&!scoped){reject(s,403);return;}
        if(first[0]=="OPTIONS")
        {
            preflight(s,cors);return;
        }
        it->ready=true;it->channel=selected;header.clear();
        s->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                 "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                 "Connection: close\r\n"+cors+"\r\n: chatterino7-v1\n\n");
    }
    void broadcast(const QByteArray &packet,const QString &channel={})
    {
        for(auto *s:clients_.keys())
        {
            const auto it=clients_.constFind(s);
            if(it==clients_.constEnd() || !it->ready)continue;
            if(!it->channel.isEmpty() && packet.startsWith("data:") && it->channel!=channel)continue;
            if(s->bytesToWrite()+packet.size()>256*1024){s->abort();continue;}
            s->write(packet);
        }
    }
};
} // namespace chatterino::obschat
