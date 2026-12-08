// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "messages/Message.hpp"
#include "providers/twitch/TwitchBadge.hpp"
#include <optional>

namespace chatterino {
// A historical badge observation, not a lookup of current permissions.
// No roles from another room or from moderation action targets.
inline std::optional<QString> observedChatRoles(const Message &message,
                                                 const QString &login,
                                                 const QString &room)
{
    if (login.isEmpty() || room.isEmpty() || message.id.isEmpty() ||
        message.platform != MessagePlatform::AnyOrTwitch ||
        message.loginName.compare(login, Qt::CaseInsensitive) != 0 ||
        message.channelName.compare(room, Qt::CaseInsensitive) != 0 ||
        message.flags.hasAny({MessageFlag::System, MessageFlag::ModerationAction,
                              MessageFlag::Subscription, MessageFlag::Timeout}))
        return std::nullopt;
    if (message.flags.has(MessageFlag::SharedMessage) && !message.receivingRoomBadges)
        return std::nullopt;
    const auto &badges = message.receivingRoomBadges ? *message.receivingRoomBadges : message.twitchBadges;
    QStringList roles;
    for (const auto &[key, label] : {
             std::pair{"broadcaster", "Broadcaster"},
             {"lead_moderator", "Lead moderator"}, {"moderator", "Moderator"},
             {"vip", "VIP"}, {"founder", "Founder"}, {"subscriber", "Subscriber"},
             {"staff", "Staff"}})
    {
        for (const auto &badge : badges)
        {
            if (badge.key_ == key)
            {
                roles.append(QString::fromLatin1(label));
                break;
            }
        }
    }
    return roles.join(" · ");
}
}
