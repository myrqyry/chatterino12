// SPDX-License-Identifier: MIT
#include "common/Args.hpp"
#include "common/Modes.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <iostream>
#include <stdexcept>

using namespace chatterino;

#define CHECK(expr) do { if (!(expr)) { std::cerr << "FAILED: " #expr "\n"; return 1; } } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir config;
    CHECK(config.isValid());

    const auto hostName = app.applicationName();
    const auto hostArgs = app.arguments();
    const auto args = Args::forEmbeddedHost(config.path());
    CHECK(args.embeddedInHost);
    CHECK(args.portableEnable);
    CHECK(args.portableDirectory == config.path());
    CHECK(!args.isFramelessEmbed);
    CHECK(!args.dontSaveSettings);
    CHECK(!args.dontLoadMainWindow);
    CHECK(args.currentArguments().isEmpty());

    const Modes modes(args);
    CHECK(modes.isPortable);
    CHECK(modes.isExternallyPackaged);
    CHECK(app.applicationName() == hostName);
    CHECK(app.arguments() == hostArgs);

    const Args standalone;
    CHECK(!standalone.embeddedInHost);

    for (const auto &invalid : {QString(), QString("relative/config")})
    {
        bool rejected = false;
        try { (void)Args::forEmbeddedHost(invalid); }
        catch (const std::invalid_argument &) { rejected = true; }
        CHECK(rejected);
    }
    std::cout << "Host mode configuration checks passed\n";
}
