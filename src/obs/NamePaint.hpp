// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "obs/ChatEvent.hpp"
#include <cmath>

namespace chatterino::obschat {
// Chatterino's v3 paint parser consumes packed RGBA. Chatbus's display
// contract consumes ARGB. Rotate bytes explicitly, including signed int32.
inline std::optional<qint64> paintColor(const QJsonValue &value)
{
    if(!value.isDouble())return {};
    auto n=value.toInteger(INT64_MIN);
    if(n<INT32_MIN||n>UINT32_MAX)return {};
    auto rgba=static_cast<uint32_t>(n);
    return static_cast<qint64>((rgba>>8)|(rgba<<24));
}
// V4 colors are RGBA hex strings, not packed V3 JSON numbers.
inline std::optional<qint64> v4PaintColor(const QJsonValue &value)
{
    const auto hex=value.toObject()["hex"].toString();
    static const QRegularExpression valid("^#[0-9a-fA-F]{8}$");
    if(!valid.match(hex).hasMatch())return {};
    bool ok=false;auto rgba=hex.mid(1).toUInt(&ok,16);
    if(!ok)return {};
    return static_cast<qint64>((rgba>>8)|(rgba<<24));
}
inline QJsonObject normalizeV4NamePaint(const QJsonObject &raw)
{
    auto id=raw["id"].toString();
    const auto data=raw["data"].toObject();
    const auto source=data["layers"].toArray();
    if(id.isEmpty()||id.size()>128||source.isEmpty()||source.size()>12)return {};
    QJsonArray layers;
    for(const auto &entry:source)
    {
        const auto layer=entry.toObject(),ty=layer["ty"].toObject();
        auto opacity=layer["opacity"].toDouble(NAN);
        if(!std::isfinite(opacity)||opacity<0||opacity>1)return {};
        QJsonObject out{{"opacity",opacity}};
        const auto type=ty["__typename"].toString();
        if(type=="PaintLayerTypeSingleColor")
        {
            auto c=v4PaintColor(ty["color"]);if(!c)return {};
            out["kind"]="solid";out["color"]=*c;
        }
        else if(type=="PaintLayerTypeImage")
        {
            QString url;
            auto images=ty["images"].toArray();
            if(images.size()>64)return {};
            for(const auto &entry:images)
            {
                auto image=entry.toObject();
                auto candidate=publicImage(image["url"].toString());
                const auto host=QUrl(candidate).host();
                if(candidate.isEmpty()||candidate.size()>2048||
                   !(host=="7tv.app"||host.endsWith(".7tv.app")||host=="7tv.io"||host.endsWith(".7tv.io")))continue;
                if(url.isEmpty())url=candidate;
                if(image["scale"].toInt()==1){url=candidate;break;}
            }
            if(url.isEmpty())return {};
            out["kind"]="image";out["url"]=url;
        }
        else if(type=="PaintLayerTypeLinearGradient"||type=="PaintLayerTypeRadialGradient")
        {
            const auto stops=ty["stops"].toArray();
            if(stops.size()<2||stops.size()>32)return {};
            QJsonArray mapped;
            double first=0,last=-1;
            for(const auto &entry:stops)
            {
                auto stop=entry.toObject();
                auto c=v4PaintColor(stop["color"]);
                auto at=stop["at"].toDouble(NAN);
                if(!c||!std::isfinite(at)||at<0||at>1||at<last)return {};
                if(mapped.isEmpty())first=at;
                last=at;mapped.append(QJsonObject{{"at",at},{"color",*c}});
            }
            if(first>=last)return {};
            out["stops"]=mapped;out["repeating"]=ty["repeating"].toBool();
            if(type=="PaintLayerTypeLinearGradient")
            {
                auto angle=ty["angle"].toDouble(NAN);
                if(!std::isfinite(angle)||std::abs(angle)>3600)return {};
                out["kind"]="linear";out["angle"]=angle;
            }
            else
            {
                auto shape=ty["shape"].toString();
                if(shape!="CIRCLE"&&shape!="ELLIPSE")return {};
                out["kind"]="radial";out["shape"]=shape.toLower();
            }
        }
        else return {};
        layers.append(out);
    }
    QJsonObject out{{"id",id},{"provider","7tv"},{"layers",layers}};
    auto name=raw["name"].toString();if(!name.isEmpty()&&name.size()<=128)out["name"]=name;
    QJsonArray shadows;
    for(const auto &entry:data["shadows"].toArray())
    {
        if(shadows.size()>=6)break;
        auto s=entry.toObject();auto c=v4PaintColor(s["color"]);
        auto x=s["offsetX"].toDouble(NAN),y=s["offsetY"].toDouble(NAN),r=s["blur"].toDouble(NAN);
        if(!c||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(r)||std::abs(x)>40||std::abs(y)>40||r<0||r>40)continue;
        shadows.append(QJsonObject{{"xOffset",x},{"yOffset",y},{"radius",r},{"color",*c}});
    }
    if(!shadows.isEmpty())out["shadows"]=shadows;
    return out;
}

// Match the entitlement that initiated the request. A stale or failed
// response must never replace another paint or reassign a user.
inline QJsonObject activeV4Paint(const QJsonObject &response,const QString &expectedId)
{
    if(!response["errors"].toArray().isEmpty()||expectedId.isEmpty())return {};
    auto paint=response["data"].toObject()["users"].toObject()["userByConnection"].toObject()["style"].toObject()["activePaint"].toObject();
    if(paint["id"].toString()!=expectedId||normalizeV4NamePaint(paint).isEmpty())return {};
    return paint;
}

inline QJsonObject normalizeNamePaint(const QJsonObject &raw)
{
    if(raw["data"].toObject().contains("layers"))return normalizeV4NamePaint(raw);
    auto id=raw["id"].toString();
    if(id.isEmpty()||id.size()>128)return {};
    auto fn=raw["function"].toString().toUpper();fn.replace('-','_');
    QJsonObject out{{"provider","7tv"},{"id",id},{"function",fn}};
    auto name=raw["name"].toString();if(!name.isEmpty()&&name.size()<=128)out["name"]=name;
    if(auto c=paintColor(raw["color"]))out["color"]=*c;
    if(fn=="URL"){
        auto url=publicImage(raw["image_url"].toString());
        if(url.isEmpty()||url.size()>2048)return {};
        out["imageUrl"]=url;
    }else if(fn=="LINEAR_GRADIENT"||fn=="RADIAL_GRADIENT"){
        const auto source=raw["stops"].toArray();
        if(source.size()<2||source.size()>20)return {};
        QJsonArray stops;
        double last=-6;
        for(const auto &v:source){
            auto stop=v.toObject();auto color=paintColor(stop["color"]);
            const auto at=stop["at"].toDouble(NAN);
            if(!color||!std::isfinite(at)||at<-5||at>5||at<last)return {};
            last=at;stops.append(QJsonObject{{"at",at},{"color",*color}});
        }
        if(raw["repeat"].toBool()&&stops.first().toObject()["at"]==stops.last().toObject()["at"])return {};
        out["stops"]=stops;out["repeat"]=raw["repeat"].toBool();
        if(fn=="LINEAR_GRADIENT"){
            auto angle=raw["angle"].toDouble(0);
            if(!std::isfinite(angle)||std::abs(angle)>3600)return {};
            out["angle"]=angle;
        }else out["shape"]="circle";
    }else return {};
    QJsonArray shadows;
    for(const auto &v:raw["shadows"].toArray()){
        if(shadows.size()>=6)break;
        auto s=v.toObject();auto c=paintColor(s["color"]);
        auto x=s["x_offset"].toDouble(NAN),y=s["y_offset"].toDouble(NAN),r=s["radius"].toDouble(NAN);
        if(!c||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(r)||std::abs(x)>40||std::abs(y)>40||r<=0||r>40)continue;
        shadows.append(QJsonObject{{"xOffset",x},{"yOffset",y},{"radius",r},{"color",*c}});
    }
    if(!shadows.isEmpty())out["shadows"]=shadows;
    return out;
}
inline void attachNamePaint(QJsonObject &event,const QJsonObject &paint)
{
    if(paint.isEmpty()||!event.contains("message"))return;
    auto message=event["message"].toObject(),user=message["user"].toObject();
    if(user.isEmpty())return;
    user["namePaint"]=paint;message["user"]=user;event["message"]=message;event["user"]=user;
}
}
