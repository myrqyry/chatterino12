// SPDX-License-Identifier: MIT
#include "common/Args.hpp"
#include "common/HostBroadcastState.hpp"
#include "common/Modes.hpp"
#include "singletons/Settings.hpp"
#include "singletons/StreamerMode.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>

#include <atomic>
#include <iostream>

namespace {
std::atomic<int> affinityWarnings{0};

void handleMessage(QtMsgType, const QMessageLogContext &, const QString &msg)
{
    if (msg.contains("moveToThread") || msg.contains("Timers cannot") ||
        msg.contains("QObject::startTimer") || msg.contains("QObject::killTimer") ||
        msg.contains("QThread: Destroyed"))
    {
        ++affinityWarnings;
        std::cerr << msg.toStdString() << '\n';
    }
}

bool waitFor(auto predicate)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!predicate() && elapsed.elapsed() < 3000)
    {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    return predicate();
}
}  // namespace

int main(int argc, char **argv)
{
    QApplication host(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid())
        return 1;
    const auto args = chatterino::Args::forEmbeddedHost(directory.path());
    const chatterino::Modes modes(args);
    chatterino::Settings settings(modes, args, directory.path());
    settings.enableStreamerMode = chatterino::StreamerModeSetting::Disabled;
    const auto old = qInstallMessageHandler(handleMessage);
    bool passed = true;
    {
        chatterino::StreamerMode notStarted;
    }
    for (int i = 0; i < 3; ++i)
    {
        chatterino::StreamerMode worker;
        settings.enableStreamerMode = chatterino::StreamerModeSetting::Enabled;
        worker.start();
        worker.start();
        passed &= waitFor([&] { return worker.isEnabled(); });
        settings.enableStreamerMode = chatterino::StreamerModeSetting::Disabled;
        passed &= waitFor([&] { return !worker.isEnabled(); });
        settings.enableStreamerMode = chatterino::StreamerModeSetting::Enabled;
        passed &= waitFor([&] { return worker.isEnabled(); });
        settings.enableStreamerMode = chatterino::StreamerModeSetting::Disabled;
    }
    {
        chatterino::hostbroadcast::set(false);
        settings.enableStreamerMode =
            chatterino::StreamerModeSetting::DetectStreamingSoftware;
        chatterino::StreamerMode worker;
        worker.start();
        passed &= waitFor([&] {
            return !worker.isEnabled();
        });
        chatterino::hostbroadcast::set(true);
        passed &= waitFor([&] {
            return worker.isEnabled();
        });
        chatterino::hostbroadcast::set(false);
        passed &= waitFor([&] {
            return !worker.isEnabled();
        });
        settings.enableStreamerMode = chatterino::StreamerModeSetting::Enabled;
        passed &= waitFor([&] {
            return worker.isEnabled();
        });
        settings.enableStreamerMode = chatterino::StreamerModeSetting::Disabled;
        chatterino::hostbroadcast::set(true);
        passed &= waitFor([&] {
            return !worker.isEnabled();
        });
    }
    chatterino::hostbroadcast::clear();
    qInstallMessageHandler(old);
    std::cout << "Streamer mode transitions: " << passed
              << "; affinity warnings: " << affinityWarnings << '\n';
    return !(passed && affinityWarnings == 0);
}
