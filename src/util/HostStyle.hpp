// SPDX-License-Identifier: MIT
#pragma once

#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QStyle>
#include <QStyleOption>
#include <QTabBar>
#include <QScrollBar>

namespace chatterino {

// Use real native widget classes as style delegates. Qt's stylesheet
// selectors inspect the widget type: calling drawControl on a custom
// chat widget alone would miss the host's QPushButton/QTabBar rules.
// The delegates never enter a visible layout or take focus.
class HostStyle
{
public:
    void button(QPainter &p, const QRect &rect, bool enabled, bool hover, bool pressed)
    {
        button_.ensurePolished();
        QStyleOptionButton opt;
        opt.initFrom(&button_);
        opt.rect = rect;
        opt.state = state(enabled,hover,pressed);
        button_.style()->drawControl(QStyle::CE_PushButtonBevel,&opt,&p,&button_);
    }

    void tab(QPainter &p, const QRect &rect, bool selected, bool hover, QTabBar::Shape shape)
    {
        tab_.ensurePolished();
        QStyleOptionTab opt;
        opt.initFrom(&tab_);
        opt.rect = rect;
        opt.state = state(true,hover,false);
        if (selected) opt.state |= QStyle::State_Selected;
        opt.shape = shape;
        opt.position = QStyleOptionTab::OnlyOneTab;
        tab_.style()->drawControl(QStyle::CE_TabBarTabShape,&opt,&p,&tab_);
    }

    void input(QPainter &p, const QRect &rect, bool focused, bool hover)
    {
        input_.ensurePolished();
        QStyleOptionFrame opt;
        opt.initFrom(&input_);
        opt.rect = rect;
        opt.state = state(true,hover,false);
        if (focused) opt.state |= QStyle::State_HasFocus;
        opt.lineWidth = input_.style()->pixelMetric(QStyle::PM_DefaultFrameWidth,&opt,&input_);
        input_.style()->drawPrimitive(QStyle::PE_PanelLineEdit,&opt,&p,&input_);
    }

    void scrollbar(QPainter &p, const QRect &rect, bool hover, bool pressed)
    {
        scroll_.ensurePolished();
        scroll_.resize(rect.size());
        QStyleOptionSlider opt;
        opt.initFrom(&scroll_);
        opt.rect = QRect(QPoint(),rect.size());
        opt.state = state(true,hover,pressed);
        opt.orientation = Qt::Vertical;
        opt.minimum = 0;
        opt.maximum = 1;
        opt.pageStep = 1000000;
        opt.sliderPosition = opt.sliderValue = 0;
        opt.subControls = QStyle::SC_ScrollBarSlider;
        opt.activeSubControls = hover || pressed ? QStyle::SC_ScrollBarSlider : QStyle::SC_None;
        p.save();
        p.translate(rect.topLeft());
        scroll_.style()->drawComplexControl(QStyle::CC_ScrollBar,&opt,&p,&scroll_);
        p.restore();
    }

private:
    static QStyle::State state(bool enabled, bool hover, bool pressed)
    {
        QStyle::State s = QStyle::State_Active;
        if (enabled) s |= QStyle::State_Enabled;
        if (hover) s |= QStyle::State_MouseOver;
        if (pressed) s |= QStyle::State_Sunken;
        else s |= QStyle::State_Raised;
        return s;
    }

    QPushButton button_;
    QTabBar tab_;
    QLineEdit input_;
    QScrollBar scroll_{Qt::Vertical};
};

} // namespace chatterino
