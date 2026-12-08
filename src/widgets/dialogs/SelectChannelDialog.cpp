// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/dialogs/SelectChannelDialog.hpp"

#include "Application.hpp"
#include "obs/ChatScope.hpp"
#include "singletons/Paths.hpp"
#include "singletons/StreamerMode.hpp"
#include <QDir>
#include <QMenu>
#include <QSettings>
#include <QToolButton>
#include "common/Args.hpp"
#include "common/QLogging.hpp"
#include "controllers/hotkeys/HotkeyController.hpp"
#include "providers/kick/KickChatServer.hpp"
#include "providers/chatbus/PublicLiveChannel.hpp"
#include "providers/chatbus/PublicLivePacket.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "singletons/Fonts.hpp"
#include "singletons/Theme.hpp"
#include "util/MultiChannel.hpp"
#include "widgets/BasePopup.hpp"
#include "widgets/helper/SizedNotebook.hpp"

#include "widgets/helper/NotebookTab.hpp"

#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

#include <vector>

namespace {

using namespace chatterino;

// Only full, recognized HTTPS channel URLs identify a provider. Bare names
// remain scoped to the user's selected platform; no network lookup is needed.
std::optional<MultiChannel::Spec> roomFromUrl(const QString &input)
{
    using Platform = MultiChannel::Platform;
    const QUrl url(input.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || url.port() != -1)
        return std::nullopt;
    const auto host = url.host();
    const auto path = url.path();
    if (host == "twitch.tv" || host == "www.twitch.tv" || host == "m.twitch.tv" ||
        host == "kick.com" || host == "www.kick.com")
    {
        const auto name = QRegularExpression("^/([a-zA-Z0-9_][a-zA-Z0-9_-]{0,99})/?$").match(path).captured(1).toLower();
        if (name.isEmpty() || QStringList{"directory","videos","downloads","settings","search","browse","categories","following","login","signup"}.contains(name))
            return std::nullopt;
        const bool kick = host == "kick.com" || host == "www.kick.com";
        if (!kick && name.contains('-')) return std::nullopt;
        return MultiChannel::Spec{kick ? Platform::Kick : Platform::Twitch, name};
    }
    if (auto name = publiclive::normalizeYouTubeRoom(input); !name.isEmpty())
        return MultiChannel::Spec{Platform::YouTube, name};
    if (auto name = publiclive::normalizeRoom(input); !name.isEmpty())
        return MultiChannel::Spec{Platform::TikTok, name};
    return std::nullopt;
}

constexpr int maxSavedRooms=32;
QStringList savedRooms(const QSettings &settings,const QString &key)
{
    QStringList rooms;
    for(const auto &room:settings.value(key).toStringList())
    {
        if(obschat::canonicalScope(room)&&!rooms.contains(room))
            rooms.append(room);
        if(rooms.size()>=maxSavedRooms)break;
    }
    return rooms;
}

QString savedRoomsPath()
{
    return QDir(getApp()->getPaths().settingsDirectory).filePath("saved-chat-rooms.ini");
}

QString labelForRoom(const QString &key)
{
    const auto platform=key.section(':',0,0);
    const auto label=platform=="youtube"?"YouTube":platform=="tiktok"?"TikTok":platform=="kick"?"Kick":"Twitch";
    return QString(label)+": "+key.section(':',1);
}

class AddToMultiChannel : public BasePopup
{
    Q_OBJECT

public:
    AddToMultiChannel(QWidget *parent = nullptr)
        : BasePopup(
              {
                  BaseWindow::EnableCustomFrame,
                  BaseWindow::DisableLayoutSave,
                  BaseWindow::BoundsCheckOnShow,
              },
              parent)
        , platform(new QComboBox)
        , name(new QLineEdit)
    {
        this->setAttribute(Qt::WA_DeleteOnClose);
        this->setWindowTitle("Add Channel");

        auto *layout = new QVBoxLayout(this->getLayoutContainer());

        this->platform->addItem(
            "Twitch", QVariant::fromValue(MultiChannel::Platform::Twitch));
        this->platform->addItem(
            "Kick", QVariant::fromValue(MultiChannel::Platform::Kick));
        if (getApp()->getArgs().embeddedInHost)
        {
            this->platform->addItem("YouTube", QVariant::fromValue(MultiChannel::Platform::YouTube));
            this->platform->addItem("TikTok", QVariant::fromValue(MultiChannel::Platform::TikTok));
        }
        layout->addWidget(this->platform);

        this->name->setPlaceholderText("Channel name or livestream URL");
        layout->addWidget(this->name);
        this->validation = new QLabel;
        this->validation->setWordWrap(true);
        this->validation->hide();
        layout->addWidget(this->validation);
        connect(this->name,&QLineEdit::textChanged,this->validation,&QWidget::hide);


        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                             QDialogButtonBox::Cancel);
        QObject::connect(buttons, &QDialogButtonBox::accepted, this,
                         &AddToMultiChannel::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, this,
                         &AddToMultiChannel::close);
        layout->addStretch();
        layout->addWidget(buttons);

