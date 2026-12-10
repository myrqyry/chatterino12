// SPDX-License-Identifier: MIT
#include "Application.hpp"
#include "common/Args.hpp"
#include "common/Channel.hpp"
#include "common/Modes.hpp"
#include "common/network/NetworkManager.hpp"
#include "controllers/commands/builtin/chatterino/Debugging.hpp"
#include "controllers/commands/CommandContext.hpp"
#include "controllers/commands/CommandController.hpp"
#include "controllers/commands/Command.hpp"
#include "util/Helpers.hpp"
#include "util/DebugCount.hpp"
#include "util/IncognitoBrowser.hpp"
#include "util/StreamLink.hpp"
#include <QFile>
#include <QMessageBox>
#include <QProcess>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <atomic>
#include "common/websockets/WebSocketPool.hpp"
#include "messages/Message.hpp"
#include "util/ObservedChatRoles.hpp"
#include "messages/MessageElement.hpp"
#include "messages/Emote.hpp"
#include "messages/Image.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include <QJsonArray>
#include "providers/twitch/TwitchChannel.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "controllers/commands/builtin/twitch/Block.hpp"
#include "providers/kick/KickChannel.hpp"
#include "providers/kick/KickPrediction.hpp"
#include "widgets/splits/KickPredictionWidget.hpp"
#include "util/BoostJsonWrap.hpp"
#include <boost/json/parse.hpp>
#include "providers/chatbus/PublicLiveChannel.hpp"
#include "util/MultiChannel.hpp"
#include <QJsonDocument>
#include <QJsonObject>
#include "common/WindowDescriptors.hpp"
#include "widgets/Scrollbar.hpp"
#include <QTextEdit>
#include <QKeyEvent>
#include <QSet>
#include <QEnterEvent>
#include "controllers/hotkeys/HotkeyController.hpp"
#include "controllers/hotkeys/Hotkey.hpp"
#include <QMenu>
#include <QSettings>
#include <QToolButton>
#include "singletons/StreamerMode.hpp"
#include "obs/DockContents.hpp"
#include "providers/IvrApi.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Resources.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "singletons/Toasts.hpp"
#include "singletons/Updates.hpp"
#include "singletons/WindowManager.hpp"
#include "util/AsyncRuntime.hpp"
#include "widgets/buttons/SvgButton.hpp"
#include "widgets/splits/SplitHeader.hpp"
#include "widgets/buttons/DrawnButton.hpp"
#include "widgets/dialogs/SelectChannelDialog.hpp"
#include "widgets/dialogs/SettingsDialog.hpp"
#include "widgets/helper/ChannelView.hpp"
#include "widgets/helper/NotebookTab.hpp"
#include "widgets/helper/SettingsDialogTab.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/splits/SplitInput.hpp"
#include "widgets/Window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDockWidget>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QEventLoop>
#include "widgets/settingspages/HostSettingsPage.hpp"
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
using namespace chatterino;

class CapturedUrl : public QObject
{
    Q_OBJECT
public:
    QUrl opened;
public Q_SLOTS:
    void capture(const QUrl &url) { opened = url; }
};

class AnimationTimerProbe : public QObject
{
public:
    QSet<QObject *> receivers;
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Timer)
            if (auto *timer = qobject_cast<QTimer *>(object); timer && timer->interval() == 20)
                receivers.insert(object);
        return false;
    }
};

