// SPDX-FileCopyrightText: 2024 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "singletons/StreamerMode.hpp"

#include "Application.hpp"
#include "common/HostBroadcastState.hpp"
#include "common/Literals.hpp"
#include "common/QLogging.hpp"
#include "common/Version.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Settings.hpp"
#include "util/PostToThread.hpp"

#include <QAbstractEventDispatcher>
#include <QDebug>
#include <QProcess>
#include <QThread>
#include <QTimer>

#ifdef Q_OS_WIN
// clang-format off
#    include <Windows.h>
#    include <VersionHelpers.h>
#    include <WtsApi32.h>
// clang-format on
#endif

#include <atomic>

namespace {

using namespace chatterino;
using namespace literals;

/// Number of timeouts to skip if nothing called `isEnabled` in the meantime.
constexpr uint8_t SKIPPED_TIMEOUTS = 5;

#ifndef CHATTERINO_OBS_ONLY
const QStringList &broadcastingBinaries()
{
#ifdef USEWINSDK
    static QStringList bins = {
        u"obs.exe"_s,         u"obs64.exe"_s,        u"PRISMLiveStudio.exe"_s,
        u"XSplit.Core.exe"_s, u"TwitchStudio.exe"_s, u"vMix64.exe"_s,
    };
#else
    static QStringList bins = {
        u"obs"_s,
        u"Twitch Studio"_s,
        u"Streamlabs Desktop"_s,
    };
#endif
    return bins;
}

bool isBroadcasterSoftwareActive()
{
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    static bool shouldShowTimeoutWarning = true;
    static bool shouldShowWarning = true;

    QProcess p;
    if (Version::instance().isFlatpak())
    {
        p.start("flatpak-spawn",
                {"--host", "pgrep", "-xi", broadcastingBinaries().join("|")},
                QIODevice::NotOpen);
    }
    else
    {
        p.start("pgrep", {"-xi", broadcastingBinaries().join("|")},
                QIODevice::NotOpen);
    }

    if (p.waitForFinished(1000) && p.exitStatus() == QProcess::NormalExit)
    {
        return (p.exitCode() == 0);
    }

    // Fallback to false and showing a warning

    switch (p.error())
    {
        case QProcess::Timedout: {
            qCWarning(chatterinoStreamerMode) << "pgrep execution timed out!";
            if (shouldShowTimeoutWarning)
            {
                shouldShowTimeoutWarning = false;

                postToThread([] {
                    getApp()->getTwitch()->addGlobalSystemMessage(
                        "Streamer Mode is set to Automatic, but pgrep timed "
                        "out. This can happen if your system lagged at the "
                        "wrong moment. If Streamer Mode continues to not work, "
                        "you can manually set it to Enabled or Disabled in the "
                        "Settings.");
                });
            }
        }
        break;

        default: {
            qCWarning(chatterinoStreamerMode)
                << "pgrep execution failed:" << p.error();

            if (shouldShowWarning)
            {
                shouldShowWarning = false;

                postToThread([] {
                    getApp()->getTwitch()->addGlobalSystemMessage(
                        "Streamer Mode is set to Automatic, but pgrep is "
                        "missing. "
                        "Install it to fix the issue or set Streamer Mode to "
                        "Enabled or Disabled in the Settings.");
                });
            }
        }
        break;
    }

    if (!p.waitForFinished(1000))
    {
        qCWarning(chatterinoStreamerMode) << "Force-killing pgrep";
        p.kill();
    }

    return false;
#elif defined(Q_OS_WIN)
    if (!IsWindowsVistaOrGreater())
    {
        return false;
    }

    WTS_PROCESS_INFO *pProcessInfo = nullptr;
    DWORD dwProcCount = 0;

    if (WTSEnumerateProcesses(WTS_CURRENT_SERVER_HANDLE, 0, 1, &pProcessInfo,
                              &dwProcCount))
    {
        //Go through all processes retrieved
        for (DWORD i = 0; i < dwProcCount; i++)
        {
            QStringView processName(pProcessInfo[i].pProcessName);

            if (broadcastingBinaries().contains(processName))
            {
                WTSFreeMemory(pProcessInfo);
                return true;
            }
        }
    }

    if (pProcessInfo)
    {
        WTSFreeMemory(pProcessInfo);
    }

#else
#    warning Unsupported OS: Broadcasting software cannot be detected
#endif
    return false;
}

#endif

}  // namespace

namespace chatterino {

using namespace std::chrono_literals;

class StreamerModePrivate
{
public:
    StreamerModePrivate(StreamerMode *parent_);
    ~StreamerModePrivate();
    StreamerModePrivate(const StreamerModePrivate &) = delete;
    StreamerModePrivate(StreamerModePrivate &&) = delete;
    StreamerModePrivate &operator=(const StreamerModePrivate &) = delete;
    StreamerModePrivate &operator=(StreamerModePrivate &&) = delete;

    [[nodiscard]] bool isEnabled() const;

    void start();

private:
    void settingChanged(StreamerModeSetting value);
    void setEnabled(bool enabled);