        this->addShortcuts();
        this->name->setFocus();
    }

    void addShortcuts() override
    {
        HotkeyController::HotkeyMap actions{
            {"accept",
             [this](const std::vector<QString> &) -> QString {
                 this->accept();
                 return {};
             }},
            {"reject",
             [this](const std::vector<QString> &) -> QString {
                 this->close();
                 return {};
             }},
        };

        this->shortcuts_ = getApp()->getHotkeys()->shortcutsForCategory(
            HotkeyCategory::PopupWindow, actions, this);
    }

Q_SIGNALS:
    // NOLINTNEXTLINE(readability-inconsistent-declaration-parameter-name)
    void specAdded(chatterino::MultiChannel::Spec spec);

private:
    void accept()
    {
        auto nameText = this->name->text().trimmed();
        auto platform =
            this->platform->currentData().value<MultiChannel::Platform>();
        if (nameText.contains("://"))
        {
            const auto detected = roomFromUrl(nameText);
            if (!detected || this->platform->findData(QVariant::fromValue(detected->platform)) < 0)
            {
                this->validation->setText("Paste a supported HTTPS channel URL or enter a channel name.");
                this->validation->show();
                this->name->setFocus();
                return;
            }
            platform=detected->platform;
            nameText=detected->name;
        }
        if (platform == MultiChannel::Platform::YouTube) nameText = publiclive::normalizeYouTubeRoom(nameText);
        if (platform == MultiChannel::Platform::TikTok) nameText = publiclive::normalizeRoom(nameText);
        if (nameText.isEmpty()) {
            this->validation->setText("Enter a valid channel name or livestream URL.");
            this->validation->show();
            this->name->setFocus(); return;
        }
        if (!nameText.isEmpty())
        {
            this->specAdded(MultiChannel::Spec{
                .platform = platform,
                .name = nameText,
            });
        }
        this->close();
    }

    QLabel *validation = nullptr;
    QComboBox *platform = nullptr;
    QLineEdit *name = nullptr;
};

QListWidgetItem *makeMultiChannelItem(const MultiChannel::Spec &spec)
{
    QString name;
    switch (spec.platform)
    {
        case MultiChannel::Platform::Twitch:
            name += u"[T] ";
            break;
        case MultiChannel::Platform::Kick:
            name += u"[K] ";
            break;
        case MultiChannel::Platform::YouTube:
            name += u"[YT] ";
            break;
        case MultiChannel::Platform::TikTok:
            name += u"[TT] ";
            break;
    }
    name += spec.name;
    auto *item = new QListWidgetItem(name);
    item->setData(Qt::UserRole, QVariant::fromValue(spec));
    return item;
}

QListWidgetItem *makeMultiChannelItem(const MultiChannel::ChildChannel &chan)
{
    return makeMultiChannelItem(MultiChannel::Spec{
        .platform = chan.platform,
        .name = chan.channel->getName(),
    });
}

}  // namespace

