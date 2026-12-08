// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatEvent.hpp"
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
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSpinBox>
#include <QPushButton>
#include <QJsonDocument>
#include <QDir>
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
    int port=5220;
    QByteArray token;
};

class ChatBridge final : public QObject
{
public:
    ChatBridge(QString path,signal_handler_t *handler)
        : path_(std::move(path)),handler_(handler)
    {
        load();
        apply(config_);
        {
            std::lock_guard lock(mutex_);
            active_=this;
        }
        if(handler_) signal_handler_connect(handler_,ActionSignal,&ChatBridge::onAction,nullptr);
        ChatEventObserver::set([this](const Channel &ch,const QString &kind,
            const MessagePtr &msg,const QString &target,std::optional<MessageFlags> flags){
            observe(ch,kind,msg,target,flags);
        });
        ChatEventObserver::setStructured([this](const Channel &ch,QJsonObject event){enqueue(ch,std::move(event));});
        connect(&providerTimer_,&QTimer::timeout,this,[this]{refreshProviderExports();});
        providerTimer_.setInterval(30000);
        providerTimer_.start();
        connect(&paintTimer_,&QTimer::timeout,this,[this]{refreshPublishedPaints();});
        paintTimer_.setInterval(1000);
        paintTimer_.start();
        connect(&audienceTimer_,&QTimer::timeout,this,[this]{publishAudience();});
        audienceTimer_.setInterval(200);
        audienceTimer_.start();

        if(auto *app=tryGetApp())
        {
            auto &accounts=app->getAccounts()->twitch;
            accountSignals_.managedConnect(accounts.currentUserAboutToChange,
                [this](const auto &,const auto &){rewardSubscription_.reset();});
            accountSignals_.managedConnect(accounts.currentUserChanged,[this]{
                QTimer::singleShot(0,this,[this]{refreshProviderExports();});
            });
        }
        refreshProviderExports();
        HostSettingsPage::factory = [this]{ return createSettingsPage(); };
    }
    ~ChatBridge() override
    {
        audienceTimer_.stop();paintTimer_.stop();providerTimer_.stop();rewardSubscription_.reset();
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
    }

    void observe(const Channel &ch,const QString &kind,const MessagePtr &msg,
                 const QString &target,std::optional<MessageFlags> flags)
    {
        const QString platform=ch.getType()==Channel::Type::Kick?"kick":"twitch";
        const auto channel=ch.getName();
        if((!config_.signals && !stream_.listening()) ||
            !config_.channels.contains(channelKey(platform,channel)))return;
        QJsonObject event;
        if(kind=="message" && msg)
        {
            event=messageEvent(platform,channel,*msg,flags);
            if(!event.isEmpty())
                if(auto *app=tryGetApp();app && app->getSeventvPaints())
                    attachNamePaint(event,app->getSeventvPaints()->getNamePaint(msg->loginName,platform=="kick"));
        }
        else event=controlEvent(platform,channel,kind,target);
        enqueue(ch,std::move(event));
    }

