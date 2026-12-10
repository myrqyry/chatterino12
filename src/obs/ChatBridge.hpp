// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatEvent.hpp"
#include "obs/SharedChat.hpp"
#include "widgets/settingspages/HostSettingsPage.hpp"
#include "widgets/Window.hpp"
#include "widgets/splits/Split.hpp"
#include "singletons/WindowManager.hpp"
#include "util/MultiChannel.hpp"
#include <QComboBox>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QDesktopServices>
#include <QMessageBox>
#include <QVBoxLayout>
#include "obs/NamePaint.hpp"
#include "providers/seventv/SeventvPaints.hpp"
#include "obs/TwitchRewards.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "providers/twitch/eventsub/Controller.hpp"
#include "obs/ChatEventStream.hpp"
#include "obs/synapse/audience_scope_v1.hpp"
#include <QDateTime>
#include "util/ChatEventObserver.hpp"
#include <obs-module.h>
#include "Application.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "providers/kick/KickChatServer.hpp"
#include "providers/kick/KickChannel.hpp"
#include "providers/twitch/TwitchChannel.hpp"
#include <QCheckBox>
#include <QElapsedTimer>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QComboBox>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSpinBox>
#include <QPushButton>
#include <QJsonDocument>
#include <QDir>
#include <algorithm>
#include <iterator>
#include <deque>
#include <mutex>

namespace chatterino::obschat {
inline constexpr auto EventSignal="chatterino7_chat_event_v1";
inline constexpr auto ActionSignal="chatterino7_chat_action_v1";
inline constexpr auto ResultSignal="chatterino7_chat_action_result_v1";

inline bool registerSignals(signal_handler_t *handler)
{
    return signal_handler_add(handler,"void chatterino7_chat_event_v1(int sequence, string type, string platform, string channel, string json)") &&
           signal_handler_add(handler,"void chatterino7_chat_action_v1(string request_id, string action, string platform, string channel, string text)") &&
           signal_handler_add(handler,"void chatterino7_chat_action_result_v1(string request_id, bool accepted, string reason)");
}

struct BridgeConfig {
    QSet<QString> channels;
    bool signals=false;
    bool stream=false;
    bool discovery=false;
    bool catalog=false;
    bool actions=false;
    bool send=false;
    QSet<QString> reconnectChannels,clearChannels,sendChannels;
    bool permissionsMigrated=false;
    QSet<QString> excludedBots,excludedPrefixes,sharedChatChannels;
    int port=5220;
    int holdbackSeconds=0;
    bool replay=false;
    bool rewardInput=false;
    QByteArray token;
    QList<NamedGrant> grants;
};

class ChatBridge final : public QObject
{
public:
    ChatBridge(QString path,signal_handler_t *handler)
        : path_(std::move(path)),handler_(handler)
    {
        load();
        {
            std::lock_guard lock(mutex_);
            active_=this;
        }
        if(handler_) signal_handler_connect(handler_,ActionSignal,&ChatBridge::onAction,nullptr);
        queueTimer_.setSingleShot(true);
        queueTimer_.setTimerType(Qt::PreciseTimer);
        connect(&queueTimer_,&QTimer::timeout,this,[this]{flushQueue();});
        holdbackClock_.start();
        holdbackTimer_.setSingleShot(true);
        holdbackTimer_.setTimerType(Qt::PreciseTimer);
        connect(&holdbackTimer_,&QTimer::timeout,this,[this]{releaseHeld();});
        connect(&providerTimer_,&QTimer::timeout,this,[this]{refreshProviderExports();});
        providerTimer_.setInterval(30000);
        providerRefreshTimer_.setSingleShot(true);
        connect(&providerRefreshTimer_,&QTimer::timeout,this,[this]{refreshProviderExports();});
        connect(&paintTimer_,&QTimer::timeout,this,[this]{refreshPublishedPaints();});
        paintTimer_.setInterval(1000);
        connect(&audienceTimer_,&QTimer::timeout,this,[this]{publishAudience();});
        audienceTimer_.setInterval(200);

        stream_.audienceAllowed=[this](const QString &scope){
            return config_.channels.contains(scope)&&!privacyPaused(scope);
        };
        stream_.subscribersChanged=[this]{updateDemand();};
        stream_.stateSnapshot=[this](const QString &scope){return snapshot(scope);};
        ChatEventObserver::setState([this](const Channel &ch){
            return stream_.listening()&&config_.channels.contains(channelKey(ch.getType()==Channel::Type::Kick?"kick":"twitch",ch.getName()))&&
                (ch.getType()==Channel::Type::Twitch||ch.getType()==Channel::Type::Kick);
        },[this](const Channel &ch,QJsonObject event){rememberState(ch,std::move(event));});
        ChatEventObserver::setRewardInputFilter([this](const Channel &ch){
            const auto scope=channelKey(ch.getType()==Channel::Type::Kick?"kick":"twitch",ch.getName());
            return config_.rewardInput&&activeScopes_.contains(scope)&&!privacyPaused(scope);
        });
        ChatEventObserver::setSharedChatFilter([this](const Channel &ch){
            const auto scope=channelKey("twitch",ch.getName());
            return ch.getType()==Channel::Type::Twitch&&config_.sharedChatChannels.contains(scope)&&activeScopes_.contains(scope)&&!privacyPaused(scope);
        });
        apply(config_);
        if(auto *app=tryGetApp())
        {
            auto &accounts=app->getAccounts()->twitch;
            accountSignals_.managedConnect(accounts.currentUserAboutToChange,
                [this](const auto &,const auto &){
                    rewardSubscription_.reset();
                    for(auto it=states_.begin();it!=states_.end();++it)
                        if(it.key().startsWith("twitch:"))clearStatePin(it.key(),it.value());
                });
            accountSignals_.managedConnect(accounts.currentUserChanged,[this]{
                QTimer::singleShot(0,this,[this]{refreshProviderExports();});
            });
        }
        HostSettingsPage::factory = [this]{ return createSettingsPage(); };
    }
    ~ChatBridge() override
    {
        audienceTimer_.stop();paintTimer_.stop();providerTimer_.stop();rewardSubscription_.reset();
        stream_.subscribersChanged={};stream_.stateSnapshot={};stream_.audienceAllowed={};
        ChatEventObserver::setState({},{});ChatEventObserver::setRewardInputFilter({});ChatEventObserver::setSharedChatFilter({});
        holdbackTimer_.stop();queueTimer_.stop();paintTimer_.stop();providerTimer_.stop();providerRefreshTimer_.stop();rewardSubscription_.reset();
        ChatEventObserver::set({});
        ChatEventObserver::setStructured({});
        if(handler_)signal_handler_disconnect(handler_,ActionSignal,&ChatBridge::onAction,nullptr);
        {
            std::lock_guard lock(mutex_);
            if(active_==this)active_=nullptr;
        }
        HostSettingsPage::factory = {};
        if(settingsPage_) {
            settingsPage_->commit = {}; settingsPage_->reload = {}; settingsPage_->discard = {};
            settingsPage_->addRoomToDraft = {};
            settingsPage_->setEnabled(false);
        }
        stream_.stop();
        if(privacyPanel_)delete privacyPanel_;
    }

    bool privacyPaused(const QString &scope={}) const
    {
        return globalPrivacyPause_||(!scope.isEmpty()&&pausedScopes_.contains(scope));
    }
    void setPrivacyPaused(const QString &scope,bool paused)
    {
        if(!scope.isEmpty()&&!config_.channels.contains(scope))return;
        if(scope.isEmpty())
        {
            if(globalPrivacyPause_==paused)return;
            globalPrivacyPause_=paused;
        }
        else
        {
            if(pausedScopes_.contains(scope)==paused)return;
            if(paused)pausedScopes_.insert(scope);
            else pausedScopes_.remove(scope);
        }
        // Invalidate old cursors even if no client is currently connected.
        // A pause is a discard boundary, not a delayed-delivery buffer.
        discardPrivacyContent(scope);
        updateDemand();
        if(privacyPanel_&&privacyRefresh_)privacyRefresh_();
    }
    void emergencyClear(const QString &scope={})
    {
        if(!scope.isEmpty()&&!config_.channels.contains(scope))return;
        discardPrivacyContent(scope);
        const auto rooms=config_.channels;
        for(const auto &key:rooms)
        {
            if(!scope.isEmpty()&&scope!=key)continue;
            auto reset=envelope(key.section(':',0,0),key.section(':',1),"system",QDateTime::currentMSecsSinceEpoch());
            reset["data"]=QJsonObject{{"kind","state-invalidated"}};
            stream_.publishState(reset,key);
            publish(controlEvent(key.section(':',0,0),key.section(':',1),"overlay-clear",{}));
        }
    }
    QWidget *createPrivacyControls(QWidget *parent)
    {
        auto *panel=new QWidget(parent);
        privacyPanel_=panel;panel->setObjectName("bridgePrivacyControls");
        auto *row=new QHBoxLayout(panel);row->setContentsMargins(4,2,4,2);row->setSpacing(4);
        auto *rooms=new QComboBox(panel);rooms->setObjectName("bridgePrivacyScope");
        rooms->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        rooms->setMinimumContentsLength(8);
        auto *pause=new QPushButton("Pause overlays",panel);pause->setObjectName("bridgePrivacyPause");
        pause->setCheckable(true);
        auto *clear=new QPushButton("Clear",panel);clear->setObjectName("bridgeEmergencyClear");
        clear->setToolTip("Immediately discard pending overlay content and clear the selected scope; native chat is unchanged.");
        row->addWidget(rooms,1);row->addWidget(pause);row->addWidget(clear);
        auto refreshButtons=[=,this]{
            const auto scope=rooms->currentData().toString();
            const bool paused=privacyPaused(scope);
            QSignalBlocker blocker(pause);
            pause->setChecked(paused);
            pause->setText(paused?"Resume overlays":"Pause overlays");
            pause->setEnabled((scope.isEmpty()||!globalPrivacyPause_)&&!config_.channels.isEmpty());
            clear->setEnabled(!config_.channels.isEmpty());
            pause->setToolTip(globalPrivacyPause_&&!scope.isEmpty()?"All overlays are paused; resume all first.":"Discard new outbound content while paused; moderation continues.");
        };
        privacyRefresh_=[=,this]{
            const auto scope=rooms->currentData().toString();
            QSignalBlocker blocker(rooms);
            rooms->clear();rooms->addItem("All shared rooms",QString{});
            auto sorted=QStringList(config_.channels.values());sorted.sort();
            for(const auto &key:sorted)rooms->addItem(key,key);
            const auto index=rooms->findData(scope);rooms->setCurrentIndex(index<0?0:index);
            refreshButtons();
        };
        connect(rooms,&QComboBox::currentIndexChanged,this,[refreshButtons](int){refreshButtons();});
        connect(pause,&QPushButton::clicked,this,[=,this](bool checked){setPrivacyPaused(rooms->currentData().toString(),checked);});
        connect(clear,&QPushButton::clicked,this,[=,this]{emergencyClear(rooms->currentData().toString());});
        privacyRefresh_();return panel;
    }

