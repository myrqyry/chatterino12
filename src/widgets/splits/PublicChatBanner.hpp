// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "widgets/splits/SplitBanner.hpp"
#include <pajlada/signals/signalholder.hpp>
#include <memory>

class QPushButton;
namespace chatterino {
class PublicLiveChannel;
class PublicChatBanner final : public SplitBanner
{
public:
    explicit PublicChatBanner(QWidget *parent);
    void setChannel(std::shared_ptr<PublicLiveChannel> channel);
private:
    void refresh();
    std::weak_ptr<PublicLiveChannel> channel_;
    pajlada::Signals::SignalHolder connections_;
    QPushButton *retry_;
    QLabel *detail_;
};
}