    void enqueue(const Channel &ch,QJsonObject event)
    {
        const QString platform=ch.getType()==Channel::Type::Kick?"kick":
            ch.getType()==Channel::Type::YouTube?"youtube":
            ch.getType()==Channel::Type::TikTok?"tiktok":
            ch.getType()==Channel::Type::Twitch?"twitch":QString{};
        const auto channel=ch.getName();
        if(platform.isEmpty() || event.isEmpty() || (!config_.signals && !stream_.listening()) ||
           !config_.channels.contains(channelKey(platform,channel)) ||
           event["platform"].toString()!=platform ||
           channelKey(platform,event["channelName"].toString())!=channelKey(platform,channel))return;
        QString channelId;
        if(auto *t=dynamic_cast<const TwitchChannel *>(&ch))channelId=t->roomId();
        else if(auto *k=dynamic_cast<const KickChannel *>(&ch); k && k->channelID())channelId=QString::number(k->channelID());
        if(!channelId.isEmpty()){
            event["channelId"]=channelId;
            if(event.contains("message")){auto m=event["message"].toObject();m["channelId"]=channelId;event["message"]=m;}
        }
        auto data=event["data"].toObject();
        if(!data.contains("source"))data["source"]="chatterino-native";
        event["data"]=data;
        if(queue_.size()>=256){++dropped_;return;}
        if(!event["id"].toString().isEmpty())
        {
            // The live notice precedes the rendered body in the same GUI turn.
            // Merge only matching subscription IDs, retaining resolved artwork.
            if(event.contains("message") && event["type"].toString()=="subscription" && platform=="twitch")
            {
                for(auto &pending:queue_)
                {
                    if(pending["type"].toString()=="subscription" &&
                       pending["id"]==event["id"] && pending["platform"]==event["platform"] &&
                       pending["channelName"]==event["channelName"] && !pending.contains("message"))
                    {
                        if(!pending["data"].toObject()["anonymous"].toBool())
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
                        return;
                    }
                }
            }
            auto key=channelKey(platform,channel)+":"+event["type"].toString()+":"+event["id"].toString();
            if(seenMessages_.contains(key))return;
            if(seenOrder_.size()>=4096)
            {
                seenMessages_.remove(seenOrder_.front());seenOrder_.pop_front();
            }
            seenMessages_.insert(key);seenOrder_.push_back(key);
        }
        queue_.push_back(std::move(event));
        if(!scheduled_)
        {
            scheduled_=true;
            QTimer::singleShot(0,this,[this]{
                scheduled_=false;
                auto batch=std::move(queue_);queue_.clear();
                for(auto &event:batch)publish(event);
            });
        }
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
        auto *actions = new SCheckBox("Accept native reconnect and overlay-clear actions",d);
        auto *send = new SCheckBox("Allow native actions to send plain chat text",d);
        auto *port = new QSpinBox(d);port->setRange(1024,65535);
        auto *status = new SLabel(d);status->setWordWrap(true);
        auto *rotate = new SCheckBox("Rotate access tokens on save (revokes existing links)",d);
        auto *copy = new QPushButton("Copy event endpoint",d);
        auto *editor = new QPushButton("Copy Overlay Kit editor link",d);
        auto *studio = new QPushButton("Open Overlay Kit Studio",d);
        auto refresh = [this,status,copy,editor] {
            status->setText(config_.stream ? (stream_.listening() ?
                "Loopback stream listening; only selected channels are shared." :
                "Stream could not bind. Choose another port and save.") : "Overlay stream disabled.");
            copy->setEnabled(stream_.listening());editor->setEnabled(stream_.listening());
        };
        auto reload = [=,this] {
            auto sorted=QStringList(config_.channels.values());sorted.sort();
            channels->setText(sorted.join(", "));
            signals->setChecked(config_.signals);stream->setChecked(config_.stream);
            discovery->setChecked(config_.discovery);catalog->setChecked(config_.catalog);catalog->setEnabled(config_.discovery);actions->setChecked(config_.actions);
            send->setChecked(config_.send);port->setValue(config_.port);rotate->setChecked(false);
            refreshRooms();refresh();
        };
        form->addRow("Shared channels",channels);
        form->addRow("Open chat rooms",roomRow);
        form->addRow(signals);form->addRow(stream);form->addRow(discovery);form->addRow(catalog);
        form->addRow("Local port",port);form->addRow(actions);form->addRow(send);
        form->addRow(status);form->addRow(rotate);form->addRow(copy);form->addRow(editor);form->addRow(studio);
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
            next.signals=signals->isChecked();next.stream=stream->isChecked();next.discovery=discovery->isChecked();next.catalog=catalog->isChecked();
            next.actions=actions->isChecked();next.send=send->isChecked();next.port=port->value();
            if(next.channels==config_.channels&&next.signals==config_.signals&&next.stream==config_.stream&&
               next.discovery==config_.discovery&&next.catalog==config_.catalog&&next.actions==config_.actions&&next.send==config_.send&&
               next.port==config_.port&&!rotate->isChecked())return true;
            if(next.token.isEmpty()||rotate->isChecked())next.token=randomToken();
            if(!save(next)){status->setText("Could not save event bridge settings.");return false;}
            apply(next);refreshProviderExports();reload();return true;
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
        connect(studio,&QPushButton::clicked,page,[]{
            QDesktopServices::openUrl(QUrl("https://myrqyry.github.io/overlay-kit/"));
        });
        reload();
        return page;
    }

private:
    QString path_;
    signal_handler_t *handler_;
    BridgeConfig config_;
    ChatEventStream stream_;
    QTimer providerTimer_;
    QTimer paintTimer_;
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
        if(!app||isAppAboutToQuit()||(!config_.signals&&!stream_.listening()))return;
        const auto now=QDateTime::currentMSecsSinceEpoch();
        std::erase_if(publishedPaints_,[&](const auto &p){return p.expires<=now||!config_.channels.contains(p.scope);});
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
        if(!app||isAppAboutToQuit()||(!config_.signals&&!stream_.listening()))
        {rewardSubscription_.reset();return;}
        auto account=app->getAccounts()->twitch.getCurrent();
        if(!account||account->isAnon()){rewardSubscription_.reset();return;}
        std::optional<eventsub::SubscriptionRequest> request;
        for(const auto &key:config_.channels)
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
    std::deque<QJsonObject> queue_;
    bool scheduled_=false;
    qint64 sequence_=0;
    qint64 dropped_=0;
    int pendingActions_=0;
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
        if(!f.open(QIODevice::ReadOnly) || f.size()>16384)return;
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
        config_.port=qBound(1024,data["port"].toInt(5220),65535);
        config_.token=data["token"].toString().toLatin1();
        static const QRegularExpression valid("^[a-f0-9]{64}$");
        if(!valid.match(QString::fromLatin1(config_.token)).hasMatch())
        {config_.token.clear();config_.stream=false;}
    }
    bool save(const BridgeConfig &c)
    {
        QJsonArray channels;
        for(const auto &key:c.channels)channels.append(key);
        QSaveFile f(path_);
        if(!f.open(QIODevice::WriteOnly))return false;
        if(!f.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner))return false;
        const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"channels",channels},
            {"signals",c.signals},{"stream",c.stream},{"discovery",c.discovery},{"catalog",c.catalog},{"actions",c.actions},{"send",c.send},
            {"port",c.port},{"token",QString::fromLatin1(c.token)}}).toJson();
        return f.write(bytes)==bytes.size() && f.commit();
    }
    void apply(const BridgeConfig &c)
    {
        // Revoke queued events and existing clients when the allowlist changes.
        queue_.clear();publishedPaints_.clear();stream_.stop();config_=c;lastAction_.clear();seenMessages_.clear();seenOrder_.clear();
        if(c.stream && !c.channels.isEmpty() && !c.token.isEmpty() &&
            !stream_.listen(static_cast<quint16>(c.port),c.token))
            blog(LOG_WARNING,"[Chatterino7] chat event stream failed to bind");
        if(c.discovery&&stream_.listening())stream_.setDiscoveryChannels(c.channels,c.catalog);
    }
    void publish(QJsonObject event)
    {
        event["bridgeSequence"]=++sequence_;
        event["bridgeDropped"]=dropped_;
        const auto bytes=QJsonDocument(event).toJson(QJsonDocument::Compact);
        if(bytes.size()>65536)return;
        const auto platform=event["platform"].toString(),channel=event["channelName"].toString();
        const auto scope=channelKey(platform,channel);
        if(!config_.channels.contains(scope))return;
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
        if(!self || self->pendingActions_>=32)return;
        auto id=bounded(data,"request_id",128),action=bounded(data,"action",64);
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
        if(action!="reconnect" && action!="send-message" && action!="clear-overlay")
        {result(id,false,"unsupported action");return;}
        if(action=="clear-overlay")
        {
            const auto event=controlEvent(key.section(':',0,0),key.section(':',1),"overlay-clear",{});
            // A local presentation action never changes chat history or sends
            // any provider command. It can clear a disconnected overlay too.
            publish(event);result(id,true,"overlay clear requested");return;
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