    void observe(const Channel &ch,const QString &kind,const MessagePtr &msg,
                 const QString &target,std::optional<MessageFlags> flags)
    {
        if(ch.getType()!=Channel::Type::Twitch&&ch.getType()!=Channel::Type::Kick)return;
        const QString platform=ch.getType()==Channel::Type::Kick?"kick":"twitch";
        const auto channel=ch.getName();
        const auto scope=channelKey(platform,channel);
        if((kind=="message"&&privacyPaused(scope))||!activeScopes_.contains(scope))
        {
            if(kind!="message"&&ChatEventObserver::hasState(ch))
                rememberState(ch,controlEvent(platform,channel,kind,target));
            return;
        }
        QJsonObject event;
        if(kind=="message" && msg)
        {
            if(!msg->flags.has(MessageFlag::CheerMessage)&&!msg->flags.has(MessageFlag::Subscription)&&
               excludesChat(platform,msg->loginName,msg->messageText))return;
            const auto *attribution=platform=="twitch"?ScopedSharedChatAttribution::find(ch,msg.get()):nullptr;
            const bool mirrored=platform=="twitch"&&(msg->flags.has(MessageFlag::SharedMessage)||
                (flags&&flags->has(MessageFlag::SharedMessage))||(attribution&&attribution->mirrored));
            if(mirrored&&(!config_.sharedChatChannels.contains(scope)||!attribution||!attribution->valid()))return;
            event=messageEvent(platform,channel,*msg,flags);
            if(!event.isEmpty()&&mirrored)attribution->attach(event);
            if(!event.isEmpty())
                if(auto *app=tryGetApp();app && app->getSeventvPaints())
                    attachNamePaint(event,app->getSeventvPaints()->getNamePaint(msg->loginName,platform=="kick"));
        }
        else
        {
            event=controlEvent(platform,channel,kind,target);
            if(ChatEventObserver::hasState(ch))rememberState(ch,event);
        }
        enqueue(ch,std::move(event));
    }

    void enqueue(const Channel &ch,QJsonObject event)
    {
        const QString platform=ch.getType()==Channel::Type::Kick?"kick":
            ch.getType()==Channel::Type::YouTube?"youtube":
            ch.getType()==Channel::Type::TikTok?"tiktok":
            ch.getType()==Channel::Type::Twitch?"twitch":QString{};
        const auto channel=ch.getName();
        if(platform.isEmpty() || event.isEmpty() || !activeScopes_.contains(channelKey(platform,channel)) ||
           event["platform"].toString()!=platform ||
           channelKey(platform,event["channelName"].toString())!=channelKey(platform,channel))return;
        if(!privacyAllows(event))return;
        if(event["type"]=="message")
        {
            const auto message=event["message"].toObject();
            if(excludesChat(platform,message["user"].toObject()["username"].toString(),message["text"].toString()))return;
        }
        QString channelId;
        if(auto *t=dynamic_cast<const TwitchChannel *>(&ch))channelId=t->roomId();
        else if(auto *k=dynamic_cast<const KickChannel *>(&ch); k && k->channelID())channelId=QString::number(k->channelID());
        auto data=event.value("data").toObject();
        if(data.contains("sharedChat")||data.contains("sourceChannelId")||data.contains("sourceChannelName"))
        {
            const auto receivingId=event.value("channelId").toString();
            const auto sourceId=data.value("sourceChannelId").toString();
            if(platform!="twitch"||!config_.sharedChatChannels.contains(channelKey(platform,channel))||
               !data.value("sharedChat").toBool()||!validSharedRoomId(sourceId)||
               !validSharedRoomId(receivingId)||sourceId==receivingId||
               (!channelId.isEmpty()&&channelId!=receivingId))return;
            static const QRegularExpression login("^[a-z0-9_]{1,100}$");
            if(data.contains("sourceChannelName")&&!login.match(data.value("sourceChannelName").toString()).hasMatch())return;
            channelId=receivingId;
        }
        if(!channelId.isEmpty()){
            event["channelId"]=channelId;
            if(event.contains("message")){auto m=event["message"].toObject();m["channelId"]=channelId;event["message"]=m;}
        }
        if(event["type"]=="reward-redemption")
            applyRewardInput(data,data["userInput"].toString(),config_.rewardInput);
        if(!data.contains("source"))data["source"]="chatterino-native";
        event["data"]=data;
        if(config_.holdbackSeconds>0||config_.replay)
        {
            // Purge synchronously, even if control admission fails.
            cancelModerated(event);
            purgeModeratedReplay(event);
        }
        if(!event["id"].toString().isEmpty())
        {
            // The live notice can precede the rendered body across GUI turns.
            // Merge only matching subscription IDs, retaining resolved artwork.
            if(event.contains("message") && event["type"].toString()=="subscription" && platform=="twitch")
            {
                for(auto it=queue_.begin();it!=queue_.end();++it)
                {
                    auto &pending=*it;
                    if(pending["type"].toString()=="subscription" &&
                       pending["id"]==event["id"] && pending["platform"]==event["platform"] &&
                       pending["channelName"]==event["channelName"] && !pending.contains("message"))
                    {
                        // If moderation already follows this notice in the
                        // batch, do not enrich it with newly arriving text.
                        const auto laterControl=std::any_of(std::next(it),queue_.end(),
                            [&](const auto &queued){
                                return queued["platform"]==pending["platform"] &&
                                    queued["channelName"]==pending["channelName"] && queuePriority(queued)==2;
                            });
                        if(!laterControl&&!pending["data"].toObject()["anonymous"].toBool())
                        {
                            pending["message"]=event["message"];
                            auto user=event["user"].toObject();
                            // The provider notice can have an ID even when the rendered
                            // summary is missing it.
                            if(user["id"].toString().isEmpty() && pending["user"].toObject().contains("id"))
                                user["id"]=pending["user"].toObject()["id"];
                            pending["user"]=user;
                            auto message=pending["message"].toObject();message["user"]=user;pending["message"]=message;
                        }
                        if(queueTimer_.isActive()&&queueTimer_.interval()>0&&
                           std::none_of(queue_.begin(),queue_.end(),awaitsSubscriptionBody))
                            queueTimer_.start(0);
                        return;
                    }
                }
            }
            auto key=channelKey(platform,channel)+":"+event["type"].toString()+":"+event["id"].toString();
            if(seenMessages_.contains(key))return;
            if(!makeQueueRoom(event))return;
            if(seenOrder_.size()>=4096)
            {
                seenMessages_.remove(seenOrder_.front());seenOrder_.pop_front();
            }
            seenMessages_.insert(key);seenOrder_.push_back(key);
        }
        else if(!makeQueueRoom(event))return;
        const bool urgent=queuePriority(event)==2;
        const bool awaitingBody=awaitsSubscriptionBody(event);
        queue_.push_back(std::move(event));
        if(urgent)
        {
            // Never prolong a pending moderation control's wait for artwork.
            batchWindowUsed_=true;
            if(!queueTimer_.isActive()||queueTimer_.interval()>0)queueTimer_.start(0);
        }
        else if(awaitingBody&&!batchWindowUsed_)
        {
            // One short, non-extending grace window per batch. Retain arrival
            // order rather than publish later messages ahead of this notice.
            batchWindowUsed_=true;
            queueTimer_.start(40);
        }
        else if(!queueTimer_.isActive())queueTimer_.start(0);
    }

