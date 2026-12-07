// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/chatbus/PublicLiveChannel.hpp"
#include "providers/chatbus/PublicLivePacket.hpp"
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
        addSystemMessage(label_+" LIVE connection timed out. Select the room again to retry.");
        stop();
    });
    QObject::connect(&process_,&QProcess::readyReadStandardOutput,&process_,[this]{consume();});
    QObject::connect(&process_,&QProcess::readyReadStandardError,&process_,[this]{process_.readAllStandardError();});
    QObject::connect(&process_,&QProcess::errorOccurred,&process_,[this](QProcess::ProcessError error){
        if(!stopping_&&error==QProcess::FailedToStart){
            startup_.stop();addSystemMessage("Could not start the local Chatbus "+label_+" runtime.");
        }
    });
    QObject::connect(&process_,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),&process_,[this](int,QProcess::ExitStatus){
        consume();startup_.stop();buffer_.clear();
        if(!stopping_&&state_!="error"&&state_!="disconnected")addSystemMessage(label_+" connection closed. Select the room again to retry.");
        state_.clear();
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
void PublicLiveChannel::stop()
{
    stopping_=true;startup_.stop();state_.clear();
    nativeTikTok_.reset();nativeYouTube_.reset();
    if(process_.state()!=QProcess::NotRunning){
        process_.closeWriteChannel();
        if(!process_.waitForFinished(800)){process_.kill();process_.waitForFinished(500);}
    }
    buffer_.clear();
}
void PublicLiveChannel::connectRoom()
{
    if(process_.state()!=QProcess::NotRunning||(nativeTikTok_&&nativeTikTok_->active())||(nativeYouTube_&&nativeYouTube_->active()))return;
    QFile config(QDir(getApp()->getPaths().settingsDirectory).filePath(provider_+"-runtime.json"));
    const bool hasConfig=config.open(QIODevice::ReadOnly)&&config.size()<=8192;
    const auto settings=hasConfig?QJsonDocument::fromJson(config.readAll()).object():QJsonObject{};
    if(provider_=="tiktok"&&settings["transport"].toString()!="pipe"){
        stopping_=false;state_.clear();
        nativeTikTok_=std::make_unique<NativeTikTokSession>(getName(),
            [this](QJsonObject event){receiveEvent(event);},
            [this](QString state,QString reason){
                state_=state;
                if(state=="connected")addSystemMessage("Connected to TikTok LIVE · read-only");
                else if(state=="disconnected"&&!reason.isEmpty())addSystemMessage(reason+" Select the room again to retry.");
            });
        nativeTikTok_->start();
        return;
    }
    if(provider_=="youtube"&&settings["transport"].toString()!="pipe"){
        stopping_=false;state_.clear();
        nativeYouTube_=std::make_unique<NativeYouTubeSession>(getName(),
            [this](QJsonObject event){receiveEvent(event);},
            [this](QString state,QString reason){
                state_=state;
                if(state=="connected")addSystemMessage("Connected to YouTube Live · read-only");
                else if(state=="disconnected"&&!reason.isEmpty())addSystemMessage(reason+" Select the room again to retry.");
            });
        nativeYouTube_->start();return;
    }
    if(!hasConfig){
        addSystemMessage(label_+" runtime is not configured. See Chatterino12 setup.");return;
    }
    const auto node=settings["node"].toString(),entry=settings["entry"].toString();
    if(!QDir::isAbsolutePath(node)||!QDir::isAbsolutePath(entry)||!QFileInfo(node).isExecutable()||!QFileInfo(entry).isFile()){
        addSystemMessage(label_+" runtime is unavailable. Check the local Chatbus installation.");return;
    }
    stopping_=false;state_.clear();buffer_.clear();
    process_.setProgram(node);process_.setArguments({entry,getName()});
    process_.setWorkingDirectory(QFileInfo(entry).absolutePath());
    process_.start();startup_.start(30000);
}
void PublicLiveChannel::consume()
{
    if(stopping_){process_.readAllStandardOutput();return;}
    buffer_+=process_.readAllStandardOutput();
    if(buffer_.size()>1048576){addSystemMessage(label_+" runtime exceeded the local input limit.");process_.kill();return;}
    qsizetype end;
    while((end=buffer_.indexOf('\n'))>=0){
        auto line=buffer_.left(end);buffer_.remove(0,end+1);
        const auto packet=publiclive::parsePacket(line,getName(),provider_);
        if(packet.kind==publiclive::PacketKind::State){
            if(packet.text==state_)continue;
            state_=packet.text;
            if(state_=="connected"){startup_.stop();addSystemMessage("Connected to "+label_+" LIVE · read-only");}
            else if(state_=="disconnected"){startup_.stop();addSystemMessage(label_+" LIVE ended or disconnected. Select the room again to retry.");}
        }else if(packet.kind==publiclive::PacketKind::Error){
            startup_.stop();addSystemMessage(label_+": "+packet.text);
        }else if(packet.kind==publiclive::PacketKind::Event)receiveEvent(packet.event);
    }
    if(buffer_.size()>262144){buffer_.clear();process_.kill();}
}
void PublicLiveChannel::receiveEvent(const QJsonObject &event)
{
    if(event["platform"].toString()!=provider_||event["channelName"].toString()!=getName()||event["origin"].toString()!="live")return;
    const auto type=event["type"].toString();
    const auto data=event["data"].toObject();
    if(type=="message-delete"){
        const auto id=data["messageId"].toString();
        if(!id.isEmpty())disableMessage(id);
        return;
    }
    if(type=="system"&&data["kind"].toString()=="chat-clear-user"){
        const auto id=data["targetUserId"].toString();if(id.isEmpty())return;
        for(const auto &m:getMessageSnapshot())if(m->userID==id&&!m->id.isEmpty())disableMessage(m->id);
        return;
    }
    if(type=="message"||(type=="donation"&&provider_=="youtube"&&event["message"].isObject())){
        const auto message=event["message"].toObject(),user=message["user"].toObject();
        const auto id=message["id"].toString(),login=user["username"].toString();
        auto text=message["text"].toString();
        if(type=="donation")text="[Super Chat "+data["formattedAmount"].toString().left(64)+"] "+text;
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
        builder.emplace<TextElement>(builder->displayName+":",MessageElementFlag::Username,builder->usernameColor);
        builder.emplace<TextElement>(text,MessageElementFlag::Text);
        addMessage(builder.release(),MessageContext::Original);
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
    // Likes, joins and shares are audience evidence, not chat rows.
}
}
