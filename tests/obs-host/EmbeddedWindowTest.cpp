// SPDX-License-Identifier: MIT
#include "Application.hpp"
#include "common/Args.hpp"
#include "common/Channel.hpp"
#include "common/Modes.hpp"
#include "common/network/NetworkManager.hpp"
#include "controllers/commands/builtin/chatterino/Debugging.hpp"
#include "controllers/commands/CommandContext.hpp"
#include "controllers/hotkeys/HotkeyController.hpp"
#include "obs/DockContents.hpp"
#include "providers/IvrApi.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Resources.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "singletons/Toasts.hpp"
#include "singletons/Updates.hpp"
#include "singletons/WindowManager.hpp"
#include "util/AsyncRuntime.hpp"
#include "widgets/buttons/SvgButton.hpp"
#include "widgets/splits/SplitHeader.hpp"
#include "widgets/buttons/DrawnButton.hpp"
#include "widgets/dialogs/SelectChannelDialog.hpp"
#include "widgets/dialogs/SettingsDialog.hpp"
#include "widgets/helper/ChannelView.hpp"
#include "widgets/helper/NotebookTab.hpp"
#include "widgets/helper/SettingsDialogTab.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/splits/SplitInput.hpp"
#include "widgets/Window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDockWidget>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QEventLoop>
#include "widgets/settingspages/HostSettingsPage.hpp"
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
using namespace chatterino;

class CapturedUrl : public QObject
{
    Q_OBJECT
public:
    QUrl opened;
public Q_SLOTS:
    void capture(const QUrl &url) { opened = url; }
};

