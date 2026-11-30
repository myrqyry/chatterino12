// SPDX-FileCopyrightText: 2017 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/SettingsDialogTab.hpp"
#include "Application.hpp"
#include "common/Args.hpp"
#include "singletons/Theme.hpp"
#include <QSvgRenderer>

#include "widgets/dialogs/SettingsDialog.hpp"
#include "widgets/settingspages/SettingsPage.hpp"

#include <QPainter>
#include <QStyleOption>

namespace chatterino {

SettingsDialogTab::SettingsDialogTab(SettingsDialog *_dialog,
                                     std::function<SettingsPage *()> _lazyPage,
                                     const QString &name, QString imageFileName,
                                     SettingsTabId id)
    : BaseWidget(_dialog)
    , dialog_(_dialog)
    , lazyPage_(std::move(_lazyPage))
    , id_(id)
    , name_(name)
{
    this->ui_.labelText = name;
    this->ui_.icon.addFile(imageFileName);

    this->setCursor(QCursor(Qt::PointingHandCursor));

    if (!getApp()->getArgs().embeddedInHost) this->setStyleSheet("color: #FFF");
    this->setToolTip(name);
}

void SettingsDialogTab::setSelected(bool _selected)
{
    if (this->selected_ == _selected)
    {
        return;
    }

    //    height: <checkbox-size>px;

    this->selected_ = _selected;
    this->update();
    this->selectedChanged(this->selected_);
}

SettingsPage *SettingsDialogTab::page()
{
    if (this->page_)
    {
        return this->page_;
    }

    this->page_ = this->lazyPage_();
    this->page_->setTab(this);
    return this->page_;
}

void SettingsDialogTab::paintEvent(QPaintEvent *)
{
    QPainter painter(this);

    if (getApp()->getArgs().embeddedInHost)
    {
        const QHash<QString, QString> icons{
            {"OBS integration","wifi"},{"General","settings-3"},{"Accounts","group"},{"Nicknames","text"},
            {"Commands","dashboard"},{"Highlights","warning"},{"Ignores","eye-close"},
            {"Filters","filter"},{"Hotkeys","layout-2"},{"Moderation","lock"},
            {"Live Notifications","wifi"},{"External tools","external-link"},
            {"Plugins","add"},{"About","globe"}};
        QColor ink = this->selected_ ? this->theme->accent : this->theme->window.text;
        painter.setRenderHint(QPainter::Antialiasing);
        if (this->selected_ || underMouse())
        {
            QColor face = ink; face.setAlpha(this->selected_ ? 35 : 15);
            painter.setPen(Qt::NoPen); painter.setBrush(face);
            painter.drawRoundedRect(rect().adjusted(1,1,-1,-1), 5, 5);
        }
        QSvgRenderer svg(QString(":/chatterino7/mingcute/%1.svg").arg(icons.value(this->name_,"settings-3")));
        QImage icon(14,14,QImage::Format_ARGB32_Premultiplied);
        icon.fill(Qt::transparent);
        QPainter ip(&icon); svg.render(&ip); ip.setCompositionMode(QPainter::CompositionMode_SourceIn);
        ip.fillRect(icon.rect(), ink); ip.end();
        painter.drawImage(5,(height()-14)/2,icon);
        painter.setPen(ink);
        QRect label(25,0,std::max(0,width()-29),height());
        painter.drawText(label, Qt::AlignLeft|Qt::AlignVCenter,
                         fontMetrics().elidedText(this->ui_.labelText,Qt::ElideRight,label.width()));
        return;
    }
    QStyleOption opt;
    opt.initFrom(this);

    this->style()->drawPrimitive(QStyle::PE_Widget, &opt, &painter, this);

    int iconSize = 20 * this->scale();
    int pad = (this->height() - iconSize) / 2;
    QPixmap pixmap = this->ui_.icon.pixmap(
        QSize(this->height() - pad * 2, this->height() - pad * 2));

    painter.drawPixmap(pad, pad, pixmap);

    pad = (3 * pad) + iconSize;

    this->style()->drawItemText(
        &painter, QRect(pad, 0, this->width() - pad, this->height()),
        Qt::AlignLeft | Qt::AlignVCenter, this->palette(), false,
        this->ui_.labelText);
}

void SettingsDialogTab::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    this->dialog_->selectTab(this);

    this->setFocus();
}

const QString &SettingsDialogTab::name() const
{
    return this->name_;
}

SettingsTabId SettingsDialogTab::id() const
{
    return this->id_;
}

}  // namespace chatterino
