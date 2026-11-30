#include "providers/seventv/SeventvPaints.hpp"
#include "obs/NamePaint.hpp"

#include "Application.hpp"
#include "common/network/NetworkRequest.hpp"
#include "common/network/NetworkResult.hpp"
#include "messages/Image.hpp"
#include "providers/seventv/eventapi/Dispatch.hpp"
#include "providers/seventv/paints/LinearGradientPaint.hpp"
#include "providers/seventv/paints/PaintDropShadow.hpp"
#include "providers/seventv/paints/RadialGradientPaint.hpp"
#include "providers/seventv/paints/UrlPaint.hpp"
#include "singletons/WindowManager.hpp"
#include "util/DebugCount.hpp"
#include "util/PostToThread.hpp"
#include "util/Variant.hpp"

#include <QUrlQuery>
#include <cmath>
#include <limits>
#include <QPainter>
#include <QPixmap>
#include <numbers>

namespace {
using namespace chatterino;
using namespace Qt::Literals;

QColor rgbaToQColor(const uint32_t color)
{
    auto red = (int)((color >> 24) & 0xFF);
    auto green = (int)((color >> 16) & 0xFF);
    auto blue = (int)((color >> 8) & 0xFF);
    auto alpha = (int)(color & 0xFF);

    return {red, green, blue, alpha};
}

std::optional<QColor> parsePaintColor(const QJsonValue &color)
{
    if (!color.isDouble())
        return std::nullopt;
    const auto value=color.toInteger(std::numeric_limits<qint64>::min());
    if(value<INT32_MIN || value>UINT32_MAX)
        return std::nullopt;
    return rgbaToQColor(static_cast<uint32_t>(value));
}

std::optional<QGradientStops> parsePaintStops(const QJsonArray &stops)
{
    if(stops.size()<2 || stops.size()>128)
        return std::nullopt;
    QGradientStops parsedStops;
    double lastStop=-1;
    for(const auto &stop:stops)
    {
        const auto object=stop.toObject();
        const auto color=parsePaintColor(object["color"]);
        const auto position=object["at"].toDouble(NAN);
        if(!color || !std::isfinite(position) || position<0 || position>1 || position<lastStop)
            return std::nullopt;
        lastStop=position;
        // Preserve hard edges where Qt permits it without pushing a stop
        // outside [0,1]. At the upper endpoint move the preceding stop
        // just below the final one instead.
        if(!parsedStops.empty() && position<=parsedStops.back().first)
        {
            if(position==1.0)
            {
                if(parsedStops.size()>1 && parsedStops[parsedStops.size()-2].first>=1.0-1e-7)
                    parsedStops.removeLast();
                else parsedStops.back().first=1.0-1e-7;
                parsedStops.append({position,*color});
            }
            else
                parsedStops.append({std::min(1.0,parsedStops.back().first+1e-7),*color});
        }
        else parsedStops.append({position,*color});
    }
    if(parsedStops.size()<2 || parsedStops.front().first>=parsedStops.back().first)
        return std::nullopt;
    return parsedStops;
}

std::vector<PaintDropShadow> parseDropShadows(const QJsonArray &dropShadows)
{
    std::vector<PaintDropShadow> result;
    for(const auto &shadow:dropShadows)
    {
        if(result.size()>=16)break;
        const auto object=shadow.toObject();
        const auto x=object["x_offset"].toDouble(NAN),y=object["y_offset"].toDouble(NAN),
                   radius=object["radius"].toDouble(NAN);
        const auto color=parsePaintColor(object["color"]);
        if(!color || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(radius) ||
           std::abs(x)>100 || std::abs(y)>100 || radius<=0 || radius>100)continue;
        result.emplace_back(x,y,radius,*color);
    }
    return result;
}

// Composite the validated V4 layers bottom-to-top, using the same order
// as Overlay Kit. Paint::getPixmap clips the texture to the username glyphs.
class LayeredPaint final : public Paint
{
    struct Layer
    {
        QJsonObject spec;
        ImagePtr image;
    };
    std::vector<Layer> layers_;
    std::vector<PaintDropShadow> shadows_;
public:
    explicit LayeredPaint(const QJsonObject &wire):Paint(wire["id"].toString())
    {
        for(const auto &v:wire["layers"].toArray())
        {
            auto layer=v.toObject();
            ImagePtr image;
            if(layer["kind"]=="image")image=Image::fromUrl({layer["url"].toString()},1);
            layers_.push_back({layer,std::move(image)});
        }
        for(const auto &v:wire["shadows"].toArray())
        {
            auto s=v.toObject();
            shadows_.emplace_back(s["xOffset"].toDouble(),s["yOffset"].toDouble(),
                s["radius"].toDouble(),QColor::fromRgba(static_cast<QRgb>(s["color"].toInteger())));
        }
    }
    const std::vector<PaintDropShadow> &getDropShadows() const override{return shadows_;}
    bool animated() const override
    {
        return std::any_of(layers_.begin(),layers_.end(),[](const auto &l){return l.image&&l.image->animated();});
    }
    QBrush asBrush(QColor userColor,QRectF drawingRect) const override
    {
        if(drawingRect.isEmpty()||drawingRect.width()>4096||drawingRect.height()>512)return userColor;
        QPixmap texture(drawingRect.size().toSize());
        if(texture.isNull())return userColor;
        texture.fill(userColor);
        QPainter painter(&texture);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF rect(texture.rect());
        for(const auto &layer:layers_)
        {
            auto s=layer.spec;
            painter.setOpacity(s["opacity"].toDouble(1));
            if(s["kind"]=="solid")
            {
                painter.fillRect(rect,QColor::fromRgba(static_cast<QRgb>(s["color"].toInteger())));
                continue;
            }
            if(layer.image)
            {
                if(auto pixmap=layer.image->pixmapOrLoad())painter.drawPixmap(rect,*pixmap,QRectF(pixmap->rect()));
                continue;
            }
            const auto stops=s["stops"].toArray();
            const auto first=stops.first().toObject()["at"].toDouble(),last=stops.last().toObject()["at"].toDouble();
            const bool repeat=s["repeating"].toBool();
            auto applyStops=[&](QGradient &g){
                g.setSpread(repeat?QGradient::RepeatSpread:QGradient::PadSpread);
                for(const auto &v:stops)
                {
                    auto stop=v.toObject();auto at=stop["at"].toDouble();
                    g.setColorAt(repeat?(at-first)/(last-first):at,QColor::fromRgba(static_cast<QRgb>(stop["color"].toInteger())));
                }
            };
            if(s["kind"]=="linear")
            {
                auto angle=s["angle"].toDouble()*std::numbers::pi/180;
                QPointF direction(std::sin(angle),-std::cos(angle));
                auto extent=(std::abs(direction.x())*rect.width()+std::abs(direction.y())*rect.height())/2;
                QLineF axis(rect.center()-direction*extent,rect.center()+direction*extent);
                QLinearGradient g(repeat?axis.pointAt(first):axis.p1(),repeat?axis.pointAt(last):axis.p2());
                applyStops(g);painter.fillRect(rect,g);
            }
            else
            {
                // Elliptical gradients use a normalized circular brush
                // scaled to the destination rectangle.
                const auto radius=std::hypot(rect.width(),rect.height())/2;
                if(s["shape"]=="ellipse")
                {
                    QRadialGradient g(QPointF(0,0),repeat?last:1);
                    applyStops(g);
                    QBrush brush(g);QTransform transform;
                    transform.translate(rect.center().x(),rect.center().y());
                    transform.scale(rect.width()/std::sqrt(2.0),rect.height()/std::sqrt(2.0));
                    brush.setTransform(transform);painter.fillRect(rect,brush);
                }
                else
                {
                    QRadialGradient g(rect.center(),radius*(repeat?last:1));
                    applyStops(g);painter.fillRect(rect,g);
                }
            }
        }
        painter.end();
        QBrush brush(texture);
        QTransform transform;transform.translate(drawingRect.x(),drawingRect.y());
        brush.setTransform(transform);return brush;
    }
};

std::optional<std::shared_ptr<Paint>> parsePaint(const QJsonObject &paintJson)
{
    if(paintJson["data"].toObject().contains("layers"))
    {
        auto wire=obschat::normalizeV4NamePaint(paintJson);
        if(wire.isEmpty())return std::nullopt;
        return std::make_shared<LayeredPaint>(wire);
    }
    const QString name = paintJson["name"].toString();
    const QString id = paintJson["id"].toString();

    const auto color = parsePaintColor(paintJson["color"]);
    const bool repeat = paintJson["repeat"].toBool();
    const float angle = (float)paintJson["angle"].toDouble();

    const auto stops = parsePaintStops(paintJson["stops"].toArray());

    const auto shadows = parseDropShadows(paintJson["shadows"].toArray());

    const QString function = paintJson["function"].toString();
    if (function == "LINEAR_GRADIENT" || function == "linear-gradient")
    {
        if(!stops || !std::isfinite(angle) || std::abs(angle)>3600) return std::nullopt;
        return std::make_shared<LinearGradientPaint>(name, id, color, *stops,
                                                     repeat, angle, shadows);
    }

    if (function == "RADIAL_GRADIENT" || function == "radial-gradient")
    {
        if(!stops) return std::nullopt;
        return std::make_shared<RadialGradientPaint>(name, id, *stops, repeat,
                                                     shadows);
    }

    if (function == "URL" || function == "url")
    {
        const QString url = obschat::publicImage(paintJson["image_url"].toString());
        if(url.isEmpty())return std::nullopt;
        const ImagePtr image = Image::fromUrl({url}, 1);
        if (image == nullptr)
        {
            return std::nullopt;
        }

        return std::make_shared<UrlPaint>(name, id, image, shadows);
    }

    return std::nullopt;
}

}  // namespace

