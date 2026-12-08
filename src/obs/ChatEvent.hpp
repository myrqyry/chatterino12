// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "messages/Emote.hpp"
#include "obs/ChatScope.hpp"
#include "providers/chatbus/PublicChatArtwork.hpp"

#include "messages/Image.hpp"
#include "messages/Message.hpp"
#include "messages/MessageElement.hpp"
#include "providers/twitch/TwitchBadge.hpp"
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <optional>

namespace chatterino::obschat {
inline QJsonObject envelope(const QString &platform, const QString &channel,
                            const QString &type, qint64 timestamp)
{
    const auto scope=channelKey(platform, channel);
    if (scope.isEmpty()) return {};
    return {{"type",type},{"platform",scope.section(':',0,0)},{"channelName",scope.section(':',1)},
            {"timestamp",timestamp},{"origin","live"}};
}

inline QString publicImage(const QString &value)
{
    QUrl url(value, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.hasQuery() ||
        url.hasFragment() || !url.userInfo().isEmpty() || url.port(-1) != -1)
        return {};
    const auto host = url.host();
    if(publiclive::isYouTubeArtworkUrl(url) && host!="www.gstatic.com")return url.toString(QUrl::FullyEncoded);
    for(const auto &suffix:{"tiktokcdn.com","tiktokcdn-us.com","tiktokcdn-eu.com","byteoversea.com","ibytedtos.com","muscdn.com","byteimg.com"})
        if(host==suffix||host.endsWith("."+QString::fromLatin1(suffix)))return url.toString(QUrl::FullyEncoded);

    // Twitch bits CDN is a single explicit distribution, not arbitrary CloudFront.
    if(host=="d3aqoihi2n8ty8.cloudfront.net" && url.path().startsWith("/actions/"))return url.toString(QUrl::FullyEncoded);
    // Public provider CDN assets only. Never export local files, authenticated
    // media URLs, arbitrary image hosts or credentials.
    for (const auto &suffix : {"jtvnw.net","twitchcdn.net","7tv.app","7tv.io",
                              "betterttv.net","frankerfacez.com","kick.com",
                              "kickcdn.com","files.kick.com","twimg.com"})
        if (host == suffix || host.endsWith("." + QString::fromLatin1(suffix)))
            return url.toString(QUrl::FullyEncoded);
    return {};
}

inline QJsonObject artwork(const EmotePtr &emote)
{
    if (!emote || emote->name.string.isEmpty()) return {};
    QJsonArray images, imageRecords;
    QString url;
    for (const auto &image : {emote->images.getImage1(),emote->images.getImage2(),emote->images.getImage3()})
    {
        if (!image) continue;
        const auto candidate=publicImage(image->url().string);
        if (candidate.isEmpty()) continue;
        if (url.isEmpty()) url=candidate;
        images.append(candidate);
        QJsonObject record{{"url",candidate}};
        if(image->loaded()){record["width"]=image->width();record["height"]=image->height();record["animated"]=image->animated();}
        if(image->scale()>0)record["scale"]=1.0/image->scale();
        imageRecords.append(record);
    }
    if (url.isEmpty()) return {};
    auto host=QUrl(url).host();
    QString provider="custom";
    if(publiclive::isYouTubeArtworkUrl(QUrl(url)))provider="youtube";
    else if(host.contains("tiktokcdn")||host.endsWith("byteoversea.com")||host.endsWith("ibytedtos.com")||host.endsWith("muscdn.com")||host.endsWith("byteimg.com"))provider="tiktok";
    else if (host.endsWith("jtvnw.net") || host.endsWith("twitchcdn.net") || host=="d3aqoihi2n8ty8.cloudfront.net") provider="twitch";
    else if(host.endsWith("7tv.app") || host.endsWith("7tv.io")) provider="7tv";
    else if(host.endsWith("betterttv.net")) provider="bttv";
    else if(host.endsWith("frankerfacez.com")) provider="ffz";
    else if(host.endsWith("kick.com") || host.endsWith("kickcdn.com")) provider="kick";
    QJsonObject result{{"id",emote->id.string.isEmpty()?url:emote->id.string},
            {"code",emote->name.string},{"url",url},{"altUrls",images},
            {"provider",provider},{"zeroWidth",emote->zeroWidth && !emote->hiddenModifier()},{"images",imageRecords}};
    if(emote->modifierFlags){
        result["modifier"]=emote->hiddenModifier()?"hidden":"overlay";
        result["modifierFlags"]=static_cast<qint64>(*emote->modifierFlags);
    }
    if(!emote->author.string.isEmpty())result["ownerName"]=emote->author.string.left(128);
    return result;
}

inline bool privateFlags(MessageFlags flags)
{
    return flags.hasAny(MessageFlag::Whisper, MessageFlag::AutoMod,
        MessageFlag::AutoModOffendingMessage, MessageFlag::AutoModOffendingMessageHeader,
        MessageFlag::AutoModBlockedTerm, MessageFlag::LowTrustUsers,
        MessageFlag::RestrictedMessage, MessageFlag::MonitoredMessage,
        MessageFlag::RecentMessage, MessageFlag::DoNotLog, MessageFlag::Debug,
        MessageFlag::Disabled, MessageFlag::ModerationAction, MessageFlag::Timeout);
}

inline QJsonArray fragments(const Message &m)
{
    // Preserve the provider message body exactly. Use only emote elements
    // actually resolved by Chatterino, matching complete whitespace tokens
    // in their original order rather than retokenizing with global emote maps.
    QJsonArray out;
    auto text=m.messageText;
    qsizetype offset=0;
    auto appendText=[&](qsizetype end) {
        if (end>offset) out.append(QJsonObject{{"type","text"},{"text",text.mid(offset,end-offset)}});
        offset=end;
    };
    // Parser-produced positions take precedence over heuristic matching.
    // Validate the current element and exact body range before using them
    // (a plugin may have edited a cloned message).
    if(m.emoteSpans)
    {
        for(const auto &span:*m.emoteSpans)
        {
            if(span.start<offset||span.end<=span.start||span.end>text.size())continue;
            const auto literal=text.mid(span.start,span.end-span.start);
            if(span.cheerBits>0)
            {
                if(literal!=span.cheerText||!m.flags.has(MessageFlag::CheerMessage))continue;
                auto art=artwork(span.cheerArtwork);
                QJsonObject fragment{{"type","cheermote"},{"text",literal},{"bits",span.cheerBits}};
                if(!art.isEmpty()){art["code"]=literal;fragment["emote"]=art;}
                appendText(span.start);out.append(fragment);offset=span.end;continue;
            }
            if(span.elementIndex>=m.elements.size())continue;
            const auto &element=m.elements[span.elementIndex];
            if(auto *gif=dynamic_cast<const TwitchGifElement *>(element.get()))
            {
                if(gif->copyText()!=literal)continue;
                const auto url=gif->getLink().value;
                static const QRegularExpression giphy("^https://i[.]giphy[.]com/([A-Za-z0-9]{1,128})[.]webp$");
                auto match=giphy.match(url);if(!match.hasMatch())continue;
                appendText(span.start);
                out.append(QJsonObject{{"type","media"},{"text",literal},{"mediaType","gif"},
                    {"url",url},{"id",match.captured(1)},{"alt",literal}});
                offset=span.end;continue;
            }
            if(element->getFlags().hasAny(MessageElementFlag::RepliedMessage,
                MessageElementFlag::Username,MessageElementFlag::Badges,
                MessageElementFlag::ModeratorTools,MessageElementFlag::ChannelPointReward))continue;
            EmotePtr base;
            QJsonArray overlays,modifiers;
            auto pos=span.start;
            auto consume=[&](const EmotePtr &emote){
                if(!emote)return false;
                if(base)while(pos<span.end&&text[pos].isSpace())++pos;
                const auto &name=emote->name.string;
                if(name.isEmpty()||name.size()>span.end-pos||
                   QStringView(text).mid(pos,name.size())!=name)return false;
                pos+=name.size();
                if(!base){base=emote;return true;}
                auto art=artwork(emote);if(art.isEmpty())return false;
                if(emote->hiddenModifier())modifiers.append(art);else overlays.append(art);
                return true;
            };
            bool valid=true;
            if(auto *layered=dynamic_cast<const LayeredEmoteElement *>(element.get()))
            {
                for(const auto &layer:layered->getEmotes())if(!consume(layer.ptr)){valid=false;break;}
            }
            else if(auto *emote=dynamic_cast<const EmoteElement *>(element.get()))valid=consume(emote->getEmote());
            else valid=false;
            if(!valid||pos!=span.end||!base)continue;
            auto art=artwork(base);if(art.isEmpty())continue;
            appendText(span.start);
            QJsonObject fragment{{"type","emote"},{"text",text.mid(span.start,span.end-span.start)},
                {"emote",art},{"overlays",overlays},{"modifiers",modifiers}};
            if (auto *emote=dynamic_cast<const EmoteElement *>(element.get()); emote && emote->isGigantified())
                fragment["gigantified"]=true;
            else if(auto *layered=dynamic_cast<const LayeredEmoteElement *>(element.get()); layered && layered->isGigantified())
                fragment["gigantified"]=true;
            out.append(fragment);
            offset=span.end;
        }
        appendText(text.size());
        return out;
    }
    static const QRegularExpression token("\\S+");
    for (const auto &element : m.elements)
    {
        if (element->getFlags().hasAny(MessageElementFlag::RepliedMessage,
                MessageElementFlag::Username,MessageElementFlag::Badges,
                MessageElementFlag::ModeratorTools,MessageElementFlag::ChannelPointReward))
            continue;
        EmotePtr base;
        QJsonArray overlays, modifiers;
        QStringList words;
        if (auto *layered=dynamic_cast<const LayeredEmoteElement *>(element.get()))
        {
            for(const auto &layer:layered->getEmotes())
            {
                if(!layer.ptr) continue;
                if(!base) base=layer.ptr;
                else {
                    auto item=artwork(layer.ptr);
                    if(!item.isEmpty()){if(layer.ptr->hiddenModifier())modifiers.append(item);else overlays.append(item);}
                }
                words.append(layer.ptr->name.string);
            }
        }
        else if(auto *emote=dynamic_cast<const EmoteElement *>(element.get()))
        {
            base=emote->getEmote();
            if(base) words.append(base->name.string);
        }
        if(!base || words.isEmpty()) continue;
        auto art=artwork(base);
        if(art.isEmpty()) continue;
        auto matches=token.globalMatch(text,offset);
        while(matches.hasNext())
        {
            auto match=matches.next();
            if(match.captured()!=words.front()) continue;
            auto end=match.capturedEnd();
            auto next=matches;
            bool complete=true;
            for(qsizetype i=1;i<words.size();++i)
            {
                if(!next.hasNext()) {complete=false;break;}
                auto part=next.next();
                if(part.captured()!=words[i]) {complete=false;break;}
                end=part.capturedEnd();
            }
            if(!complete) continue;
            appendText(match.capturedStart());
            QJsonObject fragment{{"type","emote"},{"text",text.mid(offset,end-offset)},
                        {"emote",art},{"overlays",overlays},{"modifiers",modifiers}};
            if(auto *emote=dynamic_cast<const EmoteElement *>(element.get()); emote && emote->isGigantified())
                fragment["gigantified"]=true;
            else if(auto *layered=dynamic_cast<const LayeredEmoteElement *>(element.get()); layered && layered->isGigantified())
                fragment["gigantified"]=true;
            out.append(fragment);
            offset=end;
            break;
        }
    }
    appendText(text.size());
    return out;
}

inline QJsonObject messageEvent(const QString &platform,const QString &channel,
                                const Message &m,
                                std::optional<MessageFlags> overriding)
{
    if(privateFlags(m.flags) || (overriding && privateFlags(*overriding)) ||
       m.flags.has(MessageFlag::System) || (overriding && overriding->has(MessageFlag::System)) ||
       m.id.isEmpty() || m.id.size()>256 || m.loginName.isEmpty() ||
       m.messageText.size()>8192 || m.loginName.size()>100 || m.userID.size()>128)
        return {};
    auto timestamp=m.timestamp.isValid()?m.timestamp.toMSecsSinceEpoch():QDateTime::currentMSecsSinceEpoch();
    auto type=m.flags.has(MessageFlag::CheerMessage)?"cheer":
              m.flags.has(MessageFlag::Subscription)?"subscription":"message";
    auto out=envelope(platform,channel,type,timestamp);
    if(out.isEmpty()) return out;
    QJsonObject user{{"platform",platform},{"id",m.userID},{"username",m.loginName},
                     {"displayName",m.displayName.left(100)}};
    if(m.usernameColor.isValid()) user["color"]=m.usernameColor.name();
    QJsonArray refs,roles;
    if(platform=="twitch")
    {
        const auto &roomBadges=m.receivingRoomBadges ? *m.receivingRoomBadges : m.twitchBadges;
        for(const auto &badge:roomBadges)
        {
            if(badge.key_.isEmpty() || badge.key_.size()>128)continue;
            QJsonObject ref{{"id",badge.key_},{"provider","twitch"},{"version",badge.value_.left(128)}};
            if(auto it=m.twitchBadgeInfos.find(badge.key_);it!=m.twitchBadgeInfos.end())
                ref["info"]=it->second.left(128);
            refs.append(ref);
            if(badge.key_=="subscriber" || badge.key_=="moderator" || badge.key_=="broadcaster" ||
               badge.key_=="vip" || badge.key_=="staff" || badge.key_=="founder")
                roles.append(badge.key_);
        }
    }
    if(!refs.isEmpty())user["badgeRefs"]=refs;
    if(!roles.isEmpty())user["roles"]=roles;
    QJsonArray badges;
    for(const auto &el:m.elements)
    {
        if(auto *badge=dynamic_cast<const BadgeElement *>(el.get()))
        {
            auto art=artwork(badge->getEmote());
            if(!art.isEmpty()) badges.append(QJsonObject{
                {"id",art["id"]},{"name",art["code"]},{"provider",art["provider"]},{"scope",art["provider"]=="twitch"||art["provider"]=="kick"||art["provider"]=="youtube"||art["provider"]=="tiktok"?"native":"user"},{"images",art["images"]},{"url",art["url"]}});
        }
    }
    user["badges"]=badges;
    QJsonObject traits{{"highlighted",m.flags.has(MessageFlag::RedeemedHighlight)},
                       {"firstMessage",m.flags.has(MessageFlag::FirstMessage)}};
    if(m.flags.has(MessageFlag::Action)) traits["messageType"]="action";
    QJsonObject message{{"id",m.id},{"platform",platform},{"channelName",out["channelName"]},
                        {"user",user},{"text",m.messageText},{"fragments",fragments(m)},
                        {"timestamp",timestamp},{"traits",traits}};
    if(m.replyParent && !privateFlags(m.replyParent->flags))
        message["reply"]=QJsonObject{{"parentMessageId",m.replyParent->id},
                {"parentUsername",m.replyParent->loginName},{"parentDisplayName",m.replyParent->displayName}};
    out["id"]=m.id;out["user"]=user;out["message"]=message;
    if(m.bits) out["data"]=QJsonObject{{"bits",static_cast<qint64>(m.bits)}};
    return out;
}

inline QJsonObject controlEvent(const QString &platform,const QString &channel,
                                const QString &kind,const QString &target)
{
    auto out=envelope(platform,channel,kind=="delete"?"message-delete":
                        kind=="timeout"?"user-timeout":"system",QDateTime::currentMSecsSinceEpoch());
    if(out.isEmpty()) return out;
    if(kind=="delete")
    {
        if(target.isEmpty() || target.size()>256 || target.startsWith("automod_")) return {};
        out["data"]=QJsonObject{{"messageId",target}};
    }
    else if(kind=="timeout")
    {
        static const QRegularExpression valid("^[a-zA-Z0-9_-]{1,100}$");
        if(!valid.match(target).hasMatch()) return {};
        out["user"]=QJsonObject{{"platform",platform},{"username",target.toLower()}};
    }
    else if(kind=="clear" || kind=="overlay-clear") out["data"]=QJsonObject{{"kind",kind=="clear"?"chat-clear":"overlay-clear"}};
    else return {};
    return out;
}
} // namespace chatterino::obschat
