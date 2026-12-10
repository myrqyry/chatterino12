// SPDX-License-Identifier: MIT
#include "Application.hpp"
#include "common/Args.hpp"
#include "common/HostBroadcastState.hpp"
#include "common/Modes.hpp"
#include "common/network/NetworkManager.hpp"
#include "common/WindowDescriptors.hpp"
#include "obs/ChatBridge.hpp"
#include "obs/DockContents.hpp"
#include "providers/IvrApi.hpp"
#include "providers/chatbus/PublicLiveChannel.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Resources.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "singletons/Updates.hpp"
#include "singletons/WindowManager.hpp"
#include "util/AsyncRuntime.hpp"
#include "util/Backup.hpp"
#include "widgets/Window.hpp"
#include "widgets/dialogs/SettingsDialog.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QPointer>
#include <QThread>
#include <QVBoxLayout>
#include <util/bmem.h>
#include <util/config-file.h>

#include <memory>
#include <stdexcept>

OBS_DECLARE_MODULE()
MODULE_EXPORT const char *obs_module_name(void) { return "Chatterino12"; }
MODULE_EXPORT const char *obs_module_description(void)
{
    return "Native Twitch, Kick, YouTube, TikTok and 7TV chat dock";
}

namespace {
using namespace chatterino;
constexpr const char *DockId = "chatterino7.native";
QPointer<DockContents> dockContents;
bool dockRegistered = false;
bool callbackRegistered = false;
bool exiting = false;

QString configDirectory()
{
    std::unique_ptr<char, decltype(&bfree)> raw(obs_module_config_path(""), &bfree);
    if (!raw)
        throw std::runtime_error("OBS did not provide a configuration path");
    return QDir(QString::fromUtf8(raw.get())).absolutePath();
}

// Preflight the layout before creating any controllers or starting workers.
void validateLayout(const Paths &paths)
{
    const auto name = WindowManager::WINDOW_LAYOUT_FILENAME;
    backup::loadWithBackups({name, paths.settingsDirectory, "Window layout", ""},
        [&]() -> ExpectedStr<void> {
            auto result = WindowLayout::loadFromFile(QDir(paths.settingsDirectory).filePath(name));
            if (!result)
                return makeUnexpected(result.error());
            return {};
        }, backup::LoadPolicy::EmbeddedHost);
}

class Session
{
    Args args;
    Modes modes;
    Paths paths;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<Updates> updates;
    std::unique_ptr<Application> application;
    std::unique_ptr<obschat::ChatBridge> chatBridge;
    QPointer<QAction> settingsAction;
    obs_hotkey_id privacyHotkey=OBS_INVALID_HOTKEY_ID;
    obs_hotkey_id clearHotkey=OBS_INVALID_HOTKEY_ID;
    static constexpr const char *PrivacyHotkeyName="Chatterino12.ToggleOverlayPrivacyPause";
    static constexpr const char *ClearHotkeyName="Chatterino12.EmergencyClearOverlays";
    static void onPrivacyHotkey(void *data,obs_hotkey_id,obs_hotkey_t *,bool pressed)
    {
        if(!pressed)return;
        auto *bridge=static_cast<obschat::ChatBridge *>(data);
        QMetaObject::invokeMethod(bridge,[bridge]{bridge->setPrivacyPaused({},!bridge->privacyPaused());},Qt::QueuedConnection);
    }
    static void onClearHotkey(void *data,obs_hotkey_id,obs_hotkey_t *,bool pressed)
    {
        if(!pressed)return;
        auto *bridge=static_cast<obschat::ChatBridge *>(data);
        QMetaObject::invokeMethod(bridge,[bridge]{bridge->emergencyClear();},Qt::QueuedConnection);
    }
    static void loadHotkey(obs_hotkey_id id,const char *name)
    {
        if(id==OBS_INVALID_HOTKEY_ID)return;
        auto *profile=obs_frontend_get_profile_config();
        const auto *json=profile?config_get_string(profile,"Hotkeys",name):nullptr;
        auto *data=json?obs_data_create_from_json(json):nullptr;
        auto *bindings=data?obs_data_get_array(data,"bindings"):nullptr;
        if(!bindings)bindings=obs_data_array_create();
        obs_hotkey_load(id,bindings);
        obs_data_array_release(bindings);
        if(data)obs_data_release(data);
    }
    bool asyncStarted = false;
    bool networkStarted = false;
    bool initialized = false;

public:
    explicit Session(const QString &directory)
        : args(Args::forEmbeddedHost(directory)), modes(args), paths(args, modes)
    {
        validateLayout(paths);
        settings = std::make_unique<Settings>(modes, args, paths.settingsDirectory);
        updates = std::make_unique<Updates>(modes, paths, *settings);
    }

