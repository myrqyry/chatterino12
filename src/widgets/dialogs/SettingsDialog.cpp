// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/dialogs/SettingsDialog.hpp"

#include "Application.hpp"
#include "common/Args.hpp"
#include "common/QLogging.hpp"
#include "controllers/commands/CommandController.hpp"
#include "controllers/hotkeys/HotkeyController.hpp"
#include "singletons/Settings.hpp"
#include "util/LayoutCreator.hpp"
#include "widgets/BaseWindow.hpp"
#include "widgets/helper/SettingsDialogTab.hpp"
#include "widgets/settingspages/AboutPage.hpp"
#include "widgets/settingspages/AccountsPage.hpp"
#include "widgets/settingspages/CommandPage.hpp"
#include "widgets/settingspages/ExternalToolsPage.hpp"
#include "widgets/settingspages/FiltersPage.hpp"
#include "widgets/settingspages/GeneralPage.hpp"
#include "widgets/settingspages/HostSettingsPage.hpp"
#include "widgets/settingspages/HighlightingPage.hpp"
#include "widgets/settingspages/IgnoresPage.hpp"
#include "widgets/settingspages/KeyboardSettingsPage.hpp"
#include "widgets/settingspages/ModerationPage.hpp"
#include "widgets/settingspages/NicknamesPage.hpp"
#include "widgets/settingspages/NotificationPage.hpp"
#include "widgets/settingspages/PluginsPage.hpp"

#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPointer>

using namespace Qt::Literals;

