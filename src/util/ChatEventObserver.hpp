// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "common/Channel.hpp"
#include <QCoreApplication>
#include <QJsonObject>
#include <QThread>
#include <functional>

namespace chatterino {
// Host-only observer seam. No OBS dependency in the Chatterino core.
// Installation, removal and callbacks are GUI-thread-only.
class ChatEventObserver
{
public:
    using Callback=std::function<void(const Channel &,const QString &,const MessagePtr &,
                                      const QString &,std::optional<MessageFlags>)>;
    using StructuredCallback=std::function<void(const Channel &,QJsonObject)>;
    static void setStructured(StructuredCallback cb) { structured_=std::move(cb); }
    static bool hasStructured() { return QCoreApplication::instance() && QThread::currentThread()==QCoreApplication::instance()->thread() && bool(structured_); }
    static void emitStructured(const Channel &channel,QJsonObject event)
    {
        if(QCoreApplication::instance() && QThread::currentThread()==QCoreApplication::instance()->thread() &&
           structured_ && !event.isEmpty() && (channel.getType()==Channel::Type::Twitch || channel.getType()==Channel::Type::Kick ||
            channel.getType()==Channel::Type::YouTube || channel.getType()==Channel::Type::TikTok))
            structured_(channel,std::move(event));
    }
    static void set(Callback cb) { callback_=std::move(cb); }
    static void emitEvent(const Channel &channel,const QString &kind,
                          const MessagePtr &message={},const QString &target={},
                          std::optional<MessageFlags> flags=std::nullopt)
    {
        if(!QCoreApplication::instance() ||
           QThread::currentThread()!=QCoreApplication::instance()->thread() ||
           !callback_ || (channel.getType()!=Channel::Type::Twitch &&
                          channel.getType()!=Channel::Type::Kick)) return;
        callback_(channel,kind,message,target,flags);
    }
private:
    inline static Callback callback_;
    inline static StructuredCallback structured_;
};
} // namespace chatterino
