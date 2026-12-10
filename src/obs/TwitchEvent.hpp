// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatEvent.hpp"
#include "obs/SharedChat.hpp"
#include <IrcMessage>

namespace chatterino::obschat {
inline QJsonObject twitchIrcEvent(const QString &channel,Communi::IrcMessage &irc,qint64 now,bool includeSharedChat=false,const QString &sourceName={})
{
    const auto tags=irc.tags();
    auto tag=[&](const QString &key,qsizetype limit=128){
        auto s=tags.getOrEmpty(key);return s.size()<=limit?s:QString{};
    };
    auto number=[&](const QString &key,qint64 min=0,qint64 max=1000000000)->std::optional<qint64>{
        bool ok=false;auto n=tag(key).toLongLong(&ok);
        if(!ok||n<min||n>max)return std::nullopt;
        return n;
    };
    QString type,username,userId,displayName;
    QJsonObject data{{"source","twitch-irc"}};
    SharedChatAttribution attribution;
    auto command=irc.command();
    if(command=="USERNOTICE"){
        auto notice=tag("msg-id");
        const bool wrapper=notice=="sharedchatnotice";
        attribution=sharedChatAttribution(tag("room-id"),tag("source-room-id"),tags.has("source-room-id"),wrapper);
        if(attribution.mirrored)
        {
            if(!includeSharedChat||!attribution.valid())return {};
            attribution.sourceName=sourceName;
            if(wrapper)notice=tag("source-msg-id");
        }
        if(tag("id").isEmpty())return {};
        username=tag("login",100);userId=tag("user-id");displayName=tag("display-name",100);
        data["kind"]="chat-notification";data["noticeType"]=notice;
        if(notice=="sub"||notice=="resub"||notice=="anonsub"){
            type="subscription";data["subscriptionPhase"]=notice=="resub"?"resub":"start";
            if(auto n=number("msg-param-cumulative-months"))data["months"]=*n;
            else if(notice=="sub")data["months"]=1;
            if(auto n=number("msg-param-streak-months"))data["streakMonths"]=*n;
            if(notice=="anonsub")data["anonymous"]=true;
        }else if(notice=="subgift"||notice=="anonsubgift"||notice=="submysterygift"||notice=="anonsubmysterygift"){
            // Community gift aggregate owns the alert, not each recipient.
            if(!tag("msg-param-community-gift-id").isEmpty())return {};
            type="gift-subscription";data["subscriptionPhase"]="gift";
            if(notice.endsWith("mysterygift")){
                auto count=number("msg-param-mass-gift-count",1,10000);if(!count)return {};
                data["count"]=*count;
            }else data["count"]=1;
            if(notice.startsWith("anon"))data["anonymous"]=true;
            auto recipient=tag("msg-param-recipient-user-name",100);
            if(!recipient.isEmpty())data["recipientUsername"]=recipient;
        }else if(notice=="raid"){
            type="raid";username=tag("msg-param-login",100);displayName=tag("msg-param-displayName",100);
            userId.clear();
            auto count=number("msg-param-viewerCount",0);if(!count)return {};
            data["count"]=*count;data["viewers"]=*count;
        }else return {};
        auto tier=tag("msg-param-sub-plan",32);
        if(!tier.isEmpty()&&type!="raid")data["sub_tier"]=tier;
        if(username.isEmpty()&&!data["anonymous"].toBool())return {};
    }else if(command=="CLEARCHAT"){
        username=irc.parameter(1);userId=tag("target-user-id");
        if(username.isEmpty())return {}; // generic channel clear already handled
        if(tags.has("ban-duration")){
            auto duration=number("ban-duration",1);if(!duration)return {};
            type="user-timeout";data["durationSeconds"]=*duration;
        }else type="user-ban";
        data["kind"]="chat-clear-user";
    }else if(command=="ROOMSTATE"){
        type="room-state";data["kind"]="chat-settings";
        for(const auto &[key,field]:std::initializer_list<std::pair<QString,QString>>{
            {"emote-only","emoteOnly"},{"subs-only","subsOnly"},{"r9k","uniqueChat"}}){
            auto s=tag(key);if(s=="0"||s=="1")data[field]=s=="1";
        }
        if(auto n=number("slow"))data["slow"]=*n;
        if(auto n=number("followers-only",-1)){data["followersOnly"]=*n>=0;if(*n>=0)data["followersOnlyDuration"]=*n;}
        if(data.size()==2)return {};
    }else return {};
    auto out=envelope("twitch",channel,type,now);
    if(out.isEmpty())return {};
    if(auto id=tag("id");!id.isEmpty())out["id"]=id;
    if(auto id=tag("room-id");!id.isEmpty())out["channelId"]=id;
    if(data["anonymous"].toBool()){username.clear();userId.clear();displayName.clear();}
    if(!username.isEmpty()){
        if(username.size()>100)return {};
        QJsonObject user{{"platform","twitch"},{"username",username.toLower()}};
        if(!userId.isEmpty())user["id"]=userId;
        if(!displayName.isEmpty())user["displayName"]=displayName;
        out["user"]=user;
    }
    out["data"]=data;if(attribution.mirrored)attribution.attach(out);return out;
}
inline QJsonObject streamTransition(const QString &platform,const QString &channel,bool live,
                                    const QString &streamId,const QString &title,
                                    const QDateTime &started,qint64 now)
{
    auto out=envelope(platform,channel,live?"stream-online":"stream-offline",now);
    if(out.isEmpty())return {};
    QJsonObject data{{"source","chatterino-stream-poll"}};
    if(live){
        if(!streamId.isEmpty())data["streamId"]=streamId.left(128);
        if(!title.isEmpty())data["title"]=title.left(200);
        if(started.isValid())data["startedAt"]=started.toUTC().toString(Qt::ISODateWithMs);
    }
    out["data"]=data;return out;
}
}
