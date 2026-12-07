// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "common/Channel.hpp"
#include <QProcess>
#include <QJsonObject>
#include <QTimer>

namespace chatterino {
class TikTokChannel final : public Channel
{
public:
    static ChannelPtr getOrCreate(const QString &room);
    static void shutdownAll();
    explicit TikTokChannel(const QString &room);
    ~TikTokChannel() override;
    bool isWritable() const override {return false;}
    bool canReconnect() const override {return true;}
    void reconnect() override {stop();connectRoom();}
    bool isLive() const override {return state_=="connected";}
    const QString &getDisplayName() const override {return displayName_;}
    const QString &getLocalizedName() const override {return displayName_;}
    void connectRoom();
    // Also used by controlled protocol tests; no provider access here.
    void receiveEvent(const QJsonObject &event);
private:
    void stop();
    void consume();
    QProcess process_;
    QTimer startup_;
    QByteArray buffer_;
    QString displayName_,state_;
    bool stopping_=false;
};
}
