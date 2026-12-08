// SPDX-License-Identifier: MIT
#pragma once

#include <QNetworkProxy>
#include <QUrl>
#include <optional>

namespace chatterino {

inline std::optional<QNetworkProxy> parseProxyUrl(const QString &value)
{
    const QUrl url(value, QUrl::StrictMode);
    const auto scheme = url.scheme().toLower();
    if (!url.isValid() || url.host().isEmpty() ||
        (scheme != "http" && scheme != "socks5") ||
        (!url.path().isEmpty() && url.path() != "/") ||
        url.hasQuery() || url.hasFragment())
        return std::nullopt;

    const auto port = url.port(1080); // Preserve existing default.
    if (port < 1 || port > 65535)
        return std::nullopt;

    QNetworkProxy proxy(scheme == "socks5" ? QNetworkProxy::Socks5Proxy
                                            : QNetworkProxy::HttpProxy,
                        url.host(), static_cast<quint16>(port),
                        url.userName(QUrl::FullyDecoded),
                        url.password(QUrl::FullyDecoded));
    if (proxy.type() == QNetworkProxy::HttpProxy &&
        (!proxy.user().isEmpty() || !proxy.password().isEmpty()))
    {
        const auto auth = (proxy.user() + ":" + proxy.password()).toUtf8();
        proxy.setRawHeader("Proxy-Authorization",
                           QByteArray("Basic ").append(auth.toBase64()));
    }
    return proxy;
}

inline QString proxyConfigurationSummary(const std::optional<QString> &value)
{
    if (!value)
        return QStringLiteral("Not configured");
    const auto proxy = parseProxyUrl(*value);
    if (!proxy)
        return QStringLiteral("Invalid or unsupported");
    return proxy->type() == QNetworkProxy::Socks5Proxy
               ? QStringLiteral("Configured (SOCKS5)")
               : QStringLiteral("Configured (HTTP)");
}

}  // namespace chatterino