    HostSettingsPage *createSettingsPage()
    {
        auto *page = new HostSettingsPage;
        settingsPage_ = page;
        page->setObjectName("obsIntegrationPage");
        auto *outer = new QVBoxLayout(page);
        outer->setContentsMargins(8, 4, 8, 4);
        auto *scroll = new QScrollArea(page);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        outer->addWidget(scroll);
        auto *d = new QWidget(scroll);
        scroll->setWidget(d);
        auto *form = new QFormLayout(d);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        auto *heading = new SLabel("<b>OBS integration</b>",d);
        form->addRow(heading);
        auto *description = new SLabel("Share selected chat channels with Overlay Kit and native OBS automation. Changes take effect when you save.",d);
        description->setWordWrap(true);
        form->addRow(description);
        auto *channels = new QLineEdit(d);
        channels->setObjectName("bridgeSharedChannels");
        channels->setPlaceholderText("twitch:name, kick:name, youtube:@handle, tiktok:name");
        auto *openRooms = new QComboBox(d);
        openRooms->setObjectName("bridgeOpenChannels");
        auto *addRoom = new QPushButton("Add selected room",d);
        auto refreshRooms = [openRooms,addRoom] {
            openRooms->clear();
            openRooms->addItem("Choose an open chat room");
            QSet<QString> keys;
            auto add = [&keys](const ChannelPtr &channel) {
                if(!channel)return;
                const auto type=channel->getType();
                const QString platform=type==Channel::Type::Twitch?"twitch":
                    type==Channel::Type::Kick?"kick":type==Channel::Type::YouTube?"youtube":
                    type==Channel::Type::TikTok?"tiktok":QString{};
                const auto key=channelKey(platform,channel->getName());
                if(!key.isEmpty())keys.insert(key);
            };
            if(auto *app=tryGetApp()){
                for(auto *split:app->getWindows()->getMainWindow().findChildren<Split *>()){
                    const auto channel=split->getChannel();
                    if(auto multi=std::dynamic_pointer_cast<MultiChannel>(channel))
                        for(const auto &child:multi->channels())add(child.channel);
                    else add(channel);
                }
            }
            auto sorted=QStringList(keys.values());sorted.sort();
            for(const auto &key:sorted)openRooms->addItem(key,key);
            addRoom->setEnabled(false);
        };
        connect(openRooms,&QComboBox::currentIndexChanged,addRoom,[addRoom](int index){addRoom->setEnabled(index>0);});
        page->addRoomToDraft = [channels](const QString &key){
            if(!canonicalScope(key))return;
            for(const auto &item:channels->text().split(',',Qt::SkipEmptyParts)){
                const auto parts=item.trimmed().split(':');
                if(parts.size()==2&&channelKey(parts[0],parts[1])==key)return;
            }
            const auto draft=channels->text().trimmed();
            channels->setText(draft.isEmpty()?key:draft+(draft.endsWith(',')?" ":", ")+key);
        };
        connect(addRoom,&QPushButton::clicked,page,[page,openRooms]{
            if(page->addRoomToDraft)page->addRoomToDraft(openRooms->currentData().toString());
        });
        auto *roomRow = new QWidget(d);
        auto *roomLayout = new QHBoxLayout(roomRow);
        roomLayout->setContentsMargins(0,0,0,0);
        roomLayout->addWidget(openRooms,1);roomLayout->addWidget(addRoom);
        auto *signals = new SCheckBox("Broadcast native OBS events",d);
        auto *stream = new SCheckBox("Enable read-only local overlay stream",d);
        auto *discovery = new SCheckBox("Allow Overlay Kit automatic discovery for shared channels",d);
        discovery->setToolTip("Allows myrqyry.github.io and the local Overlay Kit editor to obtain read-only channel-scoped access. Trust applies to the whole origin. Keep paired HTML private.");
        auto *catalog = new SCheckBox("Show shared channel names in Overlay Kit",d);
        catalog->setToolTip("Lets the trusted Overlay Kit origin list only the channels you explicitly share. Never lists private or unshared rooms.");
        connect(discovery,&QCheckBox::toggled,catalog,&QCheckBox::setEnabled);
        auto *replay = new SCheckBox("Recover missed overlay chat on reconnect",d);
        replay->setObjectName("bridgeReplay");
        replay->setToolTip("Opt in to a bounded in-memory 15-second reconnect buffer. Chat and removal controls only; no alert replay. Retains export demand briefly after disconnect.");
        auto *rewardInput=new SCheckBox("Export reward redemption text (may be private)",d);
        rewardInput->setObjectName("bridgeRewardInput");
        rewardInput->setToolTip("Off by default. Allows up to 240 characters of validated redemption input to reach all authorized overlay and native event consumers, even if not posted publicly.");
        auto *sharedChat=new QLineEdit(d);sharedChat->setObjectName("bridgeSharedChatChannels");
        sharedChat->setPlaceholderText("None — local chat only");
        sharedChat->setToolTip("Comma-separated shared Twitch rooms permitted to export mirrored chat and supported attributed notices. Foreign subscription/raid alerts may trigger downstream automation.");
        auto *bots=new QLineEdit(d);bots->setObjectName("bridgeExcludedBots");bots->setMaxLength(7000);
        bots->setPlaceholderText("nightbot, streamelements, kick:helper");
        bots->setToolTip("Exact account logins (case-insensitive), optionally twitch: or kick: qualified. Comma-separated. Empty disables.");
        auto *prefixes=new QLineEdit(d);prefixes->setObjectName("bridgeExcludedPrefixes");prefixes->setMaxLength(600);
        prefixes->setPlaceholderText("!, ?cmd");
        prefixes->setToolTip("Comma-separated literal, case-sensitive prefixes at the start of chat after leading whitespace. Empty disables.");
        auto *actions = new SCheckBox("Enable native OBS actions (master switch)",d);
        auto *send = new SCheckBox("Enable plain chat send (additional master switch)",d);
        auto *reconnectRooms=new QLineEdit(d);
        reconnectRooms->setObjectName("bridgeReconnectChannels");
        auto *clearRooms=new QLineEdit(d);
        clearRooms->setObjectName("bridgeClearChannels");
        auto *sendRooms=new QLineEdit(d);
        sendRooms->setObjectName("bridgeSendChannels");
        for(auto *field:{reconnectRooms,clearRooms,sendRooms})
        {
            field->setPlaceholderText("None — read-only");
            field->setToolTip("Comma-separated shared twitch:name or kick:name channels. Empty denies this action.");
        }
        auto *permissionHint=new SLabel("Read sharing does not grant actions to newly added rooms. Both master switches and the relevant channel list must permit a send.",d);
        permissionHint->setWordWrap(true);
        auto *port = new QSpinBox(d);port->setRange(1024,65535);
        auto *holdback = new QSpinBox(d);holdback->setRange(0,10);
        holdback->setObjectName("bridgeHoldbackSeconds");
        holdback->setSpecialValueText("Off");holdback->setSuffix(" s");
        holdback->setToolTip("Delay exported chat rows, not the native chat UI. Moderation received during the delay removes matching rows before export. Native OBS event consumers are also affected.");
        auto *status = new SLabel(d);status->setWordWrap(true);
        auto *rotate = new SCheckBox("Rotate access tokens on save (revokes existing links)",d);
        auto *copy = new QPushButton("Copy event endpoint",d);
        auto *editor = new QPushButton("Copy Overlay Kit editor link (master access)",d);
        auto *scopedEditor = new QPushButton("Copy scoped Overlay Kit link…",d);
        scopedEditor->setObjectName("bridgeCopyScopedEditor");
        scopedEditor->setToolTip("Choose two to eight saved shared channels. Uses a read-only, hosted-origin grant, not the master token. Enable discovery and save first.");
        auto *manageGrants = new QPushButton("Manage named overlay grants…",d);
        manageGrants->setObjectName("bridgeManageNamedGrants");
        manageGrants->setToolTip("Create, copy or revoke individual read-only grants. Changes save immediately, using saved shared channels; automatic discovery is not required.");
        auto *studio = new QPushButton("Open Overlay Kit Studio",d);
        auto refresh = [this,status,copy,editor,scopedEditor,manageGrants] {
            status->setText(config_.stream ? (stream_.listening() ?
                "Loopback stream listening; only selected channels are shared." :
                "Stream could not bind. Choose another port and save.") : "Overlay stream disabled.");
            copy->setEnabled(stream_.listening());editor->setEnabled(stream_.listening());
            scopedEditor->setEnabled(stream_.listening()&&config_.discovery&&config_.channels.size()>=2);
            manageGrants->setEnabled(stream_.listening()||!config_.grants.isEmpty());
        };
        auto reload = [=,this] {
            auto sorted=QStringList(config_.channels.values());sorted.sort();
            channels->setText(sorted.join(", "));
            signals->setChecked(config_.signals);stream->setChecked(config_.stream);
            discovery->setChecked(config_.discovery);catalog->setChecked(config_.catalog);catalog->setEnabled(config_.discovery);actions->setChecked(config_.actions);
            send->setChecked(config_.send);port->setValue(config_.port);holdback->setValue(config_.holdbackSeconds);replay->setChecked(config_.replay);rotate->setChecked(false);
            const auto display=[](const QSet<QString> &rooms){auto list=QStringList(rooms.values());list.sort();return list.join(", ");};
            rewardInput->setChecked(config_.rewardInput);
            sharedChat->setText(display(config_.sharedChatChannels));
            bots->setText(display(config_.excludedBots));prefixes->setText(display(config_.excludedPrefixes));
            reconnectRooms->setText(display(config_.reconnectChannels));
            clearRooms->setText(display(config_.clearChannels));
            sendRooms->setText(display(config_.sendChannels));
            refreshRooms();refresh();
        };
        form->addRow("Shared channels",channels);
        form->addRow("Open chat rooms",roomRow);
        form->addRow(signals);form->addRow(stream);form->addRow(discovery);form->addRow(catalog);
        form->addRow("Local port",port);form->addRow("Export moderation delay",holdback);form->addRow(replay);
        form->addRow(rewardInput);form->addRow("Include attributed shared chat in",sharedChat);
        form->addRow("Exclude chat accounts",bots);form->addRow("Exclude chat prefixes",prefixes);
        form->addRow(actions);form->addRow(send);
        form->addRow(permissionHint);
        form->addRow("Allow reconnect in",reconnectRooms);
        form->addRow("Allow overlay clear in",clearRooms);
        form->addRow("Allow chat send in",sendRooms);
        form->addRow(status);form->addRow(rotate);form->addRow(copy);form->addRow(editor);form->addRow(scopedEditor);form->addRow(manageGrants);form->addRow(studio);
        page->reload=reload;page->discard=reload;
        page->commit=[=,this] {
            auto next=config_;next.channels.clear();
            for(auto item:channels->text().split(',',Qt::SkipEmptyParts))
            {
                const auto parts=item.trimmed().split(':');
                if(parts.size()!=2 || channelKey(parts[0],parts[1]).isEmpty())
                {status->setText("Use comma-separated twitch:name, kick:name, youtube:@handle or video/channel ID, tiktok:name entries.");return false;}
                next.channels.insert(channelKey(parts[0],parts[1]));
            }
            if(next.channels.size()>32){status->setText("Select at most 32 channels.");return false;}
            const auto parsePermissions=[&](QLineEdit *field,QSet<QString> &rooms,const QSet<QString> &previous){
                rooms.clear();
                for(auto item:field->text().split(',',Qt::SkipEmptyParts))
                {
                    if(item.trimmed().isEmpty())continue;
                    const auto parts=item.trimmed().split(':');
                    const auto key=parts.size()==2?channelKey(parts[0],parts[1]):QString{};
                    if(key.isEmpty())return false;
                    if(next.channels.contains(key))rooms.insert(key);
                    // Removing a shared room revokes its old permission,
                    // but entering a new unshared room is a validation error.
                    else if(!previous.contains(key))return false;
                }
                return true;
            };
            if(!parsePermissions(reconnectRooms,next.reconnectChannels,config_.reconnectChannels)||
               !parsePermissions(clearRooms,next.clearChannels,config_.clearChannels)||
               !parsePermissions(sendRooms,next.sendChannels,config_.sendChannels))
            {status->setText("Action permission lists must contain valid shared channels.");return false;}
            const auto parseFilters=[](const QString &input,bool bot,QSet<QString> &output){
                output.clear();
                for(const auto &entry:input.split(',',Qt::SkipEmptyParts))
                {
                    if(entry.trimmed().isEmpty())continue;
                    const auto value=filterValue(entry,bot);
                    if(value.isEmpty())return false;
                    output.insert(value);
                    if(output.size()>(bot?64:16))return false;
                }
                return true;
            };
            if(!parseFilters(bots->text(),true,next.excludedBots)||!parseFilters(prefixes->text(),false,next.excludedPrefixes))
            {status->setText("Use up to 64 valid account logins and 16 literal prefixes (1–32 characters, no spaces or control characters).");return false;}
            if(!parsePermissions(sharedChat,next.sharedChatChannels,config_.sharedChatChannels)||
                std::any_of(next.sharedChatChannels.begin(),next.sharedChatChannels.end(),[](const auto &key){return !key.startsWith("twitch:");}))
            {status->setText("Shared-chat policy must list saved shared Twitch rooms.");return false;}
            next.rewardInput=rewardInput->isChecked();
            next.permissionsMigrated=false;
            next.signals=signals->isChecked();next.stream=stream->isChecked();next.discovery=discovery->isChecked();next.catalog=catalog->isChecked();
            next.actions=actions->isChecked();next.send=send->isChecked();next.port=port->value();next.holdbackSeconds=holdback->value();next.replay=replay->isChecked();
            if(next.channels==config_.channels&&next.signals==config_.signals&&next.stream==config_.stream&&
               next.discovery==config_.discovery&&next.catalog==config_.catalog&&next.actions==config_.actions&&next.send==config_.send&&
               next.port==config_.port&&next.holdbackSeconds==config_.holdbackSeconds&&next.replay==config_.replay&&
               next.reconnectChannels==config_.reconnectChannels&&next.clearChannels==config_.clearChannels&&
               next.sendChannels==config_.sendChannels&&next.excludedBots==config_.excludedBots&&
               next.excludedPrefixes==config_.excludedPrefixes&&next.rewardInput==config_.rewardInput&&next.sharedChatChannels==config_.sharedChatChannels&&!config_.permissionsMigrated&&!rotate->isChecked())return true;
            if(next.token.isEmpty()||rotate->isChecked())
            {
                next.token=randomToken();next.grants.clear();
            }
            next.grants.removeIf([&](const auto &grant){return !ChatEventStream::validNamedGrant(grant,next.channels);});
            if(!save(next)){status->setText("Could not save event bridge settings.");return false;}
            apply(next);reload();return true;
        };
        // Receiver is the bridge so these connections cannot outlive it.
        connect(copy,&QPushButton::clicked,this,[this,status]{
            QGuiApplication::clipboard()->setText(QString("http://127.0.0.1:%1/events?token=%2")
                .arg(stream_.port()).arg(QString::fromLatin1(config_.token)));
            status->setText("Event endpoint copied. Keep the access token private.");
        });
        connect(editor,&QPushButton::clicked,this,[this,status]{
            auto endpoint=QString("http://127.0.0.1:%1/events?token=%2")
                .arg(stream_.port()).arg(QString::fromLatin1(config_.token));
            QGuiApplication::clipboard()->setText(QString("https://myrqyry.github.io/overlay-kit/#chatterino=")+
                QString::fromLatin1(QUrl::toPercentEncoding(endpoint)));
            status->setText("Overlay Kit editor link copied. Keep the paired link private.");
        });
        connect(scopedEditor,&QPushButton::clicked,this,[this,page]{
            auto saved=QStringList(config_.channels.values());saved.sort();
            bool ok=false;
            const auto chosen=QInputDialog::getText(page,"Scoped Overlay Kit link",
                "Choose two to eight saved shared channels (comma-separated):",
                QLineEdit::Normal,saved.mid(0,8).join(", "),&ok);
            if(!ok)return;
            auto rooms=chosen.split(',');
            for(auto &room:rooms)room=room.trimmed();
            const auto endpoint=rooms.size()>=2?stream_.discoveryGrantEndpoint(rooms.join(','),"https://myrqyry.github.io"):QString{};
            if(endpoint.isEmpty())
            {
                QMessageBox::warning(page,"Invalid scope","Select two to eight distinct saved shared channels; discovery must be enabled.");
                return;
            }
            QGuiApplication::clipboard()->setText(QString("https://myrqyry.github.io/overlay-kit/#chatterino=")+
                QString::fromLatin1(QUrl::toPercentEncoding(endpoint)));
        });
        connect(manageGrants,&QPushButton::clicked,this,[this,page,refresh]{showNamedGrants(page);refresh();});
        connect(studio,&QPushButton::clicked,page,[]{
            QDesktopServices::openUrl(QUrl("https://myrqyry.github.io/overlay-kit/"));
        });
        reload();
        return page;
    }

private:
    // Persist first. A failed write must neither mint nor revoke a live grant.
    bool replaceNamedGrants(const QList<NamedGrant> &grants)
    {
        auto next=config_;next.grants=grants;
        if(!save(next))return false;
        config_.grants=grants;
        stream_.setNamedGrants(config_.channels,config_.grants);
        return true;
    }
    void showNamedGrants(QWidget *parent)
    {
        QDialog dialog(parent);
        dialog.setWindowTitle("Named overlay grants");
        dialog.setObjectName("bridgeNamedGrantDialog");
        auto *form=new QFormLayout(&dialog);
        auto *info=new QLabel("Read-only links for saved shared channels. Changes here save immediately; they are not undone by Cancel in the main settings.",&dialog);
        info->setWordWrap(true);form->addRow(info);
        auto *existing=new QComboBox(&dialog);existing->setObjectName("bridgeNamedGrantList");
        auto *copy=new QPushButton("Copy selected link",&dialog);copy->setObjectName("bridgeNamedGrantCopy");
        auto *revoke=new QPushButton("Revoke selected grant",&dialog);revoke->setObjectName("bridgeNamedGrantRevoke");
        form->addRow("Existing grants",existing);form->addRow(copy);form->addRow(revoke);
        auto *name=new QLineEdit(&dialog);name->setObjectName("bridgeNamedGrantName");name->setMaxLength(64);
        auto *scope=new QLineEdit(&dialog);scope->setObjectName("bridgeNamedGrantScope");scope->setMaxLength(900);
        auto saved=QStringList(config_.channels.values());saved.sort();scope->setText(saved.mid(0,8).join(", "));
        auto *audience=new QComboBox(&dialog);audience->setObjectName("bridgeNamedGrantAudience");
        audience->addItem("Hosted Overlay Kit","https://myrqyry.github.io");
        audience->addItem("Local editor (127.0.0.1:5219)","http://127.0.0.1:5219");
        audience->addItem("Local editor (localhost:5219)","http://localhost:5219");
        audience->addItem("Portable HTML / OBS local file","portable");
        auto *create=new QPushButton("Create named grant",&dialog);create->setObjectName("bridgeNamedGrantCreate");
        auto *status=new QLabel(&dialog);status->setWordWrap(true);
        form->addRow("New grant name",name);form->addRow("One to eight channels",scope);
        form->addRow("Audience",audience);form->addRow(create);form->addRow(status);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        auto refresh=[&]{
            const auto current=existing->currentData().toString();
            existing->clear();
            for(const auto &grant:config_.grants)
                existing->addItem(grant.name+" — "+grant.scope+" ("+QString::fromLatin1(grant.audience)+")",grant.id);
            const auto index=existing->findData(current);
            if(index>=0)existing->setCurrentIndex(index);
            copy->setEnabled(existing->count()>0&&stream_.listening());
            revoke->setEnabled(existing->count()>0);
            create->setEnabled(stream_.listening()&&config_.grants.size()<16);
        };
        connect(create,&QPushButton::clicked,&dialog,[&]{
            auto rooms=scope->text().split(',');for(auto &room:rooms)room=room.trimmed();
            NamedGrant grant{QUuid::createUuid().toString(QUuid::Id128),name->text().trimmed(),
                ChatEventStream::validateNamedScope(rooms.join(','),config_.channels),audience->currentData().toByteArray()};
            if(config_.grants.size()>=16||!ChatEventStream::validNamedGrant(grant,config_.channels))
            {status->setText("Use a valid name and one to eight distinct saved shared channels (maximum 16 grants).");return;}
            auto next=config_.grants;next.append(grant);
            if(!replaceNamedGrants(next)){status->setText("Could not save grant.");return;}
            refresh();existing->setCurrentIndex(existing->findData(grant.id));name->clear();
            status->setText("Grant created. Copy the selected private link.");
        });
        connect(copy,&QPushButton::clicked,&dialog,[&]{
            const auto id=existing->currentData().toString();
            const auto endpoint=stream_.namedGrantEndpoint(id);
            if(endpoint.isEmpty()){status->setText("Grant unavailable.");return;}
            QString link=endpoint;
            for(const auto &grant:config_.grants)
                if(grant.id==id&&grant.audience!="portable")
                {
                    const auto base=grant.audience=="https://myrqyry.github.io"?
                        QString("https://myrqyry.github.io/overlay-kit/"):QString::fromLatin1(grant.audience)+"/";
                    link=base+"#chatterino="+QString::fromLatin1(QUrl::toPercentEncoding(endpoint));break;
                }
            QGuiApplication::clipboard()->setText(link);
            status->setText("Private link copied. Keep it private.");
        });
        connect(revoke,&QPushButton::clicked,&dialog,[&]{
            const auto id=existing->currentData().toString();
            if(id.isEmpty())return;
            if(QMessageBox::question(&dialog,"Revoke overlay grant","Disconnect this grant and permanently invalidate its link?")!=QMessageBox::Yes)return;
            auto next=config_.grants;next.removeIf([&](const auto &grant){return grant.id==id;});
            if(!replaceNamedGrants(next)){status->setText("Could not save revocation.");return;}
            refresh();status->setText("Grant revoked. Other links remain valid.");
        });
        refresh();dialog.exec();
    }
    QString path_;
    signal_handler_t *handler_;
    BridgeConfig config_;
    ChatEventStream stream_;
    QTimer providerTimer_;
    QTimer providerRefreshTimer_;
    QTimer paintTimer_;
    static QString filterValue(QString value,bool bot)
    {
        value=value.trimmed();
        if(bot)
        {
            value=value.toLower();
            static const QRegularExpression login("^(?:(?:twitch|kick):)?[a-z0-9_-]{1,100}$");
            return login.match(value).hasMatch()?value:QString{};
        }
        if(value.isEmpty()||value.size()>32)return {};
        for(const auto ch:value)
            if(ch.isSpace()||ch.category()==QChar::Other_Control||ch.category()==QChar::Other_Format||ch==',')return {};
        return value;
    }
    bool excludesChat(const QString &platform,const QString &username,const QString &text) const
    {
        if(!config_.excludedBots.isEmpty())
        {
            const auto login=username.toLower();
            if(config_.excludedBots.contains(login)||config_.excludedBots.contains(platform+":"+login))return true;
        }
        if(!config_.excludedPrefixes.isEmpty())
        {
            // Ignore leading whitespace without allocating a trimmed string.
            QStringView body(text);
            while(!body.isEmpty()&&body.front().isSpace())body=body.mid(1);
            for(const auto &prefix:config_.excludedPrefixes)
                if(body.startsWith(prefix))return true;
        }
        return false;
    }
    QSet<QString> activeScopes_,pausedScopes_;
    bool globalPrivacyPause_=false;
    quint64 privacyEpoch_=0;
    QPointer<QWidget> privacyPanel_;
    std::function<void()> privacyRefresh_;
    bool privacyAllows(const QJsonObject &event) const
    {
        if(!privacyPaused(eventScope(event)))return true;
        // Only removal controls may cross the pause boundary.
        return privacyRemoval(event);
    }
    static bool privacyRemoval(const QJsonObject &event)
    {
        // QJsonObject's mutable lookup in dispatch can materialize a null
        // message field on bodyless controls. Null is not a message body.
        return queuePriority(event)==2&&(event["message"].isUndefined()||event["message"].isNull());
    }
    void discardPrivacyContent(const QString &scope)
    {
        ++privacyEpoch_;
        const auto matches=[&](const auto &event){return scope.isEmpty()||eventScope(event)==scope;};
        std::erase_if(queue_,[&](const auto &event){return matches(event)&&!privacyRemoval(event);});
        if(queue_.empty()){queueTimer_.stop();batchWindowUsed_=false;}
        removeHeldIf(matches);
        std::erase_if(publishedPaints_,[&](const auto &p){return scope.isEmpty()||scope==p.scope;});
        stream_.resetReplay();
        for(auto it=states_.begin();it!=states_.end();++it)
        {
            if(!scope.isEmpty()&&scope!=it.key())continue;
            clearStatePin(it.key(),it.value());
            it->room={};it->stream={};
        }
    }
    struct StateEntry {
        std::weak_ptr<const Channel> owner;
        QJsonObject room,stream,pin;
        qint64 streamAt=0,pinAt=0;
        QSet<QString> removedPins;
        bool pinBlocked=false;
    };
    QHash<QString,StateEntry> states_;
    void clearStatePin(const QString &scope,StateEntry &entry)
    {
        if(entry.pin.isEmpty())return;
        const auto id=entry.pin["data"].toObject()["messageId"].toString();
        if(!id.isEmpty())
        {
            if(entry.removedPins.size()>=128)entry.pinBlocked=true;
            else entry.removedPins.insert(id);
        }
        entry.pin={};entry.pinAt=0;
        auto event=envelope(scope.section(':',0,0),scope.section(':',1),"message-unpin",QDateTime::currentMSecsSinceEpoch());
        event["data"]=QJsonObject{{"source","chatterino-native-state"}};
        stream_.publishState(event,scope);
    }
    void rememberState(const Channel &ch,QJsonObject event)
    {
        const auto scope=channelKey(ch.getType()==Channel::Type::Kick?"kick":"twitch",ch.getName());
        if(event.isEmpty()||!config_.channels.contains(scope)||eventScope(event)!=scope||!stream_.listening())return;
        const auto type=event["type"].toString();
        const auto data=event["data"].toObject();
        const auto kind=data["kind"].toString();
        if(type!="room-state"&&type!="stream-online"&&type!="stream-offline"&&
           type!="message-pin"&&type!="message-unpin"&&queuePriority(event)!=2&&kind!="state-invalidated")return;
        auto &entry=states_[scope];
        const auto owner=ch.weak_from_this().lock();
        if(!owner)return;
        if(entry.owner.lock()!=owner){entry=StateEntry{};entry.owner=owner;}
        if(privacyPaused(scope)&&!privacyRemoval(event)&&kind!="state-invalidated")
        {
            // Remember only the ID, never the body, of pins observed during
            // a pause so the next provider poll cannot rehydrate that pin.
            if(type=="message-pin")
            {
                const auto id=data["messageId"].toString();
                if(!id.isEmpty())
                {
                    if(entry.removedPins.size()>=128)entry.pinBlocked=true;
                    else entry.removedPins.insert(id);
                }
            }
            return;
        }
        if(kind=="state-invalidated")
        {
            entry.room={};entry.stream={};clearStatePin(scope,entry);
            stream_.publishState(event,scope);return;
        }
        if(type=="message-delete"||type=="user-timeout"||type=="user-ban"||
            (type=="system"&&(kind=="chat-clear"||kind=="chat-clear-user")))
        {
            if(type=="message-delete")
            {
                const auto id=data["messageId"].toString();
                if(!id.isEmpty())
                {
                    if(entry.removedPins.size()>=128)entry.pinBlocked=true;
                    else entry.removedPins.insert(id);
                }
            }
            // Conservatively remove a cached pin on user/channel moderation
            // when identity is incomplete. A fresh different pin may recover.
            if(!entry.pin.isEmpty())
            {
                const auto pinData=entry.pin["data"].toObject();
                const auto name=event["user"].toObject()["username"].toString();
                const bool userModeration=type=="user-timeout"||type=="user-ban"||kind=="chat-clear-user";
                if(type=="message-delete"?pinData["messageId"]==data["messageId"]:
                    (!userModeration||name.isEmpty()||pinData["username"].toString().compare(name,Qt::CaseInsensitive)==0))
                    clearStatePin(scope,entry);
            }
            return;
        }
        if(type=="message-unpin")
        {
            const auto id=data["messageId"].toString();
            if(!id.isEmpty()&&!entry.pin.isEmpty()&&entry.pin["data"].toObject()["messageId"]!=id)return;
            entry.pin={};entry.pinAt=0;
            if(id.isEmpty()){entry.removedPins.clear();entry.pinBlocked=false;}
            stream_.publishState(event,scope);return;
        }
        if(type=="message-pin")
        {
            const auto id=data["messageId"].toString();
            if(id.isEmpty()||entry.pinBlocked||entry.removedPins.contains(id))return;
            const auto now=QDateTime::currentMSecsSinceEpoch();
            if(data.contains("expiresAtMs")&&data["expiresAtMs"].toInteger()<=now)return;
            const auto at=holdbackClock_.elapsed();
            const bool duplicate=!entry.pin.isEmpty()&&entry.pin["data"]==event["data"]&&at-entry.pinAt<1000;
            entry.pin=event;entry.pinAt=at;
            if(duplicate)return;
        }
        else if(type=="room-state")
        {
            if(kind!="chat-settings")return;
            auto merged=entry.room["data"].toObject();
            for(auto it=data.begin();it!=data.end();++it)merged[it.key()]=it.value();
            if(merged["followersOnly"]==false)merged.remove("followersOnlyDuration");
            if(merged["slowEnabled"]==false)merged.remove("slow");
            event["data"]=merged;
            const bool same=entry.room["data"]==event["data"];
            entry.room=event;if(same)return;
        }
        else
        {
            const bool same=entry.stream["type"]==event["type"]&&entry.stream["data"]==event["data"];
            entry.stream=event;entry.streamAt=holdbackClock_.elapsed();
            if(same)return;
        }
        stream_.publishState(event,scope);
    }
    QJsonArray snapshot(const QString &scope)
    {
        QJsonArray rows;
        const auto now=holdbackClock_.elapsed(),wall=QDateTime::currentMSecsSinceEpoch();
        // Reset stale consumer state before delivering known observations.
        // Unknown fields never imply offline, disabled or empty provider state.
        for(const auto &key:config_.channels)
        {
            if(!scope.isEmpty()&&scope!=key)continue;
            auto reset=envelope(key.section(':',0,0),key.section(':',1),"system",wall);
            reset["data"]=QJsonObject{{"kind","state-invalidated"}};
            rows.append(reset);
        }
        for(auto it=states_.begin();it!=states_.end();++it)
        {
            if((!scope.isEmpty()&&scope!=it.key())||!config_.channels.contains(it.key())||it->owner.expired()||privacyPaused(it.key()))continue;
            if(!it->room.isEmpty())rows.append(it->room);
            if(!it->stream.isEmpty()&&now-it->streamAt<=120000)rows.append(it->stream);
            const auto data=it->pin["data"].toObject();
            if(!it->pin.isEmpty()&&now-it->pinAt<=90000&&
                (!data.contains("expiresAtMs")||data["expiresAtMs"].toInteger()>wall))rows.append(it->pin);
        }
        return rows;
    }
    void updateDemand()
    {
        QSet<QString> next;
        for(const auto &scope:config_.channels)
            if(config_.signals||stream_.hasDemandFor(scope))next.insert(scope);
        if(stream_.audienceScopes().isEmpty())audienceTimer_.stop();
        else if(!audienceTimer_.isActive())audienceTimer_.start();
        const bool changed=next!=activeScopes_;
        activeScopes_=std::move(next);
        // Always keep the inexpensive delete/clear seam while sharing state.
        // Message conversion still requires active export demand.
        if(stream_.listening()||!activeScopes_.isEmpty())
            ChatEventObserver::set([this](const Channel &ch,const QString &kind,
                const MessagePtr &msg,const QString &target,std::optional<MessageFlags> flags){
                observe(ch,kind,msg,target,flags);
            });
        else ChatEventObserver::set({});
        if(!changed)return;
        // Discard queued rows and identity tracking when scope demand ends
        // (including any opt-in reconnect grace period).
        std::erase_if(queue_,[this](const auto &event){
            return !activeScopes_.contains(channelKey(event["platform"].toString(),event["channelName"].toString()));
        });
        if(queue_.empty()){queueTimer_.stop();batchWindowUsed_=false;}
        removeHeldIf([this](const auto &event){
            return !activeScopes_.contains(eventScope(event));
        });
        std::erase_if(publishedPaints_,[this](const auto &p){return !activeScopes_.contains(p.scope);});
        if(activeScopes_.isEmpty())
        {
            ChatEventObserver::setStructured({});
            paintTimer_.stop();
        }
        else
        {
            ChatEventObserver::setStructured([this](const Channel &ch,QJsonObject event){enqueue(ch,std::move(event));});
            if(!paintTimer_.isActive())paintTimer_.start();
        }
        const bool twitchObserved=std::any_of(activeScopes_.begin(),activeScopes_.end(),
            [](const QString &scope){return scope.startsWith("twitch:");});
        if(twitchObserved)
        {
            if(!providerTimer_.isActive())providerTimer_.start();
            providerRefreshTimer_.start(0);
        }
        else
        {
            providerTimer_.stop();providerRefreshTimer_.stop();rewardSubscription_.reset();
        }
    }
    QTimer audienceTimer_;
    void publishAudience()
    {
        if(!stream_.listening())return;
        for(const auto &scope:stream_.audienceScopes())
        {
            if(!config_.channels.contains(scope))continue;
            const auto bytes=scope.toUtf8();
            synapse::AudienceEnvelopeV1 frame{};
            if(!synapse::read_scoped_audience_v1(bytes.constData(),uint32_t(bytes.size()),frame))continue;
            const auto now=os_gettime_ns();
            if(!synapse::valid_audience_v1(frame,now))continue;
            const auto age=(now-frame.timestamp_ns+999999)/1000000;
            stream_.publishAudience(scope,QJsonObject{{"version",1},{"scope",scope},
                {"session",QString::number(frame.session)},{"level",double(frame.level)},
                {"participants",int(frame.participants)},
                {"timestamp",QDateTime::currentMSecsSinceEpoch()-qint64(age)}});
        }
    }

