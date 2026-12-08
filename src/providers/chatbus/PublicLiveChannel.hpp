// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "common/Channel.hpp"
#include <QProcess>
#include <QJsonObject>
#include <QTimer>

namespace chatterino {
class NativeTikTokSession;
class NativeYouTubeSession;
class PublicLiveChannel final : public Channel
{
public:
    static ChannelPtr getOrCreate(const QString &room,Type type=Type::TikTok);
    static void shutdownAll();
    explicit PublicLiveChannel(const QString &room,Type type);
    ~PublicLiveChannel() override;
    bool isWritable() const override {return false;}
    bool canReconnect() const override {return true;}
    void reconnect() override {stop();connectRoom();}
    bool isLive() const override {return state_=="connected";}
    const QString &getDisplayName() const override {return displayName_;}
    const QString &getLocalizedName() const override {return displayName_;}
    void connectRoom();
    const QString &connectionState() const {return state_;}
    const QString &connectionDetail() const {return detail_;}
    pajlada::Signals::NoArgSignal connectionChanged;
    // Also used by controlled protocol tests; no provider access here.
    void receiveEvent(const QJsonObject &event);
private:
    void addSystemMessage(const QString &text);
    void stop();
    void setConnectionState(QString state,QString detail={});
    void consume();
    QProcess process_;
    std::unique_ptr<NativeTikTokSession> nativeTikTok_;
    std::unique_ptr<NativeYouTubeSession> nativeYouTube_;
    QTimer startup_;
    QByteArray buffer_;
    QString displayName_,state_,detail_,provider_,label_;
    bool stopping_=false;
};
}