    void start(DockContents *contents)
    {
        AsyncRuntime::beginEmbedded();
        asyncStarted = true;
        initResources();
        IvrApi::initialize();
        Helix::initialize();
        NetworkManager::init();
        networkStarted = true;
        application = std::make_unique<Application>(*settings, paths, args, modes, *updates);
        application->getWindows()->setEmbeddedParent(contents);
        hostbroadcast::set(obs_frontend_streaming_active() ||
                           obs_frontend_recording_active());
        application->initialize(*settings, paths);
        initialized = true;
        auto &window = application->getWindows()->getMainWindow();
        contents->setChatWidget(&window);
        window.show();
        if (application->getThemes()->isHostTheme())
        {
            const auto *theme = application->getThemes();
            blog(LOG_INFO, "[Chatterino7] host theme: window=%s base=%s accent=%s",
                 qPrintable(theme->window.background.name()),
                 qPrintable(theme->messages.backgrounds.regular.name()),
                 qPrintable(theme->accent.name()));
        }
        chatBridge=std::make_unique<obschat::ChatBridge>(
            QDir(paths.settingsDirectory).filePath("chat-event-bridge.json"),obs_get_signal_handler());
        contents->setPrivacyWidget(chatBridge->createPrivacyControls(contents));
        privacyHotkey=obs_hotkey_register_frontend(PrivacyHotkeyName,"Chatterino12: Toggle overlay privacy pause",onPrivacyHotkey,chatBridge.get());
        clearHotkey=obs_hotkey_register_frontend(ClearHotkeyName,"Chatterino12: Emergency clear overlays",onClearHotkey,chatBridge.get());
        reloadHotkeys();
        if(privacyHotkey!=OBS_INVALID_HOTKEY_ID&&clearHotkey!=OBS_INVALID_HOTKEY_ID)
            blog(LOG_INFO,"[Chatterino7] privacy hotkeys registered");
        settingsAction = static_cast<QAction *>(
            obs_frontend_add_tools_menu_qaction("Chatterino12 Settings"));
        if (settingsAction)
            QObject::connect(
                settingsAction, &QAction::triggered, contents, [this] {
                    application->getWindows()->showSettingsDialog(
                        &application->getWindows()->getMainWindow(),
                        SettingsDialogPreference::HostIntegration);
                });
        application->connect();
    }

    void reloadHotkeys()
    {
        loadHotkey(privacyHotkey,PrivacyHotkeyName);
        loadHotkey(clearHotkey,ClearHotkeyName);
    }

    void refreshTheme()
    {
        if (initialized && application->getThemes()->isHostTheme())
            application->getThemes()->update();
    }

