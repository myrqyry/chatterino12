// SPDX-License-Identifier: GPL-3.0-or-later
// Public anonymous room/session flow adapted from Moltorino
// EEVA-inc/Moltorino@5a6e433d8a5aecc487e9b7474230209870ddd88e (MIT).
// See LICENSES/Moltorino-MIT.txt.
#include "providers/tiktok/NativeTikTokSession.hpp"
#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkReply>
#include <QNetworkCookie>
#include <QUrlQuery>
#include <algorithm>
#include <atomic>
#include <mutex>

namespace chatterino {
struct NativeTikTokSession::DeliveryGate {
    std::mutex mutex;
    NativeTikTokSession *owner=nullptr;
};
class NativeTikTokListener final : public WebSocketListener
{
public:
    explicit NativeTikTokListener(std::shared_ptr<NativeTikTokSession::DeliveryGate> gate):gate_(std::move(gate)){}
    void onOpen() override {post([](auto *s){s->opened();});}
    void onTextMessage(QByteArray) override {}
    void onBinaryMessage(QByteArray bytes) override
    {
        if(pending_->fetch_add(1)>=8){
            pending_->fetch_sub(1);
            if(!overflow_.exchange(true))post([](auto *s){s->finish("Native TikTok input exceeded delivery limit.");});
            return;
        }
        auto batch=tiktok::decodeFrame(bytes);
        post([batch=std::move(batch),pending=pending_](auto *s) mutable {
            pending->fetch_sub(1);
            if(batch)s->receive(std::move(*batch));
            else s->finish("Invalid native TikTok frame.");
        });
    }
    void onClose(std::unique_ptr<WebSocketListener>) override
    {post([](auto *s){s->finish("TikTok LIVE disconnected.");});}
private:
    void post(auto action)
    {
        // owner outlives pool shutdown; queued events are removed by QObject
        // destruction. No queued callback is addressed to OBS's application.
        std::lock_guard lock(gate_->mutex);
        auto *owner=gate_->owner;
        if(!owner)return;
        QMetaObject::invokeMethod(owner,[gate=gate_,owner,action=std::move(action)]() mutable {
            {
                std::lock_guard lock(gate->mutex);
                if(gate->owner!=owner)return;
            }
            if(owner->active_)action(owner);
        },Qt::QueuedConnection);
    }
    std::shared_ptr<NativeTikTokSession::DeliveryGate> gate_;
    std::shared_ptr<std::atomic<int>> pending_=std::make_shared<std::atomic<int>>(0);
    std::atomic<bool> overflow_{false};
};
NativeTikTokSession::NativeTikTokSession(QString room,Event event,State state)
    :room_(std::move(room)),event_(std::move(event)),state_(std::move(state))
{
    deadline_.setSingleShot(true);
    connect(&deadline_,&QTimer::timeout,this,[this]{finish("TikTok connection timed out.");});
    heartbeat_.setInterval(10000);
    connect(&heartbeat_,&QTimer::timeout,this,[this]{
        if(!active_)return;
        if(traffic_.isValid()&&traffic_.elapsed()>60000){finish("TikTok LIVE stopped delivering traffic.");return;}
        socket_.sendBinary(tiktok::heartbeat(roomID_.toULongLong()));
    });
}
NativeTikTokSession::~NativeTikTokSession(){stop();}
void NativeTikTokSession::start()
{
    if(active_)return;
    active_=true;connected_=false;
    state_("connecting",{});
    deadline_.start(30000);
    resolve();
}
void NativeTikTokSession::stop()
{
    active_=false;connected_=false;deadline_.stop();heartbeat_.stop();
    if(reply_){auto *r=reply_.data();reply_.clear();r->disconnect(this);r->abort();delete r;}
    // Abort the underlying owned connection, then join the existing socket pool.
    // The listener posts only to this still-live QObject while the pool joins.
    if(gate_){std::lock_guard lock(gate_->mutex);gate_->owner=nullptr;}
    socket_.close();
    pool_.reset();
    gate_.reset();
    socket_=WebSocketHandle{};
    cookie_.clear();seen_.clear();order_.clear();
}
void NativeTikTokSession::finish(QString reason)
{
    if(!active_)return;
    stop();
    state_("disconnected",std::move(reason));
}
void NativeTikTokSession::request(QUrl url,QByteArray body,std::function<void(QByteArray,QNetworkReply*)> done)
{
    if(!active_||reply_)return;
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setRawHeader("User-Agent",tiktok::userAgent());
    req.setRawHeader("Accept-Language","en-US,en;q=0.9");
    req.setRawHeader("Referer","https://www.tiktok.com/");
    if(!cookie_.isEmpty())req.setRawHeader("Cookie",cookie_);
    if(!body.isNull()){
        req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
        req.setRawHeader("Origin","https://www.tiktok.com");
    }
    auto *r=body.isNull()?network_.get(req):network_.post(req,body);
    reply_=r;r->setReadBufferSize(256*1024);
    auto data=std::make_shared<QByteArray>();
    connect(r,&QNetworkReply::readyRead,this,[r,data]{
        data->append(r->readAll());
        if(data->size()>2*1024*1024)r->abort();
    });
    connect(r,&QNetworkReply::finished,this,[this,r,data,done=std::move(done)]{
        if(reply_!=r||!active_)return;
        reply_.clear();data->append(r->readAll());
        r->deleteLater();
        auto status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(status!=200||r->error()!=QNetworkReply::NoError||data->size()>2*1024*1024){
            finish(status==403||status==429?"TikTok declined or limited the public connection.":"TikTok public request failed.");
            return;
        }
        done(std::move(*data),r);
    });
}
void NativeTikTokSession::resolve()
{
    QUrl url("https://www.tiktok.com/api-live/user/room");
    QUrlQuery query;
    for(const auto &[key,value]:QList<QPair<QString,QString>>{
        {"aid","1988"},{"app_name","tiktok_web"},{"device_platform","web_pc"},{"app_language","en"},
        {"browser_language","en-US"},{"user_is_login","false"},{"uniqueId",room_},{"sourceType","54"},{"staleTime","600000"}})
        query.addQueryItem(key,value);
    url.setQuery(query);
    request(url,{},[this](QByteArray body,QNetworkReply*){
        const auto root=QJsonDocument::fromJson(body).object(),data=root["data"].toObject(),user=data["user"].toObject();
        bool valid=false;roomID_=user["roomId"].toString();const auto id=roomID_.toULongLong(&valid);
        if(root["statusCode"].toInt(-1)!=0||user["uniqueId"].toString().toLower()!=room_||!valid||!id||data["liveRoom"].toObject()["status"].toInt()!=2){
            finish("TikTok room is offline or unavailable.");return;
        }
        bootstrap();
    });
}
void NativeTikTokSession::bootstrap(bool registration,QJsonObject migration)
{
    QJsonObject options{{"aid",1988},{"service","www.tiktok.com"},{"union",false},{"unionHost",""},{"needFid",false},{"fid",""}};
    if(registration){if(!migration.isEmpty())options.insert("migrate_info",migration);}
    else options.insert("migrate_priority",0);
    request(QUrl(registration?"https://www.tiktok.com/ttwid/register/":"https://www.tiktok.com/ttwid/check/"),
        QJsonDocument(options).toJson(QJsonDocument::Compact),[this,registration](QByteArray body,QNetworkReply *r){
            for(const auto &[name,value]:r->rawHeaderPairs()){
                if(name.compare("Set-Cookie",Qt::CaseInsensitive)!=0)continue;
                for(const auto &cookie:QNetworkCookie::parseCookies(value)){
                    if(cookie.name()=="ttwid"&&cookie.isSecure()&&!cookie.value().isEmpty()&&cookie.value().size()<=4096&&!cookie.value().contains('\r')&&!cookie.value().contains('\n'))
                        cookie_=cookie.toRawForm(QNetworkCookie::NameAndValueOnly);
                }
            }
            const auto root=QJsonDocument::fromJson(body).object();const auto status=root["status_code"].toInt(-1);
            if(status==0&&!cookie_.isEmpty()){open();return;}
            if(!registration&&status>1001){bootstrap(true,root["migrate_info"].toObject());return;}
            finish("TikTok did not grant an anonymous session.");
        });
}
void NativeTikTokSession::open()
{
    if(!active_)return;
    pool_=std::make_unique<WebSocketPool>("tiktok-native");
    WebSocketOptions options;
    options.url=tiktok::socketUrl(roomID_);
    options.maxMessageBytes=tiktok::MAX_FRAME_BYTES;
    options.abortOnClose=true;
    options.headers={{"User-Agent",tiktok::userAgent().toStdString()},{"Cookie",cookie_.toStdString()},{"Origin","https://www.tiktok.com"},{"Referer","https://www.tiktok.com/"}};
    gate_=std::make_shared<DeliveryGate>();gate_->owner=this;
    socket_=pool_->createSocket(std::move(options),std::make_unique<NativeTikTokListener>(gate_));
    cookie_.clear();
}
void NativeTikTokSession::opened()
{
    if(!active_)return;
    traffic_.start();
    const auto id=roomID_.toULongLong();
    socket_.sendBinary(tiktok::heartbeat(id));
    socket_.sendBinary(tiktok::enterRoom(id));
    heartbeat_.start();
}
void NativeTikTokSession::receive(tiktok::Batch batch)
{
    if(!active_)return;
    traffic_.restart();
    if(!batch.acknowledgement.isEmpty())socket_.sendBinary(batch.acknowledgement);
    for(const auto &e:batch.events){
        if(!e.roomID.isEmpty()&&e.roomID!=roomID_)continue;
        if(e.kind==TikTokEvent::Kind::AccessDenied){finish("TikTok does not allow anonymous access to this room.");return;}
        if(e.kind==TikTokEvent::Kind::Control&&(e.value==3||e.value==4)){finish("TikTok LIVE ended.");return;}
    }
    if(std::ranges::any_of(batch.events,[this](const auto &e){return e.roomID==roomID_;})&&!connected_){connected_=true;deadline_.stop();state_("connected",{});}
    for(const auto &e:batch.events)if(connected_&&!e.historical&&!e.roomID.isEmpty()&&e.roomID==roomID_)emitEvent(e);
}
void NativeTikTokSession::emitEvent(const TikTokEvent &e)
{
    if(e.id.isEmpty())return;
    const auto key=QString::number(int(e.kind))+":"+e.id;
    if(seen_.contains(key))return;
    seen_.insert(key);order_.enqueue(key);
    while(order_.size()>2048)seen_.remove(order_.dequeue());
    const auto now=e.time.isValid()?e.time.toMSecsSinceEpoch():QDateTime::currentMSecsSinceEpoch();
    QJsonObject base{{"platform","tiktok"},{"channelName",room_},{"channelId",roomID_},{"origin","live"},{"timestamp",now},{"id",e.id}};
    QJsonObject user{{"platform","tiktok"},{"id",e.author.id},{"username",e.author.handle.isEmpty()?e.author.displayName:e.author.handle},{"displayName",e.author.displayName}};
    QJsonArray badges;
    auto role=[&](bool present,QString label,QString category){
        if(present)badges.append(QJsonObject{{"label",label},{"role",category}});
    };
    const auto hasScene=[&](int scene){
        return std::ranges::any_of(e.author.badges,[&](const auto &b){
            return b.scene==scene&&isTikTokImageUrl(QUrl(b.imageUrl));
        });
    };
    role(e.author.broadcaster&&!hasScene(12),"Host","authority");
    role(e.author.moderator&&!hasScene(1),"Moderator","authority");
    role(e.author.verified,"Verified","authority");
    role(e.author.subscriber&&!hasScene(4)&&!hasScene(7),"Subscriber","subscription");
    for(const auto &b:e.author.badges){
        if(badges.size()>=8)break;
        if(!isTikTokImageUrl(QUrl(b.imageUrl)))continue;
        const auto category=b.scene==1||b.scene==12?"authority":b.scene==4||b.scene==7?"subscription":"vanity";
        badges.append(QJsonObject{{"label",b.label.left(96)},{"role",category},{"imageUrl",b.imageUrl}});
    }
    user["badges"]=badges;
    using K=TikTokEvent::Kind;
    if(e.kind==K::Chat&&!e.author.id.isEmpty()&&!user["username"].toString().isEmpty()&&(!e.text.isEmpty()||!e.emotes.empty())){
        QString text=e.text;
        QJsonArray fragments;
        if(text.isEmpty()){
            for(const auto &emote:e.emotes){
                if(fragments.size()>=16)break;
                if(!isTikTokImageUrl(QUrl(emote.imageUrl)))continue;
                const QString label="[TikTok emote]";
                fragments.append(QJsonObject{{"text",label},{"imageUrl",emote.imageUrl}});
                text+=label;
            }
        }
        if(text.isEmpty())return;
        base["type"]="message";base["message"]=QJsonObject{{"id",e.id},{"user",user},{"text",text},{"fragments",fragments}};
        event_(base);
    }else if(e.kind==K::Gift&&e.gift&&e.value>0&&!e.author.id.isEmpty()){
        base["type"]="donation";base["user"]=user;base["data"]=QJsonObject{{"giftName",e.gift->name},{"count",qint64(e.value)}};event_(base);
    }else if(e.kind==K::Follow&&!e.author.id.isEmpty()){
        base["type"]="follow";base["user"]=user;event_(base);
    }else if(e.kind==K::Delete){
        for(const auto &id:e.deletedMessages){auto p=base;p["type"]="message-delete";p["data"]=QJsonObject{{"messageId",id}};event_(p);}
        for(const auto &id:e.deletedUsers){auto p=base;p["type"]="system";p["data"]=QJsonObject{{"kind","chat-clear-user"},{"targetUserId",id}};event_(p);}
    }
}
}
