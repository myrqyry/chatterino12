// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatEvent.hpp"
#include "obs/RewardInput.hpp"
#include "util/BoostJsonWrap.hpp"

namespace chatterino::obschat {
// Map only documented fields already consumed by the native Kick handlers.
// No raw provider payload is forwarded.
inline QJsonObject kickEvent(const QString &channel,const QString &channelId,
                             std::string_view kind,BoostJsonObject p,qint64 now,bool includeRewardInput=false)
{
    auto str=[](BoostJsonValue v,qsizetype max=128){
        auto s=v.toQString();return s.size()<=max?s:QString{};
    };
    auto id=[&](BoostJsonValue v){
        auto s=str(v);if(!s.isEmpty())return s;
        auto n=v.toUint64();return n?QString::number(n):QString{};
    };
    auto actor=[&](QString name,QString userId={}){
        QJsonObject user;
        if(!name.isEmpty() && name.size()<=100){
            user={{"platform","kick"},{"username",name.toLower()},{"displayName",name}};
            if(!userId.isEmpty())user["id"]=userId;
        }
        return user;
    };
    QString type;
    QJsonObject data{{"source","kick-native"}},user;
    QString eventId;
    if(kind=="SubscriptionEvent"){
        user=actor(str(p["username"],100));
        auto months=p["months"].toInt64(-1);
        if(user.isEmpty()||months<0||months>10000)return {};
        type="subscription";data["months"]=static_cast<qint64>(months);
        data["subscriptionPhase"]=months>1?"resub":"start";
        const auto quote=str(p["custom_message"],240);
        if(!quote.isEmpty())data["quote"]=quote;
    }else if(kind=="GiftedSubscriptionsEvent"){
        user=actor(str(p["gifter_username"],100));
        const auto names=p["gifted_usernames"].toArray();
        if(user.isEmpty()||names.empty()||names.size()>10000)return {};
        QJsonArray recipients;
        for(auto v:names){auto name=str(v,100);if(name.isEmpty())return {};if(recipients.size()<256)recipients.append(name);}
        type="gift-subscription";data["subscriptionPhase"]="gift";
        data["count"]=static_cast<qint64>(names.size());data["giftedUsernames"]=recipients;
    }else if(kind=="KicksGifted"){
        user=actor(str(p["sender"]["username"],100),id(p["sender"]["id"]));
        auto amount=p["gift"]["amount"].toInt64(-1);
        eventId=id(p["gift_transaction_id"]);
        if(user.isEmpty()||eventId.isEmpty()||amount<=0||amount>9007199254740991LL)return {};
        type="donation";QJsonObject gift{{"amount",static_cast<qint64>(amount)}};
        for(auto key:{"name","type","tier"}){auto value=str(p["gift"][key],100);if(!value.isEmpty())gift[key]=value;}
        auto quote=str(p["message"],240);if(!quote.isEmpty())gift["quote"]=quote;
        data["kickGift"]=gift;
    }else if(kind=="RewardRedeemedEvent"){
        user=actor(str(p["username"],100),id(p["user_id"]));
        auto title=str(p["reward_title"],100);
        if(title.isEmpty())title=str(p["reward"]["title"],100);
        if(user.isEmpty()||title.isEmpty())return {};
        type="reward-redemption";eventId=id(p["redemption_id"]);
        QJsonObject reward{{"title",title}};
        auto rewardId=id(p["reward_id"]);if(rewardId.isEmpty())rewardId=id(p["reward"]["id"]);
        if(!rewardId.isEmpty())reward["id"]=rewardId;
        auto cost=p["reward"]["cost"].toInt64(-1);if(cost>=0&&cost<=9007199254740991LL)reward["cost"]=static_cast<qint64>(cost);
        data["reward"]=reward;if(!eventId.isEmpty())data["redemptionId"]=eventId;
        if(includeRewardInput&&p["user_input"].isString())applyRewardInput(data,str(p["user_input"],240),true);
    }else if(kind=="PinnedMessageCreatedEvent"){
        auto message=p["message"];auto messageId=id(message["id"]);
        auto name=str(message["sender"]["username"],100);
        auto body=str(message["content"],500);if(body.isEmpty())body=str(message["text"],500);
        if(messageId.isEmpty()||name.isEmpty()||body.isEmpty())return {};
        type="message-pin";data["messageId"]=messageId;data["text"]=body;data["username"]=name;
        auto by=str(p["pinnedBy"]["username"],100);if(!by.isEmpty())data["pinnedBy"]=by;
        auto duration=p["duration"].toInt64(-1);if(duration>0&&duration<=86400)data["expiresAtMs"]=now+duration*1000;
    }else if(kind=="PinnedMessageDeletedEvent"){
        type="message-unpin";auto messageId=id(p["message"]["id"]);if(!messageId.isEmpty())data["messageId"]=messageId;
    }else if(kind=="UserBannedEvent"){
        user=actor(str(p["user"]["username"],100),id(p["user"]["id"]));
        if(user.isEmpty())return {};
        auto expires=str(p["expires_at"]);
        // A timeout/ban must have explicit permanence or a valid expiry.
        if(p["permanent"].toBool())type="user-ban";
        else if((p["permanent"].toBool(false)==p["permanent"].toBool(true))||QDateTime::fromString(expires,Qt::ISODate).isValid()||p["duration"].toInt64()>0)type="user-timeout";
        else return {};
        if(QDateTime::fromString(expires,Qt::ISODate).isValid())data["expiresAt"]=expires;
    }else if(kind=="UserUnbannedEvent"){
        user=actor(str(p["user"]["username"],100),id(p["user"]["id"]));
        if(user.isEmpty())return {};
        type="system";data["kind"]="user-unbanned";
    }else if(kind=="StreamHostEvent"){
        user=actor(str(p["host_username"],100));
        if(user.isEmpty())return {};
        type="system";data["kind"]="host";
        auto viewers=p["number_viewers"].toInt64(-1);if(viewers>=0&&viewers<=9007199254740991LL)data["count"]=static_cast<qint64>(viewers);
    }else if(kind=="ChatroomUpdatedEvent"){
        type="room-state";data["kind"]="chat-settings";
        data["subsOnly"]=p["subscribers_mode"]["enabled"].toBool();
        data["emoteOnly"]=p["emotes_mode"]["enabled"].toBool();
        data["slowEnabled"]=p["slow_mode"]["enabled"].toBool();
        data["followersOnly"]=p["followers_mode"]["enabled"].toBool();
        if(data["slowEnabled"].toBool()){auto n=p["slow_mode"]["message_interval"].toInt64(-1);if(n>=0&&n<=86400)data["slow"]=static_cast<qint64>(n);}
        if(data["followersOnly"].toBool()){auto n=p["followers_mode"]["min_duration"].toInt64(-1);if(n>=0&&n<=100000)data["followersOnlyDuration"]=static_cast<qint64>(n);}
    }else return {};
    auto out=envelope("kick",channel,type,now);
    if(out.isEmpty())return {};
    if(!channelId.isEmpty())out["channelId"]=channelId;
    if(!eventId.isEmpty())out["id"]=eventId;
    if(!user.isEmpty())out["user"]=user;
    out["data"]=data;return out;
}
}
