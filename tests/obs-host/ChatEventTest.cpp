// SPDX-License-Identifier: GPL-3.0-or-later
#include "obs/ChatEvent.hpp"
#include "obs/KickEvent.hpp"
#include "obs/TwitchEvent.hpp"
#include "obs/TwitchRewards.hpp"
#include "obs/NamePaint.hpp"
#include "providers/ffz/FfzEmotes.hpp"
#include <QJsonDocument>
#include <IrcMessage>
#include "providers/twitch/TwitchBadge.hpp"
#include <boost/json/parse.hpp>
#include "messages/Message.hpp"
#include "messages/Emote.hpp"
#include "messages/MessageElement.hpp"
#include "messages/Image.hpp"
#include <QCoreApplication>
#include <QJsonArray>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
using namespace chatterino;
using namespace chatterino::obschat;
int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    Message m;
    m.id="id-1"; m.loginName="viewer"; m.displayName="Viewer"; m.userID="42";
    m.messageText="hello Kappa wide"; m.timestamp=QDateTime::fromMSecsSinceEpoch(1000);
    auto base=std::make_shared<Emote>(); base->name={"Kappa"}; base->id={"25"};
    base->images=ImageSet(Url{"https://static-cdn.jtvnw.net/emoticons/v2/25/default/dark/1.0"});
    auto layer=std::make_shared<Emote>(); layer->name={"wide"}; layer->id={"w"}; layer->zeroWidth=true;
    layer->images=ImageSet(Url{"https://cdn.7tv.app/emote/w/1x.webp"});
    m.elements.push_back(std::make_unique<LayeredEmoteElement>(
        std::vector<LayeredEmoteElement::Emote>{{base,MessageElementFlag::Emote},{layer,MessageElementFlag::Emote}},MessageElementFlag::Emote));
    m.twitchBadges.emplace_back("subscriber","18");
    m.twitchBadgeInfos["subscriber"]="22";
    auto event=messageEvent("twitch","mychannel",m,{});
    CHECK(event["type"].toString()=="message");
    CHECK(event["channelName"].toString()=="mychannel");
    auto msg=event["message"].toObject();
    CHECK(msg["text"].toString()==m.messageText);
    CHECK(msg["user"].toObject()["username"].toString()=="viewer");
    auto refs=msg["user"].toObject()["badgeRefs"].toArray();
    CHECK(refs.size()==1 && refs[0].toObject()["id"].toString()=="subscriber");
    CHECK(refs[0].toObject()["version"].toString()=="18");
    CHECK(refs[0].toObject()["info"].toString()=="22");
    CHECK(msg["user"].toObject()["roles"].toArray().contains("subscriber"));
    auto fragments=msg["fragments"].toArray();
    CHECK(fragments.size()==2);
    CHECK(fragments[1].toObject()["emote"].toObject()["provider"].toString()=="twitch");
    CHECK(fragments[1].toObject()["overlays"].toArray().size()==1);
    CHECK(event["timestamp"].toInteger()==1000);
    for(auto flag : {MessageFlag::Whisper,MessageFlag::AutoMod,MessageFlag::AutoModOffendingMessage,
                     MessageFlag::RestrictedMessage,MessageFlag::MonitoredMessage,MessageFlag::RecentMessage,
                     MessageFlag::DoNotLog,MessageFlag::System,MessageFlag::Disabled})
    {
        m.flags=flag;
        CHECK(messageEvent("twitch","mychannel",m,{}).isEmpty());
    }
    m.flags={};
    CHECK(messageEvent("twitch","mychannel",m,MessageFlags{MessageFlag::Whisper}).isEmpty());
    CHECK(messageEvent("twitch","mychannel",m,{}).contains("message"));
    CHECK(channelKey("twitch","MyChannel")=="twitch:mychannel");
    CHECK(channelKey("kick","not valid").isEmpty());
    CHECK(channelKey("private","room").isEmpty());
    CHECK(channelKey("youtube","AbcdEF12_34")=="youtube:AbcdEF12_34");
    CHECK(channelKey("youtube","@Creator.Name")=="youtube:@creator.name");
    CHECK(channelKey("tiktok","@Room.Name")=="tiktok:room.name");
    CHECK(channelKey("youtube","not valid").isEmpty());
    CHECK(channelKey("tiktok","room:name").isEmpty());
    auto clear=controlEvent("kick","room","clear",{});
    CHECK(clear["data"].toObject()["kind"].toString()=="chat-clear");
    CHECK(controlEvent("twitch","room","delete","automod_secret").isEmpty());
    CHECK(controlEvent("twitch","room","delete","id-1")["data"].toObject()["messageId"].toString()=="id-1");
    CHECK(controlEvent("twitch","room","timeout","Viewer")["user"].toObject()["username"].toString()=="viewer");
    CHECK(controlEvent("kick","room","overlay-clear",{})["data"].toObject()["kind"].toString()=="overlay-clear");
    auto sub=boost::json::parse(R"({"username":"Viewer","months":4,"custom_message":"hello","privateToken":"DO_NOT_EXPORT"})");
    auto eventSub=kickEvent("room","42","SubscriptionEvent",BoostJsonObject(sub.as_object()),1000);
    CHECK(eventSub["type"].toString()=="subscription");
    CHECK(eventSub["channelId"].toString()=="42");
    CHECK(eventSub["data"].toObject()["subscriptionPhase"].toString()=="resub");
    CHECK(eventSub["data"].toObject()["months"].toInt()==4);
    CHECK(!eventSub.contains("raw") && !eventSub["data"].toObject().contains("privateToken"));
    const auto kickReward=boost::json::parse(R"({"username":"Viewer","redemption_id":"kick-reward","reward":{"title":"Change scene","cost":100},"user_input":"PRIVATE_KICK_INPUT","secret":"DO_NOT_EXPORT"})");
    const auto kickPrivate=kickEvent("room","42","RewardRedeemedEvent",BoostJsonObject(kickReward.as_object()),1000);
    CHECK(kickPrivate["type"].toString()=="reward-redemption");
    CHECK(!kickPrivate["data"].toObject().contains("userInput"));
    CHECK(!QJsonDocument(kickPrivate).toJson().contains("PRIVATE_KICK_INPUT"));
    CHECK(kickEvent("room","42","RewardRedeemedEvent",BoostJsonObject(kickReward.as_object()),1000,true)["data"].toObject()["userInput"]=="PRIVATE_KICK_INPUT");
    for(const auto &badInput:QStringList{QString(241,'a'),QString("line\nbreak"),QString("tab\there"),
        QString("word")+QChar(0x202e),QString("word")+QChar(0x2028),QString("word")+QChar(0xfffd),QString("  ")})
    {
        auto badKick=kickReward.as_object();badKick["user_input"]=badInput.toStdString();
        const auto result=kickEvent("room","42","RewardRedeemedEvent",BoostJsonObject(badKick),1000,true);
        CHECK(result["type"]=="reward-redemption"&&!result["data"].toObject().contains("userInput"));
    }
    CHECK(sanitizedRewardInput(QString("  hello ")+QString::fromUtf8("🌱")+"  ")==QString("hello ")+QString::fromUtf8("🌱"));
    CHECK(sanitizedRewardInput(QString(240,'a')).size()==240);
    CHECK(sanitizedRewardInput(QString(QChar(0xd800))).isEmpty());
    auto gifts=boost::json::parse(R"({"gifter_username":"Viewer","gifted_usernames":["A","B"]})");
    CHECK(kickEvent("room","42","GiftedSubscriptionsEvent",BoostJsonObject(gifts.as_object()),1000)["data"].toObject()["count"].toInt()==2);
    auto ban=boost::json::parse(R"({"permanent":true,"user":{"id":5,"username":"Viewer"}})");
    CHECK(kickEvent("room","42","UserBannedEvent",BoostJsonObject(ban.as_object()),1000)["type"].toString()=="user-ban");
    auto invalid=boost::json::parse(R"({"gift":{"amount":-4},"sender":{"username":"Viewer"}})");
    CHECK(kickEvent("room","42","KicksGifted",BoostJsonObject(invalid.as_object()),1000).isEmpty());
    auto parse=[](const QByteArray &line){
        std::unique_ptr<Communi::IrcMessage> irc(Communi::IrcMessage::fromData(line,nullptr));
        return twitchIrcEvent("room",*irc,1000);
    };
    auto resub=parse("@id=notice-1;msg-id=resub;login=viewer;user-id=42;room-id=5;msg-param-cumulative-months=12;msg-param-streak-months=3;msg-param-sub-plan=1000 :tmi.twitch.tv USERNOTICE #room :hello");
    CHECK(resub["type"].toString()=="subscription");
    CHECK(resub["data"].toObject()["months"].toInt()==12);
    CHECK(resub["data"].toObject()["subscriptionPhase"].toString()=="resub");
    CHECK(resub["data"].toObject()["streakMonths"].toInt()==3);
    CHECK(resub["channelId"].toString()=="5");
    CHECK(parse("@id=raid-1;msg-id=raid;msg-param-login=raider;msg-param-viewerCount=25 :tmi.twitch.tv USERNOTICE #room")["data"].toObject()["count"].toInt()==25);
    CHECK(parse("@id=gift-1;msg-id=submysterygift;login=viewer;msg-param-mass-gift-count=5 :tmi.twitch.tv USERNOTICE #room")["type"].toString()=="gift-subscription");
    CHECK(parse("@id=gift-2;msg-id=subgift;login=viewer;msg-param-community-gift-id=abc :tmi.twitch.tv USERNOTICE #room").isEmpty());
    CHECK(parse("@id=mirror;msg-id=resub;room-id=5;source-room-id=6;login=viewer :tmi.twitch.tv USERNOTICE #room").isEmpty());
    auto mirroredNotice=[](const QByteArray &line,bool include,QString sourceName={}){
        std::unique_ptr<Communi::IrcMessage> notice(Communi::IrcMessage::fromData(line,nullptr));
        return twitchIrcEvent("room",*notice,1000,include,sourceName);
    };
    const QByteArray mirror="@id=mirror;msg-id=sharedchatnotice;source-msg-id=resub;room-id=5;source-room-id=6;login=viewer;msg-param-cumulative-months=3 :tmi.twitch.tv USERNOTICE #room";
    CHECK(mirroredNotice(mirror,false).isEmpty());
    const auto attributed=mirroredNotice(mirror,true,"Guest");
    CHECK(attributed["type"]=="subscription"&&attributed["channelId"]=="5");
    CHECK(attributed["data"].toObject()["sharedChat"].toBool());
    CHECK(attributed["data"].toObject()["sourceChannelId"]=="6");
    CHECK(attributed["data"].toObject()["sourceChannelName"]=="guest");
    CHECK(!mirroredNotice(mirror,true).value("data").toObject().contains("sourceChannelName"));
    CHECK(mirroredNotice("@id=mirror;msg-id=sharedchatnotice;source-msg-id=resub;room-id=5;login=viewer :tmi.twitch.tv USERNOTICE #room",true).isEmpty());
    CHECK(mirroredNotice("@id=mirror;msg-id=resub;room-id=5;source-room-id=invalid;login=viewer :tmi.twitch.tv USERNOTICE #room",true).isEmpty());
    CHECK(!mirroredNotice("@id=local;msg-id=resub;room-id=5;source-room-id=5;login=viewer :tmi.twitch.tv USERNOTICE #room",false).isEmpty());
    auto timed=parse("@ban-duration=60;target-user-id=42 :tmi.twitch.tv CLEARCHAT #room :viewer");
    CHECK(timed["type"].toString()=="user-timeout");
    CHECK(timed["data"].toObject()["durationSeconds"].toInt()==60);
    CHECK(parse("@target-user-id=42 :tmi.twitch.tv CLEARCHAT #room :viewer")["type"].toString()=="user-ban");
    CHECK(parse("@ban-duration=oops :tmi.twitch.tv CLEARCHAT #room :viewer").isEmpty());
    CHECK(parse("@slow=10;followers-only=0 :tmi.twitch.tv ROOMSTATE #room")["data"].toObject()["followersOnly"].toBool());
    auto live=streamTransition("kick","room",true,"","Title",QDateTime::fromMSecsSinceEpoch(1000),2000);
    CHECK(live["type"].toString()=="stream-online");
    CHECK(live["data"].toObject()["title"].toString()=="Title");
    CHECK(streamTransition("kick","room",false,"","",{},2000)["type"].toString()=="stream-offline");
    const auto redemption=QJsonDocument::fromJson(R"({"id":"redemption-1","channel_id":"5","redeemed_at":"2026-11-30T12:00:00Z","user":{"id":"42","login":"viewer","display_name":"Viewer"},"reward":{"id":"reward-1","title":"Change scene","cost":100,"is_user_input_required":true},"user_input":"PRIVATE_INPUT_FIXTURE","secret":"DO_NOT_EXPORT"})").object();
    const auto redeemed=twitchRewardEvent("room",redemption,2000);
    CHECK(redeemed["type"].toString()=="reward-redemption");
    CHECK(redeemed["id"].toString()=="redemption-1");
    CHECK(redeemed["channelId"].toString()=="5");
    CHECK(redeemed["data"].toObject()["reward"].toObject()["cost"].toInt()==100);
    CHECK(redeemed["data"].toObject()["redemptionId"].toString()=="redemption-1");
    CHECK(!QJsonDocument(redeemed).toJson().contains("PRIVATE_INPUT_FIXTURE"));
    CHECK(!QJsonDocument(redeemed).toJson().contains("DO_NOT_EXPORT"));
    CHECK(twitchRewardEvent("room",redemption,2000,true)["data"].toObject()["userInput"]=="PRIVATE_INPUT_FIXTURE");
    auto invalidInput=redemption;invalidInput["user_input"]=42;
    CHECK(!twitchRewardEvent("room",invalidInput,2000,true)["data"].toObject().contains("userInput"));
    invalidInput["user_input"]="bad\ntext";
    CHECK(!twitchRewardEvent("room",invalidInput,2000,true)["data"].toObject().contains("userInput"));
    auto missing=redemption;missing.remove("id");CHECK(twitchRewardEvent("room",missing,2000).isEmpty());
    auto bad=redemption;auto reward=bad["reward"].toObject();reward["cost"]=-1;bad["reward"]=reward;
    CHECK(twitchRewardEvent("room",bad,2000).isEmpty());
    auto power=redemption;reward["cost"]=0;reward["pricing_type"]="BITS";reward["reward_type"]="CELEBRATION";reward["bits_cost"]=500;power["reward"]=reward;
    auto powerData=twitchRewardEvent("room",power,2000)["data"].toObject();
    CHECK(powerData["reward"].toObject()["kind"].toString()=="power-up");
    CHECK(powerData["bits"].toInt()==500);
    const HelixPinnedChatMessage pin(QJsonDocument::fromJson(R"({"message_id":"pin-1","sender_user_id":"42","sender_user_login":"viewer","pinned_by_user_login":"mod","message":{"text":"public pinned chat"},"starts_at":"2026-11-30T12:00:00Z","ends_at":"2026-11-30T12:05:00Z"})").object());
    auto pinned=twitchPinEvent("room",pin,2000);
    CHECK(pinned["type"].toString()=="message-pin");
    CHECK(pinned["data"].toObject()["messageId"].toString()=="pin-1");
    CHECK(pinned["data"].toObject()["username"].toString()=="viewer");
    CHECK(pinned["data"].toObject()["expiresAtMs"].toInteger()>0);
    CHECK(twitchUnpinEvent("room","pin-1",2000)["type"].toString()=="message-unpin");
    CHECK(twitchUnpinEvent("room","",2000).isEmpty());
    const auto official=QJsonDocument::fromJson(R"({"id":"redemption-2","broadcaster_user_id":"5","broadcaster_user_login":"room","user_id":"42","user_login":"viewer","user_name":"Viewer","reward":{"id":"reward-1","title":"Change scene","cost":100},"user_input":"PRIVATE_EVENTSUB_INPUT","redeemed_at":"2026-11-30T12:00:00Z"})").object();
    auto officialEvent=twitchEventSubRewardEvent(official,2000);
    CHECK(officialEvent["type"].toString()=="reward-redemption");
    CHECK(officialEvent["channelId"].toString()=="5");
    CHECK(officialEvent["data"].toObject()["source"].toString()=="twitch-eventsub");
    CHECK(!QJsonDocument(officialEvent).toJson().contains("PRIVATE_EVENTSUB_INPUT"));
    CHECK(twitchEventSubRewardEvent(official,2000,true)["data"].toObject()["userInput"]=="PRIVATE_EVENTSUB_INPUT");
    CHECK(!rewardSubscriptionRequest(false,"5","5","room"));
    CHECK(!rewardSubscriptionRequest(true,"5","6","room"));
    CHECK(!rewardSubscriptionRequest(true,"","5","room"));
    auto request=rewardSubscriptionRequest(true,"5","5","room");
    CHECK(request && request->subscriptionType=="channel.channel_points_custom_reward_redemption.add");
    CHECK(request->ownerTwitchUserID=="5");
    const auto rawPaint=QJsonDocument::fromJson(R"({"id":"paint-1","name":"Test","function":"LINEAR_GRADIENT","angle":90,"repeat":true,"stops":[{"at":0,"color":-16776961},{"at":1,"color":65535}],"shadows":[{"x_offset":1,"y_offset":2,"radius":3,"color":255}],"secret":"PRIVATE_FIXTURE"})").object();
    const auto paint=normalizeNamePaint(rawPaint);
    CHECK(paint["provider"].toString()=="7tv");
    CHECK(paint["stops"].toArray()[0].toObject()["color"].toInteger()==0xffff0000LL);
    CHECK(paint["stops"].toArray()[1].toObject()["color"].toInteger()==0xff0000ffLL);
    CHECK(paint["shadows"].toArray()[0].toObject()["xOffset"].toInt()==1);
    CHECK(paint["shadows"].toArray()[0].toObject()["color"].toInteger()==0xff000000LL);
    CHECK(!QJsonDocument(paint).toJson().contains("PRIVATE_FIXTURE"));
    auto hardShadow=rawPaint;
    hardShadow["shadows"]=QJsonArray{
        QJsonObject{{"x_offset",1},{"y_offset",2},{"radius",0},{"color",255}},
        QJsonObject{{"x_offset",1},{"y_offset",2},{"radius",-1},{"color",255}}};
    const auto hardShadows=normalizeNamePaint(hardShadow)["shadows"].toArray();
    CHECK(hardShadows.size()==1);
    CHECK(hardShadows[0].toObject()["radius"].toDouble(-1)==0);

    auto imagePaint=rawPaint;imagePaint["function"]="URL";imagePaint["image_url"]="https://cdn.7tv.app/paint/example.webp";
    CHECK(normalizeNamePaint(imagePaint)["imageUrl"].toString()=="https://cdn.7tv.app/paint/example.webp");
    imagePaint["image_url"]="https://evil.example/paint.png";CHECK(normalizeNamePaint(imagePaint).isEmpty());
    auto malformed=rawPaint;malformed["stops"]=QJsonArray{QJsonObject{{"at",0},{"color",1}}};
    CHECK(normalizeNamePaint(malformed).isEmpty());
    auto radial=rawPaint;radial["function"]="radial-gradient";
    CHECK(normalizeNamePaint(radial)["function"].toString()=="RADIAL_GRADIENT");
    auto painted=messageEvent("twitch","room",m,{});attachNamePaint(painted,paint);
    CHECK(painted["message"].toObject()["user"].toObject()["namePaint"].toObject()==paint);
    CHECK(painted["user"].toObject()["namePaint"].toObject()==paint);
    QJsonObject privateEvent;attachNamePaint(privateEvent,paint);CHECK(privateEvent.isEmpty());
    auto ffz=ffz::detail::parseChannelEmotes(QJsonDocument::fromJson(R"({"sets":{"1":{"emoticons":[{"id":123,"name":"Flip","modifier":true,"modifier_flags":3,"urls":{"1":"//cdn.frankerfacez.com/emoticon/123/1"}},{"id":124,"name":"Overlay","modifier":true,"modifier_flags":0,"urls":{"1":"//cdn.frankerfacez.com/emoticon/124/1"}}]}}})").object());
    auto flip=ffz.at(EmoteName{"Flip"}),overlay=ffz.at(EmoteName{"Overlay"});
    CHECK(flip->modifierFlags==3 && flip->zeroWidth && flip->hiddenModifier());
    CHECK(overlay->modifierFlags==0 && overlay->zeroWidth && !overlay->hiddenModifier());
    CHECK(artwork(flip)["modifier"].toString()=="hidden");
    CHECK(artwork(flip)["modifierFlags"].toInt()==3);
    Message modified;modified.messageText="Kappa Flip Overlay!";
    modified.elements.push_back(std::make_unique<LayeredEmoteElement>(
        std::vector<LayeredEmoteElement::Emote>{{base,MessageElementFlag::Emote},{flip,MessageElementFlag::Emote},{overlay,MessageElementFlag::Emote}},MessageElementFlag::Emote));
    modified.messageText="Kappa Flip Overlay";
    auto fragment=obschat::fragments(modified).first().toObject();
    CHECK(fragment["modifiers"].toArray().size()==1);
    CHECK(fragment["overlays"].toArray().size()==1);
    CHECK(fragment["modifiers"].toArray()[0].toObject()["modifierFlags"].toInt()==3);
    CHECK(fragment["text"].toString()==modified.messageText);
    const auto v4=QJsonDocument::fromJson(R"({"id":"layered","data":{"layers":[{"opacity":1,"ty":{"__typename":"PaintLayerTypeSingleColor","color":{"hex":"#10203040"}}},{"opacity":0.5,"ty":{"__typename":"PaintLayerTypeLinearGradient","angle":90,"repeating":true,"stops":[{"at":0.2,"color":{"hex":"#ff0000ff"}},{"at":0.8,"color":{"hex":"#0000ffff"}}]}},{"opacity":0.3,"ty":{"__typename":"PaintLayerTypeRadialGradient","shape":"ELLIPSE","repeating":false,"stops":[{"at":0,"color":{"hex":"#000000ff"}},{"at":1,"color":{"hex":"#ffffffff"}}]}},{"opacity":1,"ty":{"__typename":"PaintLayerTypeImage","images":[{"url":"https://cdn.7tv.app/paint/test.webp","scale":1}]}}],"shadows":[{"offsetX":1,"offsetY":2,"blur":3,"color":{"hex":"#000000ff"}}]}})").object();
    auto layered=normalizeV4NamePaint(v4);
    CHECK(layered["layers"].toArray().size()==4);
    CHECK(layered["layers"].toArray()[0].toObject()["color"].toInteger()==0x40102030LL);
    CHECK(layered["layers"].toArray()[2].toObject()["shape"].toString()=="ellipse");
    CHECK(layered["layers"].toArray()[3].toObject()["url"].toString()=="https://cdn.7tv.app/paint/test.webp");
    const auto response=QJsonObject{{"data",QJsonObject{{"users",QJsonObject{{"userByConnection",QJsonObject{{"style",QJsonObject{{"activePaint",v4}}}}}}}}}};
    CHECK(activeV4Paint(response,"layered")==v4);
    CHECK(activeV4Paint(response,"stale").isEmpty());
    auto errored=response;errored["errors"]=QJsonArray{QJsonObject{{"message","failure"}}};
    CHECK(activeV4Paint(errored,"layered").isEmpty());
    std::cout << "Chat event contract: emote layers, scope and privacy passed\n";
}
