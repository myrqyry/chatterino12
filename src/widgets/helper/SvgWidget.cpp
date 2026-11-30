// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/SvgWidget.hpp"

#include <QPainter>
#include <QSvgRenderer>

namespace {

template <typename Renderer>
void disableAnimation(Renderer &renderer)
{
    if constexpr (requires { renderer.setAnimationEnabled(false); })
    {
        renderer.setAnimationEnabled(false);
    }
    else
    {
        // Older Qt only controls the animation repaint timer.
        renderer.setFramesPerSecond(0);
    }
}

template <typename Renderer>
QPixmap captureAnimatedFrame(Renderer &renderer)
{
    if constexpr (!requires { renderer.setAnimationEnabled(false); })
    {
        if (renderer.isValid() && renderer.animated())
        {
            const QSize size = renderer.defaultSize().boundedTo(QSize(2048, 2048));
            if (!size.isEmpty())
            {
                QPixmap frame(size);
                frame.fill(Qt::transparent);
                QPainter painter(&frame);
                renderer.render(&painter);
                return frame;
            }
        }
    }
    return {};
}

}  // namespace

namespace chatterino {

SvgWidget::SvgWidget(QWidget *parent)
    : QWidget(parent, {})
    , renderer_(new QSvgRenderer(this))
{
    disableAnimation(*this->renderer_);
}

QSvgRenderer *SvgWidget::renderer()
{
    return this->renderer_;
}

QSize SvgWidget::sizeHint() const
{
    if (this->renderer_->isValid())
    {
        return this->renderer_->defaultSize();
    }

    return {128, 64};
}

void SvgWidget::paintEvent(QPaintEvent * /* event */)
{
    QPainter p(this);
    if (!this->staticFrame_.isNull())
    {
        p.drawPixmap(this->rect(), this->staticFrame_);
    }
    else
    {
        this->renderer_->render(&p);
    }
}

void SvgWidget::load(const QString &file)
{
    this->renderer_->load(file);
    this->freezeAnimationIfNeeded();
}

void SvgWidget::load(const QByteArray &contents)
{
    this->renderer_->load(contents);
    this->freezeAnimationIfNeeded();
}

void SvgWidget::freezeAnimationIfNeeded()
{
    disableAnimation(*this->renderer_);
    this->staticFrame_ = captureAnimatedFrame(*this->renderer_);
    this->updateGeometry();
    this->update();
}

}  // namespace chatterino
