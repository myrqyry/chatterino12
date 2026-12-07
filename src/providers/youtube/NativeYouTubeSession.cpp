// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/youtube/NativeYouTubeSession.hpp"
#include "providers/chatbus/PublicLivePacket.hpp"
#include <QUrlQuery>
namespace chatterino {
NativeYouTubeSession::NativeYouTubeSession(QString room,Event event,State state)
    :room_(std::move(room)),event_(std::move(event)),state_(std::move(state))
{
    pollTimer_.setSingleShot(true);deadline_.setSingleShot(true);
    connect(&pollTimer_,&QTimer::timeout,this,[this]{poll();});
    connect(&deadline_,&QTimer::timeout,this,[this]{finish("YouTube request timed out.");});
}
NativeYouTubeSession::~NativeYouTubeSession(){stop();}
void NativeYouTubeSession::start()
{
    if(active_)return;
    active_=true;first_=true;state_("connecting",{});
    request(QUrl(publiclive::youtubeRoomUrl(room_)),{},[this](QByteArray body){
        page_=youtube::parsePage(body,room_);
        if(!page_){finish("YouTube public live chat unavailable or unsupported page.");return;}
        poll();
    });
}
void NativeYouTubeSession::stop()
{
    active_=false;pollTimer_.stop();deadline_.stop();
    if(reply_){auto *r=reply_.data();reply_.clear();r->disconnect(this);r->abort();delete r;}
    page_.reset();seen_.clear();order_.clear();
}
void NativeYouTubeSession::finish(QString reason)
{
    if(!active_)return;
    stop();state_("disconnected",std::move(reason));
}
void NativeYouTubeSession::request(QUrl url,QByteArray body,std::function<void(QByteArray)> done)
{
    if(!active_||reply_)return;
    constexpr qsizetype cap=4*1024*1024;
    QNetworkRequest req(url);
    req.setTransferTimeout(20000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setRawHeader("User-Agent","Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36");
    req.setRawHeader("Accept-Language","en-US,en;q=0.9");
    if(!body.isNull()){
        req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
        req.setRawHeader("Origin","https://www.youtube.com");
        req.setRawHeader("Referer","https://www.youtube.com/");
    }
    auto *r=body.isNull()?network_.get(req):network_.post(req,body);
    reply_=r;r->setReadBufferSize(256*1024);deadline_.start(25000);
    auto data=std::make_shared<QByteArray>();
    connect(r,&QNetworkReply::readyRead,this,[r,data]{
        data->append(r->readAll());if(data->size()>cap)r->abort();
    });
    connect(r,&QNetworkReply::finished,this,[this,r,data,done=std::move(done)]{
        if(!active_||reply_!=r)return;
        reply_.clear();deadline_.stop();data->append(r->readAll());
        const auto status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool valid=status==200&&r->error()==QNetworkReply::NoError&&data->size()<=cap;
        r->deleteLater();
        if(!valid){finish(status==403||status==429?"YouTube declined or rate-limited the public request.":"YouTube public request failed.");return;}
        done(std::move(*data));
    });
}
void NativeYouTubeSession::poll()
{
    if(!active_||!page_)return;
    QUrl url("https://www.youtube.com/youtubei/v1/live_chat/get_live_chat");
    QUrlQuery q;q.addQueryItem("key",page_->key);q.addQueryItem("prettyPrint","false");url.setQuery(q);
    QJsonObject body{{"context",page_->context},{"continuation",page_->continuation}};
    request(url,QJsonDocument(body).toJson(QJsonDocument::Compact),[this](QByteArray bytes){
        auto batch=youtube::parseBatch(QJsonDocument::fromJson(bytes).object(),room_);
        if(!batch){finish("YouTube returned unsupported live chat data.");return;}
        if(first_)state_("connected",{});
        // The first response is history. Remember its IDs but do not replay it.
        for(auto &e:batch->events){
            const auto id=e["id"].toString();
            if(!id.isEmpty()){
                if(seen_.contains(id))continue;
                seen_.insert(id);order_.enqueue(id);
                while(order_.size()>4096)seen_.remove(order_.dequeue());
            }
            if(!first_)event_(std::move(e));
        }
        first_=false;
        if(batch->next.isEmpty()){finish("YouTube Live chat ended.");return;}
        page_->continuation=std::move(batch->next);
        pollTimer_.start(batch->delay);
    });
}
}