namespace chatterino {

SelectChannelDialog::SelectChannelDialog(QWidget *parent)
    : BaseWindow(
          {
              BaseWindow::Flags::EnableCustomFrame,
              BaseWindow::Flags::Dialog,
              BaseWindow::DisableLayoutSave,
              BaseWindow::BoundsCheckOnShow,
          },
          parent)
    , selectedChannel_(Channel::getEmpty())
{
    using AutoCheckedRadioButton = detail::AutoCheckedRadioButton;

    this->setWindowTitle("Select a channel to join");

    this->tabFilter_.dialog = this;

    auto &ui = this->ui_;
    auto *rootLayout = new QVBoxLayout(this->getLayoutContainer());
    rootLayout->setContentsMargins({});
    ui.notebook = new SizedNotebook(this->getLayoutContainer());
    // A compact menu, rather than a permanent list occupying picker space.
    auto *savedButton=new QToolButton(this);
    savedButton->setText("Saved rooms");
    savedButton->setToolTip("Favorite channels and recently confirmed rooms, stored locally.");
    savedButton->setPopupMode(QToolButton::InstantPopup);
    auto *savedMenu=new QMenu(savedButton);
    savedMenu->setObjectName("savedChannelMenu");
    savedButton->setMenu(savedMenu);
    rootLayout->addWidget(savedButton,0,Qt::AlignLeft);
    connect(savedMenu,&QMenu::aboutToShow,this,[this,savedMenu]{
        savedMenu->clear();
        if(getApp()->getStreamerMode()->isEnabled())return;
        QSettings store(savedRoomsPath(),QSettings::IniFormat);
        const auto favorites=savedRooms(store,"favorites");
        const auto recent=savedRooms(store,"recent");
        const auto current=selectedRoomKey();
        auto addRoom=[this,savedMenu](const QString &key){
            if((key.startsWith("youtube:")||key.startsWith("tiktok:"))&&!ui_.youtubePage)return;
            auto *action=savedMenu->addAction(labelForRoom(key));
            connect(action,&QAction::triggered,this,[this,key]{selectRoomKey(key);});
        };
        if(!favorites.isEmpty()){
            savedMenu->addSection("Favorites");
            for(const auto &room:favorites)addRoom(room);
        }
        if(!recent.isEmpty()){
            savedMenu->addSection("Recent");
            for(const auto &room:recent)if(!favorites.contains(room))addRoom(room);
        }
        if(favorites.isEmpty()&&recent.isEmpty())savedMenu->addAction("No saved rooms yet")->setEnabled(false);
        savedMenu->addSeparator();
        const bool pinned=favorites.contains(current);
        auto *pin=savedMenu->addAction(pinned?"Unfavorite selected room":"Favorite selected room");
        pin->setEnabled(!current.isEmpty()&&(pinned||favorites.size()<maxSavedRooms));
        connect(pin,&QAction::triggered,this,[this,current]{
            if(getApp()->getStreamerMode()->isEnabled()||current.isEmpty())return;
            QSettings store(savedRoomsPath(),QSettings::IniFormat);
            auto rooms=savedRooms(store,"favorites");
            if(!rooms.removeAll(current)&&rooms.size()<maxSavedRooms)rooms.prepend(current);
            store.setValue("favorites",rooms);
        });
        auto *clear=savedMenu->addAction("Clear recent rooms");
        clear->setEnabled(!recent.isEmpty());
        connect(clear,&QAction::triggered,this,[]{
            QSettings store(savedRoomsPath(),QSettings::IniFormat);store.remove("recent");
        });
    });
    savedButton->setVisible(!getApp()->getStreamerMode()->isEnabled());
    connect(getApp()->getStreamerMode(),&IStreamerMode::changed,savedButton,[savedButton,savedMenu](bool enabled){
        if(enabled)savedMenu->hide();
        savedButton->setVisible(!enabled);
    });
    rootLayout->addWidget(ui.notebook, 1);

    ui.twitchPage = new QWidget;
    auto *layout = new QVBoxLayout(ui.twitchPage);

    // Channel
    ui.channel = new AutoCheckedRadioButton("Channel");
    layout->addWidget(ui.channel);

    ui.channelLabel = new QLabel("Join a Twitch channel by its channel name");
    ui.channelLabel->setVisible(false);
    layout->addWidget(ui.channelLabel);

    ui.channelName = new QLineEdit();
    ui.channelName->setPlaceholderText("Channel name or livestream URL");
    ui.channelName->setVisible(false);
    layout->addWidget(ui.channelName);

    QObject::connect(ui.channel, &AutoCheckedRadioButton::toggled, this,
                     [this](bool enabled) {
                         auto &ui = this->ui_;
                         ui.channelName->setVisible(enabled);
                         ui.channelLabel->setVisible(enabled);

                         if (enabled)
                         {
                             ui.channelName->setFocus();
                             ui.channelName->selectAll();
                         }
                         ui.notebook->updateGeometry();
                     });

    ui.channel->installEventFilter(&this->tabFilter_);
    ui.channelName->installEventFilter(&this->tabFilter_);

    // Whispers
    ui.whispers = new AutoCheckedRadioButton("Whispers");
    layout->addWidget(ui.whispers);

    ui.whispersLabel = new QLabel(
        "Shows the whispers that you receive while Chatterino is running");
    ui.whispersLabel->setVisible(false);
    ui.whispersLabel->setWordWrap(true);
    layout->addWidget(ui.whispersLabel);

    QObject::connect(ui.whispers, &AutoCheckedRadioButton::toggled, this,
                     [this](bool enabled) {
                         auto &ui = this->ui_;
                         ui.whispersLabel->setVisible(enabled);
                         ui.notebook->updateGeometry();
                     });

    ui.whispers->installEventFilter(&this->tabFilter_);

    // Mentions
    ui.mentions = new AutoCheckedRadioButton("Mentions");
    layout->addWidget(ui.mentions);

    ui.mentionsLabel = new QLabel(
        "Shows all the messages that highlight you from any channel");
    ui.mentionsLabel->setVisible(false);
    ui.mentionsLabel->setWordWrap(true);
    layout->addWidget(ui.mentionsLabel);

    QObject::connect(ui.mentions, &AutoCheckedRadioButton::toggled, this,
                     [this](bool enabled) {
                         auto &ui = this->ui_;
                         ui.mentionsLabel->setVisible(enabled);
                         ui.notebook->updateGeometry();
                     });

    ui.mentions->installEventFilter(&this->tabFilter_);

    // Watching
    ui.watching = new AutoCheckedRadioButton("Watching");
    layout->addWidget(ui.watching);

    ui.watchingLabel = new QLabel("Requires the Chatterino browser extension");
    ui.watchingLabel->setVisible(false);
    layout->addWidget(ui.watchingLabel);

    QObject::connect(ui.watching, &AutoCheckedRadioButton::toggled, this,
                     [this](bool enabled) {
                         auto &ui = this->ui_;
                         ui.watchingLabel->setVisible(enabled);
                         ui.notebook->updateGeometry();
                     });

    if (getApp()->getArgs().embeddedInHost)
    {
        ui.watching->hide();
        ui.watching->setEnabled(false);
        ui.watchingLabel->hide();
    }
    else
        ui.watching->installEventFilter(&this->tabFilter_);

    // Live
    ui.live = new AutoCheckedRadioButton("Live");
    layout->addWidget(ui.live);

    ui.liveLabel = new QLabel("Shows when channels go live");
    ui.liveLabel->setVisible(false);
    layout->addWidget(ui.liveLabel);

    QObject::connect(ui.live, &AutoCheckedRadioButton::toggled, this,
                     [this](bool enabled) {
                         auto &ui = this->ui_;
                         ui.liveLabel->setVisible(enabled);
                         ui.notebook->updateGeometry();
                     });

    ui.live->installEventFilter(&this->tabFilter_);

    // Automod
    ui.automod = new AutoCheckedRadioButton("AutoMod");
    layout->addWidget(ui.automod);

    ui.automodLabel = new QLabel("Shows when AutoMod catches a message in "
                                 "any channel you moderate.");
    ui.automodLabel->setVisible(false);
    ui.automodLabel->setWordWrap(true);
    layout->addWidget(ui.automodLabel);

    QObject::connect(ui.automod, &AutoCheckedRadioButton::toggled, this,
                     [this](bool enabled) {
                         auto &ui = this->ui_;
                         ui.automodLabel->setVisible(enabled);
                         ui.notebook->updateGeometry();
                     });

    ui.automod->installEventFilter(&this->tabFilter_);

    layout->addStretch(1);

    ui.notebook->addPage(ui.twitchPage, "Twitch");

    // Kick
    {
        ui.kickPage = new QWidget;
        auto *layout = new QVBoxLayout(ui.kickPage);

        auto *kickLabel = new QLabel(
            "Join a Kick channel by its name. Sign in to your Kick account "
            "to send messages and use available moderation controls.");
        kickLabel->setWordWrap(true);
        layout->addWidget(kickLabel);

        ui.kickName = new QLineEdit();
        ui.kickName->setPlaceholderText("Channel name or livestream URL");
        layout->addWidget(ui.kickName);

        layout->addStretch(1);

        ui.notebook->addPage(ui.kickPage, "Kick");
    }
    if(getApp()->getArgs().embeddedInHost){
        ui.tiktokPage=new QWidget;
        auto *layout=new QVBoxLayout(ui.tiktokPage);
        auto *label=new QLabel("Join a public TikTok LIVE chat. Enter @username or a TikTok LIVE URL. Read-only.");
        label->setWordWrap(true);layout->addWidget(label);
        ui.tiktokName=new QLineEdit;
        ui.tiktokName->setPlaceholderText("@username");
        ui.tiktokName->setObjectName("tiktokChannelName");
        layout->addWidget(ui.tiktokName);
        ui.tiktokValidation=new QLabel;
        ui.tiktokValidation->setObjectName("tiktokPickerValidation");
        ui.tiktokValidation->setTextFormat(Qt::PlainText);
        ui.tiktokValidation->setWordWrap(true);
        ui.tiktokValidation->hide();
        layout->addWidget(ui.tiktokValidation);
        connect(ui.tiktokName,&QLineEdit::textChanged,this,[this]{
            ui_.tiktokValidation->hide();ui_.notebook->updateGeometry();
        });
        layout->addStretch(1);
        ui.notebook->addPage(ui.tiktokPage,"TikTok");
        ui.youtubePage=new QWidget;
        auto *ytLayout=new QVBoxLayout(ui.youtubePage);
        auto *ytLabel=new QLabel("Public YouTube Live chat (read-only, no API key). Paste a livestream URL, video ID, channel ID or @handle.");
        ytLabel->setWordWrap(true);ytLayout->addWidget(ytLabel);
        ui.youtubeName=new QLineEdit;
        ui.youtubeName->setPlaceholderText("YouTube Live URL or @handle");
        ui.youtubeName->setObjectName("youtubeChannelName");
        ytLayout->addWidget(ui.youtubeName);
        ui.youtubeValidation=new QLabel;
        ui.youtubeValidation->setObjectName("channelPickerValidation");
        ui.youtubeValidation->setTextFormat(Qt::PlainText);
        ui.youtubeValidation->setWordWrap(true);
        ui.youtubeValidation->hide();
        ytLayout->addWidget(ui.youtubeValidation);
        connect(ui.youtubeName,&QLineEdit::textChanged,this,[this]{
            ui_.youtubeValidation->hide();ui_.notebook->updateGeometry();
        });
        ytLayout->addStretch(1);
        ui.notebook->addPage(ui.youtubePage,"YouTube");
    }
    // Multi
    {
        ui.multiPage = new QWidget;
        ui.multiView = new QListWidget;
        ui.multiView->setObjectName("multiChannelRooms");
        ui.multiIndicatorMode = new QComboBox;
        auto *layout = new QVBoxLayout(ui.multiPage);
        {
            auto *descriptionLabel = new QLabel(
                "Show multiple channels in one split. From the input box, you "
                "can select an active/context channel to send messages in. "
                "Report issues <a "
                "href=\"https://github.com/myrqyry/chatterino12/issues\">here</"
                "a>.");
            descriptionLabel->setWordWrap(true);
            descriptionLabel->setOpenExternalLinks(true);
            layout->addWidget(descriptionLabel);

            auto *header = new QWidget;
            auto *add = new QPushButton("Add");
            auto *remove = new QPushButton("Remove");
            auto *headerLayout = new QHBoxLayout(header);
            headerLayout->addWidget(add, 1);
            headerLayout->addWidget(remove, 1);
            layout->addWidget(header);

            QObject::connect(add, &QPushButton::clicked, this, [this] {
                auto *diag = new AddToMultiChannel(this);
                QObject::connect(diag, &AddToMultiChannel::specAdded, this,
                                 [this](const MultiChannel::Spec &spec) {
                                     auto *list=this->ui_.multiView;
                                     for(int i=0;i<list->count();++i)
                                     {
                                         const auto existing=list->item(i)->data(Qt::UserRole).value<MultiChannel::Spec>();
                                         if(existing.platform==spec.platform &&
                                            existing.name.compare(spec.name,spec.platform==MultiChannel::Platform::YouTube?Qt::CaseSensitive:Qt::CaseInsensitive)==0)
                                         {
                                             list->setCurrentRow(i);return;
                                         }
                                     }
                                     list->addItem(makeMultiChannelItem(spec));
                                     list->setCurrentRow(list->count()-1);
                                 });
                diag->show();
            });
            QObject::connect(remove, &QPushButton::clicked, this, [this] {
                delete this->ui_.multiView->currentItem();
            });
        }

        ui.multiView->setAutoScroll(true);
        ui.multiView->setSelectionMode(QListWidget::SingleSelection);
        ui.multiView->setSelectionBehavior(QListWidget::SelectRows);
        ui.multiView->setDragDropMode(QListWidget::InternalMove);
        ui.multiView->setFrameStyle(QFrame::NoFrame);
        ui.multiView->setSizeAdjustPolicy(QListView::AdjustToContents);
        layout->addWidget(ui.multiView, 1);

        layout->addWidget(new QLabel("Channel indicator:"));
        {
            using Mode = MultiChannelIndicatorMode;

            auto v = [](Mode mode) {
                return QVariant::fromValue(mode);
            };
            ui.multiIndicatorMode->addItem("None", v(Mode::None));
            ui.multiIndicatorMode->addItem("Platform badge if unselected",
                                           v(Mode::PlatformBadgeIfUnselected));
            ui.multiIndicatorMode->addItem("Platform badge",
                                           v(Mode::PlatformBadgeAlways));
            ui.multiIndicatorMode->addItem("Channel name",
                                           v(Mode::ChannelName));
            ui.multiIndicatorMode->setCurrentIndex(1);
        }
        layout->addWidget(ui.multiIndicatorMode);

        ui.notebook->addPage(ui.multiPage, "Multi");
    }

    ui.inputValidation=new QLabel;
    ui.inputValidation->setObjectName("roomInputValidation");
    ui.inputValidation->setWordWrap(true);
    ui.inputValidation->setContentsMargins(10,0,10,0);
    ui.inputValidation->hide();
    rootLayout->addWidget(ui.inputValidation);
    for(auto *field:{ui.channelName,ui.kickName,ui.tiktokName,ui.youtubeName})
        if(field)connect(field,&QLineEdit::textChanged,ui.inputValidation,&QWidget::hide);
    auto *buttonBox =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttonBox->setContentsMargins({10, 10, 10, 10});
    rootLayout->addWidget(buttonBox);

    QObject::connect(buttonBox, &QDialogButtonBox::accepted, this, [this] {
        this->ok();
    });
    QObject::connect(buttonBox, &QDialogButtonBox::rejected, [this] {
        this->close();
    });

    this->addShortcuts();

    this->themeChangedEvent();
}

QString SelectChannelDialog::selectedRoomKey() const
{
    auto *page=ui_.notebook->getSelectedPage();
    if(page==ui_.twitchPage&&ui_.channel->isChecked()){
        auto name=ui_.channelName->text().trimmed();
        if(name.startsWith('#'))name.remove(0,1);
        return obschat::channelKey("twitch",name);
    }
    if(page==ui_.kickPage)return obschat::channelKey("kick",ui_.kickName->text());
    if(page==ui_.youtubePage&&ui_.youtubeName)return obschat::channelKey("youtube",publiclive::normalizeYouTubeRoom(ui_.youtubeName->text()));
    if(page==ui_.tiktokPage&&ui_.tiktokName)return obschat::channelKey("tiktok",publiclive::normalizeRoom(ui_.tiktokName->text()));
    return {};
}

void SelectChannelDialog::selectRoomKey(const QString &key)
{
    if(getApp()->getStreamerMode()->isEnabled()||!obschat::canonicalScope(key))return;
    const auto platform=key.section(':',0,0);
    const auto name=key.section(':',1);
    QWidget *page=nullptr;
    QLineEdit *field=nullptr;
    if(platform=="twitch"){page=ui_.twitchPage;field=ui_.channelName;ui_.channel->setChecked(true);}
    else if(platform=="kick"){page=ui_.kickPage;field=ui_.kickName;}
    else if(platform=="youtube"){page=ui_.youtubePage;field=ui_.youtubeName;}
    else if(platform=="tiktok"){page=ui_.tiktokPage;field=ui_.tiktokName;}
    if(!page||!field)return;
    ui_.notebook->select(page);
    field->setText(name);field->setFocus();field->selectAll();
}

void SelectChannelDialog::ok()
{
    ui_.inputValidation->hide();
    auto *page=ui_.notebook->getSelectedPage();
    QLineEdit *field=nullptr;
    if(page==ui_.twitchPage&&ui_.channel->isChecked())field=ui_.channelName;
    else if(page==ui_.kickPage)field=ui_.kickName;
    else if(page==ui_.youtubePage)field=ui_.youtubeName;
    else if(page==ui_.tiktokPage)field=ui_.tiktokName;
    if(field&&field->text().contains("://"))
    {
        const auto detected=roomFromUrl(field->text());
        if(!detected || ((detected->platform==MultiChannel::Platform::YouTube || detected->platform==MultiChannel::Platform::TikTok) && !ui_.youtubePage))
        {
            // Preserve the existing provider-specific guidance on public tabs.
            if(page!=ui_.youtubePage&&page!=ui_.tiktokPage){
                ui_.inputValidation->setText("Paste a supported HTTPS livestream URL or enter a channel name.");
                ui_.inputValidation->show();field->setFocus();return;
            }
        }
        else
        {
            using P=MultiChannel::Platform;
            switch(detected->platform)
            {
                case P::Twitch: ui_.notebook->select(ui_.twitchPage);ui_.channel->setChecked(true);ui_.channelName->setText(detected->name);break;
                case P::Kick: ui_.notebook->select(ui_.kickPage);ui_.kickName->setText(detected->name);break;
                case P::YouTube: ui_.notebook->select(ui_.youtubePage);ui_.youtubeName->setText(detected->name);break;
                case P::TikTok: ui_.notebook->select(ui_.tiktokPage);ui_.tiktokName->setText(detected->name);break;
            }
        }
    }
    if(page==ui_.multiPage&&ui_.multiView->count()==0){
        ui_.inputValidation->setText("Add at least one channel to the combined split.");
        ui_.inputValidation->show();return;
    }

    if(ui_.tiktokPage&&ui_.notebook->getSelectedPage()==ui_.tiktokPage&&publiclive::normalizeRoom(ui_.tiktokName->text()).isEmpty()){
        ui_.tiktokValidation->setText("Enter a valid TikTok @username or HTTPS LIVE URL.");
        ui_.tiktokValidation->show();ui_.notebook->updateGeometry();ui_.tiktokName->setFocus();return;
    }
    if(ui_.youtubePage&&ui_.notebook->getSelectedPage()==ui_.youtubePage&&publiclive::normalizeYouTubeRoom(ui_.youtubeName->text()).isEmpty()){
        ui_.youtubeValidation->setText("Enter a valid YouTube video ID, UC channel ID, @handle or HTTPS live URL.");
        ui_.youtubeValidation->show();ui_.notebook->updateGeometry();ui_.youtubeName->setFocus();return;
    }
    if(ui_.tiktokValidation)ui_.tiktokValidation->hide();
    if(ui_.youtubeValidation)ui_.youtubeValidation->hide();
    if(!getApp()->getStreamerMode()->isEnabled()){
        const auto key=selectedRoomKey();
        if(!key.isEmpty()){
            QSettings store(savedRoomsPath(),QSettings::IniFormat);
            auto rooms=savedRooms(store,"recent");
            rooms.removeAll(key);rooms.prepend(key);
            while(rooms.size()>maxSavedRooms)rooms.removeLast();
            store.setValue("recent",rooms);
        }
    }
    // accept and close
    this->hasSelectedChannel_ = true;
    this->close();
}

void SelectChannelDialog::setSelectedChannel(
    std::optional<IndirectChannel> channel_)
{
    ui_.inputValidation->hide();
    if(ui_.tiktokValidation)ui_.tiktokValidation->hide();
    if(ui_.youtubeValidation)ui_.youtubeValidation->hide();
    if (!channel_.has_value())
    {
        this->selectedChannel_ = Channel::getEmpty();
        this->ui_.notebook->select(this->ui_.twitchPage, false, false);
        this->ui_.multiView->clear();
        this->ui_.channel->setChecked(true);

        this->hasSelectedChannel_ = false;
        return;
    }

    const auto &indirectChannel = channel_.value();
    const auto &channel = indirectChannel.get();

    assert(channel);

    this->selectedChannel_ = channel;
    this->ui_.multiView->clear();
    this->ui_.notebook->select(this->ui_.twitchPage, false, false);

    switch (indirectChannel.getType())
    {
        case Channel::Type::Twitch: {
            this->ui_.channelName->setText(channel->getName());
            this->ui_.channel->setChecked(true);
        }
        break;
        case Channel::Type::TwitchWatching: {
            if (getApp()->getArgs().embeddedInHost)
            {
                this->ui_.channelName->setText(channel->getName());
                this->ui_.channel->setChecked(true);
                this->ui_.channelName->setFocus();
            }
            else
                this->ui_.watching->setFocus();
        }
        break;
        case Channel::Type::TwitchMentions: {
            this->ui_.mentions->setFocus();
        }
        break;
        case Channel::Type::TwitchWhispers: {
            this->ui_.whispers->setFocus();
        }
        break;
        case Channel::Type::TwitchLive: {
            this->ui_.live->setFocus();
        }
        break;
        case Channel::Type::TwitchAutomod: {
            this->ui_.automod->setFocus();
        }
        break;
        case Channel::Type::Kick: {
            this->ui_.notebook->select(this->ui_.kickPage);
            this->ui_.kickName->setText(channel->getName());
            this->ui_.kickName->setFocus();
            this->ui_.kickName->selectAll();
        }
        break;
        case Channel::Type::YouTube:
            if(ui_.youtubePage){ui_.notebook->select(ui_.youtubePage);ui_.youtubeName->setText(channel->getName());ui_.youtubeName->setFocus();ui_.youtubeName->selectAll();}
            break;
        case Channel::Type::TikTok:
            if(ui_.tiktokPage){ui_.notebook->select(ui_.tiktokPage);ui_.tiktokName->setText(channel->getName());ui_.tiktokName->setFocus();ui_.tiktokName->selectAll();}
            break;
        case Channel::Type::Multi: {
            const auto *mc = dynamic_cast<const MultiChannel *>(channel.get());
            if (mc)
            {
                for (const auto &child : mc->channels())
                {
                    this->ui_.multiView->addItem(makeMultiChannelItem(child));
                }
                int indicatorIdx = this->ui_.multiIndicatorMode->findData(
                    QVariant::fromValue(mc->indicatorMode()));
                if (indicatorIdx >= 0)
                {
                    this->ui_.multiIndicatorMode->setCurrentIndex(indicatorIdx);
                }
            }
            this->ui_.notebook->select(this->ui_.multiPage);
        }
        break;
        default: {
            this->ui_.channel->setChecked(true);
        }
    }

    this->hasSelectedChannel_ = false;
}

IndirectChannel SelectChannelDialog::getSelectedChannel() const
{
    if (!this->hasSelectedChannel_)
    {
        return this->selectedChannel_;
    }

    if(ui_.youtubePage&&(ui_.notebook->getSelectedPage() == ui_.youtubePage))return PublicLiveChannel::getOrCreate(ui_.youtubeName->text(),Channel::Type::YouTube);
    if (ui_.tiktokPage&&(ui_.notebook->getSelectedPage() == ui_.tiktokPage))return PublicLiveChannel::getOrCreate(ui_.tiktokName->text());

    if ((this->ui_.notebook->getSelectedPage() == this->ui_.kickPage))
    {
        return getApp()->getKickChatServer()->getOrCreate(
            this->ui_.kickName->text().trimmed());
    }

    if ((this->ui_.notebook->getSelectedPage() == this->ui_.multiPage))
    {
        QVarLengthArray<MultiChannel::Spec, 4> specs;
        for (int i = 0; i < this->ui_.multiView->count(); i++)
        {
            auto *item = this->ui_.multiView->item(i);
            if (!item)
            {
                continue;
            }
            QVariant data = item->data(Qt::UserRole);
            if (data.metaType() == QMetaType::fromType<MultiChannel::Spec>())
            {
                specs.emplace_back(data.value<MultiChannel::Spec>());
            }
        }
        auto ptr = std::make_shared<MultiChannel>(
            specs, this->ui_.multiIndicatorMode->currentData()
                       .value<MultiChannelIndicatorMode>());
        // Keep the actual active room rather than its old positional index.
        if (auto previous=std::dynamic_pointer_cast<MultiChannel>(this->selectedChannel_))
            if (auto active=previous->activeChannel())
                for (size_t i=0;i<ptr->channels().size();++i)
                    if(ptr->channels()[i].channel==active->channel){ptr->setActiveChannelIndex(i);break;}
        return {std::move(ptr)};
    }

    if (this->ui_.channel->isChecked())
    {
        return getApp()->getTwitch()->getOrAddChannel(
            this->ui_.channelName->text().trimmed());
    }

    if (!getApp()->getArgs().embeddedInHost && this->ui_.watching->isChecked())
    {
        return getApp()->getTwitch()->getWatchingChannel();
    }

    if (this->ui_.mentions->isChecked())
    {
        return getApp()->getTwitch()->getMentionsChannel();
    }

    if (this->ui_.whispers->isChecked())
    {
        return getApp()->getTwitch()->getWhispersChannel();
    }

    if (this->ui_.live->isChecked())
    {
        return getApp()->getTwitch()->getLiveChannel();
    }

    if (this->ui_.automod->isChecked())
    {
        return getApp()->getTwitch()->getAutomodChannel();
    }

    return this->selectedChannel_;
}

bool SelectChannelDialog::hasSeletedChannel() const
{
    return this->hasSelectedChannel_;
}

bool SelectChannelDialog::EventFilter::eventFilter(QObject *watched,
                                                   QEvent *event)
{
    auto *widget = dynamic_cast<QWidget *>(watched);
    assert(widget);

    auto &ui = this->dialog->ui_;

    if (event->type() == QEvent::KeyPress)
    {
        auto *keyEvent = dynamic_cast<QKeyEvent *>(event);
        assert(keyEvent);

        if ((keyEvent->key() == Qt::Key_Tab ||
             keyEvent->key() == Qt::Key_Down) &&
            keyEvent->modifiers() == Qt::NoModifier)
        {
            // Tab has been pressed, focus next entry in list

            if (widget == ui.channelName)
            {
                // Special case for when current selection is the "Channel" entry's edit box since the Edit box actually has the focus
                ui.whispers->setFocus();
                return true;
            }

            if (widget == ui.automod)
            {
                // Special case for when current selection is "AutoMod" (the last entry in the list), next wrap is Channel, but we need to select its edit box
                ui.channel->setFocus();
                return true;
            }

            auto *nextInFocusChain = widget->nextInFocusChain();
            if (nextInFocusChain->focusPolicy() == Qt::FocusPolicy::NoFocus)
            {
                // Make sure we're not selecting one of the labels
                nextInFocusChain = nextInFocusChain->nextInFocusChain();
            }
            nextInFocusChain->setFocus();
            return true;
        }

        if (((keyEvent->key() == Qt::Key_Tab ||
              keyEvent->key() == Qt::Key_Backtab) &&
             keyEvent->modifiers() == Qt::ShiftModifier) ||
            ((keyEvent->key() == Qt::Key_Up) &&
             keyEvent->modifiers() == Qt::NoModifier))
        {
            // Shift+Tab has been pressed, focus previous entry in list

            if (widget == ui.channelName)
            {
                // Special case for when current selection is the "Channel" entry's edit box since the Edit box actually has the focus
                ui.automod->setFocus();
                return true;
            }

            if (widget == ui.whispers)
            {
                ui.channel->setFocus();
                return true;
            }

            auto *previousInFocusChain = widget->previousInFocusChain();
            if (previousInFocusChain->focusPolicy() == Qt::FocusPolicy::NoFocus)
            {
                // Make sure we're not selecting one of the labels
                previousInFocusChain =
                    previousInFocusChain->previousInFocusChain();
            }
            previousInFocusChain->setFocus();
            return true;
        }

        if (keyEvent == QKeySequence::DeleteStartOfWord &&
            ui.channelName->selectionLength() > 0)
        {
            ui.channelName->backspace();
            return true;
        }

        return false;
    }

    return false;
}

void SelectChannelDialog::closeEvent(QCloseEvent * /*event*/)
{
    this->closed.invoke();
}

void SelectChannelDialog::themeChangedEvent()
{
    BaseWindow::themeChangedEvent();

    this->setPalette(getTheme()->palette);
}

void SelectChannelDialog::scaleChangedEvent(float newScale)
{
    BaseWindow::scaleChangedEvent(newScale);

    auto &ui = this->ui_;

    // NOTE: Normally the font is automatically inherited from its parent, but since we override
    // the style sheet to respect light/dark theme, we have to manually update the font here
    auto uiFont =
        getApp()->getFonts()->getFont(FontStyle::UiMedium, this->scale());

    ui.channelName->setFont(uiFont);
}

void SelectChannelDialog::addShortcuts()
{
    HotkeyController::HotkeyMap actions{
        {"accept",
         [this](const std::vector<QString> &) -> QString {
             this->ok();
             return "";
         }},
        {"reject",
         [this](const std::vector<QString> &) -> QString {
             this->close();
             return "";
         }},

        // these make no sense, so they aren't implemented
        {"scrollPage", nullptr},
        {"search", nullptr},
        {"delete", nullptr},
        {
            "openTab",
            [this](const std::vector<QString> &arguments) -> QString {
                if (arguments.empty())
                {
                    return "openTab shortcut called without arguments. "
                           "Takes only "
                           "one argument: tab specifier";
                }
                const auto &target = arguments.at(0);
                if (target == u"last")
                {
                    this->ui_.notebook->selectLastTab();
                }
                else if (target == u"next")
                {
                    this->ui_.notebook->selectNextTab();
                }
                else if (target == u"previous")
                {
                    this->ui_.notebook->selectPreviousTab();
                }
                else
                {
                    bool ok = false;
                    int result = target.toInt(&ok);
                    if (ok)
                    {
                        this->ui_.notebook->selectVisibleIndex(result);
                    }
                    else
                    {
                        return QString("Invalid argument for openTab "
                                       "shortcut: \"%1\". Use \"last\", "
                                       "\"next\", \"previous\" or an integer.")
                            .arg(target);
                    }
                }
                return {};
            },
        },
    };

    this->shortcuts_ = getApp()->getHotkeys()->shortcutsForCategory(
        HotkeyCategory::PopupWindow, actions, this);
}

}  // namespace chatterino

#include "SelectChannelDialog.moc"