    struct PublishedPaint {
        QString scope,id,username,userId;
        QJsonObject paint;
        qint64 expires;
    };
    std::deque<PublishedPaint> publishedPaints_;
    void observePublishedIdentity(const QJsonObject &event,const QString &scope)
    {
        const auto type=event["type"].toString();const auto data=event["data"].toObject();
        const auto actor=event["user"].toObject();
        if(type=="message-delete")
        {
            const auto id=data["messageId"].toString();
            std::erase_if(publishedPaints_,[&](const auto &p){return p.scope==scope&&p.id==id;});
        }
        else if(type=="user-timeout"||type=="user-ban"||
            (type=="system"&&data["kind"]=="chat-clear-user"))
        {
            auto userId=actor["id"].toString(),username=actor["username"].toString().toLower();
            std::erase_if(publishedPaints_,[&](const auto &p){
                return p.scope==scope&&((!userId.isEmpty()&&userId==p.userId)||
                    (!username.isEmpty()&&username==p.username));
            });
        }
        else if(type=="system"&&(data["kind"]=="chat-clear"||data["kind"]=="overlay-clear"))
            std::erase_if(publishedPaints_,[&](const auto &p){return p.scope==scope;});
        else if(event.contains("message"))
        {
            const auto message=event["message"].toObject(),user=message["user"].toObject();
            const auto id=message["id"].toString(),username=user["username"].toString().toLower();
            if(id.isEmpty()||username.isEmpty()||id.startsWith("automod_"))return;
            std::erase_if(publishedPaints_,[&](const auto &p){return p.scope==scope&&p.id==id;});
            if(publishedPaints_.size()>=512)publishedPaints_.pop_front();
            publishedPaints_.push_back({scope,id,username,user["id"].toString(),
                user["namePaint"].toObject(),QDateTime::currentMSecsSinceEpoch()+300000});
        }
    }
    void refreshPublishedPaints()
    {
        auto *app=tryGetApp();
        if(!app||isAppAboutToQuit()||activeScopes_.isEmpty())return;
        const auto now=QDateTime::currentMSecsSinceEpoch();
        std::erase_if(publishedPaints_,[&](const auto &p){return p.expires<=now||!activeScopes_.contains(p.scope);});
        // Keep the per-tick work and outbound burst bounded. Only identities
        // of already published messages are observed; no chat body is retained.
        std::vector<QJsonObject> patches;
        for(auto &p:publishedPaints_)
        {
            if(patches.size()>=64)break;
            const auto platform=p.scope.section(':',0,0),channel=p.scope.section(':',1);
            auto paint=app->getSeventvPaints()->getNamePaint(p.username,platform=="kick");
            if(paint==p.paint)continue;
            auto event=envelope(platform,channel,"system",now);
            event["data"]=QJsonObject{{"kind","identity-update"},{"messageId",p.id},
                {"namePaint",paint.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(paint)},
                {"source","chatterino-native"}};
            p.paint=std::move(paint);
            patches.push_back(std::move(event));
        }
        for(auto &patch:patches)publish(std::move(patch));
    }

