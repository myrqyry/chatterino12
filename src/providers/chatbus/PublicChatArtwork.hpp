// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QUrl>

namespace chatterino::publiclive {
inline bool isYouTubeArtworkUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme() != "https" || !url.userInfo().isEmpty() ||
        url.port() != -1 || url.hasFragment() || url.toEncoded().size() > 2048)
        return false;
    const auto host = url.host().toLower();
    return host == "yt3.ggpht.com" || host == "yt4.ggpht.com" ||
           host == "yt3.googleusercontent.com" || host == "www.gstatic.com";
}
}
