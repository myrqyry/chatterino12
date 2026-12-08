// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/youtube/NativeYouTubeProtocol.hpp"
#include <iostream>
#include <QJsonArray>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
using namespace chatterino::youtube;
int main(){
 const auto html=QByteArray(R"(var ytInitialPlayerResponse = {"videoDetails":{"videoId":"AbcdEF12_34","isLive":true}};var ytInitialData = {"contents":{"liveChatRenderer":{"continuations":[{"reloadContinuationData":{"continuation":"CAQ="}}]}}};ytcfg.set({"INNERTUBE_API_KEY":"public-test","INNERTUBE_CONTEXT":{"client":{"clientName":"WEB","clientVersion":"2.1"}}});)");
 auto page=parsePage(html,"AbcdEF12_34");
 CHECK(page&&page->video=="AbcdEF12_34"&&page->continuation=="CAE=");
 CHECK(!parsePage(html,"xxxxxxxxxxx"));
 CHECK(!parsePage(QByteArray(html).replace("true","false"),"AbcdEF12_34"));
 CHECK(liveContinuation("CAQIBA==").isEmpty());
 auto response=QJsonDocument::fromJson(R"({"continuationContents":{"liveChatContinuation":{"actions":[{"addChatItemAction":{"item":{"liveChatTextMessageRenderer":{"id":"m1","authorExternalChannelId":"UCviewer","authorName":{"simpleText":"Viewer"},"message":{"runs":[{"text":"Hello "},{"emoji":{"shortcuts":[":wave:"]}}]},"timestampUsec":"1796668800000000"}}}},{"addChatItemAction":{"item":{"liveChatPaidMessageRenderer":{"id":"m2","authorExternalChannelId":"UCviewer","authorName":{"simpleText":"Viewer"},"message":{"simpleText":"Paid"},"purchaseAmountText":{"simpleText":"$5.00"}}}}},{"markChatItemAsDeletedAction":{"targetItemId":"m1"}},{"markChatItemsByAuthorAsDeletedAction":{"externalChannelId":"UCviewer"}},{"replayChatItemAction":{"actions":[]}}],"continuations":[{"invalidationContinuationData":{"continuation":"next","timeoutMs":10000}}]}}})").object();
 auto batch=parseBatch(response,"@creator");
 CHECK(batch&&batch->events.size()==4&&batch->delay==10000&&batch->next=="next");
 CHECK(batch->events[0]["channelName"].toString()=="@creator");
 CHECK(batch->events[0]["message"].toObject()["text"].toString()=="Hello :wave:");
 CHECK(batch->events[1]["data"].toObject()["formattedAmount"].toString()=="$5.00");
 CHECK(batch->events[2]["data"].toObject()["messageId"].toString()=="m1");
 CHECK(batch->events[3]["data"].toObject()["targetUserId"].toString()=="UCviewer");
 auto rich=QJsonDocument::fromJson(R"JSON({"continuationContents":{"liveChatContinuation":{"actions":[{"addChatItemAction":{"item":{"liveChatTextMessageRenderer":{"id":"rich","authorExternalChannelId":"UCviewer","authorName":{"simpleText":"Viewer"},"authorBadges":[{"liveChatAuthorBadgeRenderer":{"icon":{"iconType":"MODERATOR"},"tooltip":"Moderator"}},{"liveChatAuthorBadgeRenderer":{"customThumbnail":{"thumbnails":[{"url":"https://yt3.ggpht.com/member=s32"}]},"tooltip":"Member (6 months)"}}],"message":{"runs":[{"text":"Hi "},{"emoji":{"emojiId":"custom","shortcuts":[":wave:"],"image":{"thumbnails":[{"url":"https://yt3.ggpht.com/emote=s32"}]}}},{"text":"!"},{"emoji":{"shortcuts":[":unsafe:"],"image":{"thumbnails":[{"url":"https://yt3.ggpht.com.evil.invalid/emote"}]}}}]}}}}}]}}})JSON").object();
 auto decorated=parseBatch(rich,"@creator");CHECK(decorated&&decorated->events.size()==1);
 auto message=decorated->events[0]["message"].toObject();
 auto runs=message["fragments"].toArray();CHECK(runs.size()==4);
 CHECK(runs[1].toObject()["imageUrl"].toString()=="https://yt3.ggpht.com/emote=s32");
 CHECK(runs[3].toObject()["imageUrl"].toString().isEmpty());
 CHECK(message["text"].toString()=="Hi :wave:!:unsafe:");
 auto badges=message["user"].toObject()["badges"].toArray();
 CHECK(badges.size()==2&&badges[0].toObject()["label"].toString()=="Moderator");
 CHECK(badges[1].toObject()["imageUrl"].toString()=="https://yt3.ggpht.com/member=s32");
 CHECK(!parseBatch({},"@creator"));
 return 0;
}