    eventsub::SubscriptionHandle rewardSubscription_;
    pajlada::Signals::SignalHolder accountSignals_;
    void refreshProviderExports()
    {
        auto *app=tryGetApp();
        if(!app||isAppAboutToQuit()||activeScopes_.isEmpty())
        {rewardSubscription_.reset();return;}
        auto account=app->getAccounts()->twitch.getCurrent();
        if(!account||account->isAnon()){rewardSubscription_.reset();return;}
        std::optional<eventsub::SubscriptionRequest> request;
        for(const auto &key:activeScopes_)
        {
            if(!key.startsWith("twitch:"))continue;
            auto channel=app->getTwitch()->getChannelOrEmpty(key.section(':',1));
            auto *t=dynamic_cast<TwitchChannel *>(channel.get());
            if(!t||t->roomId().isEmpty())continue;
            if(auto candidate=rewardSubscriptionRequest(true,account->getUserId(),t->roomId(),t->getName()))
                request=std::move(candidate);
            // Pins currently have no public EventSub topic. Poll the existing
            // authorized Helix endpoint for selected, moderated channels only.
            if(t->hasModRights())t->refreshPinnedMessage(true,true);
        }
        if(!request){rewardSubscription_.reset();return;}
        if(!rewardSubscription_||!(rewardSubscription_->request==*request))
            rewardSubscription_=app->getEventSub()->subscribe(*request);
    }

