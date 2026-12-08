// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets/splits/PublicChatBanner.hpp"
#include "providers/chatbus/PublicLiveChannel.hpp"
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace chatterino {
PublicChatBanner::PublicChatBanner(QWidget *parent)
    : SplitBanner(parent),retry_(new QPushButton("Reconnect",this))
{
    setObjectName("publicChatStatus");
    headerLabel_->setObjectName("publicChatStatusLabel");
    headerLabel_->setTextFormat(Qt::PlainText);
    headerLabel_->setWordWrap(true);
    retry_->setObjectName("publicChatReconnect");
    headerRow_->addWidget(retry_);
    connect(retry_,&QPushButton::clicked,this,[this]{
        if(auto channel=channel_.lock())channel->reconnect();
    });
    hide();
}
void PublicChatBanner::setChannel(std::shared_ptr<PublicLiveChannel> channel)
{
    connections_.clear();
    channel_=channel;
    if(channel)connections_.managedConnect(channel->connectionChanged,[this]{refresh();});
    refresh();
}
void PublicChatBanner::refresh()
{
    auto channel=channel_.lock();
    if(!channel){hide();return;}
    const auto state=channel->connectionState();
    const auto provider=channel->getType()==Channel::Type::YouTube?"YouTube":"TikTok";
    QString status="Disconnected";
    if(state=="connected")status="Connected";
    else if(state=="connecting")status="Connecting…";
    else if(state=="reconnecting")status="Reconnecting…";
    else if(state=="error")status="Connection failed";
    headerLabel_->setText(QString("%1 · %2 · Read-only").arg(provider,status));
    headerLabel_->setToolTip(channel->connectionDetail());
    retry_->setToolTip(channel->connectionDetail());
    retry_->setVisible(state!="connected"&&state!="connecting"&&state!="reconnecting");
    show();
}
}
