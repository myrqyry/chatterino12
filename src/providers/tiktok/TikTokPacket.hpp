// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

namespace chatterino::tiktok {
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
enum class PacketKind {Invalid,State,Event,Error};
struct Packet {PacketKind kind=PacketKind::Invalid;QString text;QJsonObject event;};
inline Packet parsePacket(const QByteArray &line,const QString &room)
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
        if(event["platform"].toString()=="tiktok"&&event["channelName"].toString()==room&&event["origin"].toString()=="live"&&!event["type"].toString().isEmpty())return {PacketKind::Event,{},event};
    }
    return {};
}
} // namespace chatterino::tiktok