    void check();

    StreamerMode *parent_;
    pajlada::Signals::SignalHolder settingConnections_;

    QThread thread_;
    QTimer *timer_;
    bool started_ = false;
    StreamerModeSetting initialSetting_ = StreamerModeSetting::Disabled;

    std::atomic<bool> enabled_ = false;
    mutable std::atomic<uint8_t> timeouts_ = 0;
    StreamerModeSetting currentSetting_ = StreamerModeSetting::Disabled;
};

StreamerMode::StreamerMode()
    : private_(new StreamerModePrivate(this))
{
}

StreamerMode::~StreamerMode() = default;

void StreamerMode::updated(bool enabled)
{
    this->changed(enabled);
}

bool StreamerMode::isEnabled() const
{
    return this->private_->isEnabled();
}

bool StreamerMode::shouldHideModActions() const
{
    return getSettings()->streamerModeHideModActions && this->isEnabled();
}

bool StreamerMode::shouldHideRestrictedUsers() const
{
    return getSettings()->streamerModeHideRestrictedUsers && this->isEnabled();
}

void StreamerMode::start()
{
    this->private_->start();
}

StreamerModePrivate::StreamerModePrivate(StreamerMode *parent)
    : parent_(parent)
    , timer_(new QTimer)
{
    this->thread_.setObjectName("StreamerMode");
    // A QThread object belongs to the creating thread, not its worker.
    // A parented timer cannot move to the worker thread.
    QObject::connect(&this->thread_, &QThread::finished, this->timer_,
                     &QObject::deleteLater);
    QObject::connect(this->timer_, &QTimer::timeout, [this] {
        if (hostbroadcast::get() >= 0)
        {
            this->check();
            return;
        }
        auto timeouts =
            this->timeouts_.fetch_add(1, std::memory_order::relaxed);
        if (timeouts < SKIPPED_TIMEOUTS)
        {
            return;
        }
        this->timeouts_.store(0, std::memory_order::relaxed);
        this->check();
    });

    getSettings()->enableStreamerMode.connect(
        [this](auto value) {
            if (this->started_)
            {
                QMetaObject::invokeMethod(this->timer_, [this, value] {
                    this->settingChanged(static_cast<StreamerModeSetting>(value));
                }, Qt::QueuedConnection);
            }
        },
        this->settingConnections_);

    QObject::connect(&this->thread_, &QThread::started, this->timer_,
                     [this] {
                         this->settingChanged(this->initialSetting_);
                     });
}

void StreamerModePrivate::start()
{
    if (this->started_)
    {
        return;
    }
    this->initialSetting_ = getSettings()->enableStreamerMode.getEnum();
    this->started_ = true;
    this->timer_->moveToThread(&this->thread_);
    this->thread_.start();
}

StreamerModePrivate::~StreamerModePrivate()
{
    this->settingConnections_.clear();
    if (!this->started_)
    {
        delete this->timer_;
        return;
    }
    // The running timer is deleted in its own thread by finished().
    // Join rather than forcibly terminating a thread inside OBS.
    this->thread_.quit();
    this->thread_.wait();
}

bool StreamerModePrivate::isEnabled() const
{
    this->timeouts_.store(SKIPPED_TIMEOUTS, std::memory_order::relaxed);
    return this->enabled_.load(std::memory_order::relaxed);
}

void StreamerModePrivate::setEnabled(bool enabled)
{
    if (enabled == this->enabled_.load(std::memory_order::relaxed))
    {
        return;
    }

    this->enabled_.store(enabled, std::memory_order::relaxed);
    this->parent_->updated(enabled);
}

void StreamerModePrivate::settingChanged(StreamerModeSetting value)
{
    if (value == this->currentSetting_)
    {
        return;
    }
    this->currentSetting_ = value;

    // in all cases: timer_ must be invoked from the correct thread
    switch (this->currentSetting_)
    {
        case StreamerModeSetting::Disabled: {
            this->setEnabled(false);
            QMetaObject::invokeMethod(this->timer_, &QTimer::stop);
        }
        break;
        case StreamerModeSetting::Enabled: {
            this->setEnabled(true);
            QMetaObject::invokeMethod(this->timer_, &QTimer::stop);
        }
        break;
        case StreamerModeSetting::DetectStreamingSoftware: {
            QMetaObject::invokeMethod(this->timer_, [this] {
                if (!this->timer_->isActive())
                {
                    this->timer_->start(hostbroadcast::get() >= 0 ? 250ms
                                                                  : 20s);
                    this->check();
                }
            });
        }
        break;
        default:
            assert(false && "Unexpected setting");
            break;
    }
}

void StreamerModePrivate::check()
{
    const auto host = hostbroadcast::get();
#ifdef CHATTERINO_OBS_ONLY
    // Fail closed if the host state is unavailable; never inspect other processes.
    this->setEnabled(host > 0);
#else
    this->setEnabled(host >= 0 ? host != 0 : isBroadcasterSoftwareActive());
#endif
}

}  // namespace chatterino
