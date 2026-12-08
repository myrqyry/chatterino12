// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/chatbus/PublicLiveChannel.hpp"
#include "providers/chatbus/PublicLivePacket.hpp"
#include "obs/ChatEvent.hpp"
#include "util/ChatEventObserver.hpp"
#include "providers/chatbus/PublicChatArtwork.hpp"
#include "messages/Emote.hpp"
#include "messages/Image.hpp"
#include "messages/layouts/MessageLayoutContext.hpp"
#include <QJsonArray>
#include "providers/tiktok/NativeTikTokSession.hpp"
#include "providers/youtube/NativeYouTubeSession.hpp"
#include "Application.hpp"
#include "common/Args.hpp"
#include "singletons/Paths.hpp"
#include "messages/Message.hpp"
#include "messages/MessageBuilder.hpp"
#include "messages/MessageElement.hpp"
#include "common/enums/MessageContext.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>

namespace chatterino {
namespace {
QHash<QString,std::weak_ptr<PublicLiveChannel>> rooms;
bool allowedArtwork(const QString &provider,const QString &url)
{
    return provider=="youtube"?publiclive::isYouTubeArtworkUrl(QUrl(url)):
        provider=="tiktok"&&isTikTokImageUrl(QUrl(url));
}

EmotePtr artworkEmote(const QString &provider,const QString &label,const QString &url,uint16_t size)
{
    if(!allowedArtwork(provider,url))return {};
    const auto image=Image::fromPublicChatUrl({url},size);
    if(image->isEmpty())return {};
    return std::make_shared<const Emote>(Emote{
        .name={label},.images=ImageSet(image),.tooltip={label}});
}

// Keep a native badge's text fallback on image failure, without changing
// rendering behavior for Twitch/Kick badges.
class PublicBadgeElement final : public BadgeElement
{
public:
    PublicBadgeElement(const EmotePtr &emote,MessageElementFlags flags)
        :BadgeElement(emote,flags),fallback_(QString("[%1]").arg(emote->name.string),flags,MessageColor::System)
    {
        setTooltip(emote->name.string);
        fallback_.setTooltip(emote->name.string);
    }
    void addToContainer(MessageLayoutContainer &container,const MessageLayoutContext &ctx) override
    {
        if(emote_->images.getImage1()->isEmpty())
            fallback_.addToContainer(container,ctx);
        else BadgeElement::addToContainer(container,ctx);
    }
    std::unique_ptr<MessageElement> clone() const override
    {
        return std::make_unique<PublicBadgeElement>(emote_,getFlags());
    }
private:
    TextElement fallback_;
};

void appendBadges(MessageBuilder &builder,const QString &provider,const QJsonObject &user)
{
    const auto badges=user["badges"].toArray();
    for(qsizetype i=0;i<std::min<qsizetype>(badges.size(),8);++i){
        const auto badge=badges[i].toObject();
        const auto label=badge["label"].toString().simplified().left(96);
        if(label.isEmpty())continue;
        const auto role=badge["role"].toString();
        auto flags=role=="authority"?MessageElementFlag::BadgeChannelAuthority:
            role=="subscription"?MessageElementFlag::BadgeSubscription:MessageElementFlag::BadgeVanity;
        const auto image=artworkEmote(provider,label,badge["imageUrl"].toString(),18);
        if(image)builder.emplace<PublicBadgeElement>(image,flags);
        else builder.emplace<TextElement>("["+label+"]",flags,MessageColor::System)->setTooltip(label);
    }
}

void appendLiteral(MessageBuilder &builder,const QString &text)
{
    // TextElement applies its trailing-space policy to every word. Split
    // only at the last space so internal whitespace survives while the
    // fragment's final word can touch the next emote/punctuation.
    const auto lastSpace=text.lastIndexOf(' ');
    if(lastSpace>=0)
        builder.emplace<TextElement>(text.left(lastSpace),MessageElementFlag::Text)->setTrailingSpace(true);
    if(lastSpace+1<text.size())
        builder.emplace<TextElement>(text.mid(lastSpace+1),MessageElementFlag::Text)->setTrailingSpace(false);
}

void appendFragments(MessageBuilder &builder,const QString &provider,const QJsonObject &message,const QString &prefix)
{
    const auto plain=message["text"].toString();
    const auto fragments=message["fragments"].toArray();
    QString joined;
    if(fragments.size()<=128){
        for(const auto &fragment:fragments){
            joined+=fragment.toObject()["text"].toString();
            if(joined.size()>16000)break;
        }
    }
    // Never replace or omit message text based on inconsistent metadata.
    if(fragments.isEmpty()||fragments.size()>128||joined!=plain){
        builder.emplace<TextElement>(prefix+plain,MessageElementFlag::Text);
        return;
    }
    if(!prefix.isEmpty())appendLiteral(builder,prefix);
    builder.message().emoteSpans.emplace();
    qsizetype offset=prefix.size();
    int images=0;
    for(const auto &value:fragments){
        const auto f=value.toObject();
        const auto text=f["text"].toString();
        const auto url=f["imageUrl"].toString();
        const auto image=images<16&&!text.isEmpty()?artworkEmote(provider,text.left(128),url,28):EmotePtr{};
        if(image&&text.size()<=128){
            ++images;
            builder.emplace<EmoteElement>(image,MessageElementFlag::Emote)->setTrailingSpace(false);
            builder.recordEmoteSpan(offset,text.size());
        }else appendLiteral(builder,text);
        offset+=text.size();
    }
}

}
ChannelPtr PublicLiveChannel::getOrCreate(const QString &input,Type type)
{
    if(type!=Type::TikTok&&type!=Type::YouTube)return Channel::getEmpty();
    const auto room=type==Type::YouTube?publiclive::normalizeYouTubeRoom(input):publiclive::normalizeRoom(input);
    const auto key=(type==Type::YouTube?"youtube:":"tiktok:")+room;
    if(room.isEmpty()||!getApp()->getArgs().embeddedInHost)return Channel::getEmpty();
    for(auto it=rooms.begin();it!=rooms.end();)if(it.value().expired())it=rooms.erase(it);else ++it;
    if(auto existing=rooms.value(key).lock()){
        existing->connectRoom(); // Explicitly selecting a disconnected room retries.
        return existing;
    }
    if(rooms.size()>=16)return Channel::getEmpty();
    auto channel=std::make_shared<PublicLiveChannel>(room,type);
    rooms.insert(key,channel);
    channel->connectRoom();
    return channel;
}
void PublicLiveChannel::shutdownAll()
{
    for(const auto &weak:rooms)if(auto room=weak.lock())room->stop();
    rooms.clear();
}
PublicLiveChannel::PublicLiveChannel(const QString &room,Type type)
    :Channel(room,type),provider_(type==Type::YouTube?"youtube":"tiktok"),label_(type==Type::YouTube?"YouTube":"TikTok")
{
    this->platform_=provider_;displayName_=label_+" · "+room;
    startup_.setSingleShot(true);
    QObject::connect(&startup_,&QTimer::timeout,&process_,[this]{
        stop();
        setConnectionState("error",label_+" LIVE connection timed out.");
    });
    QObject::connect(&process_,&QProcess::readyReadStandardOutput,&process_,[this]{consume();});
    QObject::connect(&process_,&QProcess::readyReadStandardError,&process_,[this]{process_.readAllStandardError();});
    QObject::connect(&process_,&QProcess::errorOccurred,&process_,[this](QProcess::ProcessError error){
        if(!stopping_&&error==QProcess::FailedToStart){
            startup_.stop();setConnectionState("error","Could not start the local Chatbus "+label_+" runtime.");
        }
    });
    QObject::connect(&process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),&process_,[this](int,QProcess::ExitStatus){
        consume();startup_.stop();buffer_.clear();
        if(!stopping_&&state_!="error"&&state_!="disconnected")setConnectionState("disconnected",label_+" connection closed.");
    });
}
PublicLiveChannel::~PublicLiveChannel(){stop();}
void PublicLiveChannel::addSystemMessage(const QString &text)
{
    MessageBuilder builder(systemMessage, "["+label_+"] "+text);
    builder->platform=messagePlatform();
    builder->channelName=getName();
    addMessage(builder.release(),MessageContext::Original);
}
void PublicLiveChannel::setConnectionState(QString state,QString detail)
{
    if(state_==state&&detail_==detail)return;
    state_=std::move(state);detail_=std::move(detail);
    connectionChanged.invoke();
}
void PublicLiveChannel::stop()
{
    stopping_=true;startup_.stop();
    nativeTikTok_.reset();nativeYouTube_.reset();
    if(process_.state()!=QProcess::NotRunning){
        process_.closeWriteChannel();
        if(!process_.waitForFinished(800)){process_.kill();process_.waitForFinished(500);}
    }
    buffer_.clear();
    setConnectionState("disconnected");
}
void PublicLiveChannel::connectRoom()
{
    if(process_.state()!=QProcess::NotRunning||(nativeTikTok_&&nativeTikTok_->active())||(nativeYouTube_&&nativeYouTube_->active()))return;
    QFile config(QDir(getApp()->getPaths().settingsDirectory).filePath(provider_+"-runtime.json"));
    const bool hasConfig=config.open(QIODevice::ReadOnly)&&config.size()<=8192;
    const auto settings=hasConfig?QJsonDocument::fromJson(config.readAll()).object():QJsonObject{};
    if(provider_=="tiktok"&&settings["transport"].toString()!="pipe"){
        stopping_=false;setConnectionState("connecting");
        nativeTikTok_=std::make_unique<NativeTikTokSession>(getName(),
            [this](QJsonObject event){receiveEvent(event);},
            [this](QString state,QString reason){
                setConnectionState(std::move(state),std::move(reason));
            });
        nativeTikTok_->start();
        return;
    }
    if(provider_=="youtube"&&settings["transport"].toString()!="pipe"){
        stopping_=false;setConnectionState("connecting");
        nativeYouTube_=std::make_unique<NativeYouTubeSession>(getName(),
            [this](QJsonObject event){receiveEvent(event);},
            [this](QString state,QString reason){
                setConnectionState(std::move(state),std::move(reason));
            });
        nativeYouTube_->start();return;
    }
    if(!hasConfig){
        setConnectionState("error",label_+" runtime is not configured. See Chatterino12 setup.");return;
    }
    const auto node=settings["node"].toString(),entry=settings["entry"].toString();
    if(!QDir::isAbsolutePath(node)||!QDir::isAbsolutePath(entry)||!QFileInfo(node).isExecutable()||!QFileInfo(entry).isFile()){
        setConnectionState("error",label_+" runtime is unavailable. Check the local Chatbus installation.");return;
    }
    stopping_=false;setConnectionState("connecting");buffer_.clear();
    process_.setProgram(node);process_.setArguments({entry,getName()});
    process_.setWorkingDirectory(QFileInfo(entry).absolutePath());
    process_.start();startup_.start(30000);
}
void PublicLiveChannel::consume()
{
    if(stopping_){process_.readAllStandardOutput();return;}
    buffer_+=process_.readAllStandardOutput();
    if(buffer_.size()>1048576){setConnectionState("error",label_+" runtime exceeded the local input limit.");process_.kill();return;}
    qsizetype end;
    while((end=buffer_.indexOf('\n'))>=0){
        auto line=buffer_.left(end);buffer_.remove(0,end+1);
        const auto packet=publiclive::parsePacket(line,getName(),provider_);
        if(packet.kind==publiclive::PacketKind::State){
            if(packet.text==state_)continue;
            setConnectionState(packet.text);
            if(state_=="connected"||state_=="disconnected"||state_=="error")startup_.stop();
        }else if(packet.kind==publiclive::PacketKind::Error){
            startup_.stop();setConnectionState("error",packet.text);
        }else if(packet.kind==publiclive::PacketKind::Event)receiveEvent(packet.event);
    }
    if(buffer_.size()>262144){buffer_.clear();process_.kill();}
}
void PublicLiveChannel::receiveEvent(const QJsonObject &event)
{
    if(event["platform"].toString()!=provider_||event["channelName"].toString()!=getName()||event["origin"].toString()!="live")return;
    const auto type=event["type"].toString();
    const auto data=event["data"].toObject();
    auto publish=[&](QJsonObject output){
        if(output.isEmpty()||!ChatEventObserver::hasStructured())return;
        const auto channelId=event["channelId"].toString();
        if(!channelId.isEmpty()&&channelId.size()<=128){
            output["channelId"]=channelId;
            if(output["message"].isObject()){
                auto message=output["message"].toObject();
                message["channelId"]=channelId;output["message"]=message;
            }
        }
        ChatEventObserver::emitStructured(*this,std::move(output));
    };
    auto control=[&](QString kind,QJsonObject fields){
        if(!ChatEventObserver::hasStructured())return;
        auto output=obschat::envelope(provider_,getName(),kind,
            event["timestamp"].toInteger(QDateTime::currentMSecsSinceEpoch()));
        output["data"]=fields;publish(output);
    };
    if(type=="message-delete"){
        const auto id=data["messageId"].toString();
        if(!id.isEmpty()&&id.size()<=128){disableMessage(id);control("message-delete",{{"messageId",id}});}
        return;
    }
    if(type=="system"&&data["kind"].toString()=="chat-clear-user"){
        const auto id=data["targetUserId"].toString();if(id.isEmpty()||id.size()>128)return;
        for(const auto &m:getMessageSnapshot())if(m->userID==id&&!m->id.isEmpty())disableMessage(m->id);
        control("system",{{"kind","chat-clear-user"},{"targetUserId",id}});
        return;
    }
    if(type=="message"||(type=="donation"&&provider_=="youtube"&&event["message"].isObject())){
        const auto message=event["message"].toObject(),user=message["user"].toObject();
        const auto id=message["id"].toString(),login=user["username"].toString();
        const auto prefix=type=="donation"?"[Super Chat "+data["formattedAmount"].toString().left(64)+"] ":QString{};
        const auto text=prefix+message["text"].toString();
        if(id.isEmpty()||id.size()>128||login.isEmpty()||user["platform"].toString()!=provider_||text.isEmpty()||text.size()>16000||findMessageByID(id))return;
        MessageBuilder builder;
        builder->platform=messagePlatform();
        builder->flags.set(MessageFlag::InvalidReplyTarget);
        builder->id=id;builder->channelName=getName();builder->loginName=login.left(128);
        builder->userID=user["id"].toString().left(128);
        builder->displayName=user["displayName"].toString(login).left(128);
        builder->localizedName=builder->displayName;
        builder->messageText=text;builder->searchText=builder->displayName+" "+text;
        const auto ms=event["timestamp"].toInteger();
        builder->timestamp=ms>0?QDateTime::fromMSecsSinceEpoch(ms):QDateTime::currentDateTime();
        builder->usernameColor=QColor(getType()==Type::YouTube?"#e27979":"#77c9c1");
        builder.emplace<TimestampElement>(builder->timestamp.time());
        builder.emplace<TextElement>(provider_=="youtube"?"[YT]":"[TT]",MessageElementFlag::Text,builder->usernameColor);
        appendBadges(builder,provider_,user);
        builder.emplace<TextElement>(builder->displayName+":",MessageElementFlag::Username,builder->usernameColor);
        appendFragments(builder,provider_,message,prefix);
        auto row=builder.release();
        addMessage(row,MessageContext::Original);
        if(ChatEventObserver::hasStructured()){
            auto output=obschat::messageEvent(provider_,getName(),*row,std::nullopt);
            if(!output.isEmpty()&&type=="donation"){
                output["type"]="donation";
                output["data"]=QJsonObject{{"kind","super-chat"},{"formattedAmount",data["formattedAmount"].toString().left(64)}};
            }
            publish(std::move(output));
        }
        return;
    }
    const auto actor=event["user"].toObject();
    const auto name=actor["displayName"].toString(actor["username"].toString()).left(128);
    if(type=="follow"&&!name.isEmpty())addSystemMessage(name+" followed");
    else if(type=="donation"&&!name.isEmpty()&&provider_=="youtube"){
        addSystemMessage(name+" sent "+data["formattedAmount"].toString().left(64)+" "+(data["kind"].toString()=="super-sticker"?"Super Sticker":"Super Chat"));
    }else if(type=="donation"&&!name.isEmpty()){
        const auto gift=data["giftName"].toString("gift").left(128);
        const auto count=data["count"].toInt();
        if(count>0)addSystemMessage(name+" sent "+QString::number(count)+" × "+gift);
    }
    if(ChatEventObserver::hasStructured()&&!name.isEmpty()&&
        (actor["platform"].toString().isEmpty()||actor["platform"].toString()==provider_)){
        QJsonObject fields;
        bool valid=type=="follow"&&provider_=="tiktok";
        if(type=="donation"&&provider_=="youtube"){
            const auto amount=data["formattedAmount"].toString().left(64);
            valid=!amount.isEmpty();
            fields={{"kind",data["kind"].toString()=="super-sticker"?"super-sticker":"super-chat"},{"formattedAmount",amount}};
        }else if(type=="donation"&&provider_=="tiktok"){
            const auto count=data["count"].toInt();
            valid=count>0&&count<=1000000;
            fields={{"giftName",data["giftName"].toString("gift").left(128)},{"count",count}};
        }
        if(valid){
            auto output=obschat::envelope(provider_,getName(),type,event["timestamp"].toInteger(QDateTime::currentMSecsSinceEpoch()));
            const auto id=event["id"].toString();if(!id.isEmpty()&&id.size()<=128)output["id"]=id;
            output["user"]=QJsonObject{{"platform",provider_},{"id",actor["id"].toString().left(128)},
                {"username",actor["username"].toString(name).left(128)},{"displayName",name}};
            output["data"]=fields;publish(std::move(output));
        }
    }
    // Likes, joins and shares are audience evidence, not chat rows.
}
}