int main(int argc, char **argv)
{
    QApplication host(argc, argv);
    host.setApplicationName("OBS test host");
    host.setQuitOnLastWindowClosed(false);
    QPalette colorway = host.palette();
    colorway.setColor(QPalette::Window, QColor("#191724"));
    colorway.setColor(QPalette::Base, QColor("#191724"));
    colorway.setColor(QPalette::WindowText, QColor("#e0def4"));
    colorway.setColor(QPalette::Text, QColor("#e0def4"));
    colorway.setColor(QPalette::Button, QColor("#1f1d2e"));
    colorway.setColor(QPalette::Highlight, QColor("#eb6f92"));
    colorway.setColor(QPalette::Link, QColor("#ebbcba"));
    host.setPalette(colorway);
    const auto originalPalette = host.palette();
    const auto originalStyle = host.style();
    QTemporaryDir config;
    CHECK(config.isValid());
    const auto args = Args::forEmbeddedHost(config.path());
    const Modes modes(args);
    const Paths paths(args, modes);
    Settings settings(modes, args, paths.settingsDirectory);
    Updates updates(modes, paths, settings);
    initResources();
    IvrApi::initialize();
    Helix::initialize();
    AsyncRuntime::beginEmbedded();
    NetworkManager::init();
    QMainWindow mainWindow;
    auto *dock = new QDockWidget("Chatterino7", &mainWindow);
    auto *contents = new DockContents(dock);
    CHECK(contents->sizeHint().height() >= 280);
    CHECK(contents->minimumSizeHint().height() >= 100);
    dock->setWidget(contents);
    mainWindow.addDockWidget(Qt::RightDockWidgetArea, dock);
    mainWindow.resize(800, 480);
    mainWindow.show();

    Application app(settings, paths, args, modes, updates);
    app.getWindows()->setEmbeddedParent(contents);
    app.initialize(settings, paths);
    auto *window = &app.getWindows()->getMainWindow();
    QPointer<Window> guard(window);
    CHECK(window->parentWidget() == contents);
    CHECK(!window->isWindow());
    CHECK(!window->hasCustomWindowFrame());
    contents->setChatWidget(window);
    window->show();
    QCoreApplication::processEvents();
    CHECK(window->getNotebook().getPageCount() > 0);
    CHECK(window->isVisible());
    std::cout << "Dock hints: preferred=" << contents->sizeHint().height()
              << " minimum=" << contents->minimumSizeHint().height() << std::endl;
    CHECK(contents->sizeHint().height() >= 280);
    CHECK(contents->minimumSizeHint().height() >= 100);
    auto *other = new QDockWidget("Other dock", &mainWindow);
    other->setWidget(new QWidget);
    other->widget()->setMinimumHeight(80);
    mainWindow.splitDockWidget(dock, other, Qt::Vertical);
    dock->setFloating(true);
    dock->resize(320, 320);
    host.processEvents();
    dock->setFloating(false);
    host.processEvents();
    mainWindow.resizeDocks({dock, other}, {1, 400}, Qt::Vertical);
    host.processEvents();
    CHECK(window->height() >= 100);
    mainWindow.resizeDocks({dock, other}, {300, 150}, Qt::Vertical);
    host.processEvents();
    CHECK(window->height() >= 200);
    other->hide();
    auto *theme = app.getThemes();
    CHECK(theme->themeName.getValue() == "Host");
    CHECK(theme->accent == QColor("#eb6f92"));
    CHECK(theme->messages.backgrounds.regular == QColor("#191724"));
    QPalette second = colorway;
    second.setColor(QPalette::Highlight, QColor("#c4a7e7"));
    second.setColor(QPalette::Window, QColor("#232136"));
    host.setPalette(second);
    host.processEvents();
    CHECK(theme->accent == QColor("#c4a7e7"));
    CHECK(theme->window.background == QColor("#232136"));
    CHECK(window->palette().color(QPalette::Window) == QColor("#232136"));
    theme->themeName = "Dark";
    host.setPalette(colorway);
    host.processEvents();
    CHECK(theme->accent == QColor("#00aeef"));
    theme->themeName = "Host";
    CHECK(theme->accent == QColor("#eb6f92"));
    auto *page = window->getNotebook().getSelectedPage();
    CHECK(page);
    auto *split = page->appendNewSplit(false);
    CHECK(split);
    auto channel = std::make_shared<Channel>("native-dock-test", Channel::Type::Misc);
    split->setChannel(IndirectChannel(channel));
    channel->addSystemMessage("Native chat renderer test");
    {
        // A real embedded split follows its selected Kick room's prediction.
        auto kick=std::make_shared<KickChannel>("prediction-fixture");
        const auto data=boost::json::parse(R"({"id":"p1","title":"Which scene?","state":"ACTIVE","duration":120,"outcomes":[{"id":"a","title":"A","vote_count":2,"total_vote_amount":100,"return_rate":1.5},{"id":"b","title":"B","vote_count":1,"total_vote_amount":50,"return_rate":3}]})");
        auto prediction=KickPrediction::parse(BoostJsonObject(data.as_object()));
        CHECK(prediction&&prediction->outcomes.size()==2&&prediction->totalVoteAmount()==150);
        CHECK(prediction->outcomes[0].returnRate==1.5);
        prediction->createdAt=QDateTime::currentDateTimeUtc();
        CHECK(prediction->votingEndsAt()==prediction->createdAt.addSecs(120));
        split->setChannel(IndirectChannel(kick));host.processEvents();
        CHECK(split->getPredictionBanner()->isHidden());
        CHECK(QSvgRenderer(QString(":/chatterino7/buttons/predictions.svg")).isValid());
        kick->updatePrediction(*prediction);host.processEvents();
        CHECK(!split->getPredictionBanner()->isHidden());
        split->togglePredictionBanner();CHECK(split->getPredictionBanner()->isHidden());
        prediction->outcomes[0].voteCount++;
        kick->updatePrediction(*prediction);CHECK(split->getPredictionBanner()->isHidden());
        prediction->state=KickPrediction::State::Resolved;
        prediction->updatedAt=QDateTime::currentDateTimeUtc();
        prediction->winningOutcomeID="b";
        kick->updatePrediction(*prediction);host.processEvents();
        CHECK(!split->getPredictionBanner()->isHidden());
        CHECK(kick->currentPrediction()->winningOutcome()->id=="b");
        split->setChannel(IndirectChannel(channel));host.processEvents();
        CHECK(split->getPredictionBanner()->isHidden());
        split->setChannel(IndirectChannel(kick));host.processEvents();
        CHECK(!split->getPredictionBanner()->isHidden());
        prediction->updatedAt=QDateTime::currentDateTimeUtc().addSecs(-60);
        kick->updatePrediction(*prediction);host.processEvents();
        CHECK(!kick->currentPrediction()&&split->getPredictionBanner()->isHidden());
        split->setChannel(IndirectChannel(channel));host.processEvents();
        std::cout<<"Kick prediction parse, display, dismissal, resolution and expiry passed"<<std::endl;
    }

    {
        // A stalled peer must not keep the native transport thread or
        // listener alive after the dock shuts down.
        struct Listener final : WebSocketListener {
            explicit Listener(std::atomic<bool> &released):released(released){}
            ~Listener() override {released=true;}
            void onOpen() override {}
            void onTextMessage(QByteArray) override {}
            void onBinaryMessage(QByteArray) override {}
            void onClose(std::unique_ptr<WebSocketListener>) override {}
            std::atomic<bool> &released;
        };
        QTcpServer server;CHECK(server.listen(QHostAddress::LocalHost));
        std::atomic<bool> released=false;
        auto pool=std::make_unique<WebSocketPool>("native-abort-test");
        WebSocketOptions options;
        options.url=QUrl(QString("ws://127.0.0.1:%1/").arg(server.serverPort()));
        options.abortOnClose=true;options.maxMessageBytes=1024;
        auto socket=pool->createSocket(std::move(options),std::make_unique<Listener>(released));
        QElapsedTimer elapsed;elapsed.start();
        while(!server.hasPendingConnections()&&elapsed.elapsed()<3000){
            QEventLoop loop;QTimer::singleShot(10,&loop,&QEventLoop::quit);loop.exec();
        }
        CHECK(server.hasPendingConnections());
        auto *peer=server.nextPendingConnection();CHECK(peer);
        elapsed.restart();pool.reset();
        CHECK(released&&elapsed.elapsed()<1000);
        delete peer;
        std::cout<<"Native WebSocket stalled handshake teardown passed"<<std::endl;
    }
    {
        QTcpServer server;CHECK(server.listen(QHostAddress::LocalHost));
        int connections=0;
        QObject::connect(&server,&QTcpServer::newConnection,&server,[&]{
            auto *peer=server.nextPendingConnection();++connections;
            QObject::connect(peer,&QTcpSocket::readyRead,peer,[peer]{
                const auto request=peer->readAll();
                if(!request.contains("\r\n\r\n"))return;
                if(request.startsWith("GET /big "))
                    peer->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 1025\r\n\r\n"+QByteArray(1025,'x'));
                else if(request.startsWith("GET /redirect "))
                    peer->write("HTTP/1.1 302 Found\r\nConnection: close\r\nLocation: /small\r\nContent-Length: 0\r\n\r\n");
                else peer->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 3\r\n\r\nabc");
                peer->disconnectFromHost();
            });
        });
        auto check=[&](const QString &path,bool expected){
            bool done=false,success=false;
            QByteArray bytes;
            const QUrl url(QString("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(path));
            NetworkRequest(url).publicAsset(1024)
                .onSuccess([&](const NetworkResult &r){success=true;bytes=r.getData();})
                .onError([&](const NetworkResult &){success=false;})
                .finally([&]{done=true;}).execute();
            for(int i=0;i<150&&!done;++i){
                QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
            }
            // On a test timeout, fail the whole fixture rather than leave stack
            // references reachable by an outstanding request.
            if(!done)std::abort();
            return success==expected&&(!expected||bytes=="abc");
        };
        CHECK(check("small",true));
        CHECK(check("big",false));
        CHECK(check("redirect",false));
        CHECK(connections==3);
        std::cout<<"Public artwork request limits and redirect rejection passed"<<std::endl;
    }


#ifndef Q_OS_WIN
    {
        const auto runtime=QDir(paths.settingsDirectory).filePath("tiktok-runtime.json");
        const auto script=QDir(paths.settingsDirectory).filePath("tiktok-fixture.sh");
        const auto closed=script+".closed";
        QFile helper(script);CHECK(helper.open(QIODevice::WriteOnly));
        helper.write(R"SH(printf '%s\n' '{"type":"state","state":"connected"}' '{"type":"event","event":{"type":"message","platform":"tiktok","channelName":"creator","origin":"live","timestamp":1000,"message":{"id":"7260000000000000001","user":{"platform":"tiktok","id":"7260000000000000002","username":"viewer","displayName":"Viewer"},"text":"TikTok chat fixture"}}}' '{"type":"event","event":{"type":"message","platform":"tiktok","channelName":"creator","origin":"live","timestamp":1000,"message":{"id":"7260000000000000003","user":{"platform":"tiktok","id":"7260000000000000002","username":"viewer","displayName":"Viewer"},"text":"TikTok second row"}}}' '{"type":"event","event":{"type":"donation","platform":"tiktok","channelName":"creator","origin":"live","user":{"username":"viewer"},"data":{"giftName":"Rose","count":3}}}' '{"type":"event","event":{"type":"system","platform":"tiktok","channelName":"creator","origin":"live","data":{"kind":"tiktok-like","count":20}}}' '{"type":"event","event":{"type":"message-delete","platform":"tiktok","channelName":"creator","origin":"live","data":{"messageId":"7260000000000000001"}}}' '{"type":"event","event":{"type":"system","platform":"tiktok","channelName":"creator","origin":"live","data":{"kind":"chat-clear-user","targetUserId":"7260000000000000002"}}}'
read -r line || :
printf closed > "$0.closed"
)SH");
        helper.close();
        QFile configFile(runtime);CHECK(configFile.open(QIODevice::WriteOnly));
        configFile.write(QJsonDocument(QJsonObject{{"transport","pipe"},{"node","/bin/sh"},{"entry",script}}).toJson());configFile.close();
        auto tiktok=PublicLiveChannel::getOrCreate("@Creator");
        CHECK(tiktok->getType()==Channel::Type::TikTok);
        CHECK(!tiktok->isWritable()&&!tiktok->canSendMessage());
        CHECK(PublicLiveChannel::getOrCreate("https://www.tiktok.com/@creator/live")==tiktok);
        split->setChannel(IndirectChannel(tiktok));
        for(int i=0;i<100&&!tiktok->findMessageByID(u"7260000000000000003");++i){
            QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
        }
        auto first=tiktok->findMessageByID(u"7260000000000000001"),second=tiktok->findMessageByID(u"7260000000000000003");
        CHECK(first&&second&&first->messageText=="TikTok chat fixture");
        CHECK(first->flags.has(MessageFlag::Disabled)&&second->flags.has(MessageFlag::Disabled));
        CHECK(tiktok->getLastMessage()->messageText.contains("Rose"));
        auto *statusBanner=split->findChild<QWidget *>("publicChatStatus");
        CHECK(statusBanner&&statusBanner->isHidden());
        auto *header=split->findChild<SplitHeader *>();
        CHECK(header);
        auto *publicStatus=header->findChild<QLabel *>("publicChatHeaderStatus");
        CHECK(publicStatus&&!publicStatus->isHidden()&&publicStatus->toolTip().contains("Connected"));
        CHECK(header->minimumSizeHint().width()<=160);
        auto *sendControl=split->getInput().findChild<QWidget *>("chatSendControl");
        auto *emoteControl=split->getInput().findChild<QWidget *>("chatEmoteControl");
        CHECK(sendControl&&emoteControl&&sendControl->isHidden()&&emoteControl->isHidden());
        const auto originalSendButton=settings.showSendButton.getValue();
        settings.showSendButton=true;host.processEvents();
        CHECK(sendControl->isHidden()&&emoteControl->isHidden());

        auto *statusLabel=statusBanner->findChild<QLabel *>("publicChatStatusLabel");
        auto *retry=statusBanner->findChild<QPushButton *>("publicChatReconnect");
        CHECK(statusLabel&&retry&&statusLabel->text().contains("Connected"));
        CHECK(retry->isHidden());

        CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
        SplitDescriptor descriptor;descriptor.setChannel(IndirectChannel(tiktok));
        CHECK(descriptor.type_=="tiktok"&&descriptor.channelName_=="creator");
        CHECK(SplitDescriptor::loadFromJSON(descriptor.toJson()).decodeChannel().get()==tiktok);
        SelectChannelDialog picker(window);picker.setSelectedChannel(IndirectChannel(tiktok));
        CHECK(picker.findChild<QLineEdit *>("tiktokChannelName")->text()=="creator");
        split->setChannel(IndirectChannel(channel));host.processEvents();
        CHECK(!split->getInput().findChild<QTextEdit *>()->isReadOnly());
        CHECK(statusBanner->isHidden()&&publicStatus->isHidden());
        CHECK(!sendControl->isHidden()&&!emoteControl->isHidden());
        settings.showSendButton=originalSendButton;

        auto longTitle=std::make_shared<Channel>(QString(160,'W'),Channel::Type::Misc);
        split->setChannel(IndirectChannel(longTitle));host.processEvents();
        CHECK(header->minimumSizeHint().width()<=160);
        split->setChannel(IndirectChannel(channel));host.processEvents();
        PublicLiveChannel::shutdownAll();
        CHECK(QFileInfo::exists(closed));
        tiktok.reset();
        std::cout<<"TikTok native child pipe, moderation, read-only input and persistence passed"<<std::endl;
        const auto ytScript=QDir(paths.settingsDirectory).filePath("youtube-fixture.sh");
        QFile ytHelper(ytScript);CHECK(ytHelper.open(QIODevice::WriteOnly));
        ytHelper.write(R"SH(printf '%s\n' '{"type":"state","state":"connected"}' '{"type":"event","event":{"type":"message","platform":"youtube","channelName":"AbcdEF12_34","origin":"live","timestamp":1000,"message":{"id":"yt1","user":{"platform":"youtube","id":"UCviewer","username":"viewer","displayName":"Viewer"},"text":"YouTube chat fixture"}}}' '{"type":"event","event":{"type":"donation","platform":"youtube","channelName":"AbcdEF12_34","origin":"live","timestamp":1000,"message":{"id":"yt2","user":{"platform":"youtube","id":"UCviewer","username":"viewer","displayName":"Viewer"},"text":"Paid hello"},"data":{"kind":"super-chat","formattedAmount":"$5.00"}}}' '{"type":"event","event":{"type":"donation","platform":"youtube","channelName":"AbcdEF12_34","origin":"live","user":{"platform":"youtube","username":"viewer"},"data":{"kind":"super-sticker","formattedAmount":"$2.00"}}}'
read -r line || :
printf closed > "$0.closed"
)SH");
        ytHelper.close();
        QFile ytConfig(QDir(paths.settingsDirectory).filePath("youtube-runtime.json"));
        CHECK(ytConfig.open(QIODevice::WriteOnly));
        ytConfig.write(QJsonDocument(QJsonObject{{"transport","pipe"},{"node","/bin/sh"},{"entry",ytScript}}).toJson());ytConfig.close();
        auto yt=PublicLiveChannel::getOrCreate("https://youtu.be/AbcdEF12_34",Channel::Type::YouTube);
        CHECK(yt->getType()==Channel::Type::YouTube&&!yt->isWritable()&&!yt->canSendMessage());
        CHECK(PublicLiveChannel::getOrCreate("https://www.youtube.com/watch?v=AbcdEF12_34",Channel::Type::YouTube)==yt);
        split->setChannel(IndirectChannel(yt));
        for(int i=0;i<100&&!yt->findMessageByID(u"yt2");++i){
            QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
        }
        CHECK(yt->findMessageByID(u"yt1")&&yt->findMessageByID(u"yt1")->messageText=="YouTube chat fixture");
        CHECK(yt->findMessageByID(u"yt2")->messageText.contains("$5.00"));
        CHECK(yt->getLastMessage()->messageText.contains("Super Sticker"));
        CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
        SplitDescriptor ytDescriptor;ytDescriptor.setChannel(IndirectChannel(yt));
        CHECK(ytDescriptor.type_=="youtube"&&ytDescriptor.channelName_=="AbcdEF12_34");
        CHECK(SplitDescriptor::loadFromJSON(ytDescriptor.toJson()).decodeChannel().get()==yt);
        SelectChannelDialog ytPicker(window);ytPicker.setSelectedChannel(IndirectChannel(yt));
        CHECK(ytPicker.findChild<QLineEdit *>("youtubeChannelName")->text()=="AbcdEF12_34");
        ytPicker.show();host.processEvents();
        auto *providerTabs=ytPicker.findChild<Notebook *>();
        CHECK(providerTabs&&providerTabs->getPageCount()==5);
        CHECK(!providerTabs->getAllowUserTabManagement()&&!providerTabs->getShowAddButton());
        CHECK(providerTabs->getSelectedPage()==ytPicker.findChild<QLineEdit *>("youtubeChannelName")->parentWidget());
        ytPicker.setSelectedChannel(IndirectChannel(channel));host.processEvents();
        CHECK(providerTabs->getSelectedIndex()==0);
        ytPicker.setSelectedChannel(IndirectChannel(yt));host.processEvents();
        auto *field=ytPicker.findChild<QLineEdit *>("youtubeChannelName");
        field->setText("invalid");
        auto *ok=ytPicker.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        ok->click();CHECK(!ytPicker.hasSeletedChannel());
        auto *validation=ytPicker.findChild<QLabel *>("channelPickerValidation");
        CHECK(validation&&!validation->isHidden()&&validation->text().contains("YouTube"));

        field->setText("https://youtu.be/AbcdEF12_34");
        ok->click();CHECK(ytPicker.hasSeletedChannel()&&ytPicker.getSelectedChannel().get()==yt);
        ytPicker.setSelectedChannel(IndirectChannel(channel));
        ytPicker.show();host.processEvents();
        auto *twitchField=providerTabs->getPageAt(0)->findChild<QLineEdit *>();
        CHECK(twitchField);
        twitchField->setText("https://youtu.be/AbcdEF12_34");
        ok->click();
        CHECK(ytPicker.hasSeletedChannel()&&ytPicker.getSelectedChannel().get()==yt);
        ytPicker.setSelectedChannel(IndirectChannel(yt));
        ytPicker.show();host.processEvents();
        field->setText("https://youtube.com.evil.invalid/watch?v=AbcdEF12_34");
        ok->click();CHECK(!ytPicker.hasSeletedChannel());
        ytPicker.close();
        {
            SelectChannelDialog saved(window);
            saved.setSelectedChannel(IndirectChannel(channel));saved.show();host.processEvents();
            auto *menu=saved.findChild<QMenu *>("savedChannelMenu");
            CHECK(menu);
            auto action=[&](const QString &name)->QAction *{
                QMetaObject::invokeMethod(menu,"aboutToShow",Qt::DirectConnection);
                for(auto *a:menu->actions())if(a->text()==name)return a;
                return nullptr;
            };
            auto *recent=action("YouTube: AbcdEF12_34");CHECK(recent);
            recent->trigger();
            CHECK(saved.findChild<QLineEdit *>("youtubeChannelName")->text()=="AbcdEF12_34");
            CHECK(!saved.hasSeletedChannel());
            auto *pin=action("Favorite selected room");CHECK(pin&&pin->isEnabled());pin->trigger();
            CHECK(action("Unfavorite selected room"));
            auto *clear=action("Clear recent rooms");CHECK(clear);clear->trigger();
            CHECK(action("YouTube: AbcdEF12_34")); // favorite survives history deletion
            saved.close();
            SelectChannelDialog reopened(window);reopened.setSelectedChannel(IndirectChannel(channel));
            auto *fresh=reopened.findChild<QMenu *>("savedChannelMenu");CHECK(fresh);
            QMetaObject::invokeMethod(fresh,"aboutToShow",Qt::DirectConnection);
            QAction *favorite=nullptr;
            for(auto *a:fresh->actions())if(a->text()=="YouTube: AbcdEF12_34")favorite=a;
            CHECK(favorite);favorite->trigger();
            CHECK(!reopened.hasSeletedChannel());
            reopened.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            CHECK(reopened.hasSeletedChannel()&&reopened.getSelectedChannel().get()==yt);
            QSettings stored(QDir(paths.settingsDirectory).filePath("saved-chat-rooms.ini"),QSettings::IniFormat);
            CHECK(stored.value("recent").toStringList()==QStringList{"youtube:AbcdEF12_34"});
            CHECK(stored.value("favorites").toStringList()==QStringList{"youtube:AbcdEF12_34"});
            SelectChannelDialog privatePicker(window);
            privatePicker.setSelectedChannel(IndirectChannel(yt));privatePicker.show();
            auto *privateMenu=privatePicker.findChild<QMenu *>("savedChannelMenu");CHECK(privateMenu);
            auto *savedButton=qobject_cast<QToolButton *>(privateMenu->parent());CHECK(savedButton);
            const auto mode=settings.enableStreamerMode.getEnum();
            settings.enableStreamerMode=StreamerModeSetting::Enabled;
            for(int i=0;i<100&&!app.getStreamerMode()->isEnabled();++i){
                QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
            }
            host.processEvents();
            CHECK(app.getStreamerMode()->isEnabled()&&savedButton->isHidden());
            QMetaObject::invokeMethod(privateMenu,"aboutToShow",Qt::DirectConnection);
            CHECK(privateMenu->actions().isEmpty());
            privatePicker.findChild<QLineEdit *>("youtubeChannelName")->setText("XbcdEF12_34");
            privatePicker.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            CHECK(privatePicker.hasSeletedChannel());
            stored.sync();
            CHECK(stored.value("recent").toStringList()==QStringList{"youtube:AbcdEF12_34"});
            settings.enableStreamerMode=mode;
            for(int i=0;i<100&&app.getStreamerMode()->isEnabled();++i){
                QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
            }
            CHECK(!app.getStreamerMode()->isEnabled());
            std::cout<<"Saved room privacy and persistence passed"<<std::endl;
            std::cout<<"Saved channel history, favorites and confirmation passed"<<std::endl;
        }
        std::cout<<"Paste-and-join provider detection passed"<<std::endl;
        std::cout<<"Five provider picker tabs, reuse and URL validation passed"<<std::endl;

        split->setChannel(IndirectChannel(channel));host.processEvents();
        CHECK(!split->getInput().findChild<QTextEdit *>()->isReadOnly());
        // Four-platform mixer must preserve provider identity and read-only
        // selection, including same-name channels on different platforms.
        const std::vector<MultiChannel::Spec> specs{
            {MultiChannel::Platform::YouTube,"https://youtu.be/AbcdEF12_34"},
            {MultiChannel::Platform::TikTok,"@AbcdEF12_34"},
            {MultiChannel::Platform::Twitch,channel->getName()},
            {MultiChannel::Platform::YouTube,"AbcdEF12_34"}};
        auto mixed=std::make_shared<MultiChannel>(specs,MultiChannelIndicatorMode::PlatformBadgeAlways);
        CHECK(mixed->channels().size()==3);
        CHECK(mixed->channels()[0].channel==yt);
        CHECK(mixed->channels()[1].channel->getType()==Channel::Type::TikTok);
        CHECK(mixed->channels()[2].channel->getType()==Channel::Type::Twitch);
        mixed->setActiveChannelIndex(1);
        SelectChannelDialog multiPicker(window);
        multiPicker.setSelectedChannel(IndirectChannel(mixed));
        multiPicker.show();host.processEvents();
        auto *roomList=multiPicker.findChild<QListWidget *>();
        CHECK(roomList&&roomList->count()==3);
        auto addRoom=[&](const QString &url){
            for(auto *button:multiPicker.findChildren<QPushButton *>()){
                if(button->text()!="Add")continue;
                button->click();host.processEvents();
                for(auto *popup:multiPicker.findChildren<QWidget *>()){
                    if(popup->windowTitle()!="Add Channel"||!popup->isVisible())continue;
                    auto *entry=popup->findChild<QLineEdit *>();
                    auto *box=popup->findChild<QDialogButtonBox *>();
                    if(!entry||!box)return false;
                    entry->setText(url);box->button(QDialogButtonBox::Ok)->click();
                    host.processEvents();return true;
                }
            }
            return false;
        };
        CHECK(addRoom("https://youtu.be/AbcdEF12_34"));
        CHECK(roomList->count()==3&&roomList->currentRow()==0);
        CHECK(addRoom("https://www.tiktok.com/@new.fixture/live"));
        CHECK(roomList->count()==4&&roomList->currentItem()->text().contains("new.fixture"));
        delete roomList->takeItem(roomList->currentRow());
        CHECK(roomList->count()==3);

        auto *room=roomList->takeItem(1);roomList->insertItem(0,room);
        multiPicker.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        auto reordered=std::dynamic_pointer_cast<MultiChannel>(multiPicker.getSelectedChannel().get());
        CHECK(reordered&&reordered->activeChannel()->channel==mixed->channels()[1].channel);
        multiPicker.setSelectedChannel(IndirectChannel(mixed));
        multiPicker.show();host.processEvents();
        roomList->clear();
        multiPicker.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        CHECK(!multiPicker.hasSeletedChannel());
        multiPicker.close();reordered.reset();
        mixed->setActiveChannelIndex(0);

        CHECK(mixed->findMessageByID(u"yt1")->platform==MessagePlatform::YouTube);
        CHECK(platformMatches(MessagePlatform::YouTube,MultiChannel::Platform::YouTube));
        CHECK(!platformMatches(MessagePlatform::YouTube,MultiChannel::Platform::Twitch));
        const auto publicTT=std::dynamic_pointer_cast<PublicLiveChannel>(mixed->channels()[1].channel);
        CHECK(publicTT);
        const auto packet=QJsonDocument::fromJson(R"({"type":"message","platform":"tiktok","channelName":"abcdef12_34","origin":"live","timestamp":1001,"message":{"id":"yt1","user":{"platform":"tiktok","id":"UCviewer","username":"viewer"},"text":"TikTok same ID"}})").object();
        publicTT->receiveEvent(packet);
        const auto ttRow=publicTT->findMessageByID(u"yt1"),ytRow=yt->findMessageByID(u"yt1");
        CHECK(ttRow&&ytRow&&ttRow!=ytRow&&ttRow->platform==MessagePlatform::TikTok);
        auto mixedRows=mixed->getMessageSnapshot();
        CHECK(std::ranges::find(mixedRows,ttRow)!=mixedRows.end());
        CHECK(std::ranges::find(mixedRows,ytRow)!=mixedRows.end());
        publicTT->receiveEvent(QJsonDocument::fromJson(R"({"type":"message-delete","platform":"tiktok","channelName":"abcdef12_34","origin":"live","data":{"messageId":"yt1"}})").object());
        CHECK(ttRow->flags.has(MessageFlag::Disabled)&&!ytRow->flags.has(MessageFlag::Disabled));

        split->setChannel(IndirectChannel(mixed));host.processEvents();
        CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
        mixed->setActiveChannelIndex(1);host.processEvents();
        CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
        mixed->setActiveChannelIndex(2);host.processEvents();
        CHECK(statusBanner->isHidden());
        CHECK(!split->getInput().findChild<QTextEdit *>()->isReadOnly());
        auto *mixedEdit=split->getInput().findChild<QTextEdit *>();
        CHECK(!mixedEdit->placeholderText().isEmpty());
        // The actual composer preview must expand macros against the send
        // target, not the synthetic combined channel name.
        auto *commands=getApp()->getCommands();
        const auto commandIndex=commands->items.append(Command("/roomfixture","{channel.name}"));
        settings.showMessageLength=true;
        mixedEdit->setPlainText("/roomfixture");
        auto hasLength=[&](QString value){
            for(auto *label:split->getInput().findChildren<QLabel *>())
                if(label->text()==value)return true;
            return false;
        };
        CHECK(hasLength(QString::number(mixed->channels()[2].channel->getName().size())));
        mixed->setActiveChannelIndex(0);host.processEvents();
        CHECK(hasLength(QString::number(yt->getName().size())));
        mixed->setActiveChannelIndex(2);host.processEvents();
        CHECK(hasLength(QString::number(mixed->channels()[2].channel->getName().size())));
        const auto oldOverflow=settings.messageOverflow.getEnum();
        settings.messageOverflow=MessageOverflow::Prevent;
        mixed->setActiveChannelIndex(0);
        const QString longDraft(501,'x');
        mixedEdit->setPlainText(longDraft);
        mixed->setActiveChannelIndex(2);host.processEvents();
        CHECK(mixedEdit->toPlainText()==longDraft);
        settings.messageOverflow=oldOverflow;
        mixedEdit->clear();
        settings.showMessageLength=false;
        commands->items.removeAt(commandIndex);
        const Command identity("/identity","{my.name;anonymous}:{my.id;anonymous}");
        CHECK(commands->execCustomCommand({"/identity"},identity,true,yt)=="anonymous:anonymous");
        CHECK(commands->execCustomCommand({"/identity"},identity,true,publicTT)=="anonymous:anonymous");
        auto anonymousKick=std::make_shared<Channel>("kickfixture",Channel::Type::Kick);
        CHECK(commands->execCustomCommand({"/identity"},identity,true,anonymousKick)=="anonymous:anonymous");

        settings.showTextInputPlaceholder=false;
        CHECK(mixedEdit->placeholderText().isEmpty());
        mixed->setActiveChannelIndex(0);host.processEvents();
        CHECK(statusBanner->isHidden()&&publicStatus->toolTip().contains("YouTube"));
        CHECK(mixedEdit->placeholderText().contains("read-only"));
        settings.showTextInputPlaceholder=true;
        CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
        SplitDescriptor mixedDesc;mixedDesc.setChannel(IndirectChannel(mixed));
        auto restored=std::dynamic_pointer_cast<MultiChannel>(SplitDescriptor::loadFromJSON(mixedDesc.toJson()).decodeChannel().get());
        CHECK(restored&&restored->channels().size()==3&&restored->channels()[0].channel==yt);
        CHECK(restored->channels()[1].channel==mixed->channels()[1].channel);
        CHECK(restored->channels()[0].channel!=restored->channels()[1].channel);
        // Exercise a failed connection followed by a successful user retry,
        // using only the disposable host's configuration and fixture process.
        CHECK(ytConfig.open(QIODevice::WriteOnly|QIODevice::Truncate));
        ytConfig.write(R"({"transport":"pipe","node":"/nonexistent-node","entry":"/nonexistent-helper"})");
        ytConfig.close();
        auto publicYT=std::dynamic_pointer_cast<PublicLiveChannel>(yt);
        CHECK(publicYT);
        publicYT->reconnect();
        CHECK(!statusBanner->isHidden()&&statusLabel->text().contains("Connection failed")&&!retry->isHidden());
        dock->setFloating(true);
        for(int width:{180,240,340}){
            dock->resize(width,320);host.processEvents();
            CHECK(header->width()>0);
            CHECK(header->rect().contains(publicStatus->geometry()));
            CHECK(statusBanner->rect().contains(retry->geometry()));
            CHECK(split->getInput().findChild<QTextEdit *>()->width()>0);
            std::cout<<"Requested narrow dock width "<<width<<", actual split width "<<split->width()<<std::endl;
        }
        dock->setFloating(false);host.processEvents();

        CHECK(!statusLabel->toolTip().isEmpty());
        auto *failureDetail=statusBanner->findChild<QLabel *>("publicChatFailureDetail");
        CHECK(failureDetail&&!failureDetail->isHidden()&&!failureDetail->text().isEmpty());
        CHECK(ytConfig.open(QIODevice::WriteOnly|QIODevice::Truncate));
        ytConfig.write(QJsonDocument(QJsonObject{{"transport","pipe"},{"node","/bin/sh"},{"entry",ytScript}}).toJson());ytConfig.close();
        retry->click();
        for(int i=0;i<100&&!yt->isLive();++i){
            QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
        }
        CHECK(yt->isLive()&&statusBanner->isHidden()&&publicStatus->toolTip().contains("Connected")&&retry->isHidden()&&failureDetail->isHidden());
        std::cout<<"Public provider banner failure, reconnect and source switching passed"<<std::endl;

        split->setChannel(IndirectChannel(channel));host.processEvents();
        restored.reset();mixed.reset();
        std::cout<<"Combined public and Twitch channels, platform identity and send target isolation passed"<<std::endl;
        // Feed the native channel real rich-message metadata while the dock
        // is showing a different channel; no fixture asset download needed.
        auto rich=QJsonDocument::fromJson(R"JSON({"type":"message","platform":"youtube","channelName":"AbcdEF12_34","origin":"live","message":{"id":"rich","user":{"platform":"youtube","id":"UCviewer","username":"viewer","badges":[{"label":"Moderator","role":"authority"},{"label":"Member","role":"subscription","imageUrl":"https://yt3.ggpht.com/member=s32"}]},"text":"Hi :wave:!","fragments":[{"text":"Hi "},{"text":":wave:","imageUrl":"https://yt3.ggpht.com/emote=s32"},{"text":"!"}]}})JSON").object();
        publicYT->receiveEvent(rich);
        const auto decorated=yt->findMessageByID(u"rich");
        CHECK(decorated&&decorated->messageText=="Hi :wave:!");
        int emotes=0,badges=0,roles=0;
        for(const auto &element:decorated->elements){
            if(auto *emoji=dynamic_cast<EmoteElement *>(element.get())){
                CHECK(emoji->getEmote()->getCopyString()==":wave:");++emotes;
            }
            if(dynamic_cast<BadgeElement *>(element.get()))++badges;
            if(element->getFlags().has(MessageElementFlag::BadgeChannelAuthority))++roles;
        }
        CHECK(emotes==1&&badges==1&&roles==1);
        // A non-provider URL falls back to the original text, not a request.
        auto msg=rich["message"].toObject();msg["id"]="blocked-art";
        auto pieces=msg["fragments"].toArray();
        auto emoji=pieces[1].toObject();emoji["imageUrl"]="https://yt3.ggpht.com.evil.invalid/emoji";pieces[1]=emoji;
        msg["fragments"]=pieces;rich["message"]=msg;publicYT->receiveEvent(rich);
        const auto blocked=yt->findMessageByID(u"blocked-art");
        CHECK(blocked&&blocked->messageText=="Hi :wave:!");
        CHECK(std::ranges::none_of(blocked->elements,[](const auto &e){return dynamic_cast<EmoteElement *>(e.get())!=nullptr;}));
        std::cout<<"Public provider native badge and emote elements passed"<<std::endl;
        PublicLiveChannel::shutdownAll();CHECK(QFileInfo::exists(ytScript+".closed"));
        yt.reset();
        std::cout<<"YouTube native child pipe, paid messages, read-only input and persistence passed"<<std::endl;
        // Optional explicit public-provider probe, never part of offline CI.
        const auto nativeRoom=qEnvironmentVariable("CHATTERINO_TEST_NATIVE_TIKTOK_ROOM");
        if(!nativeRoom.isEmpty()){
            CHECK(QFile::remove(runtime)); // No helper configuration: native is the default.
            auto live=PublicLiveChannel::getOrCreate(nativeRoom,Channel::Type::TikTok);
            CHECK(live->getType()==Channel::Type::TikTok);
            split->setChannel(IndirectChannel(live));
            bool connected=false,received=false;
            for(int i=0;i<600&&!received;i++){
                QEventLoop loop;QTimer::singleShot(100,&loop,&QEventLoop::quit);loop.exec();
                connected=connected||live->isLive();
                for(const auto &message:live->getMessageSnapshot()){
                    if(!message->id.isEmpty()&&!message->flags.has(MessageFlag::System)){received=true;break;}
                }
                if(connected&&!live->isLive())break;
            }
            std::cout<<"Native TikTok real provider: connected="<<connected<<" liveRow="<<received<<std::endl;
            CHECK(connected);
            if(qEnvironmentVariableIsSet("CHATTERINO_TEST_REQUIRE_TIKTOK_CHAT"))CHECK(received);
            split->setChannel(IndirectChannel(channel));host.processEvents();
            PublicLiveChannel::shutdownAll();CHECK(!live->isLive());live.reset();
            std::cout<<"Native TikTok real provider teardown passed"<<std::endl;
        }
        const auto nativeYT=qEnvironmentVariable("CHATTERINO_TEST_NATIVE_YOUTUBE_ROOM");
        if(!nativeYT.isEmpty()){
            CHECK(QFile::remove(QDir(paths.settingsDirectory).filePath("youtube-runtime.json")));
            auto live=PublicLiveChannel::getOrCreate(nativeYT,Channel::Type::YouTube);
            split->setChannel(IndirectChannel(live));
            bool received=false, artworkLoaded=false, artworkObserved=false;
            const bool probeArtwork=qEnvironmentVariableIsSet("CHATTERINO_TEST_NATIVE_YOUTUBE_ARTWORK");
            for(int i=0;i<600&&(!received||(probeArtwork&&!artworkLoaded));i++){
                QEventLoop loop;QTimer::singleShot(100,&loop,&QEventLoop::quit);loop.exec();
                for(const auto &message:live->getMessageSnapshot()){
                    if(message->id.isEmpty()||message->flags.has(MessageFlag::System))continue;
                    received=true;
                    if(!probeArtwork)break;
                    for(const auto &element:message->elements){
                        EmotePtr asset;
                        if(auto *emote=dynamic_cast<EmoteElement *>(element.get()))asset=emote->getEmote();
                        else if(auto *badge=dynamic_cast<BadgeElement *>(element.get()))asset=badge->getEmote();
                        if(!asset)continue;
                        artworkObserved=true;
                        const auto pixmap=asset->images.getImage1()->pixmapOrLoad();
                        if(pixmap&&!pixmap->isNull())artworkLoaded=true;
                    }
                }
            }
            if(probeArtwork)std::cout<<"Native YouTube artwork observed="<<artworkObserved<<" decoded="<<artworkLoaded<<std::endl;
            CHECK(received&&live->isLive());
            CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
            split->setChannel(IndirectChannel(channel));host.processEvents();
            PublicLiveChannel::shutdownAll();CHECK(!live->isLive());live.reset();
            std::cout<<"Native YouTube public provider delivered a new chat row and shut down"<<std::endl;
        }
        const auto liveRoom=qEnvironmentVariable("CHATTERINO_TEST_YOUTUBE_ROOM");
        if(!liveRoom.isEmpty()){
            QFile liveConfig(QDir(paths.settingsDirectory).filePath("youtube-runtime.json"));
            CHECK(liveConfig.open(QIODevice::WriteOnly|QIODevice::Truncate));
            liveConfig.write(QJsonDocument(QJsonObject{{"transport","pipe"},{"node",qEnvironmentVariable("CHATTERINO_TEST_NODE")},{"entry",qEnvironmentVariable("CHATTERINO_TEST_YOUTUBE_ENTRY")}}).toJson());liveConfig.close();
            auto live=PublicLiveChannel::getOrCreate(liveRoom,Channel::Type::YouTube);
            CHECK(live->getType()==Channel::Type::YouTube);
            split->setChannel(IndirectChannel(live));
            bool received=false;
            for(int i=0;i<300&&!received;i++){
                QEventLoop loop;QTimer::singleShot(100,&loop,&QEventLoop::quit);loop.exec();
                for(const auto &message:live->getMessageSnapshot())if(!message->id.isEmpty()&&!message->flags.has(MessageFlag::System)){received=true;break;}
            }
            CHECK(received);
            CHECK(split->getInput().findChild<QTextEdit *>()->isReadOnly());
            split->setChannel(IndirectChannel(channel));host.processEvents();
            PublicLiveChannel::shutdownAll();live.reset();
            std::cout<<"Live YouTube provider to native dock received a chat row"<<std::endl;
        }


    }
#endif

    CHECK(!QFileInfo::exists(QDir(paths.crashdumpDirectory).filePath("chatterino-recovery.json")));
    auto *header = split->findChild<SplitHeader *>();
    CHECK(header);
    QAction *studioAction = nullptr;
    for (auto *button : header->findChildren<Button *>())
    {
        if (!dynamic_cast<DrawnButton *>(button))
            continue;
        QMetaObject::invokeMethod(button, "leftMousePress", Qt::DirectConnection);
        if (auto *menu = button->menu())
        {
            for (auto *action : menu->actions())
            {
                CHECK(!action->text().contains("Popup overlay"));
                CHECK(!action->text().contains("Desktop chat overlay"));
                if (action->text() == "Open Overlay Kit Studio")
                    studioAction = action;
            }
        }
        if (studioAction)
            break;
    }
    CHECK(studioAction);
    CapturedUrl captured;
    QDesktopServices::setUrlHandler("https", &captured, "capture");
    studioAction->trigger();
    QDesktopServices::unsetUrlHandler("https");
    CHECK(captured.opened == QUrl("https://myrqyry.github.io/overlay-kit/"));

    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    AnimationTimerProbe timerProbe;
    host.installEventFilter(&timerProbe);
    wait(140);
    const auto baselineTimers = timerProbe.receivers;
    timerProbe.receivers.clear();
    DrawnButton idleButton(DrawnButton::Symbol::Plus, {}, nullptr);
    wait(140);
    const bool idle = (timerProbe.receivers - baselineTimers).isEmpty();
    timerProbe.receivers.clear();
    QEnterEvent enter(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
    QCoreApplication::sendEvent(&idleButton, &enter);
    wait(120);
    const bool animates = !(timerProbe.receivers - baselineTimers).isEmpty();
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(&idleButton, &leave);
    wait(160);
    timerProbe.receivers.clear();
    wait(100);
    const bool settles = (timerProbe.receivers - baselineTimers).isEmpty();
    host.removeEventFilter(&timerProbe);
    const bool lowBits = kFormatNumbers(100) == "100" && kFormatNumbers(1000) == "1K";
    const bool fallback = app.getCommands()->execCustomCommand(
        {"/cmd", "one"}, Command("/cmd", "{1} and {2;two}"), true, channel) == "one and two";
    std::cout << "Upstream regression idle=" << idle << " animates=" << animates
              << " settles=" << settles << " lowBits=" << lowBits
              << " numericFallback=" << fallback << std::endl;
    CHECK(idle && animates && settles && lowBits && fallback);

    {
        BaseWindow popup(BaseWindow::DisableLayoutSave, nullptr);
        popup.resize(340, 210);
        popup.move(60, 70);
        popup.show();
        host.processEvents();
        const QRect restored = popup.geometry();
        popup.showMaximized();
        host.processEvents();
        CHECK(popup.getBounds() == restored);
        popup.showNormal();
        host.processEvents();
        CHECK(popup.getBounds() == popup.geometry());
    }
    CHECK(window->getBounds() == window->geometry());
    {
        SplitDescriptor descriptor;
        descriptor.setChannel(IndirectChannel(channel));
        CHECK(descriptor.channelName_ == channel->getName());
        descriptor.kickChannelID = 123;
        descriptor.mcIndex = 4;
        descriptor.children.push_back({"kick", "stale"});
        descriptor.setChannel(IndirectChannel(Channel::getEmpty()));
        CHECK(descriptor.channelName_.isEmpty() && descriptor.children.empty());
        CHECK(descriptor.kickChannelID == 0 && descriptor.mcIndex == 0);
    }
    QDesktopServices::setUrlHandler("https", &captured, "capture");
    settings.openLinksIncognito = true;
    settings.openStreamsIncognito = false;
    openStreamUrl("https://kick.com/example");
    CHECK(captured.opened == QUrl("https://kick.com/example"));
    settings.openLinksIncognito = false;
    settings.openStreamsIncognito = true;
    openStreamUrl("https://www.twitch.tv/example");
    CHECK(captured.opened == QUrl("https://www.twitch.tv/example"));
    QDesktopServices::unsetUrlHandler("https");
    CHECK(QSvgRenderer(QStringLiteral(":/chatterino7/buttons/streamerModeEnabledDark.svg")).isValid());
    CHECK(QSvgRenderer(QStringLiteral(":/chatterino7/buttons/streamerModeEnabledLight.svg")).isValid());
    app.getWindows()->queueSave();
    CHECK(DebugCount::getDebugText().contains("WindowLayoutSaveQueued:"));
#ifndef Q_OS_WIN
    {
        // An actual child process exits with a failure after successful launch.
        QTemporaryDir fixture;
        CHECK(fixture.isValid());
        QFile executable(fixture.filePath("streamlink"));
        CHECK(executable.open(QIODevice::WriteOnly));
        CHECK(executable.write("#!/bin/sh\nprintf 'streamlink fixture error\\n' >&2\nexit 7\n") > 0);
        executable.close();
        CHECK(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        const auto custom = settings.streamlinkUseCustomPath.getValue();
        const auto path = settings.streamlinkPath.getValue();
        settings.streamlinkUseCustomPath = true;
        settings.streamlinkPath = fixture.path();
        openStreamlink("https://example.invalid/fixture", "best");
        QEventLoop wait;
        QTimer::singleShot(900, &wait, &QEventLoop::quit);
        wait.exec();
        QMessageBox *error = nullptr;
        for (auto *box : window->findChildren<QMessageBox *>())
            if (box->windowTitle() == "Streamlink error") error = box;
        settings.streamlinkUseCustomPath = custom;
        settings.streamlinkPath = path;
        CHECK(error);
        CHECK(error->detailedText().contains("streamlink fixture error"));
        error->close();
        host.processEvents();
    }
#endif


    auto &notebook = window->getNotebook();
    auto *offline = notebook.addPage(false);
    CHECK(offline && offline->getTab());
    // A tab already on screen must follow a changed shortcut.
    QAction *closeTabAction = nullptr;
    for (auto *menu : offline->getTab()->findChildren<QMenu *>())
        for (auto *action : menu->actions())
            if (action->text() == "Close Tab")
                closeTabAction = action;
    CHECK(closeTabAction);
    auto originalClose = app.getHotkeys()->getHotkeyByName("remove tab");
    CHECK(originalClose);
    app.getHotkeys()->replaceHotkey("remove tab", std::make_shared<Hotkey>(
        HotkeyCategory::Window, QKeySequence("Ctrl+Alt+F8"), "removeTab",
        std::vector<QString>{}, "remove tab"));
    app.getHotkeys()->onItemsUpdated.invoke();
    const bool tabShortcutUpdated = closeTabAction->shortcut() == QKeySequence("Ctrl+Alt+F8");
    app.getHotkeys()->replaceHotkey("remove tab", originalClose);
    app.getHotkeys()->onItemsUpdated.invoke();
    CHECK(tabShortcutUpdated);
    settings.tabVisibility = NotebookTabVisibility::LiveOnly;
    notebook.refresh();
    CHECK(!offline->getTab()->isVisible());
    offline->getTab()->setAlwaysShow(true);
    notebook.refresh();
    CHECK(offline->getTab()->isVisible());
    QJsonObject savedTab;
    WindowManager::encodeTab(offline, false, savedTab);
    CHECK(TabDescriptor::loadFromJSON(savedTab).alwaysShow_);
    CHECK(!TabDescriptor::loadFromJSON({}).alwaysShow_);
    offline->getTab()->setAlwaysShow(false);
    notebook.refresh();
    CHECK(!offline->getTab()->isVisible());
    settings.tabVisibility = NotebookTabVisibility::AllTabs;
    notebook.refresh();

    auto &input = split->getInput();
    auto reply = std::make_shared<Message>();
    reply->displayName = "viewer";
    input.setReply(reply, channel);
    input.insertText("keep my draft");
    CHECK(input.getInputText() == "@viewer keep my draft");
    auto *edit = input.findChild<QTextEdit *>();
    CHECK(edit);
    // The preference only hides ordinary send hints, never access warnings.
    settings.showTextInputPlaceholder=false;
    CHECK(input.getInputText()=="@viewer keep my draft");
    CHECK(edit->placeholderText().isEmpty()); // Misc channel has no send hint.
    settings.showTextInputPlaceholder=true;
    {
        Message m;
        m.loginName="Viewer";m.channelName="room";m.id="1";
        m.twitchBadges={{"moderator","1"},{"subscriber","12"},{"vip","1"}};
        CHECK(observedChatRoles(m,"viewer","room")=="Moderator · VIP · Subscriber");
        CHECK(!observedChatRoles(m,"other","room").has_value());
        CHECK(!observedChatRoles(m,"viewer","another").has_value());
        m.flags.set(MessageFlag::SharedMessage);
        CHECK(!observedChatRoles(m,"viewer","room").has_value());
        m.receivingRoomBadges=std::vector<TwitchBadge>{{"founder","0"}};
        CHECK(observedChatRoles(m,"viewer","room")=="Founder");
        m.flags.set(MessageFlag::ModerationAction);
        CHECK(!observedChatRoles(m,"viewer","room").has_value());
        m.flags = {};
        m.platform=MessagePlatform::YouTube;
        CHECK(!observedChatRoles(m,"viewer","room").has_value());
    }
    mainWindow.activateWindow();
    edit->setFocus();
    host.processEvents();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(edit, &escape);
    CHECK(input.getInputText() == "keep my draft");
    input.setInputText({});
    reply.reset();

    // Actual dock-local shortcuts navigate eligible messages without sending.
    {
        auto replyChannel = std::make_shared<TwitchChannel>("reply_navigation_fixture");
        split->setChannel(IndirectChannel(replyChannel));
        settings.showTextInputPlaceholder=false;
        CHECK(edit->placeholderText().contains("Log in"));
        settings.showTextInputPlaceholder=true;

        auto makeMessage = [](QString id, QString name, bool system) {
            auto msg = std::make_shared<Message>();
            msg->id = id;
            msg->loginName = name;
            msg->displayName = name;
            msg->channelName = "reply_navigation_fixture";
            msg->timestamp = QDateTime::currentDateTime();
            if (system)
                msg->flags.set(MessageFlag::System);
            msg->elements.emplace_back(std::make_unique<TextElement>(
                name, MessageElementFlag::Text));
            return msg;
        };
        replyChannel->addMessage(makeMessage("older", "older", false), MessageContext::Repost);
        replyChannel->addMessage(makeMessage("system", "system", true), MessageContext::Repost);
        replyChannel->addMessage(makeMessage("newer", "newer", false), MessageContext::Repost);
        host.processEvents();
        auto activate = [&](const QKeySequence &key) {
            for (auto *shortcut : split->findChildren<QShortcut *>())
                if (shortcut->key() == key) {
                    QMetaObject::invokeMethod(shortcut, "activated", Qt::DirectConnection);
                    return true;
                }
            return false;
        };
        input.setInputText("draft");
        CHECK(activate(QKeySequence("Ctrl+Up")));
        CHECK(input.getInputText().trimmed() == "@newer draft");
        CHECK(activate(QKeySequence("Ctrl+Up")));
        CHECK(input.getInputText().trimmed() == "@older draft");
        CHECK(activate(QKeySequence("Ctrl+Down")));
        CHECK(input.getInputText().trimmed() == "@newer draft");
        CHECK(activate(QKeySequence("Ctrl+Down")));
        CHECK(input.getInputText().trimmed() == "draft");
        input.setInputText({});
        split->setChannel(IndirectChannel(channel));
    }

    {
        // Isolated real scrollbar: the live ChannelView can recalculate its
        // bounds during grab(), so use a fixed message range for this paint test.
        Scrollbar markerBar(100, nullptr);
        settings.lastMessageColor = "#ff17dd";
        markerBar.setMinimum(0);
        markerBar.setMaximum(10);
        markerBar.resize(16, 100);
        markerBar.setLastMessageMarker(5);
        auto image = markerBar.grab().toImage();
        const auto center = image.pixelColor(image.width()/2, image.height()/2);
        std::cout << "Last-read marker center=" << center.name().toStdString()
                  << " size=" << image.width() << "x" << image.height() << std::endl;
        CHECK(center == QColor("#ff17dd"));
        markerBar.setLastMessageMarker(std::nullopt);
        image = markerBar.grab().toImage();
        CHECK(image.pixelColor(image.width()/2, image.height()/2) != QColor("#ff17dd"));
    }

    {
        auto twitch=std::make_shared<TwitchChannel>("executor-fixture");
        auto anon=std::make_shared<TwitchAccount>("justinfan64537", "", "", "");
        const CommandContext explicitContext{
            .words={"/block","example"}, .channel=twitch,
            .twitchChannel=twitch.get(), .kickChannel=nullptr, .executor=anon};
        CHECK(explicitContext.executor==anon);
        CHECK(anon->isAnon());
        commands::blockUser(explicitContext);
        CHECK(twitch->getLastMessage()->messageText.contains("logged in"));
        std::cout<<"Explicit anonymous command executor rejected without provider action"<<std::endl;
    }
    const auto beforeCommands = channel->getMessageSnapshot().size();
    const auto logPath = config.filePath("must-not-create.log");
    const CommandContext command{{"/debug-enable-logfile", logPath}, channel, nullptr, nullptr};
    commands::enableLogfile(command);
    commands::disableLogfile(command);
    commands::relaunchWithLogfile({{"/debug-relaunch-with-logfile"}, channel, nullptr, nullptr});
    commands::setLoggingRules({{"/c2-set-logging-rules", "*.debug=true"}, channel, nullptr, nullptr});
    CHECK(!QFileInfo::exists(logPath));
    CHECK(channel->getMessageSnapshot().size() == beforeCommands + 4);
    QCoreApplication::processEvents();
    CHECK(!split->getChannelView().getMessagesSnapshot().empty());
    CHECK(!split->grab().isNull());
    CHECK(host.applicationName() == "OBS test host");
    CHECK(host.palette() == originalPalette && host.style() == originalStyle);
    const QString css = "QPushButton { background: #116633; border: 1px solid #116633; border-radius: 8px; } QTabBar::tab { background: #333399; border: 1px solid #333399; border-radius: 6px; } QTabBar::tab:selected { background: #7744bb; } QLineEdit { background: #225588; border: 1px solid #225588; border-radius: 7px; }";
    host.setStyleSheet(css);
    theme->update();
    host.processEvents();
    auto hasColor = [](const QImage &image, QColor color) {
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x,y) == color) return true;
        return false;
    };
    CHECK(hasColor(page->getTab()->grab().toImage(), QColor("#7744bb")));
    CHECK(page->getTab()->height() <= 24);
    for (auto *button : window->getNotebook().findChildren<SvgButton *>(QString(),Qt::FindDirectChildrenOnly))
        if (button->isVisible()) CHECK(button->height() <= 24);
    CHECK(QSvgRenderer(QStringLiteral(":/chatterino7/mingcute/settings-3.svg")).isValid());
    HostSettingsPage::factory = [] {
        auto *page = new HostSettingsPage;
        page->setObjectName("obsIntegrationPage");
        return page;
    };
    auto buttons = window->getNotebook().findChildren<SvgButton *>(QString(), Qt::FindDirectChildrenOnly);
    CHECK(buttons.size() == 3);
    SvgButton *settingsButton = nullptr;
    for (auto *button : buttons)
        if (button->source().dark.endsWith("/settings-darkMode.svg")) settingsButton = button;
    CHECK(settingsButton);
    CHECK(QMetaObject::invokeMethod(settingsButton, "leftClicked", Qt::DirectConnection));
    QEventLoop openLoop;
    QTimer::singleShot(120, &openLoop, &QEventLoop::quit);
    openLoop.exec();
    host.processEvents();
    auto *dialog = window->findChild<SettingsDialog *>("SettingsDialog");
    CHECK(dialog);
    CHECK(dialog->windowTitle() == "Chatterino12 Settings");
    CHECK(dialog->findChild<QWidget *>("obsIntegrationPage"));
    CHECK(!dialog->findChild<QWidget *>("tabWidget")->isVisible());
    auto *full = dialog->findChild<QPushButton *>("fullChatterinoSettings");
    CHECK(full && full->isVisible());
    full->click();
    host.processEvents();
    CHECK(dialog->findChild<QWidget *>("tabWidget")->isVisible());

    CHECK(dialog->width() <= 800 && dialog->height() <= 540);
    for (auto *tab : dialog->findChildren<SettingsDialogTab *>())
        CHECK(tab->height() <= 24);
    // Check actual constructed controls, not just a list of setting names.
    auto settingsText = [&] {
        QStringList result;
        for (auto *label : dialog->findChildren<QLabel *>())
            result << label->text();
        for (auto *box : dialog->findChildren<QCheckBox *>())
            result << box->text();
        for (auto *button : dialog->findChildren<QPushButton *>())
            result << button->text();
        return result.join('\n');
    };
    const auto labels = settingsText();
    CHECK(!labels.contains("Receive beta updates"));
    CHECK(!labels.contains("Browser Integration"));
    CHECK(!labels.contains("Restart on crash"));
    CHECK(!labels.contains("Show preferences button"));
    CHECK(labels.contains("Chat popup windows always on top"));
    CHECK(!labels.contains("Desktop chat overlay"));
    CHECK(!labels.contains("Shadow offset x"));
    CHECK(labels.contains("Open Overlay Kit Studio"));
    CHECK(!app.getHotkeys()->getDisplaySequence(HotkeyCategory::Split, "popupOverlay").count());
    CHECK(!app.getHotkeys()->getDisplaySequence(HotkeyCategory::Split, "toggleOverlayInertia").count());
    CHECK(labels.contains("OBS is streaming or recording"));
    CHECK(labels.contains("Follow OBS theme") ||
          theme->themeName.getValue() == "Host");
    auto *search = dialog->findChild<QLineEdit *>();
    CHECK(search);
    search->setText("Browser Integration");
    host.processEvents();
    CHECK(!settingsText().contains("Browser Integration"));
    search->clear();
    CHECK(!app.getHotkeys()
               ->getDisplaySequence(HotkeyCategory::Window, "quit")
               .count());
    dialog->close();
    HostSettingsPage::factory = {};
    {
        SelectChannelDialog picker(window);
        picker.show();
        host.processEvents();
        auto buttons = picker.findChildren<QRadioButton *>();
        bool foundNormal = false;
        for (auto *button : buttons)
        {
            if (button->text() == "Watching")
                CHECK(!button->isVisible());
            if (button->text() == "Mentions")
                foundNormal = true;
        }
        CHECK(foundNormal);
        bool foundKickDescription = false;
        for (auto *label : picker.findChildren<QLabel *>())
        {
            if (label->text().contains("Join a Kick channel"))
            {
                foundKickDescription = true;
                CHECK(!label->text().contains("experimental", Qt::CaseInsensitive));
                CHECK(!label->text().contains("SevenTV/chatterino7/issues"));
            }
        }
        CHECK(foundKickDescription);

        picker.setSelectedChannel(app.getTwitch()->getWatchingChannel());
        CHECK(picker.getSelectedChannel().getType() !=
              Channel::Type::TwitchWatching);
        picker.hide();
    }
    settings.notificationToast = true;
    CHECK(!Toasts::isEnabled());

    CHECK(hasColor(split->getInput().grab().toImage(), QColor("#225588")));
    CHECK(host.styleSheet() == css);
    theme->themeName = "Dark";
    host.processEvents();
    CHECK(!hasColor(page->getTab()->grab().toImage(), QColor("#7744bb")));
    theme->themeName = "Host";
    host.processEvents();
    CHECK(hasColor(page->getTab()->grab().toImage(), QColor("#7744bb")));
    for (auto *shortcut : window->findChildren<QShortcut *>())
        CHECK(shortcut->context() != Qt::ApplicationShortcut &&
              shortcut->context() != Qt::WindowShortcut);
    window->setTopMost(true);
    CHECK(!window->isWindow() && !window->isTopMost());
    dock->close();
    CHECK(mainWindow.isVisible() && !window->isVisible());
    dock->show();
    CHECK(window->isVisible());
    window->close();
    CHECK(mainWindow.isVisible());
    window->show();
    int ticks = 0;
    QTimer::singleShot(50, &host, [&] { ++ticks; host.exit(0); });
    host.exec();
    CHECK(ticks == 1);
    channel.reset();
    auto delayedMarker = std::make_shared<int>(1);
    std::weak_ptr<int> delayedWeak = delayedMarker;
    AsyncRuntime::schedule(std::chrono::seconds(30), [delayedMarker] {});
    delayedMarker.reset();
#ifndef Q_OS_WIN
    QTemporaryDir streamFixture;
    CHECK(streamFixture.isValid());
    QFile streamExecutable(streamFixture.filePath("streamlink"));
    CHECK(streamExecutable.open(QIODevice::WriteOnly));
    CHECK(streamExecutable.write("#!/bin/sh\nexec sleep 30\n") > 0);
    streamExecutable.close();
    CHECK(streamExecutable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    settings.streamlinkUseCustomPath = true;
    settings.streamlinkPath = streamFixture.path();
    openStreamlink("https://example.invalid/fixture", "best");
    QPointer<QProcess> activeStream = window->findChild<QProcess *>("ChatterinoStreamlink");
    CHECK(activeStream && activeStream->waitForStarted(2000));
#endif
    app.aboutToQuit();
#ifndef Q_OS_WIN
    CHECK(activeStream.isNull());
#endif
    CHECK(delayedWeak.expired());
    CHECK(guard.isNull());
    settings.requestSave();
    settings.disableSave();
    app.stop();
    NetworkManager::deinit();
    CHECK(mainWindow.isVisible());
    QTimer::singleShot(250, &host, [&] { ++ticks; host.exit(0); });
    host.exec();
    CHECK(ticks == 2);
    std::cout << "Embedded real window and host lifecycle checks passed\n";
    return 0;
}

#include "EmbeddedWindowTest.moc"