    QPointer<HostSettingsPage> settingsPage_;
    // Preserve the arrival order of surviving events. Moderation controls
    // outrank alerts and other state, which outrank ordinary chat/cosmetics.
    // No bounded queue can promise delivery under an all-control flood.
    static int queuePriority(const QJsonObject &event)
    {
        const auto type=event["type"].toString();
        const auto kind=event["data"].toObject()["kind"].toString();
        if(type=="message-delete"||type=="user-timeout"||type=="user-ban"||
           type=="message-unpin"||(type=="system"&&
           (kind=="chat-clear"||kind=="chat-clear-user"||kind=="overlay-clear")))
            return 2;
        if(type=="message"||type=="identity-update"||
           (type=="system"&&kind=="identity-update"))return 0;
        return 1;
    }
    bool makeQueueRoom(const QJsonObject &event)
    {
        if(queue_.size()<256)return true;
        ++dropped_;
        const auto priority=queuePriority(event);
        if(priority==0)return false;
        // Prefer the oldest ordinary row, then the oldest lower-priority
        // alert/state. Never displace an equal or higher-priority event.
        auto victim=queue_.end();
        auto lowest=priority;
        for(auto it=queue_.begin();it!=queue_.end();++it)
        {
            const auto candidate=queuePriority(*it);
            if(candidate<lowest)
            {
                victim=it;lowest=candidate;
                if(lowest==0)break;
            }
        }
        if(victim==queue_.end())
        {
            // A reconnect must not claim continuity when removal delivery
            // was lost. Old cursors become invalid for the whole epoch.
            if(config_.replay&&priority==2)stream_.resetReplay();
            return false;
        }
        queue_.erase(victim);
        return true;
    }
    static bool awaitsSubscriptionBody(const QJsonObject &event)
    {
        const auto data=event["data"].toObject();
        return event["type"]=="subscription"&&event["platform"]=="twitch"&&
            !event["id"].toString().isEmpty()&&!event.contains("message")&&
            data["source"]=="twitch-irc"&&data["subscriptionPhase"]=="resub"&&
            !data["anonymous"].toBool();
    }
    void flushQueue()
    {
        queueTimer_.stop();
        batchWindowUsed_=false;
        auto batch=std::move(queue_);queue_.clear();
        const auto epoch=privacyEpoch_;
        for(auto &event:batch)
        {
            // A reentrant local consumer can pause/clear while a batch
            // is being delivered. Do not leak the remainder of that batch.
            if(epoch!=privacyEpoch_)break;
            dispatch(std::move(event));
        }
    }
    static QString eventScope(const QJsonObject &event)
    {
        return channelKey(event["platform"].toString(),event["channelName"].toString());
    }
    static bool removesMessage(const QJsonObject &control,const QJsonObject &row)
    {
        if(!row["message"].isObject()||eventScope(control)!=eventScope(row))return false;
        const auto type=control["type"].toString();
        const auto data=control["data"].toObject();
        const auto kind=data["kind"].toString();
        const auto message=row["message"].toObject();
        if(type=="message-delete")
        {
            const auto id=data["messageId"].toString();
            return !id.isEmpty()&&message["id"].toString()==id;
        }
        if(type=="system"&&(kind=="chat-clear"||kind=="overlay-clear"))return true;
        if(type=="user-timeout"||type=="user-ban"||(type=="system"&&kind=="chat-clear-user"))
        {
            const auto actor=control["user"].toObject(),user=message["user"].toObject();
            const auto id=actor["id"].toString(),name=actor["username"].toString();
            return (!id.isEmpty()&&user["id"].toString()==id)||
                (!name.isEmpty()&&name.compare(user["username"].toString(),Qt::CaseInsensitive)==0);
        }
        return false;
    }
    struct HeldRow {QJsonObject event;qint64 deadline;qsizetype bytes;};
    std::deque<HeldRow> held_;
    qsizetype heldBytes_=0;
    QElapsedTimer holdbackClock_;
    QTimer holdbackTimer_;
    void scheduleHeld()
    {
        if(held_.empty()){holdbackTimer_.stop();return;}
        holdbackTimer_.start(static_cast<int>(qMax<qint64>(0,held_.front().deadline-holdbackClock_.elapsed())));
    }
    template<class Predicate> void removeHeldIf(Predicate predicate)
    {
        std::erase_if(held_,[&](const auto &row){
            if(!predicate(row.event))return false;
            heldBytes_-=row.bytes;
            return true;
        });
        scheduleHeld();
    }
    void purgeModeratedReplay(const QJsonObject &control)
    {
        if(!config_.replay||queuePriority(control)!=2)return;
        stream_.purgeReplay(eventScope(control),[&](const auto &row){return removesMessage(control,row);});
    }
    void cancelModerated(const QJsonObject &control)
    {
        if(queuePriority(control)!=2)return;
        const auto matches=[&](const auto &row){return removesMessage(control,row);};
        std::erase_if(queue_,matches);
        removeHeldIf(matches);
    }
    void releaseHeld()
    {
        // Reentrant signal consumers may alter demand or configuration;
        // remove the row before invoking any external callbacks.
        while(!held_.empty()&&held_.front().deadline<=holdbackClock_.elapsed())
        {
            auto row=std::move(held_.front());held_.pop_front();heldBytes_-=row.bytes;
            publish(std::move(row.event));
        }
        scheduleHeld();
    }
    void dispatch(QJsonObject event)
    {
        if(!activeScopes_.contains(eventScope(event))||!privacyAllows(event))return;
        if(config_.holdbackSeconds<=0){publish(std::move(event));return;}
        if(!event.value("message").isObject())
        {
            cancelModerated(event);
            publish(std::move(event));return;
        }
        // Fail closed under pressure: never bypass the moderation delay.
        // Bound both row count and serialized content retained in memory.
        const auto bytes=QJsonDocument(event).toJson(QJsonDocument::Compact).size();
        if(held_.size()>=256||bytes>4*1024*1024-heldBytes_)
        {
            ++dropped_;return;
        }
        heldBytes_+=bytes;
        held_.push_back({std::move(event),holdbackClock_.elapsed()+config_.holdbackSeconds*1000,bytes});
        scheduleHeld();
    }
    std::deque<QJsonObject> queue_;
    QTimer queueTimer_;
    bool batchWindowUsed_=false;
    qint64 sequence_=0;
    qint64 dropped_=0;
    qint64 oversizedDropped_=0;
    int pendingActions_=0;
    // Protected by mutex_; rejection IDs are small and have a separate
    // bound so an automation flood cannot grow the GUI callback queue.
    std::deque<QString> rejectedActions_;
    quint64 unreportedRejections_=0;
    bool rejectionDrainScheduled_=false;
    QHash<QString,qint64> lastAction_;
    QSet<QString> seenMessages_;
    std::deque<QString> seenOrder_;
    inline static std::mutex mutex_;
    inline static ChatBridge *active_=nullptr;