int main(int argc, char **argv)
{
    QApplication host(argc, argv);
    host.setApplicationName("OBS test host");
    host.setQuitOnLastWindowClosed(false);
    QPalette colorway = host.palette();
    colorway.setColor(QPalette::Window, QColor("#191724"));
    colorway.setColor(QPalette::Base, QColor("#191724"));
    colorway.setColor(QPalette::WindowText, QColor("#e0def4"));
    colorway.setColor(QPalette::Text, QColor("#e0def4"));
    colorway.setColor(QPalette::Button, QColor("#1f1d2e"));
    colorway.setColor(QPalette::Highlight, QColor("#eb6f92"));
    colorway.setColor(QPalette::Link, QColor("#ebbcba"));
    host.setPalette(colorway);
    const auto originalPalette = host.palette();
    const auto originalStyle = host.style();
    QTemporaryDir config;
    CHECK(config.isValid());
    const auto args = Args::forEmbeddedHost(config.path());
    const Modes modes(args);
    const Paths paths(args, modes);
    Settings settings(modes, args, paths.settingsDirectory);
    Updates updates(modes, paths, settings);
    initResources();
    IvrApi::initialize();
    Helix::initialize();
    AsyncRuntime::beginEmbedded();
    NetworkManager::init();
    QMainWindow mainWindow;
    auto *dock = new QDockWidget("Chatterino7", &mainWindow);
    auto *contents = new DockContents(dock);
    CHECK(contents->sizeHint().height() >= 280);
    CHECK(contents->minimumSizeHint().height() >= 100);
    dock->setWidget(contents);
    mainWindow.addDockWidget(Qt::RightDockWidgetArea, dock);
    mainWindow.resize(800, 480);
    mainWindow.show();

    Application app(settings, paths, args, modes, updates);
    app.getWindows()->setEmbeddedParent(contents);
    app.initialize(settings, paths);
    auto *window = &app.getWindows()->getMainWindow();
    QPointer<Window> guard(window);
    CHECK(window->parentWidget() == contents);
    CHECK(!window->isWindow());
    CHECK(!window->hasCustomWindowFrame());
    contents->setChatWidget(window);
    window->show();
    QCoreApplication::processEvents();
    CHECK(window->getNotebook().getPageCount() > 0);
    CHECK(window->isVisible());
    std::cout << "Dock hints: preferred=" << contents->sizeHint().height()
              << " minimum=" << contents->minimumSizeHint().height() << std::endl;
    CHECK(contents->sizeHint().height() >= 280);
    CHECK(contents->minimumSizeHint().height() >= 100);
    auto *other = new QDockWidget("Other dock", &mainWindow);
    other->setWidget(new QWidget);
    other->widget()->setMinimumHeight(80);
    mainWindow.splitDockWidget(dock, other, Qt::Vertical);
    dock->setFloating(true);
    dock->resize(320, 320);
    host.processEvents();
    dock->setFloating(false);
    host.processEvents();
    mainWindow.resizeDocks({dock, other}, {1, 400}, Qt::Vertical);
    host.processEvents();
    CHECK(window->height() >= 100);
    mainWindow.resizeDocks({dock, other}, {300, 150}, Qt::Vertical);
    host.processEvents();
    CHECK(window->height() >= 200);
    other->hide();
    auto *theme = app.getThemes();
    CHECK(theme->themeName.getValue() == "Host");
    CHECK(theme->accent == QColor("#eb6f92"));
    CHECK(theme->messages.backgrounds.regular == QColor("#191724"));
    QPalette second = colorway;
    second.setColor(QPalette::Highlight, QColor("#c4a7e7"));
    second.setColor(QPalette::Window, QColor("#232136"));
    host.setPalette(second);
    host.processEvents();
    CHECK(theme->accent == QColor("#c4a7e7"));
    CHECK(theme->window.background == QColor("#232136"));
    CHECK(window->palette().color(QPalette::Window) == QColor("#232136"));
    theme->themeName = "Dark";
    host.setPalette(colorway);
    host.processEvents();
    CHECK(theme->accent == QColor("#00aeef"));
    theme->themeName = "Host";
    CHECK(theme->accent == QColor("#eb6f92"));
    auto *page = window->getNotebook().getSelectedPage();
    CHECK(page);
    auto *split = page->appendNewSplit(false);
    CHECK(split);
    auto channel = std::make_shared<Channel>("native-dock-test", Channel::Type::Misc);
    split->setChannel(IndirectChannel(channel));
    channel->addSystemMessage("Native chat renderer test");
    CHECK(!QFileInfo::exists(QDir(paths.crashdumpDirectory).filePath("chatterino-recovery.json")));
    auto *header = split->findChild<SplitHeader *>();
    CHECK(header);
    QAction *studioAction = nullptr;
    for (auto *button : header->findChildren<Button *>())
    {
        if (!dynamic_cast<DrawnButton *>(button))
            continue;
        QMetaObject::invokeMethod(button, "leftMousePress", Qt::DirectConnection);
        if (auto *menu = button->menu())
        {
            for (auto *action : menu->actions())
            {
                CHECK(!action->text().contains("Popup overlay"));
                CHECK(!action->text().contains("Desktop chat overlay"));
                if (action->text() == "Open Overlay Kit Studio")
                    studioAction = action;
            }
        }
        if (studioAction)
            break;
    }
    CHECK(studioAction);
    CapturedUrl captured;
    QDesktopServices::setUrlHandler("https", &captured, "capture");
    studioAction->trigger();
    QDesktopServices::unsetUrlHandler("https");
    CHECK(captured.opened == QUrl("https://myrqyry.github.io/overlay-kit/"));

    const auto beforeCommands = channel->getMessageSnapshot().size();
    const auto logPath = config.filePath("must-not-create.log");
    const CommandContext command{{"/debug-enable-logfile", logPath}, channel, nullptr, nullptr};
    commands::enableLogfile(command);
    commands::disableLogfile(command);
    commands::relaunchWithLogfile({{"/debug-relaunch-with-logfile"}, channel, nullptr, nullptr});
    commands::setLoggingRules({{"/c2-set-logging-rules", "*.debug=true"}, channel, nullptr, nullptr});
    CHECK(!QFileInfo::exists(logPath));
    CHECK(channel->getMessageSnapshot().size() == beforeCommands + 4);
    QCoreApplication::processEvents();
    CHECK(!split->getChannelView().getMessagesSnapshot().empty());
    CHECK(!split->grab().isNull());
    CHECK(host.applicationName() == "OBS test host");
    CHECK(host.palette() == originalPalette && host.style() == originalStyle);
    const QString css = "QPushButton { background: #116633; border: 1px solid #116633; border-radius: 8px; } QTabBar::tab { background: #333399; border: 1px solid #333399; border-radius: 6px; } QTabBar::tab:selected { background: #7744bb; } QLineEdit { background: #225588; border: 1px solid #225588; border-radius: 7px; }";
    host.setStyleSheet(css);
    theme->update();
    host.processEvents();
    auto hasColor = [](const QImage &image, QColor color) {
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x,y) == color) return true;
        return false;
    };
    CHECK(hasColor(page->getTab()->grab().toImage(), QColor("#7744bb")));
    CHECK(page->getTab()->height() <= 24);
    for (auto *button : window->getNotebook().findChildren<SvgButton *>(QString(),Qt::FindDirectChildrenOnly))
        if (button->isVisible()) CHECK(button->height() <= 24);
    CHECK(QSvgRenderer(QStringLiteral(":/chatterino7/mingcute/settings-3.svg")).isValid());
    HostSettingsPage::factory = [] {
        auto *page = new HostSettingsPage;
        page->setObjectName("obsIntegrationPage");
        return page;
    };
    auto buttons = window->getNotebook().findChildren<SvgButton *>(QString(), Qt::FindDirectChildrenOnly);
    CHECK(buttons.size() == 2);
    CHECK(QMetaObject::invokeMethod(buttons.front(), "leftClicked", Qt::DirectConnection));
    QEventLoop openLoop;
    QTimer::singleShot(120, &openLoop, &QEventLoop::quit);
    openLoop.exec();
    host.processEvents();
    auto *dialog = window->findChild<SettingsDialog *>("SettingsDialog");
    CHECK(dialog);
    CHECK(dialog->windowTitle() == "Chatterino12 Settings");
    CHECK(dialog->findChild<QWidget *>("obsIntegrationPage"));
    CHECK(!dialog->findChild<QWidget *>("tabWidget")->isVisible());
    auto *full = dialog->findChild<QPushButton *>("fullChatterinoSettings");
    CHECK(full && full->isVisible());
    full->click();
    host.processEvents();
    CHECK(dialog->findChild<QWidget *>("tabWidget")->isVisible());

    CHECK(dialog->width() <= 800 && dialog->height() <= 540);
    for (auto *tab : dialog->findChildren<SettingsDialogTab *>())
        CHECK(tab->height() <= 24);
    // Check actual constructed controls, not just a list of setting names.
    auto settingsText = [&] {
        QStringList result;
        for (auto *label : dialog->findChildren<QLabel *>())
            result << label->text();
        for (auto *box : dialog->findChildren<QCheckBox *>())
            result << box->text();
        for (auto *button : dialog->findChildren<QPushButton *>())
            result << button->text();
        return result.join('\n');
    };
    const auto labels = settingsText();
    CHECK(!labels.contains("Receive beta updates"));
    CHECK(!labels.contains("Browser Integration"));
    CHECK(!labels.contains("Restart on crash"));
    CHECK(!labels.contains("Show preferences button"));
    CHECK(labels.contains("Chat popup windows always on top"));
    CHECK(!labels.contains("Desktop chat overlay"));
    CHECK(!labels.contains("Shadow offset x"));
    CHECK(labels.contains("Open Overlay Kit Studio"));
    CHECK(!app.getHotkeys()->getDisplaySequence(HotkeyCategory::Split, "popupOverlay").count());
    CHECK(!app.getHotkeys()->getDisplaySequence(HotkeyCategory::Split, "toggleOverlayInertia").count());
    CHECK(labels.contains("OBS is streaming or recording"));
    CHECK(labels.contains("Follow OBS theme") ||
          theme->themeName.getValue() == "Host");
    auto *search = dialog->findChild<QLineEdit *>();
    CHECK(search);
    search->setText("Browser Integration");
    host.processEvents();
    CHECK(!settingsText().contains("Browser Integration"));
    search->clear();
    CHECK(!app.getHotkeys()
               ->getDisplaySequence(HotkeyCategory::Window, "quit")
               .count());
    dialog->close();
    HostSettingsPage::factory = {};
    {
        SelectChannelDialog picker(window);
        picker.show();
        host.processEvents();
        auto buttons = picker.findChildren<QRadioButton *>();
        bool foundNormal = false;
        for (auto *button : buttons)
        {
            if (button->text() == "Watching")
                CHECK(!button->isVisible());
            if (button->text() == "Mentions")
                foundNormal = true;
        }
        CHECK(foundNormal);
        picker.setSelectedChannel(app.getTwitch()->getWatchingChannel());
        CHECK(picker.getSelectedChannel().getType() !=
              Channel::Type::TwitchWatching);
        picker.hide();
    }
    settings.notificationToast = true;
    CHECK(!Toasts::isEnabled());

    CHECK(hasColor(split->getInput().grab().toImage(), QColor("#225588")));
    CHECK(host.styleSheet() == css);
    theme->themeName = "Dark";
    host.processEvents();
    CHECK(!hasColor(page->getTab()->grab().toImage(), QColor("#7744bb")));
    theme->themeName = "Host";
    host.processEvents();
    CHECK(hasColor(page->getTab()->grab().toImage(), QColor("#7744bb")));
    for (auto *shortcut : window->findChildren<QShortcut *>())
        CHECK(shortcut->context() != Qt::ApplicationShortcut &&
              shortcut->context() != Qt::WindowShortcut);
    window->setTopMost(true);
    CHECK(!window->isWindow() && !window->isTopMost());
    dock->close();
    CHECK(mainWindow.isVisible() && !window->isVisible());
    dock->show();
    CHECK(window->isVisible());
    window->close();
    CHECK(mainWindow.isVisible());
    window->show();
    int ticks = 0;
    QTimer::singleShot(50, &host, [&] { ++ticks; host.exit(0); });
    host.exec();
    CHECK(ticks == 1);
    channel.reset();
    auto delayedMarker = std::make_shared<int>(1);
    std::weak_ptr<int> delayedWeak = delayedMarker;
    AsyncRuntime::schedule(std::chrono::seconds(30), [delayedMarker] {});
    delayedMarker.reset();
    app.aboutToQuit();
    CHECK(delayedWeak.expired());
    CHECK(guard.isNull());
    settings.requestSave();
    settings.disableSave();
    app.stop();
    NetworkManager::deinit();
    CHECK(mainWindow.isVisible());
    QTimer::singleShot(250, &host, [&] { ++ticks; host.exit(0); });
    host.exec();
    CHECK(ticks == 2);
    std::cout << "Embedded real window and host lifecycle checks passed\n";
    return 0;
}

#include "EmbeddedWindowTest.moc"