    void stop()
    {
        if (settingsAction)
            delete settingsAction;
        // Unregister callbacks before destroying their QObject receiver.
        if(privacyHotkey!=OBS_INVALID_HOTKEY_ID)obs_hotkey_unregister(privacyHotkey);
        if(clearHotkey!=OBS_INVALID_HOTKEY_ID)obs_hotkey_unregister(clearHotkey);
        privacyHotkey=clearHotkey=OBS_INVALID_HOTKEY_ID;
        PublicLiveChannel::shutdownAll();
        chatBridge.reset();
        if (application)
        {
            if (!initialized)
            {
                args.dontSaveSettings = true;
                settings->disableSave();
            }
            application->aboutToQuit();
            networkStarted = false;
            asyncStarted = false;
            if (initialized)
                settings->requestSave();
            settings->disableSave();
            application->stop();
            application.reset();
            hostbroadcast::clear();
        }
        if (networkStarted)
        {
            NetworkManager::deinit();
            networkStarted = false;
        }
        if (asyncStarted)
        {
            AsyncRuntime::shutdownEmbedded();
            asyncStarted = false;
        }
    }
};

std::unique_ptr<Session> session;
void startChat()
{
    if (!dockContents || session || exiting)
        return;
    try
    {
        session = std::make_unique<Session>(configDirectory());
        session->start(dockContents);
        blog(LOG_INFO, "[Chatterino7] native chat window initialized");
    }
    catch (const std::exception &error)
    {
        blog(LOG_ERROR, "[Chatterino7] initialization failed: %s", error.what());
        if (session)
        {
            session->stop();
            session.reset();
        }
        if (dockContents)
        {
            auto *label = new QLabel("Chatterino12 could not start. See the OBS log.", dockContents);
            label->setWordWrap(true);
            dockContents->layout()->addWidget(label);
        }
    }
}

void stopChat()
{
    if (session)
    {
        session->stop();
        session.reset();
        blog(LOG_INFO, "[Chatterino7] chat session stopped");
    }
}

void onFrontendEvent(enum obs_frontend_event event, void *)
{
    switch (event)
    {
        case OBS_FRONTEND_EVENT_FINISHED_LOADING:
            startChat();
            break;
        case OBS_FRONTEND_EVENT_STREAMING_STARTING:
        case OBS_FRONTEND_EVENT_RECORDING_STARTING:
            if (session)
                hostbroadcast::set(true);
            break;
        case OBS_FRONTEND_EVENT_STREAMING_STARTED:
        case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
        case OBS_FRONTEND_EVENT_RECORDING_STARTED:
        case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
            if (session)
                hostbroadcast::set(obs_frontend_streaming_active() ||
                                   obs_frontend_recording_active());
            break;
        case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
            if(session)session->reloadHotkeys();
            break;
        case OBS_FRONTEND_EVENT_THEME_CHANGED:
            if (session) session->refreshTheme();
            break;
        case OBS_FRONTEND_EVENT_EXIT:
            exiting = true;
            stopChat();
            break;
        default:
            break;
    }
}
}  // namespace

bool obs_module_load(void)
{
    // Keep development builds opt-in, including ordinary desktop launches.
    std::unique_ptr<char, decltype(&bfree)> marker(
        obs_module_config_path("enable-experimental"), &bfree);
    const bool localOptIn = marker &&
        QFileInfo(QString::fromUtf8(marker.get())).isFile();
    if (!localOptIn && qEnvironmentVariableIntValue("CHATTERINO7_OBS_EXPERIMENTAL") != 1)
    {
        blog(LOG_WARNING, "[Chatterino7] experimental native module disabled");
        return false;
    }
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!app || app->thread() != QThread::currentThread() ||
        !obs_frontend_get_main_window())
        return false;
    if(!obschat::registerSignals(obs_get_signal_handler())) return false;
    auto contents = std::make_unique<DockContents>();
    if (!obs_frontend_add_dock_by_id(DockId, "Chatterino12", contents.get()))
        return false;
    dockContents = contents.release();
    dockRegistered = true;
    obs_frontend_add_event_callback(onFrontendEvent, nullptr);
    callbackRegistered = true;
    blog(LOG_INFO, "[Chatterino7] native OBS dock registered");
    return true;
}

void obs_module_unload(void)
{
    if (callbackRegistered)
    {
        obs_frontend_remove_event_callback(onFrontendEvent, nullptr);
        callbackRegistered = false;
    }
    stopChat();
    if (dockRegistered && dockContents)
    {
        obs_frontend_remove_dock(DockId);
    }
    dockRegistered = false;
    dockContents.clear();
}
