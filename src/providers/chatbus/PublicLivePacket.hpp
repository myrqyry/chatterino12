// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace chatterino::publiclive {
inline QString normalizeRoom(QString name)
{
    name=name.trimmed();
    if(name.contains("://")){
        const QUrl url(name,QUrl::StrictMode);
        if(!url.isValid()||url.scheme()!="https"||(url.host()!="www.tiktok.com"&&url.host()!="tiktok.com")||
           !url.userInfo().isEmpty()||url.port()!=-1)return {};
        const auto match=QRegularExpression("^/@([a-zA-Z0-9._]{1,24})(?:/live)?/?$").match(url.path());
        if(!match.hasMatch())return {};
        name=match.captured(1);
    }
    if(name.startsWith('@'))name.remove(0,1);
    name=name.toLower();
    return QRegularExpression("^[a-z0-9._]{1,24}$").match(name).hasMatch()?name:QString{};
}
inline QString normalizeYouTubeRoom(QString room)
{
    room=room.trimmed();
    if(room.contains("://")){
        const QUrl url(room,QUrl::StrictMode);
        if(!url.isValid()||url.scheme()!="https"||!url.userInfo().isEmpty()||url.port()!=-1)return {};
        const auto path=url.path(),host=url.host();
        if(host=="youtu.be"){
            room=QRegularExpression("^/([a-zA-Z0-9_-]{11})/?$").match(path).captured(1);
        }else if(host=="youtube.com"||host=="www.youtube.com"||host=="m.youtube.com"){
            if(path=="/watch"){
                const auto values=QUrlQuery(url).allQueryItemValues("v");
                room=values.size()==1?values[0]:QString{};
            }else{
                if(path.startsWith("/channel/"))
                    room=QRegularExpression("^/channel/(UC[a-zA-Z0-9_-]{22})(?:/live)?/?$").match(path).captured(1);
                else
                    room=QRegularExpression("^/(?:live/)?([a-zA-Z0-9_-]+)/?$").match(path).captured(1);
                if(room.isEmpty())room=QRegularExpression("^/(@[a-zA-Z0-9._-]{3,30})(?:/live)?/?$").match(path).captured(1);
            }
        }else return {};
    }
    if(QRegularExpression("^@[a-zA-Z0-9._-]{3,30}$").match(room).hasMatch())return room.toLower();
    if(QRegularExpression("^(UC[a-zA-Z0-9_-]{22}|[a-zA-Z0-9_-]{11})$").match(room).hasMatch())return room;
    return {};
}
inline QString youtubeRoomUrl(const QString &room)
{
    if(room.startsWith('@'))return "https://www.youtube.com/"+room+"/live";
    if(room.size()==24&&room.startsWith("UC"))return "https://www.youtube.com/channel/"+room+"/live";
    return "https://www.youtube.com/watch?v="+room;
}
enum class PacketKind {Invalid,State,Event,Error};
struct Packet {PacketKind kind=PacketKind::Invalid;QString text;QJsonObject event;};
inline Packet parsePacket(const QByteArray &line,const QString &room,const QString &platform="tiktok")
{
    if(line.size()>262144)return {};
    QJsonParseError error;
    const auto data=QJsonDocument::fromJson(line,&error).object();
    if(error.error!=QJsonParseError::NoError)return {};
    const auto type=data["type"].toString();
    if(type=="state"){
        const auto state=data["state"].toString();
        if(QStringList{"connecting","connected","disconnected","error","idle","reconnecting"}.contains(state))return {PacketKind::State,state,{}};
    }
    if(type=="error")return {PacketKind::Error,data["message"].toString().left(200),{}};
    if(type=="event"){
        const auto event=data["event"].toObject();
        if(event["platform"].toString()==platform&&event["channelName"].toString()==room&&event["origin"].toString()=="live"&&!event["type"].toString().isEmpty())return {PacketKind::Event,{},event};
    }
    return {};
}
} // namespace chatterino::publiclive