    static QByteArray randomToken()
    {
        QByteArray bytes;
        for(int i=0;i<8;++i)
            bytes+=QByteArray::number(QRandomGenerator::system()->generate(),16).rightJustified(8,'0');
        return bytes;
    }
    void load()
    {
        QFile f(path_);
        if(!f.open(QIODevice::ReadOnly) || f.size()>65536)return;
        const auto data=QJsonDocument::fromJson(f.readAll()).object();
        if(data["version"].toInt()!=1)return;
        for(const auto &entry:data["channels"].toArray())
        {
            auto parts=entry.toString().split(':');
            if(parts.size()==2 && config_.channels.size()<32)
            {
                auto key=channelKey(parts[0],parts[1]);
                if(!key.isEmpty())config_.channels.insert(key);
            }
        }
        config_.signals=data["signals"].toBool();config_.stream=data["stream"].toBool();
        config_.discovery=data["discovery"].toBool();config_.catalog=data["catalog"].toBool();
        config_.actions=data["actions"].toBool();config_.send=data["send"].toBool();
        if(!data.contains("actionPermissions"))
        {
            // Preserve only privileges already enabled by a legacy config.
            // Future additions to the read allowlist do not inherit actions.
            config_.permissionsMigrated=true;
            if(config_.actions)
            {
                config_.reconnectChannels=config_.clearChannels=config_.channels;
                if(config_.send)config_.sendChannels=config_.channels;
            }
        }
        else
        {
            const auto permissions=data["actionPermissions"].toObject();
            const auto read=[&](const QString &action){
                QSet<QString> rooms;
                const auto entries=permissions[action].toArray();
                if(entries.size()>32)return rooms;
                for(const auto &entry:entries)
                {
                    const auto key=entry.toString();
                    if(config_.channels.contains(key))rooms.insert(key);
                }
                return rooms;
            };
            config_.reconnectChannels=read("reconnect");
            config_.clearChannels=read("clear-overlay");
            config_.sendChannels=read("send-message");
        }
        const auto readFilters=[&](const QString &key,bool bot){
            QSet<QString> values;
            for(const auto &entry:data[key].toArray())
            {
                const auto value=filterValue(entry.toString(),bot);
                if(!value.isEmpty())values.insert(value);
                if(values.size()>=(bot?64:16))break;
            }
            return values;
        };
        for(const auto &entry:data["sharedChatChannels"].toArray())
        {
            const auto key=entry.toString();
            if(key.startsWith("twitch:")&&config_.channels.contains(key))config_.sharedChatChannels.insert(key);
        }
        config_.excludedBots=readFilters("excludedBots",true);
        config_.excludedPrefixes=readFilters("excludedPrefixes",false);
        config_.port=qBound(1024,data["port"].toInt(5220),65535);
        config_.holdbackSeconds=qBound(0,data["holdbackSeconds"].toInt(),10);
        config_.replay=data["replay"].toBool();config_.rewardInput=data["rewardInput"].toBool();
        config_.token=data["token"].toString().toLatin1();
        static const QRegularExpression valid("^[a-f0-9]{64}$");
        if(!valid.match(QString::fromLatin1(config_.token)).hasMatch())
        {config_.token.clear();config_.stream=false;return;}
        QSet<QString> ids;
        for(const auto &row:data["namedGrants"].toArray())
        {
            if(config_.grants.size()>=16)break;
            const auto value=row.toObject();
            NamedGrant grant{value["id"].toString(),value["name"].toString(),value["scope"].toString(),value["audience"].toString().toLatin1()};
            if(ChatEventStream::validNamedGrant(grant,config_.channels)&&!ids.contains(grant.id))
            {ids.insert(grant.id);config_.grants.append(grant);}
        }
    }
    bool save(const BridgeConfig &c)
    {
        QJsonArray channels;
        for(const auto &key:c.channels)channels.append(key);
        const auto permissionArray=[](const QSet<QString> &rooms){
            auto sorted=QStringList(rooms.values());sorted.sort();
            return QJsonArray::fromStringList(sorted);
        };
        const QJsonObject permissions{{"reconnect",permissionArray(c.reconnectChannels)},
            {"clear-overlay",permissionArray(c.clearChannels)},{"send-message",permissionArray(c.sendChannels)}};
        QJsonArray grants;
        for(const auto &grant:c.grants)grants.append(QJsonObject{{"id",grant.id},{"name",grant.name},
            {"scope",grant.scope},{"audience",QString::fromLatin1(grant.audience)}});
        QSaveFile f(path_);
        if(!f.open(QIODevice::WriteOnly))return false;
        if(!f.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner))return false;
        const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"channels",channels},
            {"signals",c.signals},{"stream",c.stream},{"discovery",c.discovery},{"catalog",c.catalog},{"actions",c.actions},{"send",c.send},
            {"port",c.port},{"holdbackSeconds",c.holdbackSeconds},{"replay",c.replay},{"token",QString::fromLatin1(c.token)},{"namedGrants",grants},{"actionPermissions",permissions},
            {"excludedBots",permissionArray(c.excludedBots)},{"excludedPrefixes",permissionArray(c.excludedPrefixes)},{"rewardInput",c.rewardInput},{"sharedChatChannels",permissionArray(c.sharedChatChannels)}}).toJson();
        return f.write(bytes)==bytes.size() && f.commit();
    }
    void apply(const BridgeConfig &c)
    {
        // Revoke queued events and existing clients when the allowlist changes.
        states_.clear();holdbackTimer_.stop();held_.clear();heldBytes_=0;
        queueTimer_.stop();batchWindowUsed_=false;queue_.clear();publishedPaints_.clear();stream_.stop();config_=c;lastAction_.clear();seenMessages_.clear();seenOrder_.clear();
        if(c.stream && !c.channels.isEmpty() && !c.token.isEmpty() &&
            !stream_.listen(static_cast<quint16>(c.port),c.token))
            blog(LOG_WARNING,"[Chatterino7] chat event stream failed to bind");
        if(c.discovery&&stream_.listening())stream_.setDiscoveryChannels(c.channels,c.catalog);
        if(stream_.listening())
        {
            stream_.setNamedGrants(c.channels,c.grants);
            stream_.setReplayEnabled(c.replay);
        }
        pausedScopes_.intersect(c.channels);
        updateDemand();
        if(privacyPanel_&&privacyRefresh_)privacyRefresh_();
    }
    // Preserve v1 fields used by the current Overlay Kit validator. Only
    // omit optional rendition metadata when the full payload cannot fit.
    static QJsonObject compactArtwork(QJsonObject art)
    {
        art.remove("altUrls");
        art.remove("images");
        return art;
    }
    static void compactMessageArtwork(QJsonObject &event)
    {
        auto message=event["message"].toObject();
        if(message.isEmpty())return;
        QJsonArray fragments;
        for(const auto &entry:message["fragments"].toArray())
        {
            auto f=entry.toObject();
            if(f["emote"].isObject())f["emote"]=compactArtwork(f["emote"].toObject());
            for(const auto key:{"overlays","modifiers"})
            {
                if(!f[key].isArray())continue;
                QJsonArray layers;
                for(const auto &layer:f[key].toArray())layers.append(compactArtwork(layer.toObject()));
                f[key]=layers;
            }
            fragments.append(f);
        }
        message["fragments"]=fragments;
        event["message"]=message;
    }
    void publish(QJsonObject event)
    {
        const auto platform=event["platform"].toString(),channel=event["channelName"].toString();
        const auto scope=channelKey(platform,channel);
        if(!activeScopes_.contains(scope)||!privacyAllows(event))return;
        if(event["type"]=="message-pin")
        {
            const auto it=states_.constFind(scope);
            if(it!=states_.constEnd()&&(it->pinBlocked||it->removedPins.contains(event["data"].toObject()["messageId"].toString())))return;
        }
        purgeModeratedReplay(event);
        event["bridgeSequence"]=++sequence_;
        event["bridgeDropped"]=dropped_;
        event["bridgeOversizedDropped"]=oversizedDropped_;
        auto bytes=QJsonDocument(event).toJson(QJsonDocument::Compact);
        if(bytes.size()>65536&&event["message"].isObject())
        {
            compactMessageArtwork(event);
            event["bridgePayloadDegraded"]="artwork";
            bytes=QJsonDocument(event).toJson(QJsonDocument::Compact);
            if(bytes.size()>65536)
            {
                auto message=event["message"].toObject();
                if(message["text"].isString())
                {
                    // Keep the authoritative text, IDs, identity, alert
                    // metadata and moderation scope; never truncate JSON.
                    message["fragments"]=QJsonArray{QJsonObject{{"type","text"},{"text",message["text"]}}};
                    event["message"]=message;
                    event["bridgePayloadDegraded"]="text";
                    bytes=QJsonDocument(event).toJson(QJsonDocument::Compact);
                }
            }
        }
        if(bytes.size()>65536)
        {
            ++dropped_;++oversizedDropped_;
            if(config_.replay&&queuePriority(event)==2)stream_.resetReplay();
            // Exponential logging avoids flooding OBS logs; never log body,
            // event IDs, channel names, tokens or provider payload.
            if((oversizedDropped_&(oversizedDropped_-1))==0)
                blog(LOG_WARNING,"[Chatterino7] %lld bridge payloads exceeded the 64 KiB limit",
                    static_cast<long long>(oversizedDropped_));
            return;
        }
        if(platform=="twitch"||platform=="kick")observePublishedIdentity(event,scope);
        if(stream_.listening())stream_.publish(bytes,scope);
        if(!handler_ || !config_.signals)return;
        calldata_t cd;calldata_init(&cd);
        calldata_set_int(&cd,"sequence",sequence_);
        calldata_set_string(&cd,"type",qPrintable(event["type"].toString()));
        calldata_set_string(&cd,"platform",qPrintable(platform));
        calldata_set_string(&cd,"channel",qPrintable(channel));
        calldata_set_string(&cd,"json",bytes.constData());
        signal_handler_signal(handler_,EventSignal,&cd);
        calldata_free(&cd);
    }

    static QString bounded(calldata_t *data,const char *key,qsizetype max)
    {
        const char *value=nullptr;
        if(!calldata_get_string(data,key,&value) || !value)return {};
        return QString::fromUtf8(value).left(max);
    }
    static void onAction(void *,calldata_t *data)
    {
        std::lock_guard lock(mutex_);
        auto *self=active_;
        if(!self)return;
        auto id=bounded(data,"request_id",128);
        if(self->pendingActions_>=32)
        {
            if(self->rejectedActions_.size()<256)
                self->rejectedActions_.push_back(std::move(id));
            else ++self->unreportedRejections_;
            if(!self->rejectionDrainScheduled_)
            {
                self->rejectionDrainScheduled_=true;
                QMetaObject::invokeMethod(self,[self]{self->drainActionRejections();},Qt::QueuedConnection);
            }
            return;
        }
        auto action=bounded(data,"action",64);
        auto platform=bounded(data,"platform",16),channel=bounded(data,"channel",100);
        auto text=bounded(data,"text",501);
        ++self->pendingActions_;
        QMetaObject::invokeMethod(self,[self,id,action,platform,channel,text]{
            {
                std::lock_guard lock(mutex_);
                --self->pendingActions_;
            }
            self->perform(id,action,platform,channel,text);
        },Qt::QueuedConnection);
    }
    void drainActionRejections()
    {
        std::deque<QString> ids;
        quint64 unreported=0;
        {
            std::lock_guard lock(mutex_);
            ids.swap(rejectedActions_);
            unreported=unreportedRejections_;
            unreportedRejections_=0;
            rejectionDrainScheduled_=false;
        }
        // Do not emit a result inside the native action signal or under
        // mutex_: callbacks may themselves submit actions.
        for(const auto &id:ids)result(id,false,"action queue full");
        if(unreported)
            blog(LOG_WARNING,"[Chatterino7] %llu action rejection IDs exceeded the notification queue",
                static_cast<unsigned long long>(unreported));
    }
    void result(const QString &id,bool accepted,const QString &reason)
    {
        if(!handler_)return;
        calldata_t cd;calldata_init(&cd);
        calldata_set_string(&cd,"request_id",qPrintable(id));
        calldata_set_bool(&cd,"accepted",accepted);
        calldata_set_string(&cd,"reason",qPrintable(reason));
        signal_handler_signal(handler_,ResultSignal,&cd);
        calldata_free(&cd);
    }
    void perform(const QString &id,const QString &action,const QString &platform,
                 const QString &channel,const QString &text)
    {
        const auto key=channelKey(platform,channel);
        if(!config_.actions || !config_.channels.contains(key))
        {result(id,false,"action or channel not enabled");return;}
        if(action!="reconnect" && action!="send-message" && action!="clear-overlay"&&action!="pause-overlay"&&action!="resume-overlay")
        {result(id,false,"unsupported action");return;}
        const auto &allowed=action=="reconnect"?config_.reconnectChannels:
            action=="send-message"?config_.sendChannels:config_.clearChannels;
        if(!allowed.contains(key)||(action=="send-message"&&!config_.send))
        {result(id,false,"action not permitted for channel");return;}
        if(action=="pause-overlay"||action=="resume-overlay")
        {
            if(action=="resume-overlay"&&globalPrivacyPause_)
            {result(id,false,"global privacy pause active");return;}
            setPrivacyPaused(key,action=="pause-overlay");
            result(id,true,action=="pause-overlay"?"overlay paused":"overlay resumed");return;
        }
        if(action=="clear-overlay")
        {
            if(privacyPaused(key)){emergencyClear(key);result(id,true,"overlay clear requested");return;}
            const auto event=controlEvent(key.section(':',0,0),key.section(':',1),"overlay-clear",{});
            // A local presentation action never changes chat history or sends
            // any provider command. It can clear a disconnected overlay too.
            // Publish earlier queued events before the explicit clear so
            // a delayed notice cannot reappear after clearing the overlay.
            flushQueue();
            dispatch(event);result(id,true,"overlay clear requested");return;
        }
        auto *app=tryGetApp();
        if(!app){result(id,false,"chat unavailable");return;}
        std::shared_ptr<Channel> ch;
        const auto normalized=key.section(':',1);
        if(key.startsWith("twitch:"))ch=app->getTwitch()->getChannelOrEmpty(normalized);
        else if(key.startsWith("kick:"))ch=app->getKickChatServer()->findBySlug(normalized);
        else {result(id,false,"public chat is read-only; reconnect in its dock");return;}
        if(!ch || ch->isEmpty()){result(id,false,"channel not connected");return;}
        auto now=QDateTime::currentMSecsSinceEpoch();
        const auto rateKey=key+":"+action;
        if(lastAction_.contains(rateKey) && now-lastAction_[rateKey]<(action=="reconnect"?10000:1500))
        {result(id,false,"rate limited");return;}
        if(action=="reconnect")
        {
            if(!ch->canReconnect()){result(id,false,"reconnect unavailable");return;}
            lastAction_[rateKey]=now;ch->reconnect();result(id,true,"reconnect requested");return;
        }
        const auto plain=text.trimmed();
        if(!config_.send || !ch->canSendMessage() || !ch->isWritable() ||
            plain.isEmpty() || plain.size()>500 || plain.startsWith('/') || plain.startsWith('.') ||
            plain.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")))
        {result(id,false,"plain chat send not permitted");return;}
        lastAction_[rateKey]=now;
        ch->sendMessage(plain);
        result(id,true,"send requested; delivery not confirmed");
    }
};
} // namespace chatterino::obschat
