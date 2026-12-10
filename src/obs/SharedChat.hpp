// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <utility>

namespace chatterino { class Channel; struct Message; }
namespace chatterino::obschat {
inline bool validSharedRoomId(const QString &id)
{
    static const QRegularExpression valid("^[0-9]{1,32}$");
    return valid.match(id).hasMatch();
}
struct SharedChatAttribution
{
    QString receivingId,sourceId,sourceName;
    bool mirrored=false;
    bool valid() const
    {
        return mirrored&&validSharedRoomId(receivingId)&&validSharedRoomId(sourceId)&&receivingId!=sourceId;
    }
    void attach(QJsonObject &event) const
    {
        auto data=event.value("data").toObject();
        data["sharedChat"]=true;data["sourceChannelId"]=sourceId;
        static const QRegularExpression login("^[a-zA-Z0-9_]{1,100}$");
        if(login.match(sourceName).hasMatch())data["sourceChannelName"]=sourceName.toLower();
        event["channelId"]=receivingId;event["data"]=data;
    }
};
inline SharedChatAttribution sharedChatAttribution(const QString &room,const QString &source,
    bool sourcePresent,bool wrapper=false)
{
    return {room,source,{},wrapper||(sourcePresent&&
        (!validSharedRoomId(room)||!validSharedRoomId(source)||room!=source))};
}
// The live IRC handler owns source tags. Channel::addMessage notifies the
// bridge synchronously; match both exact objects, never infer from badge art
// or retain metadata for historical/cloned rows.
class ScopedSharedChatAttribution
{
public:
    ScopedSharedChatAttribution(const Channel &channel,const Message *message,SharedChatAttribution attribution)
        : channel_(&channel),message_(message),attribution_(std::move(attribution)),previous_(current_)
    {current_=this;}
    ~ScopedSharedChatAttribution(){current_=previous_;}
    ScopedSharedChatAttribution(const ScopedSharedChatAttribution &)=delete;
    ScopedSharedChatAttribution &operator=(const ScopedSharedChatAttribution &)=delete;
    static const SharedChatAttribution *find(const Channel &channel,const Message *message)
    {
        for(auto *entry=current_;entry;entry=entry->previous_)
            if(entry->channel_==&channel&&entry->message_==message)return &entry->attribution_;
        return nullptr;
    }
private:
    const Channel *channel_;
    const Message *message_;
    SharedChatAttribution attribution_;
    const ScopedSharedChatAttribution *previous_;
    inline static thread_local const ScopedSharedChatAttribution *current_=nullptr;
};
}
