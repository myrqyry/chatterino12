// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatEvent.hpp"
#include "obs/RewardInput.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/eventsub/SubscriptionRequest.hpp"

namespace chatterino::obschat {
inline QJsonObject twitchRewardEvent(const QString &channel,const QJsonObject &redemption,qint64 now,bool includeRewardInput=false)
{
    auto bounded=[](const QJsonObject &o,const QString &key,qsizetype max=128){
        auto s=o[key].toString();return s.size()<=max?s:QString{};
    };
    auto id=bounded(redemption,"id"),channelId=bounded(redemption,"channel_id");
    auto r=redemption["reward"].toObject(),u=redemption["user"].toObject();
    auto rewardId=bounded(r,"id"),title=bounded(r,"title",100);
    auto username=bounded(u,"login",100);
    if(id.isEmpty()||channelId.isEmpty()||username.isEmpty())return {};
    const auto kind=bounded(r,"reward_type",64);
    const bool bits=r["pricing_type"].toString()=="BITS";
    if(rewardId.isEmpty()&&!kind.isEmpty())rewardId=kind;
    if(title.isEmpty()){
        if(kind=="CELEBRATION")title="On-Screen Celebration";
        else if(kind=="SEND_ANIMATED_MESSAGE")title="Message Effects";
        else if(kind=="SEND_GIGANTIFIED_EMOTE")title="Gigantify an Emote";
    }
    if(rewardId.isEmpty()||title.isEmpty())return {};
    auto count=[](QJsonValue v)->std::optional<qint64>{
        if(!v.isDouble())return {};
        auto n=v.toInteger(-1);if(n<0||n>1000000000)return {};return n;
    };
    QJsonObject reward{{"id",rewardId},{"title",title}};
    if(!kind.isEmpty()){reward["type"]=kind;reward["kind"]=bits?"power-up":"automatic";}
    QJsonObject data{{"source","twitch-native-redemption"},{"redemptionId",id}};
    if(bits){
        auto cost=count(r["bits_cost"]);
        if(!cost||*cost==0)cost=count(r["default_bits_cost"]);
        if(!cost||*cost==0)return {};
        data["bits"]=*cost;
    }else{
        auto cost=count(r["cost"]);if(!cost)return {};reward["cost"]=*cost;
    }
    data["reward"]=reward;
    auto redeemed=QDateTime::fromString(bounded(redemption,"redeemed_at"),Qt::ISODate);
    if(redeemed.isValid()){data["redeemedAt"]=redeemed.toUTC().toString(Qt::ISODateWithMs);now=redeemed.toMSecsSinceEpoch();}
    auto status=bounded(redemption,"status",32);
    if(status=="unfulfilled"||status=="fulfilled"||status=="canceled")data["status"]=status;
    // Private by default; never export reward prompts or arbitrary raw fields.
    if(includeRewardInput)applyRewardInput(data,redemption["user_input"].toString(),true);
    auto out=envelope("twitch",channel,"reward-redemption",now);
    if(out.isEmpty())return {};
    QJsonObject user{{"platform","twitch"},{"username",username.toLower()}};
    if(auto s=bounded(u,"id");!s.isEmpty())user["id"]=s;
    if(auto s=bounded(u,"display_name",100);!s.isEmpty())user["displayName"]=s;
    out["user"]=user;out["id"]=id;out["channelId"]=channelId;out["data"]=data;
    return out;
}
// Official EventSub custom redemption payload. Normalize the explicit fields
// into the same evidence path as the existing native provider notification.
inline QJsonObject twitchEventSubRewardEvent(const QJsonObject &event,qint64 now,bool includeRewardInput=false)
{
    auto out=twitchRewardEvent(event["broadcaster_user_login"].toString(),
        QJsonObject{{"id",event["id"]},{"channel_id",event["broadcaster_user_id"]},
            {"redeemed_at",event["redeemed_at"]},{"status",event["status"]},{"reward",event["reward"]},
            {"user_input",includeRewardInput?event["user_input"]:QJsonValue{}},
            {"user",QJsonObject{{"id",event["user_id"]},{"login",event["user_login"]},
                                {"display_name",event["user_name"]}}}},now,includeRewardInput);
    if(!out.isEmpty()){
        auto data=out["data"].toObject();data["source"]="twitch-eventsub";out["data"]=data;
    }
    return out;
}
inline std::optional<eventsub::SubscriptionRequest> rewardSubscriptionRequest(
    bool enabled,const QString &accountId,const QString &channelId,const QString &channel)
{
    // This topic requires the broadcaster's authorization, not mod rights.
    if(!enabled||accountId.isEmpty()||accountId!=channelId||channelKey("twitch",channel).isEmpty())return {};
    return eventsub::SubscriptionRequest{
        .subscriptionType="channel.channel_points_custom_reward_redemption.add",
        .subscriptionVersion="1",.ownerTwitchUserID=accountId,
        .conditions={{"broadcaster_user_id",channelId}}};
}
inline QJsonObject twitchPinEvent(const QString &channel,const HelixPinnedChatMessage &pin,qint64 now)
{
    if(pin.messageID.isEmpty()||pin.messageID.size()>128||pin.messageID.startsWith("automod_")||
       pin.sender.login.isEmpty()||pin.sender.login.size()>100||pin.messageText.isEmpty()||pin.messageText.size()>500)return {};
    auto out=envelope("twitch",channel,"message-pin",now);
    if(out.isEmpty())return {};
    QJsonObject data{{"source","twitch-native-pin"},{"messageId",pin.messageID},
                     {"username",pin.sender.login},{"text",pin.messageText}};
    if(!pin.pinnedBy.login.isEmpty()&&pin.pinnedBy.login.size()<=100)data["pinnedBy"]=pin.pinnedBy.login;
    if(pin.endsAt&&pin.endsAt->isValid())data["expiresAtMs"]=pin.endsAt->toMSecsSinceEpoch();
    out["data"]=data;return out;
}
inline QJsonObject twitchUnpinEvent(const QString &channel,const QString &id,qint64 now)
{
    if(id.isEmpty()||id.size()>128||id.startsWith("automod_"))return {};
    auto out=envelope("twitch",channel,"message-unpin",now);
    if(!out.isEmpty())out["data"]=QJsonObject{{"source","twitch-native-pin"},{"messageId",id}};
    return out;
}
}