namespace chatterino {

SettingsDialog::SettingsDialog(QWidget *parent)
    : BaseWindow(
          {
              BaseWindow::Flags::DisableCustomScaling,
              BaseWindow::Flags::Dialog,
              BaseWindow::DisableLayoutSave,
              BaseWindow::BoundsCheckOnShow,
              BaseWindow::UseSettingsStylesheet,
          },
          parent)
{
    this->setObjectName("SettingsDialog");
    this->setWindowTitle(getApp()->getArgs().embeddedInHost ? "Chatterino12 Settings" : "Chatterino Settings");
    this->setWindowRole(u"chatterino.settings"_s);
    // Disable the ? button in the titlebar until we decide to use it
    this->setWindowFlags(this->windowFlags() &
                         ~Qt::WindowContextHelpButtonHint);

    this->resize(getApp()->getArgs().embeddedInHost ? QSize(760, 500) : QSize(915, 600));

    this->initUi();
    this->addTabs();
    if (hostPage_) showFullPreferences(false);

    this->addShortcuts();
    this->signalHolder_.managedConnect(getApp()->getHotkeys()->onItemsUpdated,
                                       [this]() {
                                           this->clearShortcuts();
                                           this->addShortcuts();
                                       });
}

void SettingsDialog::addShortcuts()
{
    this->setSearchPlaceholderText();
    HotkeyController::HotkeyMap actions{
        {"search",
         [this](std::vector<QString>) -> QString {
             this->ui_.search->setFocus();
             this->ui_.search->selectAll();
             return "";
         }},
        {"delete", nullptr},
        {"accept", nullptr},
        {"reject", nullptr},
        {"scrollPage", nullptr},
        {"openTab", nullptr},
    };

    this->shortcuts_ = getApp()->getHotkeys()->shortcutsForCategory(
        HotkeyCategory::PopupWindow, actions, this);
}
void SettingsDialog::setSearchPlaceholderText()
{
    QString searchHotkey;
    auto searchSeq = getApp()->getHotkeys()->getDisplaySequence(
        HotkeyCategory::PopupWindow, "search");
    if (!searchSeq.isEmpty())
    {
        searchHotkey =
            "(" + searchSeq.toString(QKeySequence::SequenceFormat::NativeText) +
            ")";
    }
    this->ui_.search->setPlaceholderText("Find in settings... " + searchHotkey);
}

void SettingsDialog::initUi()
{
    auto outerBox = LayoutCreator<QWidget>(this->getLayoutContainer())
                        .setLayoutType<QVBoxLayout>()
                        .withoutSpacing();

    // TOP
    auto title = outerBox.emplace<PageHeader>();
    auto edit = LayoutCreator<PageHeader>(title.getElement())
                    .setLayoutType<QHBoxLayout>()
                    .withoutMargin()
                    .emplace<QLineEdit>()
                    .assign(&this->ui_.search);
    this->setSearchPlaceholderText();
    edit->setClearButtonEnabled(true);
    edit->findChild<QAbstractButton *>()->setIcon(
        QPixmap(":/chatterino7/buttons/clearSearch.png"));
    this->ui_.search->installEventFilter(this);

    QObject::connect(edit.getElement(), &QLineEdit::textChanged, this,
                     &SettingsDialog::filterElements);

    // CENTER
    auto centerBox =
        outerBox.emplace<QHBoxLayout>().withoutMargin().withoutSpacing();

    // left side (tabs)
    centerBox.emplace<QWidget>()
        .assign(&this->ui_.tabContainerContainer)
        .setLayoutType<QVBoxLayout>()
        .withoutMargin()
        .assign(&this->ui_.tabContainer);
    this->ui_.tabContainerContainer->setFixedWidth(
        static_cast<int>((getApp()->getArgs().embeddedInHost ? 132 : 150) * this->dpi_));

    // right side (pages)
    centerBox.emplace<QStackedLayout>()
        .assign(&this->ui_.pageStack)
        .withoutMargin();

    this->ui_.pageStack->setContentsMargins(0, 0, 0, 0);

    outerBox->addSpacing(getApp()->getArgs().embeddedInHost ? 6 : 12);

    // BOTTOM
    if (getApp()->getArgs().embeddedInHost && HostSettingsPage::factory)
    {
        auto row = outerBox.emplace<QHBoxLayout>().withoutMargin();
        ui_.fullButton = row.emplace<QPushButton>("Full Chatterino settings").getElement();
        ui_.fullButton->setObjectName("fullChatterinoSettings");
        row->addStretch();
        connect(ui_.fullButton, &QPushButton::clicked, this, [this] {
            showFullPreferences(!fullPreferences_);
        });
    }
    auto buttons = outerBox.emplace<QDialogButtonBox>(Qt::Horizontal);
    {
        this->ui_.okButton =
            buttons->addButton("Ok", QDialogButtonBox::YesRole);
        this->ui_.cancelButton =
            buttons->addButton("Cancel", QDialogButtonBox::NoRole);
    }

    // ---- misc
    this->ui_.tabContainerContainer->setObjectName("tabWidget");
    this->ui_.pageStack->setObjectName("pages");

    QObject::connect(this->ui_.okButton, &QPushButton::clicked, this,
                     &SettingsDialog::onOkClicked);
    QObject::connect(this->ui_.cancelButton, &QPushButton::clicked, this,
                     &SettingsDialog::onCancelClicked);
}

void SettingsDialog::filterElements(const QString &text)
{
    if (hostPage_ && !fullPreferences_) return;
    // filter elements and hide pages
    for (auto &&tab : this->tabs_)
    {
        // filterElements returns true if anything on the page matches the search query
        tab->setVisible(tab->page()->filterElements(text) ||
                        tab->name().contains(text, Qt::CaseInsensitive));
    }

    // find next visible page
    if (this->lastSelectedByUser_ && this->lastSelectedByUser_->isVisible())
    {
        this->selectTab(this->lastSelectedByUser_, false);
    }
    else if (!this->selectedTab_->isVisible())
    {
        for (auto &&tab : this->tabs_)
        {
            if (tab->isVisible())
            {
                this->selectTab(tab, false);
                break;
            }
        }
    }

    // remove duplicate spaces
    bool shouldShowSpace = false;

    for (int i = 0; i < this->ui_.tabContainer->count(); i++)
    {
        auto *item = this->ui_.tabContainer->itemAt(i);
        if (auto *x = dynamic_cast<QSpacerItem *>(item); x)
        {
            x->changeSize(10, shouldShowSpace ? (getApp()->getArgs().embeddedInHost ? 8 : 16) : 0);
            shouldShowSpace = false;
        }
        else if (item->widget())
        {
            shouldShowSpace |= item->widget()->isVisible();
        }
    }
}

void SettingsDialog::setElementFilter(const QString &query)
{
    this->ui_.search->setText(query);
}

bool SettingsDialog::eventFilter(QObject *object, QEvent *event)
{
    if (object == this->ui_.search && event->type() == QEvent::KeyPress)
    {
        auto *keyEvent = dynamic_cast<QKeyEvent *>(event);
        if (keyEvent == QKeySequence::DeleteStartOfWord &&
            this->ui_.search->selectionLength() > 0)
        {
            this->ui_.search->backspace();
            return true;
        }
    }
    return false;
}

void SettingsDialog::addTabs()
{
    this->ui_.tabContainer->setSpacing(0);
    this->ui_.tabContainer->setContentsMargins(0, 20, 0, 20);

    if (getApp()->getArgs().embeddedInHost && HostSettingsPage::factory)
    {
        hostPage_ = HostSettingsPage::factory();
        if (hostPage_)
            this->addTab([this]{ return hostPage_; }, "OBS integration",
                ":/chatterino7/settings/about.svg", SettingsTabId::HostIntegration);
    }
    // Constructors are wrapped in std::function to remove some strain from first time loading.

    // clang-format off
    this->addTab([]{return new GeneralPage;},          "General",        ":/chatterino7/settings/about.svg", SettingsTabId::General);
    this->ui_.tabContainer->addSpacing(getApp()->getArgs().embeddedInHost ? 8 : 16);
    this->addTab([]{return new AccountsPage;},         "Accounts",       ":/chatterino7/settings/accounts.svg", SettingsTabId::Accounts);
    this->addTab([]{return new NicknamesPage;},        "Nicknames",      ":/chatterino7/settings/accounts.svg");
    this->ui_.tabContainer->addSpacing(getApp()->getArgs().embeddedInHost ? 8 : 16);
    this->addTab([]{return new CommandPage;},          "Commands",       ":/chatterino7/settings/commands.svg");
    this->addTab([]{return new HighlightingPage;},     "Highlights",     ":/chatterino7/settings/notifications.svg", SettingsTabId::Highlights);
    this->addTab([]{return new IgnoresPage;},          "Ignores",        ":/chatterino7/settings/ignore.svg");
    this->addTab([]{return new FiltersPage;},          "Filters",        ":/chatterino7/settings/filters.svg");
    this->ui_.tabContainer->addSpacing(getApp()->getArgs().embeddedInHost ? 8 : 16);
    this->addTab([]{return new KeyboardSettingsPage;}, "Hotkeys",        ":/chatterino7/settings/keybinds.svg");
    this->addTab([]{return new ModerationPage;},       "Moderation",     ":/chatterino7/settings/moderation.svg", SettingsTabId::Moderation);
    this->addTab([]{return new NotificationPage;},     "Live Notifications",  ":/chatterino7/settings/notification2.svg");
    this->addTab([]{return new ExternalToolsPage;},    "External tools", ":/chatterino7/settings/externaltools.svg");
#ifdef CHATTERINO_HAVE_PLUGINS
    this->addTab([]{return new PluginsPage;},          "Plugins",        ":/chatterino7/settings/plugins.svg");
#endif
    this->ui_.tabContainer->addStretch(1);
    this->addTab([]{return new AboutPage;},            "About",          ":/chatterino7/settings/about.svg", SettingsTabId::About, Qt::AlignBottom);
    // clang-format on
}

void SettingsDialog::showFullPreferences(bool full)
{
    if (!hostPage_) return;
    fullPreferences_ = full;
    ui_.tabContainerContainer->setVisible(full);
    ui_.search->clear();
    ui_.search->setVisible(full);
    if (ui_.fullButton)
        ui_.fullButton->setText(full ? "Back to OBS settings" : "Full Chatterino settings");
    if (full)
    {
        // A search in the full view may have hidden navigation entries.
        // Restoring the view must restore them even when the query is empty.
        filterElements(QString());
        for (auto *tab : tabs_)
            if (tab->id() != SettingsTabId::HostIntegration) tab->page()->onShow();
    }
    selectTab(full ? SettingsTabId::General : SettingsTabId::HostIntegration);
}

void SettingsDialog::addTab(std::function<SettingsPage *()> page,
                            const QString &name, const QString &iconPath,
                            SettingsTabId id, Qt::Alignment alignment)
{
    auto *tab =
        new SettingsDialogTab(this, std::move(page), name, iconPath, id);
    tab->setFixedHeight(static_cast<int>((getApp()->getArgs().embeddedInHost ? 22 : 30) * this->dpi_));

    this->ui_.tabContainer->addWidget(tab, 0, alignment);
    this->tabs_.push_back(tab);

    if (this->tabs_.size() == 1)
    {
        this->selectTab(tab);
    }
}

void SettingsDialog::selectTab(SettingsDialogTab *tab, bool byUser)
{
    // add page if it's not been added yet
    [&] {
        for (int i = 0; i < this->ui_.pageStack->count(); i++)
        {
            if (this->ui_.pageStack->itemAt(i)->widget() == tab->page())
            {
                return;
            }
        }

        this->ui_.pageStack->addWidget(tab->page());
    }();

    this->ui_.pageStack->setCurrentWidget(tab->page());

    if (this->selectedTab_ != nullptr)
    {
        this->selectedTab_->setSelected(false);
        if (!getApp()->getArgs().embeddedInHost) this->selectedTab_->setStyleSheet("color: #FFF");
    }

    tab->setSelected(true);
    if (!getApp()->getArgs().embeddedInHost) tab->setStyleSheet(
        "background: #222; color: #4FC3F7;"  // Should this be same as accent color?
        "/*border: 1px solid #555; border-right: none;*/");
    this->selectedTab_ = tab;
    if (byUser)
    {
        this->lastSelectedByUser_ = tab;
    }
}

void SettingsDialog::selectTab(SettingsTabId id)
{
    auto *t = this->tab(id);
    assert(t);
    if (!t)
    {
        return;
    }

    this->selectTab(t);
}

SettingsDialogTab *SettingsDialog::tab(SettingsTabId id)
{
    for (auto &&tab : this->tabs_)
    {
        if (tab->id() == id)
        {
            return tab;
        }
    }

    assert(false);
    return nullptr;
}

void SettingsDialog::showDialog(QWidget *parent,
                                SettingsDialogPreference preferredTab, const QString &roomToShare)
{
    static QPointer<SettingsDialog> instance;
    const bool alreadyOpen = instance && instance->isVisible();
    if (!instance)
        instance = new SettingsDialog(parent);
    if (!alreadyOpen || !instance->hostPage_)
    {
        instance->refresh();
        getSettings()->saveSnapshot();
    }
    if (instance->hostPage_)
    {
        if (preferredTab == SettingsDialogPreference::HostIntegration ||
            (!alreadyOpen && preferredTab == SettingsDialogPreference::NoPreference))
            instance->showFullPreferences(false);
        else if (preferredTab != SettingsDialogPreference::NoPreference)
            instance->showFullPreferences(true);
    }

    switch (preferredTab)
    {
        case SettingsDialogPreference::Accounts:
            instance->selectTab(SettingsTabId::Accounts);
            break;

        case SettingsDialogPreference::Highlights:
            instance->selectTab(SettingsTabId::Highlights);
            break;

        case SettingsDialogPreference::ModerationActions:
            if (auto *tab = instance->tab(SettingsTabId::Moderation))
            {
                instance->selectTab(tab);
                if (auto *page = dynamic_cast<ModerationPage *>(tab->page()))
                {
                    page->selectModerationActions();
                }
            }
            break;

        case SettingsDialogPreference::StreamerMode: {
            instance->selectTab(SettingsTabId::General);
        }
        break;

        case SettingsDialogPreference::About: {
            instance->selectTab(SettingsTabId::About);
        }
        break;

        default:;
    }

    if(preferredTab==SettingsDialogPreference::HostIntegration &&
       instance->hostPage_ && instance->hostPage_->addRoomToDraft && !roomToShare.isEmpty())
        instance->hostPage_->addRoomToDraft(roomToShare);
    instance->show();
    if (preferredTab == SettingsDialogPreference::StreamerMode)
    {
        // this is needed because each time the settings are opened, the query is reset
        instance->setElementFilter("Streamer Mode");
    }
    instance->activateWindow();
    instance->raise();
    instance->setFocus();
}

void SettingsDialog::refresh()
{
    // Keep the compact host entry inexpensive and preserve the draft.
    if (hostPage_ && !fullPreferences_)
    {
        hostPage_->onShow();
        return;
    }
    // Updates tabs.
    for (auto *tab : this->tabs_)
    {
        tab->page()->onShow();
    }
}

void SettingsDialog::scaleChangedEvent(float newScale)
{
    assert(newScale == 1.F &&
           "Scaling is disabled for the settings dialog - its scale should "
           "always be 1");

    for (SettingsDialogTab *tab : this->tabs_)
    {
        tab->setFixedHeight(getApp()->getArgs().embeddedInHost ? 22 : 30);
    }

    if (this->ui_.tabContainerContainer)
    {
        this->ui_.tabContainerContainer->setFixedWidth(getApp()->getArgs().embeddedInHost ? 132 : 150);
    }
}

void SettingsDialog::showEvent(QShowEvent *e)
{
    this->ui_.search->setText("");
    BaseWindow::showEvent(e);
}

///// Widget creation helpers
void SettingsDialog::onOkClicked()
{
    if (hostPage_ && hostPage_->commit && !hostPage_->commit())
    {
        showFullPreferences(false);
        return;
    }
    if (!getApp()->getArgs().dontSaveSettings)
    {
        getApp()->getCommands()->save();
    }

    getSettings()->requestSave();

    this->close();
}

void SettingsDialog::onCancelClicked()
{
    if (hostPage_ && hostPage_->discard) hostPage_->discard();
    getSettings()->restoreSnapshot();

    this->close();
}

}  // namespace chatterino
