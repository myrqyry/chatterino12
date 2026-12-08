// SPDX-FileCopyrightText: 2023 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "providers/NetworkConfigurationProvider.hpp"

#include "common/Env.hpp"
#include "common/QLogging.hpp"
#include "providers/ProxyConfiguration.hpp"

#include <QNetworkProxy>
#include <QSslConfiguration>
#include <QUrl>

namespace chatterino {

void NetworkConfigurationProvider::applyFromEnv(const Env &env)
{
    if (env.proxyUrl)
    {
        const auto proxy = parseProxyUrl(*env.proxyUrl);
        if (!proxy)
        {
            qCWarning(chatterinoNetwork) << "Invalid or unsupported proxy configuration";
            return;
        }
        QNetworkProxy::setApplicationProxy(*proxy);
        qCDebug(chatterinoNetwork) << proxyConfigurationSummary(env.proxyUrl);
    }
}

}  // namespace chatterino
