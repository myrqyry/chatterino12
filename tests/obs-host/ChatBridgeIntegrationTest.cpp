// SPDX-License-Identifier: GPL-3.0-or-later
#include "obs/ChatBridge.hpp"
#include "providers/chatbus/PublicLiveChannel.hpp"
#include "widgets/dialogs/SettingsDialog.hpp"
#include "widgets/Window.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitHeader.hpp"
#include "widgets/buttons/DrawnButton.hpp"
#include <QMenu>
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/Notebook.hpp"
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include "obs/KickEvent.hpp"
#include "obs/TwitchEvent.hpp"
#include "obs/TwitchRewards.hpp"
#include "messages/MessageBuilder.hpp"
#include "messages/layouts/MessageLayoutElement.hpp"
#include "messages/layouts/MessageLayoutContext.hpp"
#include "messages/layouts/MessageLayoutContainer.hpp"
#include <QImage>
#include <QPainter>
#include "providers/seventv/eventapi/Dispatch.hpp"
#include "providers/ffz/FfzEmotes.hpp"
#include "providers/twitch/IrcMessageHandler.hpp"
#include "providers/kick/KickMessageBuilder.hpp"
#include "providers/kick/KickChannel.hpp"
#include "util/VectorMessageSink.hpp"
#include <boost/json/parse.hpp>
#include "obs/DockContents.hpp"
#include "common/Args.hpp"
#include "common/Modes.hpp"
#include "common/network/NetworkManager.hpp"
#include "providers/IvrApi.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Resources.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Updates.hpp"
#include "singletons/WindowManager.hpp"
#include "util/AsyncRuntime.hpp"
#include <QApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#include <thread>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
using namespace chatterino;
using namespace chatterino::obschat;
static bool until(auto condition)
{
    QElapsedTimer t;t.start();
    while(t.elapsed()<3000){QCoreApplication::processEvents();if(condition())return true;QThread::msleep(1);}
    return false;
}
struct Capture {
    QList<QJsonObject> events;
    QList<QString> results;
    QList<QString> resultIds;
    QList<bool> resultAccepted;
};
static void captureEvent(void *ctx,calldata_t *cd)
{
    auto *c=static_cast<Capture *>(ctx);
    c->events.append(QJsonDocument::fromJson(calldata_string(cd,"json")).object());
}
static void captureResult(void *ctx,calldata_t *cd)
{
    auto *c=static_cast<Capture *>(ctx);
    c->results.append(QString::fromUtf8(calldata_string(cd,"reason")));
    c->resultIds.append(QString::fromUtf8(calldata_string(cd,"request_id")));
    c->resultAccepted.append(calldata_bool(cd,"accepted"));
}
int main(int argc,char **argv)
{
    QApplication host(argc,argv);
    host.setQuitOnLastWindowClosed(false);
    QTemporaryDir config;
    CHECK(config.isValid());
    const auto args=Args::forEmbeddedHost(config.path());
    const Modes modes(args);
    const Paths paths(args,modes);
    Settings settings(modes,args,paths.settingsDirectory);
    Updates updates(modes,paths,settings);
    initResources();IvrApi::initialize();Helix::initialize();
    AsyncRuntime::beginEmbedded();NetworkManager::init();
    DockContents contents;
    Application app(settings,paths,args,modes,updates);
    app.getWindows()->setEmbeddedParent(&contents);
    app.initialize(settings,paths);

    // Native rendering: an asymmetric in-memory pixmap makes flips and
    // width reservation observable without any CDN request.
    {
        QPixmap source(8,8);source.fill(Qt::red);
        {QPainter p(&source);p.fillRect(4,0,4,8,Qt::blue);}
        auto image=Image::fromResourcePixmap(source);
        auto base=std::make_shared<Emote>();base->name={"Base"};base->images=ImageSet(image);
        auto flip=std::make_shared<Emote>();flip->name={"Flip"};flip->zeroWidth=true;flip->modifierFlags=3u|8u;
        settings.enableZeroWidthEmotes=true;
        settings.emoteScale=1.0f;
        MessageBuilder builder;
        builder.appendEmote(base);builder.appendEmote(flip);
        auto message=builder.release();
        CHECK(message->elements.size()==1);
        auto *layer=dynamic_cast<LayeredEmoteElement *>(message->elements.front().get());
        CHECK(layer && layer->getEmotes().size()==2);
        MessageColors colors;
        MessageLayoutContainer layout;
        layout.beginLayout(300,1,1,{});
        const MessageLayoutContext ctx{colors,MessageElementFlag::Emote,300,1,1,nullptr,*message};
        layer->addToContainer(layout,ctx);layout.endLayout();
        MessageLayoutElement *element=nullptr;
        for(int y=0;y<60&&!element;++y)for(int x=0;x<100&&!element;++x)element=layout.getElementAt({qreal(x),qreal(y)});
        CHECK(element && element->getRect().width()==16);
        QImage out(32,16,QImage::Format_ARGB32);out.fill(Qt::transparent);
        element->setPosition({0,0});
        {QPainter p(&out);element->paint(p,colors);CHECK(p.transform().isIdentity());}
        CHECK(out.pixelColor(1,3)==QColor(Qt::blue));
        CHECK(out.pixelColor(14,3)==QColor(Qt::red));
        CHECK(out.pixelColor(17,3).alpha()==0);
        auto cursed=std::make_shared<Emote>(*flip);cursed->modifierFlags=1u|16384u;
        MessageBuilder curseBuilder;curseBuilder.appendEmote(base);curseBuilder.appendEmote(cursed);
        auto curseMessage=curseBuilder.release();
        auto *curseLayer=dynamic_cast<LayeredEmoteElement *>(curseMessage->elements.front().get());
        LayeredImageLayoutElement curseLayout(*curseLayer,{image},{{8,8}},{8,8});
        QImage gray(8,8,QImage::Format_ARGB32);gray.fill(Qt::transparent);
        {QPainter p(&gray);static_cast<MessageLayoutElement &>(curseLayout).paint(p,colors);}
        auto color=gray.pixelColor(1,3);
        CHECK(color.red()==color.green() && color.green()==color.blue() && color.alpha()==255);
        auto bounce=std::make_shared<Emote>(*flip);bounce->modifierFlags=1u|65536u;
        MessageBuilder motionBuilder;motionBuilder.appendEmote(base);motionBuilder.appendEmote(bounce);
        auto motionMessage=motionBuilder.release();
        auto *motionLayer=dynamic_cast<LayeredEmoteElement *>(motionMessage->elements.front().get());
        LayeredImageLayoutElement motionLayout(*motionLayer,{image},{{8,8}},{8,8});
        settings.animateEmotes=true;
        QImage motion(8,8,QImage::Format_ARGB32);motion.fill(Qt::transparent);
        {QPainter p(&motion);auto &view=static_cast<MessageLayoutElement &>(motionLayout);
          view.paint(p,colors);CHECK(motion.pixelColor(1,3).alpha()==0);
          CHECK(view.paintAnimated(p,0));CHECK(p.transform().isIdentity());}
        CHECK(motion.pixelColor(1,3).alpha()>0);
        settings.animateEmotes=false;
        {QPainter p(&motion);CHECK(!static_cast<MessageLayoutElement &>(motionLayout).paintAnimated(p,0));}
        settings.animateEmotes=true;
    }

    // Reject malformed native gradients before the renderer dereferences
    // the first/last repeat stop. Verify unsigned RGBA is decoded correctly.
    {
        auto *paints=app.getSeventvPaints();
        std::vector<seventv::eventapi::User> users{
            seventv::eventapi::TwitchUser(QJsonObject{{"id","44"},{"username","paint_test"}})};
        auto invalid=QJsonDocument::fromJson(R"({"id":"bad-repeat","function":"LINEAR_GRADIENT","repeat":true,"stops":[]})").object();
        paints->addPaint(invalid);paints->assignPaintToUsers("bad-repeat",users);
        CHECK(!paints->getPaint("paint_test",false));
        auto valid=QJsonDocument::fromJson(R"({"id":"unsigned-paint","function":"LINEAR_GRADIENT","angle":90,"stops":[{"at":0,"color":4278190335},{"at":1,"color":65535}]})").object();
        paints->addPaint(valid);paints->assignPaintToUsers("unsigned-paint",users);
        auto resolved=paints->getPaint("paint_test",false);CHECK(resolved);
        auto brush=resolved->asBrush(Qt::black,{0,0,40,20});
        CHECK(brush.gradient() && brush.gradient()->stops().first().second==QColor(Qt::red));
        paints->clearPaintFromUsers("unsigned-paint",users);
    }
    {
        auto *paints=app.getSeventvPaints();
        std::vector<seventv::eventapi::User> users{
            seventv::eventapi::TwitchUser(QJsonObject{{"id","45"},{"username","Layer_Test"}})};
        paints->assignPaintToUsers("layered-test",users);
        CHECK(!paints->getPaint("layer_test",false));
        auto raw=QJsonDocument::fromJson(R"({"id":"layered-test","data":{"layers":[{"opacity":1,"ty":{"__typename":"PaintLayerTypeSingleColor","color":{"hex":"#0000ffff"}}},{"opacity":0.5,"ty":{"__typename":"PaintLayerTypeSingleColor","color":{"hex":"#ff0000ff"}}}]}})").object();
        paints->addPaint(raw);
        auto resolved=paints->getPaint("LAYER_TEST",false);CHECK(resolved);
        auto brush=resolved->asBrush(Qt::black,{0,0,40,20});
        auto pixel=brush.textureImage().pixelColor(10,10);
        CHECK(pixel.red()>=127 && pixel.red()<=128 && pixel.blue()>=127 && pixel.blue()<=128);
        auto wire=paints->getNamePaint("layer_test",false);
        CHECK(wire["layers"].toArray().size()==2);
        CHECK(wire["layers"].toArray()[1].toObject()["color"].toInteger()==0xffff0000LL);
        CHECK(paints->getNamePaint("layer_test",true).isEmpty());
        auto updated=raw;auto data=updated["data"].toObject();auto layers=data["layers"].toArray();
        auto first=layers[1].toObject();first["opacity"]=1;layers[1]=first;data["layers"]=layers;updated["data"]=data;
        paints->addPaint(updated);
        CHECK(paints->getPaint("layer_test",false)->asBrush(Qt::black,{0,0,40,20}).textureImage().pixelColor(10,10)==QColor(Qt::red));
        auto gradient=QJsonDocument::fromJson(R"({"id":"layered-test","data":{"layers":[{"opacity":1,"ty":{"__typename":"PaintLayerTypeLinearGradient","angle":90,"repeating":false,"stops":[{"at":0,"color":{"hex":"#ff0000ff"}},{"at":1,"color":{"hex":"#0000ffff"}}]}}]}})").object();
        paints->addPaint(gradient);
        auto linear=paints->getPaint("layer_test",false)->asBrush(Qt::black,{0,0,40,20}).textureImage();
        CHECK(linear.pixelColor(1,10).red()>220 && linear.pixelColor(38,10).blue()>220);
        auto radial=QJsonDocument::fromJson(R"({"id":"layered-test","data":{"layers":[{"opacity":1,"ty":{"__typename":"PaintLayerTypeRadialGradient","shape":"ELLIPSE","repeating":false,"stops":[{"at":0,"color":{"hex":"#ff0000ff"}},{"at":1,"color":{"hex":"#0000ffff"}}]}}]}})").object();
        paints->addPaint(radial);
        auto circle=paints->getPaint("layer_test",false)->asBrush(Qt::black,{0,0,40,20}).textureImage();
        CHECK(circle.pixelColor(20,10).red()>220 && circle.pixelColor(0,0).blue()>220);
        // Legacy cosmetic definitions must not downgrade richer paint data.
        auto legacy=QJsonDocument::fromJson(R"({"id":"layered-test","function":"LINEAR_GRADIENT","stops":[{"at":0,"color":255},{"at":1,"color":255}]})").object();
        paints->addPaint(legacy);
        CHECK(paints->getNamePaint("layer_test",false)["layers"].toArray().size()==1);
        paints->clearPaintFromUsers("layered-test",users);
        CHECK(!paints->getPaint("layer_test",false));
        paints->assignPaintToUsers("pending-removed",users);
        paints->clearPaintFromUsers("pending-removed",users);
        raw["id"]="pending-removed";paints->addPaint(raw);
        CHECK(!paints->getPaint("layer_test",false));
    }
    {
        auto channel=std::make_shared<TwitchChannel>("span_room");
        // IRC history is still displayable, but not a fresh notification.
        std::unique_ptr<Communi::IrcMessage> historyIrc(Communi::IrcMessage::fromData(
            "@id=history-check;user-id=42;display-name=Viewer;historical=1 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :old message",nullptr));
        auto [history, historyAlert] = MessageBuilder::makeIrcMessage(channel.get(),historyIrc.get(),{},QString("old message"),0);
        CHECK(history && history->flags.has(MessageFlag::DoNotTriggerNotification));
        CHECK(historyAlert.sound.isEmpty() && !historyAlert.windowAlert);
        // Source/receiving room mismatch also identifies a mirrored notice.
        std::unique_ptr<Communi::IrcMessage> mirroredNotice(Communi::IrcMessage::fromData(
            "@id=mirror-notice;user-id=42;display-name=Viewer;msg-id=announcement;room-id=111;source-room-id=222 :viewer!viewer@viewer.tmi.twitch.tv USERNOTICE #span_room :hello",nullptr));
        auto [notice, noticeAlert] = MessageBuilder::makeSystemMessageWithUser(
            "Viewer announced hello", "viewer", "Viewer", MessageColor::System,
            QTime::currentTime(), *mirroredNotice, channel.get());
        CHECK(notice && notice->flags.has(MessageFlag::SharedMessage));
        std::unique_ptr<Communi::IrcMessage> modiversary(Communi::IrcMessage::fromData(
            "@id=modiversary;user-id=42;display-name=Viewer;msg-id=modiversary;room-id=111 :viewer!viewer@viewer.tmi.twitch.tv USERNOTICE #span_room :hello",nullptr));
        auto [milestone, milestoneAlert] = MessageBuilder::makeSystemMessageWithUser(
            "Viewer celebrated moderation", "viewer", "Viewer", MessageColor::System,
            QTime::currentTime(), *modiversary, channel.get());
        CHECK(milestone && !milestone->flags.has(MessageFlag::WatchStreak));
        CHECK(milestone->flags.has(MessageFlag::UncategorizedNotification));
        // A destination moderator can have no deprecated user-type field.
        std::unique_ptr<Communi::IrcMessage> modIrc(Communi::IrcMessage::fromData(
            "@id=mod-check;user-id=42;display-name=Viewer;room-id=111;badges=moderator/1;mod=1 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :hello",nullptr));
        auto [modMessage, modAlert] = MessageBuilder::makeIrcMessage(
            channel.get(),modIrc.get(),{},QString("hello"),0);
        CHECK(modMessage);
        CHECK(std::ranges::none_of(modMessage->elements, [](const auto &e) {
            return dynamic_cast<TwitchModerationElement *>(e.get()) != nullptr;
        }));
        QString content=QString::fromUtf8("Kappa 😀 Kappa!");
        std::unique_ptr<Communi::IrcMessage> irc(Communi::IrcMessage::fromData(
            "@id=span-twitch;user-id=42;display-name=Viewer;emotes=25:8-12 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :"+content.toUtf8(),nullptr));
        auto [msg,alert]=MessageBuilder::makeIrcMessage(channel.get(),irc.get(),{},content,0);
        CHECK(msg);
        const auto parts=obschat::fragments(*msg);
        CHECK(parts.size()==3);
        CHECK(parts[0].toObject()["text"].toString()==QString::fromUtf8("Kappa 😀 "));
        CHECK(parts[1].toObject()["type"].toString()=="emote");
        CHECK(parts[1].toObject()["text"].toString()=="Kappa");
        CHECK(parts[1].toObject()["emote"].toObject()["id"].toString()=="25");
        CHECK(parts[2].toObject()["text"].toString()=="!");
        CHECK(obschat::fragments(*msg->clone())==parts);
        QString bigText="Kappa Kappa!";
        std::unique_ptr<Communi::IrcMessage> bigIrc(Communi::IrcMessage::fromData(
            "@id=big-twitch;user-id=42;display-name=Viewer;msg-id=gigantified-emote-message;emotes=25:0-4,6-10 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :Kappa Kappa!",nullptr));
        auto [big,ba]=MessageBuilder::makeIrcMessage(channel.get(),bigIrc.get(),{},bigText,0);
        CHECK(big);
        auto bigParts=obschat::fragments(*big);
        CHECK(bigParts.size()==4);
        CHECK(!bigParts[0].toObject()["gigantified"].toBool());
        const bool bigLast=bigParts[2].toObject()["gigantified"].toBool();
        CHECK(bigParts[3].toObject()["text"].toString()=="!");
        CHECK(obschat::fragments(*big->clone())==bigParts);
        std::unique_ptr<Communi::IrcMessage> sharedIrc(Communi::IrcMessage::fromData(
            "@id=shared-badge;user-id=42;display-name=Viewer;room-id=111;source-room-id=222;source-id=source-badge;badges=vip/1;source-badges=moderator/1,subscriber/3 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :hello",nullptr));
        auto [shared,sa]=MessageBuilder::makeIrcMessage(channel.get(),sharedIrc.get(),{},QString("hello"),0);
        CHECK(shared && shared->flags.has(MessageFlag::SharedMessage));
        auto hasBadge=[&](const QString &key){return std::ranges::any_of(shared->twitchBadges,[&](const auto &badge){return badge.key_==key;});};
        CHECK(hasBadge("moderator") && hasBadge("vip") && !hasBadge("subscriber"));
        auto sharedUser=obschat::messageEvent("twitch","span_room",*shared,{}).value("user").toObject();
        const auto roles=sharedUser.value("roles").toArray();
        const bool scopedRoles=roles.contains("vip") && !roles.contains("moderator");
        std::cout<<"Upstream parser regression bigLast="<<bigLast<<" scopedRoles="<<scopedRoles<<std::endl;
        CHECK(bigLast && scopedRoles);

        settings.showTwitchGifs=true;
        QString gifText="hi GIF!";
        std::unique_ptr<Communi::IrcMessage> gifIrc(Communi::IrcMessage::fromData(
            "@id=span-gif;user-id=42;display-name=Viewer;gifs=3-5|Abc123|https://i.giphy.com/Abc123.webp :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :hi GIF!",nullptr));
        auto [gif,ga]=MessageBuilder::makeIrcMessage(channel.get(),gifIrc.get(),{},gifText,0);
        CHECK(gif);
        auto gp=obschat::fragments(*gif);
        CHECK(gp.size()==3 && gp[1].toObject()["type"].toString()=="media");
        CHECK(gp[1].toObject()["url"].toString()=="https://i.giphy.com/Abc123.webp");
        CHECK(gp[2].toObject()["text"].toString()=="!");
        const auto set=QJsonDocument::fromJson(R"({"prefix":"Cheer","tiers":[{"id":"1","min_bits":1,"color":"#ff0000","images":{"dark":{"animated":{"1":"https://d3aqoihi2n8ty8.cloudfront.net/actions/cheer/dark/animated/1/1.gif"},"static":{"1":"https://d3aqoihi2n8ty8.cloudfront.net/actions/cheer/dark/static/1/1.png"}}}}]})").object();
        channel->setCheerEmoteSets({HelixCheermoteSet(set)});
        QString cheerText="Cheer10 Cheer20 Cheer99";
        std::unique_ptr<Communi::IrcMessage> cheerIrc(Communi::IrcMessage::fromData(
            "@id=span-cheer;user-id=42;display-name=Viewer;bits=30 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #span_room :Cheer10 Cheer20 Cheer99",nullptr));
        for(bool stacked:{false,true}){
            settings.stackBits=stacked;
            auto [cheer,ca]=MessageBuilder::makeIrcMessage(channel.get(),cheerIrc.get(),{},cheerText,0);
            CHECK(cheer);
            auto cp=obschat::fragments(*cheer);
            CHECK(cp.size()==4 && cp[0].toObject()["type"].toString()=="cheermote");
            CHECK(cp[0].toObject()["bits"].toInt()==10 && cp[2].toObject()["bits"].toInt()==20);
            CHECK(cp[3].toObject()["text"].toString()==" Cheer99");
            CHECK(cp[0].toObject()["emote"].toObject()["url"].toString().contains("d3aqoihi2n8ty8.cloudfront.net"));
        }
        settings.stackBits=false;

        auto kick=std::make_shared<KickChannel>("span_room");
        auto payload=boost::json::parse(R"({"id":"span-kick","content":"Kappa x[emote:25:Kappa]![emote:26:Kappa]","created_at":"2026-11-30T12:00:00Z","sender":{"id":42,"username":"Viewer","identity":{}}})");
        auto [km,ka]=KickMessageBuilder::makeChatMessage(kick.get(),BoostJsonObject(payload.as_object()));
        CHECK(km && km->messageText=="Kappa xKappa!Kappa");
        auto kp=obschat::fragments(*km);
        CHECK(kp.size()==4);
        CHECK(kp[0].toObject()["text"].toString()=="Kappa x");
        CHECK(kp[1].toObject()["emote"].toObject()["id"].toString()=="25");
        CHECK(kp[2].toObject()["text"].toString()=="!");
        CHECK(kp[3].toObject()["emote"].toObject()["id"].toString()=="26");
        const auto savedRules = getSettings()->ignoredEmoteCodes.getValue();
        getSettings()->ignoredEmoteCodes = QString("twitch:Kappa");
        auto [hiddenTwitch, ignoredAlert] = MessageBuilder::makeIrcMessage(channel.get(), irc.get(), {}, content, 0);
        CHECK(hiddenTwitch);
        auto hiddenParts = obschat::fragments(*hiddenTwitch);
        CHECK(hiddenParts.size() == 1 && hiddenParts[0].toObject()["text"].toString() == content);
        auto [unchangedKick, unusedKickAlert] = KickMessageBuilder::makeChatMessage(kick.get(), BoostJsonObject(payload.as_object()));
        CHECK(unchangedKick && obschat::fragments(*unchangedKick) == kp);
        getSettings()->ignoredEmoteCodes = QString("Kappa");
        auto [hiddenKick, ignoredKickAlert] = KickMessageBuilder::makeChatMessage(kick.get(), BoostJsonObject(payload.as_object()));
        CHECK(hiddenKick);
        const auto hiddenKickParts = obschat::fragments(*hiddenKick);
        CHECK(hiddenKickParts.size() == 1 && hiddenKickParts[0].toObject()["text"].toString() == km->messageText);
        getSettings()->ignoredEmoteCodes = savedRules;
        auto badgePayload = boost::json::parse(R"({"id":"badge-order","content":"test","type":"reply","metadata":{},"created_at":"2026-11-30T12:00:00Z","sender":{"id":42,"username":"Viewer","identity":{"badges_v2":[{"selected":true,"name":"second","image_url":"https://example.invalid/second.png"},{"selected":false,"name":"hidden","image_url":"https://example.invalid/hidden.png"},{"selected":true,"name":"first","image_url":"https://example.invalid/first.png"},{"selected":true,"name":"invalid"}]}}})");
        auto [badged, badgeAlert] = KickMessageBuilder::makeChatMessage(kick.get(), BoostJsonObject(badgePayload.as_object()));
        CHECK(badged && !badged->flags.has(MessageFlag::ReplyMessage));
        QStringList actualBadgeOrder;
        for (const auto &el : badged->elements)
            if (auto *badge = dynamic_cast<BadgeElement *>(el.get()); badge && badge->getEmote())
                actualBadgeOrder << badge->getEmote()->name.string;
        CHECK(actualBadgeOrder.indexOf("second") >= 0);
        CHECK(actualBadgeOrder.indexOf("first") > actualBadgeOrder.indexOf("second"));
        CHECK(!actualBadgeOrder.contains("hidden") && !actualBadgeOrder.contains("invalid"));


        // Malformed markup must not mask a later valid marker; same-ID
        // renamed emotes retain their current code rather than a stale cache.
        auto malformed=boost::json::parse(R"({"id":"span-kick-bad","content":"[emote:nope:Bad][emote:25:Renamed]","created_at":"2026-11-30T12:00:00Z","sender":{"id":42,"username":"Viewer","identity":{}}})");
        auto [mm,ma]=KickMessageBuilder::makeChatMessage(kick.get(),BoostJsonObject(malformed.as_object()));
        CHECK(mm && mm->messageText=="[emote:nope:Bad]Renamed");
        auto mp=obschat::fragments(*mm);
        CHECK(mp.size()==2 && mp[0].toObject()["text"].toString()=="[emote:nope:Bad]");
        CHECK(mp[1].toObject()["emote"].toObject()["code"].toString()=="Renamed");
        CHECK(mp[1].toObject()["emote"].toObject()["id"].toString()=="25");

    }
    QTcpServer reserve;
    const auto fixturePort=argc==2&&QString::fromUtf8(argv[1])=="--serve-browser-fixture"?qEnvironmentVariableIntValue("C7_DISCOVERY_FIXTURE_PORT"):0;
    CHECK(fixturePort>=0&&fixturePort<=65535);
    CHECK(reserve.listen(QHostAddress::LocalHost,static_cast<quint16>(fixturePort)));
    int port=reserve.serverPort();reserve.close();
    QByteArray token(64,'a');
    QFile f(config.filePath("bridge.json"));
    CHECK(f.open(QIODevice::WriteOnly));
    f.write(QJsonDocument(QJsonObject{{"version",1},{"channels",QJsonArray{"twitch:room","kick:room"}},
        {"signals",true},{"stream",true},{"discovery",true},{"catalog",true},{"actions",true},{"send",false},{"port",port},
        {"token",QString::fromLatin1(token)}}).toJson());
    f.close();
    auto *handler=signal_handler_create();CHECK(handler);
    CHECK(registerSignals(handler));
    Capture captured;
    QByteArray revokedNamedPath,survivingNamedPath;
    signal_handler_connect(handler,EventSignal,captureEvent,&captured);
    signal_handler_connect(handler,ResultSignal,captureResult,&captured);
    {
        ChatBridge bridge(config.filePath("bridge.json"),handler);
        if(argc==1)
        {
            auto &window=app.getWindows()->getMainWindow();
            auto *fixtureSplit=window.getNotebook().getSelectedPage()->appendNewSplit(false);
            CHECK(fixtureSplit);
            auto openRoom=std::make_shared<Channel>("AbcdEF12_34",Channel::Type::YouTube);
            fixtureSplit->setChannel(IndirectChannel(openRoom));
            SettingsDialog::showDialog(&window);
            auto *dialog=window.findChild<SettingsDialog *>("SettingsDialog");
            CHECK(dialog);
            auto *channels=dialog->findChild<QLineEdit *>("bridgeSharedChannels");
            CHECK(channels && channels->text().contains("twitch:room"));
            auto *reconnectRooms=dialog->findChild<QLineEdit *>("bridgeReconnectChannels");
            auto *clearRooms=dialog->findChild<QLineEdit *>("bridgeClearChannels");
            auto *sendRooms=dialog->findChild<QLineEdit *>("bridgeSendChannels");
            CHECK(reconnectRooms&&clearRooms&&sendRooms);
            CHECK(reconnectRooms->text()=="kick:room, twitch:room");
            CHECK(clearRooms->text()=="kick:room, twitch:room");
            CHECK(sendRooms->text().isEmpty());
            auto *bots=dialog->findChild<QLineEdit *>("bridgeExcludedBots");
            auto *prefixes=dialog->findChild<QLineEdit *>("bridgeExcludedPrefixes");
            CHECK(bots&&prefixes&&bots->text().isEmpty()&&prefixes->text().isEmpty());
            auto *rewardInput=dialog->findChild<QCheckBox *>("bridgeRewardInput");
            CHECK(rewardInput&&!rewardInput->isChecked());
            auto *sharedChat=dialog->findChild<QLineEdit *>("bridgeSharedChatChannels");
            CHECK(sharedChat&&sharedChat->text().isEmpty());
            auto *holdback=dialog->findChild<QSpinBox *>("bridgeHoldbackSeconds");
            CHECK(holdback && holdback->minimum()==0 && holdback->maximum()==10 && holdback->value()==0);
            auto *scopedCopy=dialog->findChild<QPushButton *>("bridgeCopyScopedEditor");
            CHECK(scopedCopy&&scopedCopy->isEnabled());
            bool acceptedGrantDialog=false;
            QTimer::singleShot(0,dialog,[&]{
                if(auto *input=qobject_cast<QInputDialog *>(QApplication::activeModalWidget()))
                {
                    input->setTextValue("twitch:room, kick:room");
                    acceptedGrantDialog=true;input->accept();
                }
            });
            scopedCopy->click();
            CHECK(acceptedGrantDialog);
            const auto copied=QUrl(QGuiApplication::clipboard()->text());
            CHECK(copied.host()=="myrqyry.github.io"&&copied.path()=="/overlay-kit/");
            const QUrl scopedLink(QUrlQuery(copied.fragment(QUrl::FullyEncoded)).queryItemValue("chatterino",QUrl::FullyDecoded));
            CHECK(scopedLink.host()=="127.0.0.1"&&scopedLink.port()==port);
            const QUrlQuery grantQuery(scopedLink);
            CHECK(grantQuery.queryItemValue("channels",QUrl::FullyDecoded)=="kick:room,twitch:room");
            CHECK(grantQuery.queryItemValue("token").size()==64&&grantQuery.queryItemValue("token")!=QString::fromLatin1(token));
            auto click=[&](const QString &label){
                for(auto *button:dialog->findChildren<QPushButton *>())if(button->text()==label){button->click();return true;}
                return false;
            };
            auto readConfig=[&]{
                QFile saved(config.filePath("bridge.json"));saved.open(QIODevice::ReadOnly);
                return QJsonDocument::fromJson(saved.readAll()).object();
            };
            auto *openChannels=dialog->findChild<QComboBox *>("bridgeOpenChannels");
            CHECK(openChannels);
            const auto roomIndex=openChannels->findData("youtube:AbcdEF12_34");
            CHECK(roomIndex>0);
            CHECK(!readConfig()["channels"].toArray().contains("youtube:AbcdEF12_34"));
            openChannels->setCurrentIndex(roomIndex);
            CHECK(click("Add selected room"));
            CHECK(channels->text().contains("youtube:AbcdEF12_34"));
            CHECK(!readConfig()["channels"].toArray().contains("youtube:AbcdEF12_34"));
            openChannels->setCurrentIndex(roomIndex);CHECK(click("Add selected room"));
            CHECK(channels->text().count("youtube:AbcdEF12_34")==1);
            CHECK(click("Cancel"));
            SettingsDialog::showDialog(&window);
            CHECK(!channels->text().contains("youtube:AbcdEF12_34"));
            // Trigger the actual split menu action rather than editing the
            // sharing settings directly. Existing unsaved changes survive.
            auto *header=fixtureSplit->findChild<SplitHeader *>();
            CHECK(header);
            auto findAction=[&](const QString &name)->QAction *{
                for(auto *button:header->findChildren<DrawnButton *>()){
                    QMetaObject::invokeMethod(button,"leftMousePress",Qt::DirectConnection);
                    if(auto *menu=button->menu())
                        for(auto *action:menu->actions())if(action->text()==name)return action;
                }
                return nullptr;
            };
            channels->setText("twitch:room, kick:room, twitch:pending");
            auto *share=findAction("Share this room with Overlay Kit…");CHECK(share);
            share->trigger();
            CHECK(until([&]{return channels->text().contains("youtube:AbcdEF12_34");}));
            CHECK(channels->text().contains("twitch:pending"));
            CHECK(!readConfig()["channels"].toArray().contains("youtube:AbcdEF12_34"));
            CHECK(findAction("Open stream in browser"));
            CHECK(click("Cancel"));CHECK(!dialog->isVisible());
            CHECK(!readConfig()["channels"].toArray().contains("youtube:AbcdEF12_34"));
            CHECK(!findAction("Manage chat accounts…"));
            fixtureSplit->setChannel(IndirectChannel(std::make_shared<Channel>("room",Channel::Type::Twitch)));
            auto *accounts=findAction("Manage chat accounts…");CHECK(accounts);accounts->trigger();
            CHECK(until([&]{return dialog->isVisible()&&dialog->findChild<QWidget *>("chatAccountsPage")&&dialog->findChild<QWidget *>("chatAccountsPage")->isVisible();}));
            CHECK(click("Cancel"));
            SettingsDialog::showDialog(&window);
            std::cout<<"Contextual sharing draft and account navigation passed"<<std::endl;
            fixtureSplit->setChannel(IndirectChannel(Channel::getEmpty()));
            auto *manage=dialog->findChild<QPushButton *>("bridgeManageNamedGrants");
            CHECK(manage&&manage->isEnabled());
            bool managerWorked=false;
            QTimer::singleShot(0,dialog,[&]{
                auto *manager=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!manager||manager->objectName()!="bridgeNamedGrantDialog")return;
                auto run=[&]()->bool{
                    auto *name=manager->findChild<QLineEdit *>("bridgeNamedGrantName");
                    auto *scope=manager->findChild<QLineEdit *>("bridgeNamedGrantScope");
                    auto *list=manager->findChild<QComboBox *>("bridgeNamedGrantList");
                    auto *create=manager->findChild<QPushButton *>("bridgeNamedGrantCreate");
                    auto *copy=manager->findChild<QPushButton *>("bridgeNamedGrantCopy");
                    auto *revoke=manager->findChild<QPushButton *>("bridgeNamedGrantRevoke");
                    if(!name||!scope||!list||!create||!copy||!revoke)return false;
                    auto copiedTarget=[]{
                        const QUrl link(QGuiApplication::clipboard()->text());
                        const QUrl endpoint(QUrlQuery(link.fragment(QUrl::FullyEncoded)).queryItemValue("chatterino",QUrl::FullyDecoded));
                        return endpoint.path(QUrl::FullyEncoded).toUtf8()+"?"+endpoint.query(QUrl::FullyEncoded).toUtf8();
                    };
                    name->setText("Overlay A");scope->setText("twitch:room");create->click();
                    if(list->count()!=1)return false;
                    copy->click();revokedNamedPath=copiedTarget();
                    name->setText("Overlay B");scope->setText("twitch:room");create->click();
                    if(list->count()!=2)return false;
                    copy->click();survivingNamedPath=copiedTarget();
                    if(revokedNamedPath==survivingNamedPath||!survivingNamedPath.startsWith("/events?token="))return false;
                    list->setCurrentIndex(0);
                    QTimer::singleShot(0,manager,[&]{
                        if(auto *confirm=qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                            confirm->button(QMessageBox::Yes)->click();
                    });
                    revoke->click();
                    return list->count()==1&&list->currentText().startsWith("Overlay B");
                };
                managerWorked=run();manager->reject();
            });
            manage->click();
            CHECK(managerWorked);
            const auto grants=readConfig()["namedGrants"].toArray();
            CHECK(grants.size()==1&&grants[0].toObject()["name"]=="Overlay B");
            CHECK(!grants[0].toObject().contains("token"));
            channels->setText("twitch:invalid space");
            CHECK(click("Ok"));CHECK(dialog->isVisible());
            CHECK(readConfig()["channels"].toArray().contains("twitch:room"));
            channels->setText("twitch:changed");
            CHECK(click("Full Chatterino settings"));
            CHECK(click("Back to OBS settings"));
            CHECK(channels->text()=="twitch:changed");
            SettingsDialog::showDialog(&window, SettingsDialogPreference::HostIntegration);
            CHECK(channels->text()=="twitch:changed");
            CHECK(click("Cancel"));CHECK(!dialog->isVisible());
            CHECK(readConfig()["channels"].toArray().contains("twitch:room"));
            SettingsDialog::showDialog(&window);
            CHECK(channels->text().contains("twitch:room"));
            channels->setText("twitch:room,kick:room,twitch:extra");
            holdback->setValue(3);
            bots->setText("NIGHTBOT, kick:Helper, nightbot");
            prefixes->setText("! , ?cmd");
            rewardInput->setChecked(true);
            sharedChat->setText("twitch:extra");
            CHECK(click("Ok"));CHECK(!dialog->isVisible());
            CHECK(readConfig()["channels"].toArray().contains("twitch:extra"));
            CHECK(readConfig()["holdbackSeconds"].toInt()==3);
            CHECK(readConfig()["excludedBots"].toArray()==QJsonArray({"kick:helper","nightbot"}));
            CHECK(readConfig()["excludedPrefixes"].toArray()==QJsonArray({"!","?cmd"}));
            CHECK(readConfig()["rewardInput"].toBool());
            CHECK(readConfig()["sharedChatChannels"].toArray()==QJsonArray({"twitch:extra"}));
            const auto migrated=readConfig()["actionPermissions"].toObject();
            CHECK(migrated["reconnect"].toArray()==QJsonArray({"kick:room","twitch:room"}));
            CHECK(migrated["clear-overlay"].toArray()==QJsonArray({"kick:room","twitch:room"}));
            CHECK(migrated["send-message"].toArray().isEmpty());
            SettingsDialog::showDialog(&window);
            CHECK(holdback->value()==3);
            CHECK(rewardInput->isChecked());rewardInput->setChecked(false);
            CHECK(sharedChat->text()=="twitch:extra");
            sharedChat->setText("kick:room");
            CHECK(click("Ok"));CHECK(dialog->isVisible());
            sharedChat->setText("twitch:extra");
            CHECK(bots->text()=="kick:helper, nightbot"&&prefixes->text()=="!, ?cmd");
            prefixes->setText("bad prefix");
            CHECK(click("Ok"));CHECK(dialog->isVisible());
            CHECK(readConfig()["excludedPrefixes"].toArray()==QJsonArray({"!","?cmd"}));
            bots->clear();prefixes->clear();
            // Invalid unshared entries fail validation and leave saved policy alone.
            sendRooms->setText("twitch:not_shared");
            CHECK(click("Ok"));CHECK(dialog->isVisible());
            CHECK(readConfig()["actionPermissions"].toObject()["send-message"].toArray().isEmpty());
            sendRooms->clear();
            clearRooms->setText("twitch:room,twitch:extra");
            CHECK(click("Ok"));CHECK(!dialog->isVisible());
            CHECK(readConfig()["actionPermissions"].toObject()["clear-overlay"].toArray().contains("twitch:extra"));
            SettingsDialog::showDialog(&window);
            channels->setText("twitch:room,kick:room,youtube:AbcdEF12_34,tiktok:room.name");
            holdback->setValue(0);
            CHECK(click("Ok"));
            CHECK(!readConfig()["channels"].toArray().contains("twitch:extra"));
            CHECK(!readConfig()["rewardInput"].toBool());
            CHECK(readConfig()["sharedChatChannels"].toArray().isEmpty());
            CHECK(readConfig()["actionPermissions"].toObject()["clear-overlay"].toArray()==QJsonArray({"twitch:room"}));
        }

        auto paint=QJsonDocument::fromJson(R"({"id":"fixture-paint","name":"Fixture","function":"LINEAR_GRADIENT","angle":90,"stops":[{"at":0,"color":-16776961},{"at":1,"color":65535}]})").object();
        auto *paints=app.getSeventvPaints();
        paints->addPaint(paint);
        std::vector<seventv::eventapi::User> users{
            seventv::eventapi::TwitchUser(QJsonObject{{"id","42"},{"username","viewer"}}),
            seventv::eventapi::TwitchUser(QJsonObject{{"id","43"},{"username","fixture_viewer"}})};
        paints->assignPaintToUsers("fixture-paint",users);
        CHECK(paints->getNamePaint("VIEWER",false)["id"].toString()=="fixture-paint");
        CHECK(paints->getNamePaint("viewer",true).isEmpty());

        // Optional fixture for the real Chromium/Overlay Kit integration test.
        // This is a linked test executable, never a production module path.
        if(argc==2 && QString::fromUtf8(argv[1])=="--serve-browser-fixture")
        {
            auto channel=std::make_shared<Channel>("room",Channel::Type::Twitch);
            auto emotes=ffz::detail::parseChannelEmotes(QJsonDocument::fromJson(R"({"sets":{"1":{"emoticons":[{"id":123,"name":"Flip","modifier":true,"modifier_flags":3,"urls":{"1":"//cdn.frankerfacez.com/emoticon/123/1"}}]}}})").object());
            auto modifier=emotes.at(EmoteName{"Flip"});
            auto base=std::make_shared<Emote>();base->id={"25"};base->name={"Kappa"};
            base->images=ImageSet(Url{"https://static-cdn.jtvnw.net/emoticons/v2/25/default/dark/1.0"});
            auto layeredPaint=QJsonDocument::fromJson(R"({"id":"fixture-v4","data":{"layers":[{"opacity":1,"ty":{"__typename":"PaintLayerTypeSingleColor","color":{"hex":"#0000ffff"}}},{"opacity":0.5,"ty":{"__typename":"PaintLayerTypeSingleColor","color":{"hex":"#ff0000ff"}}}]}})").object();
            paints->addPaint(layeredPaint);
            std::vector<seventv::eventapi::User> layeredUsers{seventv::eventapi::TwitchUser(QJsonObject{{"id","46"},{"username","fixture_layers"}})};
            paints->assignPaintToUsers("fixture-v4",layeredUsers);
            auto mediaChannel=std::make_shared<TwitchChannel>("room");
            auto set=QJsonDocument::fromJson(R"({"prefix":"Cheer","tiers":[{"id":"1","min_bits":1,"color":"#ff0000","images":{"dark":{"animated":{"1":"https://d3aqoihi2n8ty8.cloudfront.net/actions/cheer/dark/animated/1/1.gif"}}}}]})").object();
            mediaChannel->setCheerEmoteSets({HelixCheermoteSet(set)});
            std::vector<seventv::eventapi::User> lateUsers{seventv::eventapi::TwitchUser(QJsonObject{{"id","48"},{"username","late_viewer"}})};
            int sequence=0;
            QTimer timer;
            QObject::connect(&timer,&QTimer::timeout,&host,[&] {
                auto message=std::make_shared<Message>();
                message->id=QString("native-browser-%1").arg(++sequence);
                message->loginName=sequence%2?"fixture_viewer":"fixture_layers";
                message->displayName="Fixture Viewer";
                message->messageText="Chatterino native bridge browser fixture Kappa Flip";
                MessageBuilder builder;
                builder.appendEmote(base);builder.appendEmote(modifier);
                message->elements=std::move(builder.release()->elements);
                message->timestamp=QDateTime::currentDateTime();
                channel->addMessage(message,MessageContext::Original);
                QString exact=QString::fromUtf8("Kappa 😀 Kappa!");
                auto frame=QByteArray("@id=browser-span-")+QByteArray::number(sequence)+";user-id=47;display-name=SpanFixture;emotes=25:8-12 :spanfixture!spanfixture@spanfixture.tmi.twitch.tv PRIVMSG #room :"+exact.toUtf8();
                std::unique_ptr<Communi::IrcMessage> irc(Communi::IrcMessage::fromData(frame,nullptr));
                auto [parsed,alert]=MessageBuilder::makeIrcMessage(channel.get(),irc.get(),{},exact,0);
                if(parsed)channel->addMessage(parsed,MessageContext::Original);
                if(sequence>1)channel->disableMessage(QString("browser-span-%1").arg(sequence-1));
                QString mediaText="GIF! Cheer10";
                auto mediaFrame=QByteArray("@id=browser-media-")+QByteArray::number(sequence)+";user-id=49;display-name=MediaFixture;bits=10;gifs=0-2|Abc123|https://i.giphy.com/Abc123.webp :mediafixture!mediafixture@mediafixture.tmi.twitch.tv PRIVMSG #room :"+mediaText.toUtf8();
                std::unique_ptr<Communi::IrcMessage> mediaIrc(Communi::IrcMessage::fromData(mediaFrame,nullptr));
                auto [media,ma]=MessageBuilder::makeIrcMessage(mediaChannel.get(),mediaIrc.get(),{},mediaText,0);
                if(media)channel->addMessage(media,MessageContext::Original);
                if(sequence>1)channel->disableMessage(QString("browser-media-%1").arg(sequence-1));
                // Publish one stable row after the browser has connected,
                // then assign and remove its paint without replacing the row.
                if(sequence==4){
                    auto late=std::make_shared<Message>();late->id="browser-late-paint";
                    late->loginName="late_viewer";late->userID="48";late->displayName="Late Fixture";
                    late->messageText="Late paint fixture";late->timestamp=QDateTime::currentDateTime();
                    channel->addMessage(late,MessageContext::Original);
                }
                if(sequence==7)paints->assignPaintToUsers("fixture-paint",lateUsers);
                if(sequence==12)paints->clearPaintFromUsers("fixture-paint",lateUsers);
                auto hidden=std::make_shared<Message>();
                hidden->id=QString("held-%1").arg(sequence);
                hidden->loginName="fixture_viewer";
                hidden->messageText="PRIVATE_AUTOMOD_FIXTURE";
                hidden->flags=MessageFlag::AutoMod;
                channel->addMessage(hidden,MessageContext::Original);
                if(sequence>1)channel->disableMessage(QString("native-browser-%1").arg(sequence-1));
            });
            timer.start(500);
            std::cout<<"FIXTURE_READY "<<port<<std::endl;
            QTimer::singleShot(20000,&host,&QCoreApplication::quit);
            host.exec();
            timer.stop();
            channel.reset();
        }
        else
        {
        QTcpSocket browser;
        QByteArray wire;
        browser.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return browser.state()==QAbstractSocket::ConnectedState;}));
        browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: localhost:"+QByteArray::number(port)+"\r\nOrigin: http://127.0.0.1:5219\r\n\r\n");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("text/event-stream");}));
        auto channel=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto other=std::make_shared<Channel>("other",Channel::Type::Twitch);
        auto whispers=std::make_shared<Channel>("room",Channel::Type::TwitchWhispers);
        auto make=[](QString id,MessageFlags flags={}) {
            auto m=std::make_shared<Message>();m->id=id;m->loginName="viewer";m->messageText="hello";
            m->flags=flags;m->timestamp=QDateTime::currentDateTime();return m;
        };
        channel->addMessage(make("public"),MessageContext::Original);
        channel->addMessage(make("public"),MessageContext::Original);
        channel->addMessage(make("repost"),MessageContext::Repost);
        channel->addMessage(make("private",MessageFlag::Whisper),MessageContext::Original);
        channel->addMessage(make("held",MessageFlag::AutoMod),MessageContext::Original);
        other->addMessage(make("other-room"),MessageContext::Original);
        whispers->addMessage(make("whisper-channel"),MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("\"id\":\"public\"") && captured.events.size()==1;}));
        CHECK(!wire.contains("repost") && !wire.contains("private") && !wire.contains("held") &&
              !wire.contains("other-room") && !wire.contains("whisper-channel"));
        CHECK(captured.events.front()["message"].toObject()["user"].toObject()["namePaint"].toObject()["id"].toString()=="fixture-paint");
        CHECK(wire.contains("fixture-paint"));
        paints->clearPaintFromUsers("fixture-paint",users);
        CHECK(paints->getNamePaint("viewer",false).isEmpty());
        channel->disableMessage("public");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("message-delete") && captured.events.size()==2;}));
        // Native automation input from another thread, with no active account or
        // authorized send; verifies a negative acknowledgment, not a send.
        std::thread worker([&]{
            calldata_t cd;calldata_init(&cd);
            calldata_set_string(&cd,"request_id","test");
            calldata_set_string(&cd,"action","send-message");
            calldata_set_string(&cd,"platform","twitch");
            calldata_set_string(&cd,"channel","other");
            calldata_set_string(&cd,"text","not sent");
            signal_handler_signal(handler,ActionSignal,&cd);
            calldata_free(&cd);
        });worker.join();
        CHECK(until([&]{return captured.results.size()==1;}));
        CHECK(captured.results.front()=="action or channel not enabled");
        channel->addMessage(make("still-in-chat"),MessageContext::Original);
        CHECK(until([&]{return captured.events.size()==3;}));
        calldata_t clear;calldata_init(&clear);
        calldata_set_string(&clear,"request_id","clear-test");
        calldata_set_string(&clear,"action","clear-overlay");
        calldata_set_string(&clear,"platform","twitch");
        calldata_set_string(&clear,"channel","room");
        calldata_set_string(&clear,"text","");
        signal_handler_signal(handler,ActionSignal,&clear);
        calldata_free(&clear);
        CHECK(until([&]{wire+=browser.readAll();return captured.results.size()==2;}));
        CHECK(captured.results.back()=="overlay clear requested");
        CHECK(captured.events.size()==4);
        CHECK(captured.events.back()["data"].toObject()["kind"].toString()=="overlay-clear");
        CHECK(channel->findMessageByID(QStringLiteral("still-in-chat")) &&
              !channel->findMessageByID(QStringLiteral("still-in-chat"))->flags.has(MessageFlag::Disabled));
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto sub=boost::json::parse(R"({"username":"Viewer","months":4})");
        ChatEventObserver::emitStructured(*kick,kickEvent("room","42","SubscriptionEvent",BoostJsonObject(sub.as_object()),1000));
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("subscriptionPhase") && captured.events.size()==5;}));
        CHECK(captured.events.back()["type"].toString()=="subscription");
        CHECK(captured.events.back()["channelId"].toString()=="42");
        CHECK(captured.events.back()["bridgeSequence"].toInteger()==5);
        kick.reset();
        std::unique_ptr<Communi::IrcMessage> notice(Communi::IrcMessage::fromData(
            "@id=notice-1;msg-id=resub;login=viewer;user-id=42;room-id=5;msg-param-cumulative-months=12 :tmi.twitch.tv USERNOTICE #room :hello",nullptr));
        const auto normalized=twitchIrcEvent("room",*notice,1000);
        ChatEventObserver::emitStructured(*channel,normalized);
        channel->addMessage(make("notice-1",MessageFlag::Subscription),MessageContext::Original);
        ChatEventObserver::emitStructured(*channel,normalized);
        channel->addMessage(make("notice-1",MessageFlag::Subscription),MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("notice-1") && captured.events.size()>=6;}));
        CHECK(captured.events.size()==6);
        CHECK(captured.events.back()["data"].toObject()["months"].toInt()==12);
        CHECK(captured.events.back()["message"].toObject()["text"].toString()=="hello");
        ChatEventObserver::emitStructured(*channel,normalized);
        channel->addMessage(make("notice-1",MessageFlag::Subscription),MessageContext::Original);
        QCoreApplication::processEvents();
        CHECK(captured.events.size()==6);
        // Exercise the real live-vs-history handler with a fully initialized
        // TwitchChannel, not only the isolated normalization function.
        auto liveChannel=std::make_shared<TwitchChannel>("room");
        std::unique_ptr<Communi::IrcMessage> raid(Communi::IrcMessage::fromData(
            "@id=raid-live;msg-id=raid;msg-param-login=raider;msg-param-viewerCount=25;room-id=5 :tmi.twitch.tv USERNOTICE #room",nullptr));
        VectorMessageSink history({},MessageFlag::RecentMessage);
        IrcMessageHandler::parseMessageInto(raid.get(),history,liveChannel.get());
        QCoreApplication::processEvents();
        CHECK(captured.events.size()==6);
        IrcMessageHandler::parseMessageInto(raid.get(),*liveChannel,liveChannel.get());
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==7;}));
        CHECK(captured.events.back()["type"].toString()=="raid");
        CHECK(captured.events.back()["data"].toObject()["count"].toInt()==25);
        liveChannel.reset();
        auto official=QJsonDocument::fromJson(R"({"id":"redemption-bridge","broadcaster_user_id":"5","broadcaster_user_login":"room","user_id":"42","user_login":"viewer","reward":{"id":"reward-1","title":"Switch scene","cost":100},"user_input":"PRIVATE_EVENTSUB_FIXTURE"})").object();
        auto rewardEvent=twitchEventSubRewardEvent(official,2000);
        ChatEventObserver::emitStructured(*channel,rewardEvent);
        auto legacy=rewardEvent;
        auto data=legacy["data"].toObject();data["source"]="twitch-native-redemption";legacy["data"]=data;
        ChatEventObserver::emitStructured(*channel,legacy);
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("redemption-bridge") && captured.events.size()>=8;}));
        CHECK(captured.events.size()==8);
        CHECK(captured.events.back()["data"].toObject()["source"].toString()=="twitch-eventsub");
        CHECK(!wire.contains("PRIVATE_EVENTSUB_FIXTURE"));
        const HelixPinnedChatMessage pin(QJsonDocument::fromJson(R"({"message_id":"pin-bridge","sender_user_login":"viewer","message":{"text":"public pinned message"},"ends_at":"2026-11-30T12:05:00Z"})").object());
        ChatEventObserver::emitStructured(*channel,twitchPinEvent("room",pin,2000));
        ChatEventObserver::emitStructured(*channel,twitchUnpinEvent("room","pin-bridge",3000));
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==10 && wire.contains("message-unpin");}));
        CHECK(captured.events[8]["type"].toString()=="message-pin");
        CHECK(captured.events[9]["type"].toString()=="message-unpin");
        // Cosmetic-only patches target previously published public rows.
        auto late=make("late-paint");late->loginName="late_viewer";late->userID="48";
        auto held=make("late-private",MessageFlag::AutoMod);held->loginName=late->loginName;
        channel->addMessage(late,MessageContext::Original);
        channel->addMessage(held,MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==11;}));
        std::vector<seventv::eventapi::User> lateUsers{seventv::eventapi::TwitchUser(QJsonObject{{"id","48"},{"username","late_viewer"}})};
        paints->assignPaintToUsers("fixture-paint",lateUsers);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==12;}));
        auto identity=captured.events.back()["data"].toObject();
        CHECK(identity["kind"].toString()=="identity-update");
        CHECK(identity["messageId"].toString()=="late-paint");
        CHECK(identity["namePaint"].toObject()["id"].toString()=="fixture-paint");
        CHECK(!wire.contains("late-private"));
        paints->clearPaintFromUsers("fixture-paint",lateUsers);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==13;}));
        CHECK(captured.events.back()["data"].toObject()["namePaint"].isNull());
        channel->disableMessage("late-paint");
        CHECK(until([&]{return captured.events.size()==14;}));
        paints->assignPaintToUsers("fixture-paint",lateUsers);
        QElapsedTimer settle;settle.start();
        while(settle.elapsed()<1800){QCoreApplication::processEvents();QThread::msleep(5);}
        CHECK(captured.events.size()==14);
        paints->clearPaintFromUsers("fixture-paint",lateUsers);
        {
        // Exercise the actual public channel admission path, with no provider
        // network connection. Same IDs in different platforms must not collide.
        auto yt=std::make_shared<PublicLiveChannel>("AbcdEF12_34",Channel::Type::YouTube);
        auto tt=std::make_shared<PublicLiveChannel>("room.name",Channel::Type::TikTok);
        auto unshared=std::make_shared<PublicLiveChannel>("abcdef12_34",Channel::Type::YouTube);
        auto row=[](QString platform,QString room){
            return QJsonObject{{"platform",platform},{"channelName",room},{"origin","live"},
                {"type","message"},{"timestamp",1000},{"raw","PRIVATE_RAW_FIXTURE"},
                {"message",QJsonObject{{"id","same-id"},{"text","public native chat"},
                    {"user",QJsonObject{{"platform",platform},{"id","viewer-id"},{"username","viewer"},{"raw","PRIVATE_USER_FIXTURE"}}}}}};
        };
        auto y=row("youtube","AbcdEF12_34");
        yt->receiveEvent(y);yt->receiveEvent(y);
        tt->receiveEvent(row("tiktok","room.name"));
        unshared->receiveEvent(row("youtube","abcdef12_34"));
        auto replay=row("youtube","AbcdEF12_34");replay["origin"]="replay";yt->receiveEvent(replay);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=16;}));
        CHECK(captured.events.size()==16);
        CHECK(captured.events[14]["channelName"].toString()=="AbcdEF12_34");
        CHECK(captured.events[15]["platform"].toString()=="tiktok");
        CHECK(!wire.contains("PRIVATE_RAW_FIXTURE")&&!wire.contains("PRIVATE_USER_FIXTURE"));
        QJsonObject deletion{{"platform","tiktok"},{"channelName","room.name"},{"origin","live"},{"type","message-delete"},
            {"data",QJsonObject{{"messageId","same-id"}}}};
        tt->receiveEvent(deletion);
        CHECK(until([&]{return captured.events.size()==17;}));
        CHECK(captured.events.back()["data"].toObject()["messageId"].toString()=="same-id");
        CHECK(yt->findMessageByID(u"same-id")&&!yt->findMessageByID(u"same-id")->flags.has(MessageFlag::Disabled));
        CHECK(tt->findMessageByID(u"same-id")->flags.has(MessageFlag::Disabled));
        QJsonObject clearUser{{"platform","youtube"},{"channelName","AbcdEF12_34"},{"origin","live"},{"type","system"},
            {"data",QJsonObject{{"kind","chat-clear-user"},{"targetUserId","viewer-id"}}}};
        yt->receiveEvent(clearUser);
        CHECK(until([&]{return captured.events.size()==18;}));
        CHECK(captured.events.back()["data"].toObject()["targetUserId"].toString()=="viewer-id");
        auto gift=QJsonObject{{"platform","tiktok"},{"channelName","room.name"},{"origin","live"},
            {"type","donation"},{"id","gift-1"},{"channelId","123456"},
            {"user",QJsonObject{{"platform","tiktok"},{"id","viewer-id"},{"username","viewer"}}},
            {"data",QJsonObject{{"giftName","Rose"},{"count",3},{"raw","PRIVATE_GIFT_FIXTURE"}}}};
        tt->receiveEvent(gift);tt->receiveEvent(gift);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=19;}));
        CHECK(captured.events.size()==19);
        CHECK(captured.events.back()["type"].toString()=="donation");
        CHECK(captured.events.back()["data"].toObject()["count"].toInt()==3);
        CHECK(!wire.contains("PRIVATE_GIFT_FIXTURE"));
        auto paid=row("youtube","AbcdEF12_34");
        auto msg=paid["message"].toObject();msg["id"]="paid-row";msg["text"]="Thank you :wave:!";
        msg["fragments"]=QJsonArray{QJsonObject{{"text","Thank you "}},QJsonObject{{"text",":wave:"},{"imageUrl","https://yt3.ggpht.com/test=s32"}},QJsonObject{{"text","!"}}};
        paid["message"]=msg;paid["type"]="donation";paid["data"]=QJsonObject{{"kind","super-chat"},{"formattedAmount","$5.00"}};
        yt->receiveEvent(paid);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=20;}));
        CHECK(captured.events.size()==20&&captured.events.back()["type"].toString()=="donation");
        CHECK(captured.events.back()["data"].toObject()["formattedAmount"].toString()=="$5.00");
        const auto fragments=captured.events.back()["message"].toObject()["fragments"].toArray();
        CHECK(fragments.size()==3&&fragments[1].toObject()["emote"].toObject()["provider"].toString()=="youtube");
        std::cout<<"Public native provider scoped chat and moderation bridge passed"<<std::endl;
        }
        // Saturate the same GUI-turn queue using the real Channel observer.
        captured.events.clear();
        for(int i=0;i<256;++i)
            channel->addMessage(make(QString("burst-%1").arg(i)),MessageContext::Original);
        auto burstReward=rewardEvent;burstReward["id"]="burst-reward";
        ChatEventObserver::emitStructured(*channel,burstReward);
        ChatEventObserver::emitStructured(*channel,burstReward);
        channel->disableMessage("burst-10");
        channel->addMessage(make("burst-overflow"),MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=256;}));
        CHECK(captured.events.size()==256);
        CHECK(captured.events.front()["id"].toString()=="burst-2");
        CHECK(captured.events[253]["id"].toString()=="burst-255");
        CHECK(captured.events[254]["id"].toString()=="burst-reward");
        CHECK(captured.events[255]["type"].toString()=="message-delete");
        CHECK(captured.events[255]["data"].toObject()["messageId"].toString()=="burst-10");
        CHECK(captured.events[255]["bridgeDropped"].toInteger()==3);
        for(qsizetype i=1;i<captured.events.size();++i)
            CHECK(captured.events[i]["bridgeSequence"].toInteger()==captured.events[i-1]["bridgeSequence"].toInteger()+1);
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("burst-reward")&&wire.contains("\"messageId\":\"burst-10\"");}));
        // A moderation event can evict an alert if no ordinary chat remains.
        captured.events.clear();
        for(int i=0;i<256;++i){
            auto alert=rewardEvent;alert["id"]=QString("protected-%1").arg(i);
            ChatEventObserver::emitStructured(*channel,alert);
        }
        ChatEventObserver::emitStructured(*channel,controlEvent("twitch","room","clear",{}));
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=256;}));
        CHECK(captured.events.size()==256);
        CHECK(captured.events.front()["id"].toString()=="protected-1");
        CHECK(captured.events.back()["data"].toObject()["kind"].toString()=="chat-clear");
        CHECK(captured.events.back()["bridgeDropped"].toInteger()==4);
        // Flood the action seam from a non-GUI caller while the GUI is not
        // pumping. Every rejected request must receive its original ID.
        captured.results.clear();captured.resultIds.clear();captured.resultAccepted.clear();
        auto actionBurst=[&](int count){
          std::thread worker([&]{
            for(int i=0;i<count;++i){
                const auto id=QString("overflow-%1").arg(i).toUtf8();
                calldata_t cd;calldata_init(&cd);
                calldata_set_string(&cd,"request_id",id.constData());
                calldata_set_string(&cd,"action","send-message");
                calldata_set_string(&cd,"platform","twitch");
                calldata_set_string(&cd,"channel","other");
                calldata_set_string(&cd,"text","not sent");
                signal_handler_signal(handler,ActionSignal,&cd);
                calldata_free(&cd);
            }
          });worker.join();
        };
        actionBurst(40);
        CHECK(until([&]{return captured.results.size()==40;}));
        CHECK(captured.resultIds.size()==40);
        for(int i=0;i<40;++i){
            const auto id=QString("overflow-%1").arg(i);
            CHECK(captured.resultIds.count(id)==1);
            const auto index=captured.resultIds.indexOf(id);
            CHECK(!captured.resultAccepted[index]);
            CHECK(captured.results[index]==(i<32?"action or channel not enabled":"action queue full"));
        }
        // The separate rejection backlog also has an explicit bound. Once
        // drained, another request is handled normally again.
        captured.results.clear();captured.resultIds.clear();captured.resultAccepted.clear();
        actionBurst(300);
        CHECK(until([&]{return captured.results.size()==288;}));
        CHECK(captured.results.count("action queue full")==256);
        CHECK(captured.resultIds.contains("overflow-287"));
        CHECK(!captured.resultIds.contains("overflow-288"));
        captured.results.clear();captured.resultIds.clear();captured.resultAccepted.clear();
        actionBurst(1);
        CHECK(until([&]{return captured.results.size()==1;}));
        CHECK(captured.results.front()=="action or channel not enabled");
        // A rendered resub body can arrive in the next Qt event-loop turn.
        captured.events.clear();
        auto lateNotice=normalized;lateNotice["id"]="resub-next-turn";
        ChatEventObserver::emitStructured(*channel,lateNotice);
        QTimer::singleShot(0,&host,[&]{
            channel->addMessage(make("resub-next-turn",MessageFlag::Subscription),MessageContext::Original);
        });
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        CHECK(captured.events.front()["id"].toString()=="resub-next-turn");
        CHECK(captured.events.front()["data"].toObject()["months"].toInt()==12);
        CHECK(captured.events.front()["message"].toObject()["text"].toString()=="hello");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("resub-next-turn");}));
        // A bodyless notice must still be delivered once after the grace
        // window. A moderation event must terminate that wait.
        captured.events.clear();
        auto bareNotice=normalized;bareNotice["id"]="resub-no-body";
        ChatEventObserver::emitStructured(*channel,bareNotice);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        CHECK(!captured.events.front().contains("message"));
        captured.events.clear();
        auto clearedNotice=normalized;clearedNotice["id"]="resub-cleared";
        ChatEventObserver::emitStructured(*channel,clearedNotice);
        ChatEventObserver::emitStructured(*channel,controlEvent("twitch","room","delete","resub-cleared"));
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==2;}));
        CHECK(captured.events[0]["id"].toString()=="resub-cleared");
        CHECK(captured.events[1]["type"].toString()=="message-delete");
        channel->addMessage(make("resub-cleared",MessageFlag::Subscription),MessageContext::Original);
        QCoreApplication::processEvents();
        CHECK(captured.events.size()==2);
        captured.events.clear();
        auto blockedNotice=normalized;blockedNotice["id"]="resub-blocked-in-batch";
        ChatEventObserver::emitStructured(*channel,blockedNotice);
        ChatEventObserver::emitStructured(*channel,controlEvent("twitch","room","delete","resub-blocked-in-batch"));
        channel->addMessage(make("resub-blocked-in-batch",MessageFlag::Subscription),MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==2;}));
        CHECK(!captured.events[0].contains("message"));
        CHECK(captured.events[1]["type"].toString()=="message-delete");
        captured.events.clear();
        auto pendingClear=normalized;pendingClear["id"]="resub-before-overlay-clear";
        ChatEventObserver::emitStructured(*channel,pendingClear);
        calldata_t delayedClear;calldata_init(&delayedClear);
        calldata_set_string(&delayedClear,"request_id","delayed-clear");
        calldata_set_string(&delayedClear,"action","clear-overlay");
        calldata_set_string(&delayedClear,"platform","twitch");
        calldata_set_string(&delayedClear,"channel","room");
        calldata_set_string(&delayedClear,"text","");
        signal_handler_signal(handler,ActionSignal,&delayedClear);
        calldata_free(&delayedClear);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==2;}));
        CHECK(captured.events[0]["id"].toString()=="resub-before-overlay-clear");
        CHECK(captured.events[1]["data"].toObject()["kind"].toString()=="overlay-clear");
        channel->addMessage(make("resub-before-overlay-clear",MessageFlag::Subscription),MessageContext::Original);
        QCoreApplication::processEvents();
        CHECK(captured.events.size()==2);
        // Large but valid artwork-heavy chat must not silently disappear.
        captured.events.clear();
        auto heavy=make("heavy-artwork");
        auto repeated=std::make_shared<Emote>();
        repeated->id={"heavy"};repeated->name={"Heavy"};
        repeated->images=ImageSet(Url{"https://cdn.7tv.app/emote/"+QString(200,'a')+"/1x.webp"});
        heavy->messageText=QString("Heavy ").repeated(120).trimmed();
        for(int i=0;i<120;++i)
            heavy->elements.push_back(std::make_unique<EmoteElement>(repeated,MessageElementFlag::Emote));
        CHECK(QJsonDocument(messageEvent("twitch","room",*heavy,{})).toJson(QJsonDocument::Compact).size()>65536);
        channel->addMessage(heavy,MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        CHECK(captured.events.front()["id"].toString()=="heavy-artwork");
        CHECK(captured.events.front()["message"].toObject()["text"].toString()==heavy->messageText);
        CHECK(captured.events.front()["bridgePayloadDegraded"].toString()=="artwork");
        auto compactFragments=captured.events.front()["message"].toObject()["fragments"].toArray();
        CHECK(compactFragments[0].toObject()["emote"].toObject()["url"].toString().startsWith("https://cdn.7tv.app/"));
        CHECK(!compactFragments[0].toObject()["emote"].toObject().contains("altUrls"));
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("heavy-artwork");}));
        QJsonArray payloadFixtures{captured.events.front()};
        // If even primary artwork is too large, retain the exact chat text
        // and original identity rather than truncating or dropping the row.
        captured.events.clear();
        auto extreme=make("heavy-text-fallback");
        extreme->messageText=QString("Heavy ").repeated(300).trimmed();
        for(int i=0;i<300;++i)
            extreme->elements.push_back(std::make_unique<EmoteElement>(repeated,MessageElementFlag::Emote));
        channel->addMessage(extreme,MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        const auto textFallback=captured.events.front();
        CHECK(textFallback["id"].toString()=="heavy-text-fallback");
        CHECK(textFallback["bridgePayloadDegraded"].toString()=="text");
        CHECK(textFallback["bridgeDropped"].toInteger()==4);
        const auto textMessage=textFallback["message"].toObject();
        CHECK(textMessage["text"].toString()==extreme->messageText);
        CHECK(textMessage["user"].toObject()["username"].toString()=="viewer");
        const auto textFragments=textMessage["fragments"].toArray();
        CHECK(textFragments.size()==1);
        CHECK(textFragments[0].toObject()["type"].toString()=="text");
        CHECK(textFragments[0].toObject()["text"].toString()==extreme->messageText);
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("heavy-text-fallback");}));
        payloadFixtures.append(textFallback);
        // Optional capture of the real published events for decoder qualification.
        if(const auto fixturePath=qEnvironmentVariable("C7_PAYLOAD_FIXTURE_PATH");!fixturePath.isEmpty())
        {
            QFile fixtureFile(fixturePath);
            CHECK(fixtureFile.open(QIODevice::WriteOnly));
            const auto json=QJsonDocument(payloadFixtures).toJson(QJsonDocument::Compact);
            CHECK(fixtureFile.write(json)==json.size());
        }
        // A payload beyond even the text-only representation is counted.
        captured.events.clear();
        auto impossible=rewardEvent;impossible["id"]="oversize-drop";
        auto oversizedData=impossible["data"].toObject();
        oversizedData["fixture"]=QString(70000,'x');impossible["data"]=oversizedData;
        ChatEventObserver::emitStructured(*channel,impossible);
        channel->addMessage(make("after-oversize"),MessageContext::Original);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        CHECK(captured.events.front()["id"].toString()=="after-oversize");
        CHECK(captured.events.front()["bridgeDropped"].toInteger()==5);
        CHECK(captured.events.front()["bridgeOversizedDropped"].toInteger()==1);
        CHECK(!wire.contains("oversize-drop"));
        // Native signals remain active with no connected SSE client.
        browser.disconnectFromHost();
        CHECK(until([&]{return browser.state()==QAbstractSocket::UnconnectedState;}));
        QCoreApplication::processEvents();
        captured.events.clear();
        channel->addMessage(make("native-only"),MessageContext::Original);
        CHECK(until([&]{return captured.events.size()==1;}));
        CHECK(captured.events.front()["id"].toString()=="native-only");
        channel.reset();other.reset();whispers.reset();
        }
    }
    if(argc==1)
    {
        QFile idleConfig(config.filePath("idle-bridge.json"));
        CHECK(idleConfig.open(QIODevice::WriteOnly));
        idleConfig.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room"}},
            {"signals",false},{"stream",true},{"discovery",true},{"catalog",true},
            {"port",port},{"token",QString::fromLatin1(token)}}).toJson());
        idleConfig.close();
        ChatBridge idleBridge(config.filePath("idle-bridge.json"),handler);
        CHECK(!ChatEventObserver::hasStructured());
        auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto add=[](Channel &channel,const QString &id){
            auto m=std::make_shared<Message>();
            m->id=id;m->loginName="viewer";m->messageText="idle fixture";
            m->timestamp=QDateTime::currentDateTime();
            channel.addMessage(m,MessageContext::Original);
        };
        const auto before=captured.events.size();
        add(*twitch,"idle-id");
        QCoreApplication::processEvents();
        QTcpSocket client;QByteArray received;
        auto connectScope=[&](const QByteArray &scope){
            received.clear();
            client.connectToHost(QHostAddress::LocalHost,port);
            if(!until([&]{return client.state()==QAbstractSocket::ConnectedState;}))return false;
            client.write("GET /events?token="+token+"&channel="+scope+
                " HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+
                "\r\nOrigin: http://localhost:5219\r\n\r\n");
            return until([&]{received+=client.readAll();return received.contains("text/event-stream");});
        };
        CHECK(connectScope("twitch%3Aroom"));
        CHECK(ChatEventObserver::hasStructured());
        add(*twitch,"idle-id");
        add(*kick,"unobserved-id");
        CHECK(until([&]{received+=client.readAll();return received.contains("idle-id");}));
        CHECK(!received.contains("unobserved-id"));
        CHECK(received.contains("\"bridgeSequence\":1"));
        client.disconnectFromHost();
        CHECK(until([&]{return client.state()==QAbstractSocket::UnconnectedState;}));
        CHECK(until([&]{return !ChatEventObserver::hasStructured();}));
        CHECK(connectScope("kick%3Aroom"));
        add(*kick,"unobserved-id");
        CHECK(until([&]{received+=client.readAll();return received.contains("unobserved-id");}));
        CHECK(received.contains("\"bridgeSequence\":2"));
        CHECK(captured.events.size()==before);
        client.disconnectFromHost();
        CHECK(until([&]{return client.state()==QAbstractSocket::UnconnectedState;}));
        CHECK(until([&]{return !ChatEventObserver::hasStructured();}));
    }
    if(argc==1)
    {
        QFile holdConfig(config.filePath("holdback-bridge.json"));
        CHECK(holdConfig.open(QIODevice::WriteOnly));
        holdConfig.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room"}},
            {"signals",true},{"stream",true},{"actions",true},{"holdbackSeconds",1},
            {"port",port},{"token",QString::fromLatin1(token)}}).toJson());
        holdConfig.close();
        ChatBridge bridge(config.filePath("holdback-bridge.json"),handler);
        auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto add=[](Channel &channel,QString id,QString name){
            auto m=std::make_shared<Message>();
            m->id=id;m->loginName=name;m->userID=name=="moderated"?"42":"43";
            m->messageText=id;m->timestamp=QDateTime::currentDateTime();
            channel.addMessage(m,MessageContext::Original);
        };
        QTcpSocket browser;QByteArray wire;
        browser.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return browser.state()==QAbstractSocket::ConnectedState;}));
        browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: 127.0.0.1:"+
            QByteArray::number(port)+"\r\n\r\n");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("text/event-stream");}));
        captured.events.clear();
        QElapsedTimer delay;delay.start();
        add(*twitch,"hold-delete","moderated");
        add(*twitch,"hold-ban","moderated");
        add(*kick,"hold-ban","moderated");
        add(*twitch,"hold-safe","safe");
        CHECK(twitch->findMessageByID(QStringLiteral("hold-safe")));
        // Allow the normal batch to drain, but not the holdback.
        QCoreApplication::processEvents();
        CHECK(captured.events.isEmpty());
        twitch->disableMessage("hold-delete");
        auto ban=controlEvent("twitch","room","timeout","moderated");
        ChatEventObserver::emitStructured(*twitch,ban);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=2;}));
        CHECK(captured.events.size()==2);
        CHECK(captured.events[0]["type"].toString()=="message-delete");
        CHECK(captured.events[1]["type"].toString()=="user-timeout");
        CHECK(delay.elapsed()<1000);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=4;}));
        CHECK(delay.elapsed()>=1000);
        CHECK(captured.events.size()==4);
        CHECK(captured.events[2]["platform"].toString()=="kick");
        CHECK(captured.events[2]["id"].toString()=="hold-ban");
        CHECK(captured.events[3]["id"].toString()=="hold-safe");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("hold-safe");}));
        CHECK(!wire.contains("\"text\":\"hold-delete\""));
        // Clear-overlay cancels held rows without changing Chatterino history.
        captured.events.clear();
        add(*twitch,"hold-cleared","safe");
        QCoreApplication::processEvents();
        calldata_t clear;calldata_init(&clear);
        calldata_set_string(&clear,"request_id","hold-clear");
        calldata_set_string(&clear,"action","clear-overlay");
        calldata_set_string(&clear,"platform","twitch");
        calldata_set_string(&clear,"channel","room");
        calldata_set_string(&clear,"text","");
        signal_handler_signal(handler,ActionSignal,&clear);
        calldata_free(&clear);
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        CHECK(captured.events.front()["data"].toObject()["kind"].toString()=="overlay-clear");
        CHECK(twitch->findMessageByID(QStringLiteral("hold-cleared")));
        QElapsedTimer settle;settle.start();
        while(settle.elapsed()<1150){QCoreApplication::processEvents();wire+=browser.readAll();QThread::msleep(5);}
        CHECK(captured.events.size()==1);
        CHECK(!wire.contains("hold-cleared"));
        // Same-turn deletion and channel clear remove queued rows too.
        captured.events.clear();
        add(*twitch,"hold-same-turn","safe");
        twitch->disableMessage("hold-same-turn");
        add(*twitch,"hold-clear-room","safe");
        ChatEventObserver::emitStructured(*twitch,controlEvent("twitch","room","clear",{}));
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==2;}));
        CHECK(captured.events[0]["type"].toString()=="message-delete");
        CHECK(captured.events[1]["data"].toObject()["kind"].toString()=="chat-clear");
        settle.restart();
        while(settle.elapsed()<1100){QCoreApplication::processEvents();wire+=browser.readAll();QThread::msleep(5);}
        CHECK(captured.events.size()==2);
        CHECK(!wire.contains("\"text\":\"hold-same-turn\""));
        CHECK(!wire.contains("hold-clear-room"));
        // Fill the holdback independently of the short admission queue.
        captured.events.clear();
        for(int batch=0;batch<4;++batch)
        {
            for(int i=0;i<65;++i)add(*twitch,QString("held-burst-%1").arg(batch*65+i),"safe");
            QCoreApplication::processEvents();
        }
        CHECK(captured.events.isEmpty());
        ChatEventObserver::emitStructured(*twitch,controlEvent("twitch","room","clear",{}));
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==1;}));
        CHECK(captured.events.front()["bridgeDropped"].toInteger()==4);
        CHECK(captured.events.front()["data"].toObject()["kind"].toString()=="chat-clear");
        settle.restart();
        while(settle.elapsed()<1100){QCoreApplication::processEvents();wire+=browser.readAll();QThread::msleep(5);}
        CHECK(captured.events.size()==1);
        CHECK(!wire.contains("held-burst-"));
    }
    if(argc==1)
    {
        QFile replayConfig(config.filePath("replay-bridge.json"));
        CHECK(replayConfig.open(QIODevice::WriteOnly));
        replayConfig.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room"}},
            {"signals",false},{"stream",true},{"replay",true},
            {"port",port},{"token",QString::fromLatin1(token)}}).toJson());
        replayConfig.close();
        ChatBridge bridge(config.filePath("replay-bridge.json"),handler);
        auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto add=[](Channel &channel,QString id,QString name){
            auto m=std::make_shared<Message>();m->id=id;m->loginName=name;m->messageText=id;
            m->timestamp=QDateTime::currentDateTime();
            channel.addMessage(m,MessageContext::Original);
        };
        QTcpSocket socket;QByteArray wire;
        auto connectReplay=[&](QByteArray last={}){
            wire.clear();socket.connectToHost(QHostAddress::LocalHost,port);
            if(!until([&]{return socket.state()==QAbstractSocket::ConnectedState;}))return false;
            socket.write("GET /events?token="+token+"&channel=twitch%3Aroom HTTP/1.1\r\nHost: 127.0.0.1:"+
                QByteArray::number(port)+"\r\n"+(last.isEmpty()?QByteArray():"Last-Event-ID: "+last+"\r\n")+"\r\n");
            return until([&]{wire+=socket.readAll();return wire.contains("text/event-stream");});
        };
        CHECK(connectReplay());
        add(*twitch,"replay-anchor","safe");
        CHECK(until([&]{wire+=socket.readAll();return wire.contains("replay-anchor");}));
        const auto start=wire.indexOf("id: ");
        CHECK(start>=0);
        const auto cursor=wire.mid(start+4,wire.indexOf('\n',start)-start-4);
        socket.disconnectFromHost();
        CHECK(until([&]{return socket.state()==QAbstractSocket::UnconnectedState;}));
        QCoreApplication::processEvents();
        CHECK(ChatEventObserver::hasStructured());
        add(*twitch,"replay-deleted","safe");
        add(*twitch,"replay-banned","banned");
        add(*kick,"replay-foreign","safe");
        add(*twitch,"replay-kept","safe");
        QCoreApplication::processEvents();
        twitch->disableMessage("replay-deleted");
        ChatEventObserver::emitStructured(*twitch,controlEvent("twitch","room","timeout","BANNED"));
        QCoreApplication::processEvents();
        CHECK(connectReplay(cursor));
        CHECK(until([&]{wire+=socket.readAll();return wire.contains("user-timeout");}));
        CHECK(wire.contains("replay-kept"));
        CHECK(wire.contains("event: bridge-replay"));
        CHECK(wire.contains("message-delete"));
        CHECK(!wire.contains("\"text\":\"replay-deleted\""));
        CHECK(!wire.contains("replay-banned"));
        CHECK(!wire.contains("replay-foreign"));
        CHECK(!wire.contains("replay-anchor"));
    }
    if(argc==1)
    {
        QFile stateConfig(config.filePath("state-bridge.json"));
        CHECK(stateConfig.open(QIODevice::WriteOnly));
        stateConfig.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room"}},
            {"signals",false},{"stream",true},{"port",port},{"token",QString::fromLatin1(token)}}).toJson());
        stateConfig.close();
        ChatBridge bridge(config.filePath("state-bridge.json"),handler);
        auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto privateRoom=std::make_shared<Channel>("private",Channel::Type::Twitch);
        CHECK(!ChatEventObserver::hasStructured());
        CHECK(ChatEventObserver::hasState(*twitch));
        CHECK(!ChatEventObserver::hasState(*privateRoom));
        const auto now=QDateTime::currentMSecsSinceEpoch();
        auto room=envelope("twitch","room","room-state",now);
        room["data"]=QJsonObject{{"kind","chat-settings"},{"slow",5},{"emoteOnly",true}};
        ChatEventObserver::emitState(*twitch,room);
        room["data"]=QJsonObject{{"kind","chat-settings"},{"followersOnly",false}};
        ChatEventObserver::emitState(*twitch,room);
        ChatEventObserver::emitState(*twitch,streamTransition("twitch","room",true,"stream-id","known-title",{},now));
        ChatEventObserver::emitState(*kick,streamTransition("kick","room",true,{},"foreign-title",{},now));
        auto pin=envelope("twitch","room","message-pin",now);
        pin["data"]=QJsonObject{{"messageId","removed-pin"},{"username","viewer"},{"text","hidden-pin"}};
        ChatEventObserver::emitState(*twitch,pin);
        // The delete seam remains active for shared state even when normal
        // structured export is idle. A repeated stale pin must stay hidden.
        twitch->disableMessage("removed-pin");
        ChatEventObserver::emitState(*twitch,pin);
        auto current=pin;current["data"]=QJsonObject{{"messageId","current-pin"},{"username","viewer"},{"text","current-text"}};
        ChatEventObserver::emitState(*twitch,current);
        QTcpSocket client;QByteArray wire;
        client.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return client.state()==QAbstractSocket::ConnectedState;}));
        client.write("GET /events?token="+token+"&channel=twitch%3Aroom HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+"\r\n\r\n");
        CHECK(until([&]{wire+=client.readAll();return wire.contains("current-text");}));
        CHECK(wire.contains("event: bridge-state"));
        CHECK(wire.contains("state-invalidated"));
        CHECK(wire.contains("known-title"));
        CHECK(wire.contains("\"slow\":5")&&wire.contains("\"emoteOnly\":true")&&wire.contains("\"followersOnly\":false"));
        CHECK(!wire.contains("hidden-pin")&&!wire.contains("foreign-title"));
        // A late first observation reaches an already connected consumer.
        wire.clear();
        ChatEventObserver::emitState(*twitch,streamTransition("twitch","room",false,{},{},{},now+1));
        CHECK(until([&]{wire+=client.readAll();return wire.contains("stream-offline");}));
        CHECK(wire.contains("event: bridge-state"));
        // Exercise the real provider success paths rather than relying only
        // on synthetic state observations. An initial offline result is
        // evidence; the constructor's default offline flag is not.
        auto observedTwitch=std::make_shared<TwitchChannel>("room");
        wire.clear();
        observedTwitch->updateStreamStatus(std::nullopt,true);
        CHECK(until([&]{wire+=client.readAll();return wire.contains("stream-offline");}));
        CHECK(wire.contains("event: bridge-state"));
        auto observedKick=std::make_shared<KickChannel>("room");
        KickChannel::RoomModes modes; modes.subscribersMode=true;
        modes.slowModeDuration=std::chrono::seconds(7);
        observedKick->updateRoomModes(modes);
        QTcpSocket kickClient;QByteArray kickWire;
        kickClient.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return kickClient.state()==QAbstractSocket::ConnectedState;}));
        kickClient.write("GET /events?token="+token+"&channel=kick%3Aroom HTTP/1.1\r\nHost: 127.0.0.1:"+
            QByteArray::number(port)+"\r\n\r\n");
        CHECK(until([&]{kickWire+=kickClient.readAll();return kickWire.contains("\"slow\":7");}));
        CHECK(kickWire.contains("\"subsOnly\":true"));
        CHECK(!kickWire.contains("foreign-title")); // previous owner not retained
    }
    if(argc==1)
    {
        // Reconstruct the actual bridge from the saved settings after the
        // original instance and all intervening fixtures were destroyed.
        ChatBridge restored(config.filePath("bridge.json"),handler);
        auto response=[&](const QByteArray &target,QByteArray &wire){
            QTcpSocket client;
            client.connectToHost(QHostAddress::LocalHost,port);
            if(!until([&]{return client.state()==QAbstractSocket::ConnectedState;}))return false;
            client.write("GET "+target+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+
                "\r\nOrigin: https://myrqyry.github.io\r\n\r\n");
            return until([&]{wire+=client.readAll();return wire.contains("\r\n\r\n");});
        };
        QByteArray denied,accepted,foreign;
        CHECK(response(revokedNamedPath,denied)&&denied.contains("403"));
        CHECK(response(survivingNamedPath,accepted)&&accepted.contains("text/event-stream"));
        CHECK(response(survivingNamedPath+"&channel=kick%3Aroom",foreign)&&foreign.contains("403"));
    }
    if(argc==1)
    {
        QFile permissionsFile(config.filePath("permission-bridge.json"));
        CHECK(permissionsFile.open(QIODevice::WriteOnly));
        permissionsFile.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room","twitch:read_only","kick:permission_probe_missing"}},
            {"signals",true},{"stream",false},{"actions",true},{"send",true},
            {"actionPermissions",QJsonObject{{"reconnect",QJsonArray{"kick:permission_probe_missing"}},
                {"clear-overlay",QJsonArray{"twitch:room","twitch:unshared"}},{"send-message",QJsonArray{"kick:permission_probe_missing"}}}},
            {"port",port},{"token",QString::fromLatin1(token)}}).toJson());
        permissionsFile.close();
        ChatBridge bridge(config.filePath("permission-bridge.json"),handler);
        captured.events.clear();captured.results.clear();captured.resultIds.clear();captured.resultAccepted.clear();
        auto request=[&](const char *id,const char *action,const char *platform,const char *room){
            calldata_t cd;calldata_init(&cd);
            calldata_set_string(&cd,"request_id",id);calldata_set_string(&cd,"action",action);
            calldata_set_string(&cd,"platform",platform);calldata_set_string(&cd,"channel",room);
            calldata_set_string(&cd,"text","not sent");
            signal_handler_signal(handler,ActionSignal,&cd);calldata_free(&cd);
        };
        request("deny-clear","clear-overlay","kick","room");
        request("deny-reconnect","reconnect","twitch","room");
        request("deny-send","send-message","twitch","room");
        request("deny-read-only","clear-overlay","twitch","read_only");
        request("allow-clear","clear-overlay","twitch","room");
        CHECK(until([&]{return captured.results.size()==5;}));
        for(int i=0;i<4;++i)
        {
            CHECK(!captured.resultAccepted[i]);
            CHECK(captured.results[i]=="action not permitted for channel");
        }
        CHECK(captured.resultAccepted[4]);
        CHECK(captured.events.size()==1);
        CHECK(captured.events.front()["platform"]=="twitch");
        CHECK(captured.events.front()["data"].toObject()["kind"]=="overlay-clear");
        // Permissions are checked before provider lookup, and allowed requests
        // still require an actual connected channel. Never send in this fixture.
        request("allowed-reconnect-offline","reconnect","kick","permission_probe_missing");
        request("allowed-send-offline","send-message","kick","permission_probe_missing");
        request("unshared-config-entry","clear-overlay","twitch","unshared");
        CHECK(until([&]{return captured.results.size()==8;}));
        CHECK(captured.results[5]=="channel not connected");
        CHECK(captured.results[6]=="channel not connected");
        CHECK(captured.results[7]=="action or channel not enabled");
        auto readOnly=std::make_shared<Channel>("read_only",Channel::Type::Twitch);
        auto m=std::make_shared<Message>();m->id="read-only-row";m->loginName="viewer";m->messageText="read-only-row";
        m->timestamp=QDateTime::currentDateTime();
        readOnly->addMessage(m,MessageContext::Original);
        CHECK(until([&]{return captured.events.size()==2;}));
        CHECK(captured.events.back()["id"]=="read-only-row");
    }
    if(argc==1)
    {
        // An explicit empty/malformed policy must not fall back to the
        // legacy implicit allowlist, even with both switches enabled.
        for(const auto &policy:QList<QJsonValue>{QJsonObject{},QJsonValue("invalid")})
        {
            QFile file(config.filePath("permission-empty.json"));
            CHECK(file.open(QIODevice::WriteOnly|QIODevice::Truncate));
            file.write(QJsonDocument(QJsonObject{{"version",1},{"channels",QJsonArray{"twitch:room"}},
                {"signals",true},{"actions",true},{"send",true},{"actionPermissions",policy},
                {"token",QString::fromLatin1(token)}}).toJson());file.close();
            ChatBridge bridge(config.filePath("permission-empty.json"),handler);
            captured.results.clear();captured.resultAccepted.clear();
            calldata_t cd;calldata_init(&cd);
            calldata_set_string(&cd,"request_id","deny-empty");
            calldata_set_string(&cd,"action","clear-overlay");
            calldata_set_string(&cd,"platform","twitch");
            calldata_set_string(&cd,"channel","room");
            calldata_set_string(&cd,"text","");
            signal_handler_signal(handler,ActionSignal,&cd);calldata_free(&cd);
            CHECK(until([&]{return captured.results.size()==1;}));
            CHECK(!captured.resultAccepted.front()&&captured.results.front()=="action not permitted for channel");
        }
    }
    if(argc==1)
    {
        QFile privacyFile(config.filePath("privacy-bridge.json"));
        CHECK(privacyFile.open(QIODevice::WriteOnly));
        privacyFile.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room"}},
            {"signals",true},{"stream",true},{"actions",true},{"replay",true},{"holdbackSeconds",1},
            {"actionPermissions",QJsonObject{{"clear-overlay",QJsonArray{"twitch:room"}}}},
            {"port",port},{"token",QString::fromLatin1(token)}}).toJson());
        privacyFile.close();
        ChatBridge bridge(config.filePath("privacy-bridge.json"),handler);
        auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto add=[](Channel &channel,QString id){
            auto m=std::make_shared<Message>();m->id=id;m->loginName="viewer";m->messageText=id;
            m->timestamp=QDateTime::currentDateTime();channel.addMessage(m,MessageContext::Original);
        };
        QTcpSocket browser;QByteArray wire;
        auto connectBrowser=[&](QByteArray cursor={}){
            browser.connectToHost(QHostAddress::LocalHost,port);
            if(!until([&]{return browser.state()==QAbstractSocket::ConnectedState;}))return false;
            browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+
                "\r\n"+(cursor.isEmpty()?QByteArray():"Last-Event-ID: "+cursor+"\r\n")+"\r\n");
            return until([&]{wire+=browser.readAll();return wire.contains("text/event-stream");});
        };
        CHECK(connectBrowser());
        captured.events.clear();
        add(*twitch,"pause-before");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("pause-before");}));
        const auto pos=wire.lastIndexOf("id: ");CHECK(pos>=0);
        const auto cursor=wire.mid(pos+4,wire.indexOf('\n',pos)-pos-4);
        add(*twitch,"pause-held");QCoreApplication::processEvents();
        add(*twitch,"pause-queued");
        QWidget panelParent;
        auto *panel=bridge.createPrivacyControls(&panelParent);
        auto *rooms=panel->findChild<QComboBox *>("bridgePrivacyScope");
        auto *pause=panel->findChild<QPushButton *>("bridgePrivacyPause");
        auto *panic=panel->findChild<QPushButton *>("bridgeEmergencyClear");
        CHECK(rooms&&pause&&panic);
        rooms->setCurrentIndex(rooms->findData("twitch:room"));
        pause->click();
        CHECK(bridge.privacyPaused("twitch:room")&&!bridge.privacyPaused("kick:room"));
        CHECK(pause->isChecked());
        add(*twitch,"pause-during");
        add(*kick,"pause-other");
        twitch->disableMessage("pause-before");
        auto pin=envelope("twitch","room","message-pin",QDateTime::currentMSecsSinceEpoch());
        pin["data"]=QJsonObject{{"messageId","paused-pin"},{"username","viewer"},{"text","paused-pin-body"}};
        ChatEventObserver::emitState(*twitch,pin);
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("message-delete")&&wire.contains("pause-other");}));
        CHECK(!wire.contains("pause-held")&&!wire.contains("pause-queued")&&!wire.contains("pause-during")&&!wire.contains("paused-pin-body"));
        auto removed=std::find_if(captured.events.begin(),captured.events.end(),[](const auto &event){
            return event["type"]=="message-delete"&&event["data"].toObject()["messageId"]=="pause-before";
        });
        CHECK(removed!=captured.events.end()&&!removed->contains("message"));
        if(const auto output=qEnvironmentVariable("C7_PRIVACY_FIXTURE_PATH");!output.isEmpty())
        {
            QFile fixture(output);
            CHECK(fixture.open(QIODevice::WriteOnly|QIODevice::Truncate));
            fixture.write(QJsonDocument(*removed).toJson(QJsonDocument::Compact));
        }
        CHECK(twitch->findMessageByID(QStringLiteral("pause-during")));
        browser.disconnectFromHost();CHECK(until([&]{return browser.state()==QAbstractSocket::UnconnectedState;}));
        wire.clear();CHECK(connectBrowser(cursor));
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("bridge-gap");}));
        CHECK(!wire.contains("paused-pin-body"));
        pause->click();
        CHECK(!bridge.privacyPaused("twitch:room"));
        ChatEventObserver::emitState(*twitch,pin);
        ChatEventObserver::emitStructured(*twitch,pin);
        add(*twitch,"pause-resumed");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("pause-resumed");}));
        CHECK(!wire.contains("paused-pin-body"));
        auto action=[&](const char *id,const char *operation,const char *platform){
            calldata_t cd;calldata_init(&cd);calldata_set_string(&cd,"request_id",id);
            calldata_set_string(&cd,"action",operation);calldata_set_string(&cd,"platform",platform);
            calldata_set_string(&cd,"channel","room");calldata_set_string(&cd,"text","");
            signal_handler_signal(handler,ActionSignal,&cd);calldata_free(&cd);
        };
        captured.results.clear();captured.resultAccepted.clear();
        action("deny-pause","pause-overlay","kick");
        action("allow-pause","pause-overlay","twitch");
        CHECK(until([&]{return captured.results.size()==2;}));
        CHECK(!captured.resultAccepted[0]&&captured.resultAccepted[1]);
        CHECK(bridge.privacyPaused("twitch:room")&&!bridge.privacyPaused("kick:room"));
        rooms->setCurrentIndex(0);pause->click();
        action("deny-resume-global","resume-overlay","twitch");
        CHECK(until([&]{return captured.results.size()==3;}));
        CHECK(!captured.resultAccepted[2]&&captured.results[2]=="global privacy pause active");
        add(*kick,"panic-held");QCoreApplication::processEvents();
        panic->click();
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("overlay-clear");}));
        CHECK(bridge.privacyPaused("kick:room"));
        pause->click();
        CHECK(!bridge.privacyPaused("kick:room")&&bridge.privacyPaused("twitch:room"));
        action("allow-resume","resume-overlay","twitch");
        CHECK(until([&]{return captured.results.size()==4;}));
        CHECK(captured.resultAccepted[3]&&!bridge.privacyPaused("twitch:room"));
        add(*kick,"panic-resumed");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("panic-resumed");}));
        CHECK(!wire.contains("panic-held"));
    }
    if(argc==1)
    {
        QFile filterFile(config.filePath("filter-bridge.json"));
        CHECK(filterFile.open(QIODevice::WriteOnly));
        filterFile.write(QJsonDocument(QJsonObject{{"version",1},
            {"channels",QJsonArray{"twitch:room","kick:room"}},
            {"signals",true},{"stream",true},{"replay",true},
            {"excludedBots",QJsonArray{"Nightbot","kick:helper"}},
            {"excludedPrefixes",QJsonArray{"!","?cmd"}},
            {"port",port},{"token",QString::fromLatin1(token)}}).toJson());filterFile.close();
        ChatBridge bridge(config.filePath("filter-bridge.json"),handler);
        auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
        auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
        auto add=[](Channel &channel,QString id,QString user,QString text){
            auto m=std::make_shared<Message>();m->id=id;m->loginName=user;m->messageText=text;
            m->timestamp=QDateTime::currentDateTime();channel.addMessage(m,MessageContext::Original);
        };
        QTcpSocket browser;QByteArray wire;
        browser.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return browser.state()==QAbstractSocket::ConnectedState;}));
        browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+"\r\n\r\n");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("text/event-stream");}));
        captured.events.clear();
        add(*twitch,"excluded-bot","NIGHTBOT","bot-body");
        add(*kick,"excluded-kick-helper","helper","helper-body");
        add(*twitch,"excluded-prefix","viewer","  !command");
        add(*kick,"excluded-custom-prefix","viewer","?cmd test");
        add(*twitch,"allowed-helper","helper","ordinary helper");
        add(*twitch,"allowed-similar-name","nightbotfan","ordinary viewer");
        add(*kick,"allowed-mid-prefix","viewer","hello !command");
        twitch->disableMessage("excluded-bot");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("allowed-mid-prefix")&&wire.contains("message-delete");}));
        CHECK(captured.events.size()==4);
        CHECK(wire.contains("allowed-helper")&&wire.contains("allowed-similar-name"));
        CHECK(!wire.contains("bot-body")&&!wire.contains("helper-body")&&!wire.contains("excluded-prefix")&&!wire.contains("excluded-custom-prefix"));
        CHECK(twitch->findMessageByID(QStringLiteral("excluded-bot")));
        CHECK(twitch->findMessageByID(QStringLiteral("excluded-prefix")));
        // A direct structured ordinary-chat event cannot bypass the filter.
        Message direct;direct.id="structured-excluded";direct.loginName="nightbot";
        direct.messageText="structured-hidden-body";direct.timestamp=QDateTime::currentDateTime();
        ChatEventObserver::emitStructured(*twitch,messageEvent("twitch","room",direct,{}));
        // Genuine subscription/cheer events are not ordinary chat commands.
        direct.id="structured-alert";direct.flags.set(MessageFlag::CheerMessage);direct.messageText="!alert";
        ChatEventObserver::emitStructured(*twitch,messageEvent("twitch","room",direct,{}));
        add(*kick,"allowed-case-sensitive","viewer","?CMD test");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("allowed-case-sensitive")&&wire.contains("structured-alert");}));
        CHECK(!wire.contains("structured-hidden-body"));
        const auto pos=wire.lastIndexOf("id: ");CHECK(pos>=0);
        const auto cursor=wire.mid(pos+4,wire.indexOf('\n',pos)-pos-4);
        browser.disconnectFromHost();
        CHECK(until([&]{return browser.state()==QAbstractSocket::UnconnectedState;}));
        add(*twitch,"replay-excluded","nightbot","hidden-reconnect-body");
        add(*kick,"replay-allowed","viewer","ordinary reconnect chat");
        QCoreApplication::processEvents();
        browser.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return browser.state()==QAbstractSocket::ConnectedState;}));
        wire.clear();
        browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: 127.0.0.1:"+
            QByteArray::number(port)+"\r\nLast-Event-ID: "+cursor+"\r\n\r\n");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("replay-allowed");}));
        CHECK(wire.contains("event: bridge-replay")&&!wire.contains("hidden-reconnect-body")&&!wire.contains("replay-excluded"));
    }
    if(argc==1)
    {
        for(const bool enabled:{false,true})
        {
            QFile rewardFile(config.filePath("reward-privacy.json"));
            CHECK(rewardFile.open(QIODevice::WriteOnly|QIODevice::Truncate));
            rewardFile.write(QJsonDocument(QJsonObject{{"version",1},
                {"channels",QJsonArray{"twitch:room","kick:room"}},
                {"signals",true},{"stream",true},{"rewardInput",enabled},
                {"port",port},{"token",QString::fromLatin1(token)}}).toJson());rewardFile.close();
            ChatBridge bridge(config.filePath("reward-privacy.json"),handler);
            auto twitch=std::make_shared<Channel>("room",Channel::Type::Twitch);
            auto kick=std::make_shared<Channel>("room",Channel::Type::Kick);
            auto unshared=std::make_shared<Channel>("unshared",Channel::Type::Twitch);
            CHECK(ChatEventObserver::allowsRewardInput(*twitch)==enabled);
            CHECK(ChatEventObserver::allowsRewardInput(*kick)==enabled);
            CHECK(!ChatEventObserver::allowsRewardInput(*unshared));
            bridge.setPrivacyPaused("twitch:room",true);
            CHECK(!ChatEventObserver::allowsRewardInput(*twitch));
            bridge.setPrivacyPaused("twitch:room",false);
            QTcpSocket browser;QByteArray wire;
            browser.connectToHost(QHostAddress::LocalHost,port);
            CHECK(until([&]{return browser.state()==QAbstractSocket::ConnectedState;}));
            browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+"\r\n\r\n");
            CHECK(until([&]{wire+=browser.readAll();return wire.contains("text/event-stream");}));
            captured.events.clear();
            const auto official=QJsonDocument::fromJson(R"({"id":"reward-privacy-twitch","broadcaster_user_id":"5","broadcaster_user_login":"room","user_id":"42","user_login":"viewer","reward":{"id":"reward","title":"Request","cost":100},"user_input":"Twitch-private-text"})").object();
            const auto kickRaw=boost::json::parse(R"({"username":"viewer","redemption_id":"reward-privacy-kick","reward_title":"Request","user_input":"Kick-private-text"})");
            // Deliberately request opt-in at the mapper even when the bridge
            // is disabled, to exercise the independent final admission gate.
            ChatEventObserver::emitStructured(*twitch,twitchEventSubRewardEvent(official,2000,true));
            ChatEventObserver::emitStructured(*kick,kickEvent("room","42","RewardRedeemedEvent",BoostJsonObject(kickRaw.as_object()),2000,true));
            auto bad=twitchEventSubRewardEvent(official,2000,true);bad["id"]="reward-privacy-invalid";
            auto badData=bad["data"].toObject();badData["userInput"]="unsafe\ninput";bad["data"]=badData;
            ChatEventObserver::emitStructured(*twitch,bad);
            CHECK(until([&]{wire+=browser.readAll();return captured.events.size()==3&&wire.contains("reward-privacy-invalid");}));
            CHECK(wire.contains("Twitch-private-text")==enabled);
            CHECK(wire.contains("Kick-private-text")==enabled);
            CHECK(captured.events[0]["data"].toObject().contains("userInput")==enabled);
            CHECK(captured.events[1]["data"].toObject().contains("userInput")==enabled);
            CHECK(!captured.events[2]["data"].toObject().contains("userInput"));
        }
        CHECK(!ChatEventObserver::allowsRewardInput(*std::make_shared<Channel>("room",Channel::Type::Twitch)));
    }
    if(argc==1)
    {
        QFile file(config.filePath("shared-chat-policy.json"));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{"version",1},{"channels",QJsonArray{"twitch:room"}},
            {"signals",true},{"stream",false},{"token",QString::fromLatin1(token)}}).toJson());file.close();
        ChatBridge bridge(config.filePath("shared-chat-policy.json"),handler);
        auto channel=std::make_shared<Channel>("room",Channel::Type::Twitch);
        captured.events.clear();
        auto msg=std::make_shared<Message>();msg->id="foreign-row";msg->loginName="viewer";
        msg->messageText="foreign-chat";msg->timestamp=QDateTime::currentDateTime();
        msg->flags.set(MessageFlag::SharedMessage);
        channel->addMessage(msg,MessageContext::Original);
        auto local=std::make_shared<Message>();local->id="local-row";local->loginName="viewer";
        local->messageText="local-chat";local->timestamp=QDateTime::currentDateTime();
        channel->addMessage(local,MessageContext::Original);
        CHECK(until([&]{return !captured.events.isEmpty()&&captured.events.back()["id"]=="local-row";}));
        CHECK(captured.events.size()==1);
        CHECK(!captured.events.front()["data"].toObject().contains("sharedChat"));
        CHECK(channel->findMessageByID(QStringLiteral("foreign-row")));
    }
    if(argc==1)
    {
        QFile file(config.filePath("shared-chat-allowed.json"));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(QJsonObject{{"version",1},{"channels",QJsonArray{"twitch:room","twitch:guest"}},
            {"sharedChatChannels",QJsonArray{"twitch:room","kick:room","twitch:unshared"}},
            {"signals",true},{"stream",true},{"port",port},{"token",QString::fromLatin1(token)}}).toJson());file.close();
        ChatBridge bridge(config.filePath("shared-chat-allowed.json"),handler);
        auto receiving=std::make_shared<TwitchChannel>("room");
        auto guest=std::make_shared<TwitchChannel>("guest");
        CHECK(ChatEventObserver::allowsSharedChat(*receiving));
        CHECK(!ChatEventObserver::allowsSharedChat(*guest));
        QTcpSocket browser;QByteArray wire;
        browser.connectToHost(QHostAddress::LocalHost,port);
        CHECK(until([&]{return browser.state()==QAbstractSocket::ConnectedState;}));
        browser.write("GET /events?token="+token+" HTTP/1.1\r\nHost: 127.0.0.1:"+QByteArray::number(port)+"\r\n\r\n");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("text/event-stream");}));
        captured.events.clear();
        auto parseLive=[](TwitchChannel &channel,const QByteArray &line){
            std::unique_ptr<Communi::IrcMessage> irc(Communi::IrcMessage::fromData(line,nullptr));
            IrcMessageHandler::parseMessageInto(irc.get(),channel,&channel);
        };
        parseLive(*receiving,"@id=foreign-live;user-id=42;display-name=Viewer;room-id=111;source-room-id=222;source-id=source-badge;badges=vip/1;source-badges=moderator/1 :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #room :attributed chat");
        parseLive(*guest,"@id=foreign-denied;user-id=42;display-name=Viewer;room-id=333;source-room-id=222;source-id=source-badge :viewer!viewer@viewer.tmi.twitch.tv PRIVMSG #guest :denied chat");
        parseLive(*receiving,"@id=foreign-notice;msg-id=sharedchatnotice;source-msg-id=resub;room-id=111;source-room-id=222;login=viewer;msg-param-cumulative-months=3 :tmi.twitch.tv USERNOTICE #room");
        CHECK(until([&]{wire+=browser.readAll();return captured.events.size()>=2&&wire.contains("foreign-notice");}));
        CHECK(captured.events.size()==2);
        CHECK(wire.contains("foreign-live")&&!wire.contains("foreign-denied"));
        const auto live=captured.events[0];const auto evidence=live["data"].toObject();
        CHECK(live["id"]=="foreign-live"&&live["channelName"]=="room"&&live["channelId"]=="111");
        CHECK(evidence["sharedChat"].toBool()&&evidence["sourceChannelId"]=="222");
        CHECK(live["message"].toObject()["channelId"]=="111");
        // A producer cannot inject an invalid source login or source/receiving equality.
        auto invalid=live;invalid["id"]="invalid-attribution";
        auto invalidData=evidence;invalidData["sourceChannelName"]="bad name";invalid["data"]=invalidData;
        ChatEventObserver::emitStructured(*receiving,invalid);
        invalid["id"]="invalid-same-room";invalidData=evidence;invalidData["sourceChannelId"]="111";invalid["data"]=invalidData;
        ChatEventObserver::emitStructured(*receiving,invalid);
        const auto roles=live["user"].toObject()["roles"].toArray();
        CHECK(roles.contains("vip")&&!roles.contains("moderator"));
        CHECK(captured.events[1]["data"].toObject()["sourceChannelId"]=="222");
        CHECK(receiving->findMessageByID(QStringLiteral("foreign-live")));
        CHECK(guest->findMessageByID(QStringLiteral("foreign-denied")));
        receiving->disableMessage("foreign-live");
        CHECK(until([&]{wire+=browser.readAll();return wire.contains("message-delete");}));
        CHECK(captured.events.back()["data"].toObject()["messageId"]=="foreign-live");
        CHECK(captured.events.size()==3&&!wire.contains("invalid-attribution")&&!wire.contains("invalid-same-room"));
    }
    signal_handler_destroy(handler);
    app.aboutToQuit();settings.disableSave();app.stop();
    std::cout<<"Real Channel -> libobs signal + TCP overlay stream; privacy and cross-thread action rejection passed\n";
}
