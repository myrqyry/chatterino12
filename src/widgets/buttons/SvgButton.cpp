// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/buttons/SvgButton.hpp"

#include "singletons/Theme.hpp"

#include <QSvgRenderer>

namespace chatterino {

SvgButton::SvgButton(Src source, BaseWidget *parent, QSize padding)
    : Button(parent)
    , source_(std::move(source))
    , svg_(new QSvgRenderer(this->currentSvgPath(), this))
    , padding_(padding)
{
    this->svg_->setAspectRatioMode(Qt::KeepAspectRatio);
    this->setContentCacheEnabled(true);
}

SvgButton::Src SvgButton::source() const
{
    return this->source_;
}

void SvgButton::setSource(Src source)
{
    if (this->source_.dark == source.dark &&
        this->source_.light == source.light)
    {
        return;
    }
    this->source_ = std::move(source);
    this->loadSource();
    this->invalidateContent();
}

void SvgButton::setColor(std::optional<QColor> color)
{
    this->color_ = color;
    this->invalidateContent();
}

void SvgButton::setPadding(QSize padding)
{
    if (this->padding_ == padding)
    {
        return;
    }

    this->padding_ = padding;
    this->invalidateContent();
}

void SvgButton::themeChangedEvent()
{
    Button::themeChangedEvent();

    // The host palette may change even when both source names are identical.
    if (this->source_.dark == this->source_.light && !this->theme->isHostTheme())
        return;
    this->loadSource();
    this->invalidateContent();
}

void SvgButton::scaleChangedEvent(float scale)
{
    Button::scaleChangedEvent(scale);

    this->invalidateContent();
}

void SvgButton::resizeEvent(QResizeEvent *e)
{
    Button::resizeEvent(e);

    this->invalidateContent();
}

void SvgButton::paintContent(QPainter &painter)
{
    QSize actualPadding = this->scale() * this->padding_;
    QPoint topLeft{actualPadding.width(), actualPadding.height()};
    QSize contentSize = this->size() - 2 * actualPadding;
    auto bounds = QRectF{topLeft, contentSize};
    const bool mingcute = this->currentSvgPath().contains("/mingcute/");
    if (mingcute)
    {
        const int side = std::max(1, std::min({width(), height(), int(15 * scale())}));
        bounds = QRectF((width()-side)/2., (height()-side)/2., side, side);
    }
    this->svg_->render(&painter, bounds);

    if (this->color_.has_value() || mingcute)
    {
        painter.save();

        // Set the composition mode so that the upcoming color fill only applies the color
        // on top of the pre-existing SVG contents
        //
        // More info on how the composition modes work can be found here: https://doc.qt.io/qt-6/qpainter.html#CompositionMode-enum
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(bounds, this->color_.value_or(this->theme->window.text));

        painter.restore();
    }
}

QString SvgButton::currentSvgPath() const
{
    if (this->theme->isHostTheme())
    {
        const auto &src = this->source_.dark;
        if (src.contains("/settings-darkMode")) return ":/chatterino7/mingcute/settings-3.svg";
        if (src.contains("/account-darkMode") || src.contains("/chatters-darkMode")) return ":/chatterino7/mingcute/group.svg";
        if (src.contains("/pinnedMessage-chat")) return ":/chatterino7/mingcute/pin.svg";
        if (src.contains("/update-darkMode")) return ":/chatterino7/mingcute/refresh-1.svg";
        if (src.contains("/cancel.svg")) return ":/chatterino7/mingcute/close.svg";
    }
    if (this->theme->isLightTheme())
    {
        return this->source_.light;
    }
    return this->source_.dark;
}

void SvgButton::loadSource()
{
    this->svg_->load(this->currentSvgPath());
    this->svg_->setAspectRatioMode(Qt::KeepAspectRatio);
}

}  // namespace chatterino
