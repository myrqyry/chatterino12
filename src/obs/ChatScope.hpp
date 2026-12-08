// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>
#include <QRegularExpression>

namespace chatterino::obschat {
inline QString channelKey(QString platform, QString name)
{
    platform=platform.toLower();
    name=name.trimmed();
    if(platform=="youtube"){
        static const QRegularExpression handle("^@[a-zA-Z0-9._-]{3,30}$");
        static const QRegularExpression id("^(UC[a-zA-Z0-9_-]{22}|[a-zA-Z0-9_-]{11})$");
        if(handle.match(name).hasMatch())name=name.toLower();
        else if(!id.match(name).hasMatch())return {};
    }else if(platform=="tiktok"){
        if(name.startsWith('@'))name.remove(0,1);
        name=name.toLower();
        static const QRegularExpression valid("^[a-z0-9._]{1,24}$");
        if(!valid.match(name).hasMatch())return {};
    }else if(platform=="twitch"||platform=="kick"){
        name=name.toLower();
        static const QRegularExpression valid("^[a-z0-9_-]{1,100}$");
        if(!valid.match(name).hasMatch())return {};
    }else return {};
    return platform+":"+name;
}
inline bool canonicalScope(const QString &scope)
{
    const auto parts=scope.split(':');
    return parts.size()==2&&channelKey(parts[0],parts[1])==scope;
}
}
