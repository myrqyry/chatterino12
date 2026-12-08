// SPDX-License-Identifier: MIT
#include "providers/ProxyConfiguration.hpp"
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
int main()
{
    using namespace chatterino;
    auto socks = parseProxyUrl("socks5://alice:p%40ss@127.0.0.1:1080");
    CHECK(socks && socks->type() == QNetworkProxy::Socks5Proxy);
    CHECK(socks->user() == "alice" && socks->password() == "p@ss");
    CHECK(socks->port() == 1080);
    auto http = parseProxyUrl("http://localhost:8080");
    CHECK(http && http->type() == QNetworkProxy::HttpProxy && http->port() == 8080);
    CHECK(!parseProxyUrl("https://localhost:443"));
    CHECK(!parseProxyUrl("ftp://localhost:21"));
    CHECK(!parseProxyUrl("socks5://:1080"));
    CHECK(!parseProxyUrl("http://localhost:0"));
    CHECK(!parseProxyUrl("http://localhost/path"));
    CHECK(!parseProxyUrl("http://localhost?token=secret"));
    CHECK(proxyConfigurationSummary(QString("socks5://alice:secret@localhost:1080")) == "Configured (SOCKS5)");
    CHECK(proxyConfigurationSummary(QString("bad:secret")) == "Invalid or unsupported");
    CHECK(proxyConfigurationSummary(std::nullopt) == "Not configured");
}