namespace chatterino {

SeventvPaints::SeventvPaints() = default;

std::shared_ptr<Paint> SeventvPaints::getPaint(const QString &userName,
                                               bool kick) const
{
    std::shared_lock lock(this->mutex_);

    const auto &map=kick?this->kickPaintMap_:this->twitchPaintMap_;
    auto assignment=map.find(userName.toLower());
    if(assignment==map.end())return nullptr;
    auto it=this->knownPaints_.find(assignment->second);
    return it==this->knownPaints_.end()?nullptr:it->second;
}

QJsonObject SeventvPaints::getNamePaint(const QString &userName,bool kick) const
{
    std::shared_lock lock(this->mutex_);
    const auto &map=kick?this->kickPaintMap_:this->twitchPaintMap_;
    auto assignment=map.find(userName.toLower());
    if(assignment==map.end())return {};
    auto paint=this->knownNamePaints_.find(assignment->second);
    return paint==this->knownNamePaints_.end()?QJsonObject{}:paint->second;
}

void SeventvPaints::addPaint(const QJsonObject &paintJson)
{
    const auto paintID = paintJson["id"].toString();
    if(paintID.isEmpty() || paintID.size()>128)return;

    std::unique_lock lock(this->mutex_);

    auto wire=obschat::normalizeNamePaint(paintJson);
    auto old=this->knownNamePaints_.find(paintID);
    // A V3 presence replay must not replace a richer V4 definition.
    if(old!=this->knownNamePaints_.end() &&
       (old->second==wire || (old->second.contains("layers") && !wire.contains("layers"))))return;
    auto paint=parsePaint(paintJson);
    if(!paint)return;
    if(!this->knownPaints_.contains(paintID))DebugCount::increase(DebugObject::SeventvPaints);
    this->knownPaints_[paintID]=*paint;
    if(!wire.isEmpty())this->knownNamePaints_[paintID]=std::move(wire);
    else this->knownNamePaints_.erase(paintID);
    lock.unlock();
    postToThread([]{
        if(auto *app=tryGetApp();app&&!isAppAboutToQuit())app->getWindows()->invalidateChannelViewBuffers();
    });
}

void SeventvPaints::assignPaintToUsers(
    const QString &paintID, std::span<const seventv::eventapi::User> users)
{
    std::unique_lock lock(this->mutex_);

    if(paintID.isEmpty()||paintID.size()>128)return;

    bool changed = false;
    int64_t nAdded = 0;
    auto addToMap = [&](auto &map, const QString &username) {
        auto key=username.toLower();if(key.isEmpty()||key.size()>100)return;
        auto it = map.find(key);
        if (it == map.end())
        {
            map.emplace(key, paintID);
            changed = true;
            nAdded++;
        }
        else if (it->second != paintID)
        {
            it->second = paintID;
            changed = true;
        }
    };
    for (const auto &user : users)
    {
        std::visit(variant::Overloaded{
                       [&](const seventv::eventapi::TwitchUser &u) {
                           addToMap(this->twitchPaintMap_, u.userName);
                       },
                       [&](const seventv::eventapi::KickUser &u) {
                           addToMap(this->kickPaintMap_, u.userName);
                       },
                   },
                   user);
    }

    if (nAdded > 0)
    {
        DebugCount::increase(DebugObject::SeventvPaintAssignments, nAdded);
    }

    if (changed)
    {
        postToThread([] {
            if(auto *app=tryGetApp();app&&!isAppAboutToQuit())app->getWindows()->invalidateChannelViewBuffers();
        });
    }
}

void SeventvPaints::clearPaintFromUsers(
    const QString &paintID, std::span<const seventv::eventapi::User> users)
{
    std::unique_lock lock(this->mutex_);

    int64_t nRemoved = 0;
    auto removeFromMap = [&](auto &map, const QString &username) {
        const auto it = map.find(username.toLower());
        if (it != map.end() && it->second == paintID)
        {
            map.erase(it);
            nRemoved++;
        }
    };
    for (const auto &user : users)
    {
        std::visit(variant::Overloaded{
                       [&](const seventv::eventapi::TwitchUser &u) {
                           removeFromMap(this->twitchPaintMap_, u.userName);
                       },
                       [&](const seventv::eventapi::KickUser &u) {
                           removeFromMap(this->kickPaintMap_, u.userName);
                       },
                   },
                   user);
    }

    if (nRemoved > 0)
    {
        DebugCount::decrease(DebugObject::SeventvPaintAssignments, nRemoved);
        postToThread([] {
            if(auto *app=tryGetApp();app&&!isAppAboutToQuit())app->getWindows()->invalidateChannelViewBuffers();
        });
    }
}

void SeventvPaints::requestV4Paint(const QString &paintId,const QString &platform,const QString &userId)
{
    if(isAppAboutToQuit()||paintId.isEmpty()||paintId.size()>128||
       (platform!="TWITCH"&&platform!="KICK")||userId.isEmpty()||userId.size()>24||
       !std::all_of(userId.begin(),userId.end(),[](QChar c){return c>='0'&&c<='9';}))return;
    using namespace std::chrono;
    auto now=steady_clock::now();
    std::erase_if(v4RetryAt_,[now](const auto &entry){return entry.second<=now;});
    if(v4RetryAt_.contains(paintId)||v4RetryAt_.size()>=512||v4Queue_.size()>=64)return;
    // Reserve before queuing to deduplicate repeated presence events.
    v4RetryAt_[paintId]=now+minutes(5);
    v4Queue_.push_back({paintId,platform,userId});
    drainV4Queue();
}

void SeventvPaints::drainV4Queue()
{
    if(v4Busy_||isAppAboutToQuit())return;
    using namespace std::chrono_literals;
    while(!v4Queue_.empty())
    {
        auto request=std::move(v4Queue_.front());v4Queue_.pop_front();
        {
            std::shared_lock lock(mutex_);
            auto assigned=[&](const auto &map){return std::any_of(map.begin(),map.end(),
                [&](const auto &entry){return entry.second==request.paintId;});};
            if(!assigned(twitchPaintMap_)&&!assigned(kickPaintMap_))continue;
        }
        // Query the active paint only, rather than user inventory. No
        // credentials, account information or chat text are sent.
        const QString query=QStringLiteral(R"GQL(query NativePaint($platform: Platform!, $id: String!) {
            users { userByConnection(platform: $platform, platformId: $id) { style { activePaint {
              id name data { layers { id opacity ty { __typename
                ... on PaintLayerTypeSingleColor { color { hex } }
                ... on PaintLayerTypeLinearGradient { angle repeating stops { at color { hex } } }
                ... on PaintLayerTypeRadialGradient { repeating shape stops { at color { hex } } }
                ... on PaintLayerTypeImage { images { url scale frameCount } }
              } } shadows { offsetX offsetY blur color { hex } } }
            } } } }
        })GQL");
        v4Busy_=true;
        NetworkRequest(std::string("https://7tv.io/v4/gql"),NetworkRequestType::Post)
            .json(QJsonObject{{"operationName","NativePaint"},{"query",query},
                {"variables",QJsonObject{{"platform",request.platform},{"id",request.userId}}}})
            .hideRequestBody()
            .timeout(10000)
            .onSuccess([id=request.paintId](const NetworkResult &result){
                auto *app=tryGetApp();
                if(!app||isAppAboutToQuit()||result.getData().size()>262144)return;
                auto paint=obschat::activeV4Paint(result.parseJson(),id);
                if(!paint.isEmpty())app->getSeventvPaints()->addPaint(paint);
            })
            .finally([]{
                // Use the module-owned timer so shutdown cancels pending work.
                AsyncRuntime::schedule(1s,[]{
                    if(auto *app=tryGetApp();app&&!isAppAboutToQuit()){
                        auto *manager=app->getSeventvPaints();
                        manager->v4Busy_=false;
                        manager->drainV4Queue();
                    }
                });
            }).execute();
        return;
    }
}

}  // namespace chatterino
