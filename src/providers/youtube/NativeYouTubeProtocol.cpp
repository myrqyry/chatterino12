// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/youtube/NativeYouTubeProtocol.hpp"
#include "providers/chatbus/PublicChatArtwork.hpp"
#include <QDateTime>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
namespace chatterino::youtube {
namespace {
constexpr qsizetype MAX_PAGE=4*1024*1024;
QJsonObject extract(const QByteArray &html,qsizetype start)
{
    while(start<html.size()&&QChar::fromLatin1(html[start]).isSpace())++start;
    if(start>=html.size()||html[start]!='{')return {};
    bool quoted=false,escaped=false;int depth=0;
    for(auto i=start;i<html.size();++i){
        char c=html[i];
        if(quoted){if(escaped)escaped=false;else if(c=='\\')escaped=true;else if(c=='"')quoted=false;continue;}
        if(c=='"'){quoted=true;continue;}
        if(c=='{'||c=='['){if(++depth>128)return {};}
        else if(c=='}'||c==']'){if(--depth==0)return QJsonDocument::fromJson(html.mid(start,i-start+1)).object();}
    }
    return {};
}
QJsonObject marked(const QByteArray &html,const QList<QByteArray> &markers)
{
    for(const auto &marker:markers){
        auto pos=html.indexOf(marker);
        if(pos>=0){auto object=extract(html,pos+marker.size());if(!object.isEmpty())return object;}
    }
    return {};
}
QJsonObject findRenderer(const QJsonValue &value,int depth,int &budget)
{
    if(depth>48||--budget<0)return {};
    if(value.isObject()){
        const auto obj=value.toObject();
        if(obj["liveChatRenderer"].isObject())return obj["liveChatRenderer"].toObject();
        for(const auto &v:obj){auto found=findRenderer(v,depth+1,budget);if(!found.isEmpty())return found;}
    }else if(value.isArray()){
        for(const auto &v:value.toArray()){auto found=findRenderer(v,depth+1,budget);if(!found.isEmpty())return found;}
    }
    return {};
}
QString plain(const QJsonValue &value)
{
    const auto obj=value.toObject();auto text=obj["simpleText"].toString();
    if(text.isEmpty()){
        for(const auto &entry:obj["runs"].toArray()){
            const auto run=entry.toObject();
            if(run["text"].isString())text+=run["text"].toString();
            else if(run["emoji"].isObject()){
                const auto emoji=run["emoji"].toObject();
                const auto shortcuts=emoji["shortcuts"].toArray();
                text+=shortcuts.isEmpty()?emoji["emojiId"].toString():shortcuts[0].toString();
            }
            if(text.size()>16000)return {};
        }
    }
    return text.size()<=16000?text:QString{};
}
QString artwork(const QJsonValue &value)
{
    const auto thumbnails=value.toObject()["thumbnails"].toArray();
    for (const auto &entry : thumbnails)
    {
        const auto url=entry.toObject()["url"].toString();
        if (publiclive::isYouTubeArtworkUrl(QUrl(url))) return url;
    }
    return {};
}
QJsonArray fragments(const QJsonValue &value)
{
    QJsonArray result;
    const auto runs=value.toObject()["runs"].toArray();
    if (runs.size()>128) return {};
    int images=0;
    for (const auto &entry:runs)
    {
        const auto run=entry.toObject();
        if (run["text"].isString())
            result.append(QJsonObject{{"text",run["text"].toString()}});
        else if (run["emoji"].isObject())
        {
            const auto emoji=run["emoji"].toObject();
            const auto shortcuts=emoji["shortcuts"].toArray();
            const auto label=shortcuts.isEmpty()?emoji["emojiId"].toString():shortcuts[0].toString();
            if (label.isEmpty()) continue;
            const auto url=images<16?artwork(emoji["image"]):QString{};
            if (!url.isEmpty()) ++images;
            result.append(QJsonObject{{"text",label},{"imageUrl",url}});
        }
    }
    return result;
}
QJsonArray badges(const QJsonObject &renderer)
{
    QJsonArray result;
    for (const auto &entry:renderer["authorBadges"].toArray())
    {
        if (result.size()>=8) break;
        const auto badge=entry.toObject()["liveChatAuthorBadgeRenderer"].toObject();
        const auto icon=badge["icon"].toObject()["iconType"].toString();
        auto label=badge["tooltip"].toString().left(96);
        QString role;
        if (icon=="MODERATOR") {role="authority";label="Moderator";}
        else if (icon=="OWNER") {role="authority";label="Owner";}
        else if (icon=="VERIFIED") {role="authority";label="Verified";}
        const auto url=artwork(badge["customThumbnail"]);
        if (!url.isEmpty() && role.isEmpty()) role="subscription";
        if (label.isEmpty()) label="YouTube badge";
        if (!role.isEmpty()) result.append(QJsonObject{{"label",label},{"role",role},{"imageUrl",url}});
    }
    return result;
}
QString id(const QJsonValue &v){const auto s=v.toString();return s.size()<=128&&!s.contains(QChar(0))?s:QString{};}
}
QString liveContinuation(const QString &token)
{
    // Same explicit live-chat view selection as our qualified Chatbus reader.
    // Fail closed on unknown/ambiguous token structure, never read Top Chat silently.
    if(token.isEmpty()||token.size()>16384)return {};
    const auto decoded=QUrl::fromPercentEncoding(token.toUtf8()).toLatin1();
    auto result=QByteArray::fromBase64Encoding(decoded,QByteArray::Base64UrlEncoding|QByteArray::AbortOnBase64DecodingErrors);
    if(!result)return {};
    auto bytes=result.decoded;
    const QByteArray selector("\x08\x04",2);
    const auto at=bytes.indexOf(selector);
    if(at<0||bytes.indexOf(selector,at+2)>=0)return {};
    bytes[at+1]=char(1);
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding));
}
std::optional<Page> parsePage(const QByteArray &html,const QString &room)
{
    if(html.size()>MAX_PAGE)return {};
    const auto player=marked(html,{"var ytInitialPlayerResponse =","window[\"ytInitialPlayerResponse\"] ="});
    const auto video=player["videoDetails"].toObject();
    const auto vid=video["videoId"].toString();
    if(!QRegularExpression("^[a-zA-Z0-9_-]{11}$").match(vid).hasMatch()||video["isLive"]!=QJsonValue(true))return {};
    if(room.size()==11&&!room.startsWith('@')&&vid!=room)return {};
    if(room.startsWith("UC")&&room.size()==24&&video["channelId"].toString()!=room)return {};
    const auto data=marked(html,{"var ytInitialData =","window[\"ytInitialData\"] =","window['ytInitialData'] ="});
    int budget=100000;const auto renderer=findRenderer(data,0,budget);
    if(renderer.isEmpty()||renderer["isReplay"].toBool())return {};
    const auto tokens=renderer["continuations"].toArray();
    if(tokens.isEmpty())return {};
    const auto token=liveContinuation(tokens[0].toObject()["reloadContinuationData"].toObject()["continuation"].toString());
    if(token.isEmpty())return {};
    QJsonObject config;
    qsizetype pos=0;
    while((pos=html.indexOf("ytcfg.set(",pos))>=0){
        pos+=10;const auto obj=extract(html,pos);
        for(const auto &k:{"INNERTUBE_API_KEY","INNERTUBE_CONTEXT"})if(obj.contains(k))config.insert(k,obj[k]);
    }
    const auto key=config["INNERTUBE_API_KEY"].toString();const auto context=config["INNERTUBE_CONTEXT"].toObject();
    const auto client=context["client"].toObject();
    if(key.isEmpty()||key.size()>256||client["clientName"].toString()!="WEB"||client["clientVersion"].toString().isEmpty())return {};
    return Page{vid,key,token,context};
}
std::optional<Batch> parseBatch(const QJsonObject &response,const QString &room)
{
    const auto contents=response["continuationContents"].toObject();
    if(!contents["liveChatContinuation"].isObject())return {};
    const auto chat=contents["liveChatContinuation"].toObject();
    if(chat.contains("actions")&&!chat["actions"].isArray())return {};
    const auto actions=chat["actions"].toArray();
    if(actions.size()>1024)return {};
    Batch batch;qsizetype total=0;
    for(const auto &value:actions){
        const auto action=value.toObject();
        QJsonObject base{{"platform","youtube"},{"channelName",room},{"origin","live"},{"timestamp",QDateTime::currentMSecsSinceEpoch()}};
        QString target;
        for(const auto &k:{"markChatItemAsDeletedAction","removeChatItemAction"})if(target.isEmpty())target=id(action[k].toObject()["targetItemId"]);
        if(!target.isEmpty()){base["type"]="message-delete";base["data"]=QJsonObject{{"messageId",target}};batch.events.push_back(base);continue;}
        for(const auto &k:{"markChatItemsByAuthorAsDeletedAction","removeChatItemByAuthorAction"})if(target.isEmpty())target=id(action[k].toObject()["externalChannelId"]);
        if(!target.isEmpty()){base["type"]="system";base["data"]=QJsonObject{{"kind","chat-clear-user"},{"targetUserId",target}};batch.events.push_back(base);continue;}
        const auto item=action["addChatItemAction"].toObject()["item"].toObject();
        const bool paid=item["liveChatPaidMessageRenderer"].isObject(),sticker=item["liveChatPaidStickerRenderer"].isObject();
        const auto r=item[paid?"liveChatPaidMessageRenderer":sticker?"liveChatPaidStickerRenderer":"liveChatTextMessageRenderer"].toObject();
        const auto mid=id(r["id"]),uid=id(r["authorExternalChannelId"]),name=plain(r["authorName"]).left(128),message=plain(r["message"]);
        if(mid.isEmpty()||uid.isEmpty()||name.isEmpty()||(!paid&&!sticker&&message.isEmpty()))continue;
        total+=message.size();if(total>256*1024)return {};
        bool ok=false;auto ts=r["timestampUsec"].toString().toLongLong(&ok);
        if(ok&&ts>0&&ts<4102444800000000LL)base["timestamp"]=ts/1000;
        const QJsonObject user{{"platform","youtube"},{"id",uid},{"username",name},{"displayName",name},{"badges",badges(r)}};
        base["id"]=mid;base["type"]=paid||sticker?"donation":"message";base["user"]=user;
        if(paid||sticker){const auto amount=plain(r["purchaseAmountText"]).left(64);if(amount.isEmpty())continue;base["data"]=QJsonObject{{"kind",sticker?"super-sticker":"super-chat"},{"formattedAmount",amount}};}
        if(!sticker)base["message"]=QJsonObject{{"id",mid},{"user",user},{"text",message},{"fragments",fragments(r["message"])}};
        batch.events.push_back(base);
    }
    if(chat.contains("continuations")&&!chat["continuations"].isArray())return {};
    const auto tokens=chat["continuations"].toArray();
    if(tokens.size()>32)return {};
    for(const auto &v:tokens){
        for(const auto &k:{"invalidationContinuationData","timedContinuationData","reloadContinuationData"}){
            const auto c=v.toObject()[k].toObject();const auto token=c["continuation"].toString();
            if(token.isEmpty()||token.size()>16384)continue;
            batch.next=token;
            const auto ms=c["timeoutMs"].toInteger(1000);
            // Never poll earlier than the provider's specified delay.
            batch.delay=int(std::clamp<qint64>(ms,1000,2147483647));
            return batch;
        }
    }
    if(!tokens.isEmpty())return {};
    return batch;
}
}
