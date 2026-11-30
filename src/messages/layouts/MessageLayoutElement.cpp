// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "messages/layouts/MessageLayoutElement.hpp"

#include "Application.hpp"
#include "messages/Emote.hpp"
#include "controllers/emotes/EmoteController.hpp"
#include "singletons/helper/GifTimer.hpp"
#include "messages/Image.hpp"
#include "messages/layouts/MessageLayoutContext.hpp"
#include "messages/MessageElement.hpp"
#include "providers/seventv/paints/PaintDropShadow.hpp"
#include "providers/seventv/SeventvPaints.hpp"
#include "providers/twitch/TwitchEmotes.hpp"
#include "singletons/Settings.hpp"
#include "util/DebugCount.hpp"

#include <QDebug>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsPixmapItem>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPixmapCache>
#include <QImage>
#include <cmath>
#include <numbers>

namespace {

const QChar RTL_EMBED(0x202B);

void alignRectBottomCenter(QRectF &rect, const QRectF &reference)
{
    QPointF newCenter(reference.center().x(),
                      reference.bottom() - (rect.height() / 2.0));
    rect.moveCenter(newCenter);
}

// FFZ effect flags, as documented by the provider. Unknown flags remain
// metadata; the native renderer only interprets the known effects.
constexpr uint32_t FlipX=2,FlipY=4,GrowX=8,Rainbow=2048,HyperRed=4096,
                   HyperShake=8192,Cursed=16384,Jam=32768,Bounce=65536;
constexpr uint32_t AnimatedEffects=Rainbow|HyperShake|Jam|Bounce;

uint32_t layerEffects(const chatterino::MessageElement &creator)
{
    auto *element=dynamic_cast<const chatterino::LayeredEmoteElement *>(&creator);
    uint32_t flags=0;
    if(element)
        for(const auto &layer:element->getEmotes())flags|=layer.ptr->modifierFlags.value_or(0);
    return flags;
}

bool animatedEffects(uint32_t flags)
{
    return (flags&AnimatedEffects) && chatterino::getSettings()->animateEmotes;
}

// Use the existing GIF clock: pause/focus policy and repaint scheduling
// remain owned by Chatterino, rather than another timer per message.
unsigned long effectTime()
{
    auto *app=chatterino::tryGetApp();
    return app?app->getEmotes()->getGIFTimer()->position():0;
}

// Compose transforms on the entire stack and restore painter state even
// on an early return. Motion stays inside the reserved layout rectangle.
class LayerTransform
{
public:
    LayerTransform(QPainter &painter,uint32_t flags,const QRectF &rect,
                   unsigned long ms,bool animate):painter_(painter)
    {
        if(!(flags&(FlipX|FlipY|GrowX)) && !(animate&&(flags&AnimatedEffects)))return;
        active_=true;painter_.save();
        painter_.setClipRect(rect,Qt::IntersectClip);
        painter_.translate(rect.center());
        painter_.scale((flags&FlipX?-1.0:1.0)*(flags&GrowX?2.0:1.0),flags&FlipY?-1.0:1.0);
        if(animate)
        {
            auto phase=[ms](unsigned long period){return 2.0*std::numbers::pi*double(ms%period)/period;};
            if(flags&HyperShake){painter_.translate(std::sin(phase(110)),std::cos(phase(110)));painter_.rotate(2*std::sin(phase(110)));}
            if(flags&Jam)painter_.rotate(10*std::sin(phase(520)));
            if(flags&Bounce){
                const auto t=double(ms%640)/640.0;
                const auto squash=std::abs(std::sin(2*std::numbers::pi*t));
                painter_.scale(t>=0.4&&t<0.8?-1.0:1.0,1.0-0.30*squash);
            }
        }
        painter_.translate(-rect.center());
    }
    ~LayerTransform(){if(active_)painter_.restore();}
private:
    QPainter &painter_;
    bool active_=false;
};

// Cache bounded color-effect variants through Qt's existing pixmap cache.
// No per-message timer or unbounded frame cache. Color transforms are native
// approximations of FFZ's browser CSS effects, not CSS pixel emulation.
QPixmap effectPixmap(const QPixmap &source,uint32_t flags,unsigned long ms)
{
    const auto effects=flags&(Rainbow|HyperRed|Cursed);
    if(!effects)return source;
    const int phase=(effects&Rainbow)?int((ms%2200)*24/2200):0;
    const auto key=QString("c7-ffz-%1-%2-%3").arg(source.cacheKey()).arg(effects).arg(phase);
    QPixmap cached;
    if(QPixmapCache::find(key,&cached))return cached;
    auto image=source.toImage();
    if(image.width()>256||image.height()>256)image=image.scaled(256,256,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    image=image.convertToFormat(QImage::Format_ARGB32);
    for(int y=0;y<image.height();++y)
    {
        auto *line=reinterpret_cast<QRgb *>(image.scanLine(y));
        for(int x=0;x<image.width();++x)
        {
            QColor color=QColor::fromRgba(line[x]);
            if(effects&Rainbow)
            {
                auto hue=color.hsvHueF();
                if(hue>=0)color.setHsvF(std::fmod(hue+phase/24.0,1.0),color.hsvSaturationF(),color.valueF(),color.alphaF());
            }
            if(effects&HyperRed)
            {
                int gray=qGray(color.rgb());
                color.setRgb(std::min(255,gray*2),gray/5,gray/5,color.alpha());
            }
            if(effects&Cursed)
            {
                int gray=qBound(0,int((qGray(color.rgb())-128)*2.35+128)*78/100,255);
                color.setRgb(gray,gray,gray,color.alpha());
            }
            line[x]=color.rgba();
        }
    }
    auto pixmap=QPixmap::fromImage(image);
    QPixmapCache::insert(key,pixmap);
    return pixmap;
}

}  // namespace

namespace chatterino {

const QRectF &MessageLayoutElement::getRect() const
{
    return this->rect_;
}

MessageLayoutElement::MessageLayoutElement(MessageElement &creator, QSizeF size)
    : rect_(QPointF{}, size)
    , creator_(creator)
{
    DebugCount::increase(DebugObject::MessageLayoutElement);
}

MessageLayoutElement::~MessageLayoutElement()
{
    DebugCount::decrease(DebugObject::MessageLayoutElement);
}

MessageElement &MessageLayoutElement::getCreator() const
{
    return this->creator_;
}

void MessageLayoutElement::setPosition(QPointF point)
{
    this->rect_.moveTopLeft(point);
}

bool MessageLayoutElement::hasTrailingSpace() const
{
    return this->trailingSpace;
}

size_t MessageLayoutElement::getLine() const
{
    return this->line_;
}

void MessageLayoutElement::setLine(size_t line)
{
    this->line_ = line;
}

MessageLayoutElement *MessageLayoutElement::setTrailingSpace(bool value)
{
    this->trailingSpace = value;

    return this;
}

MessageLayoutElement *MessageLayoutElement::setLink(const Link &link)
{
    this->link_ = link;
    return this;
}

MessageLayoutElement *MessageLayoutElement::setText(const QString &_text)
{
    this->text_ = _text;
    return this;
}

Link MessageLayoutElement::getLink() const
{
    if (this->link_)
    {
        return *this->link_;
    }
    return this->creator_.getLink();
}

const QString &MessageLayoutElement::getText() const
{
    return this->text_;
}

FlagsEnum<MessageElementFlag> MessageLayoutElement::getFlags() const
{
    return this->creator_.getFlags();
}

int MessageLayoutElement::getWordId() const
{
    return this->wordId_;
}

void MessageLayoutElement::setWordId(int wordId)
{
    this->wordId_ = wordId;
}

//
// IMAGE
//

ImageLayoutElement::ImageLayoutElement(MessageElement &creator, ImagePtr image,
                                       QSizeF size)
    : MessageLayoutElement(creator, size)
    , image_(std::move(image))
{
    this->trailingSpace = creator.hasTrailingSpace();
}

void ImageLayoutElement::addCopyTextToString(QString &str, uint32_t from,
                                             uint32_t to) const
{
    const auto *emoteElement =
        dynamic_cast<EmoteElement *>(&this->getCreator());
    if (emoteElement)
    {
        str += emoteElement->getEmote()->getCopyString();
        str = TwitchEmotes::cleanUpEmoteCode(str);
        if (this->hasTrailingSpace() && to >= 2)
        {
            str += ' ';
        }
    }
    else if (const auto *imageElement =
                 dynamic_cast<ScalingImageElement *>(&this->getCreator()))
    {
        str += imageElement->copyText();
        if (!imageElement->copyText().isEmpty() && this->hasTrailingSpace() &&
            to >= 2)
        {
            str += ' ';
        }
    }
}

size_t ImageLayoutElement::getSelectionIndexCount() const
{
    return this->trailingSpace ? 2 : 1;
}

void ImageLayoutElement::paint(QPainter &painter,
                               const MessageColors & /*messageColors*/)
{
    if (this->image_ == nullptr)
    {
        return;
    }

    auto pixmap = this->image_->pixmapOrLoad();
    if (pixmap && !this->image_->animated())
    {
        // fourtf: make it use qreal values
        painter.drawPixmap(QRectF(this->getRect()), *pixmap, QRectF());
    }
}

bool ImageLayoutElement::paintAnimated(QPainter &painter, qreal yOffset)
{
    if (this->image_ == nullptr)
    {
        return false;
    }

    if (this->image_->animated())
    {
        if (auto pixmap = this->image_->pixmapOrLoad())
        {
            auto rect = this->getRect();
            rect.moveTop(rect.y() + yOffset);
            const bool smooth =
                this->getFlags().has(MessageElementFlag::TwitchGif);
            if (smooth)
            {
                painter.save();
                painter.setRenderHint(QPainter::SmoothPixmapTransform);
            }
            painter.drawPixmap(QRectF(rect), *pixmap, QRectF());
            if (smooth)
            {
                painter.restore();
            }
            return true;
        }
    }
    return false;
}

int ImageLayoutElement::getMouseOverIndex(QPointF abs) const
{
    if (abs.x() >= this->getRect().center().x())
    {
        return static_cast<int>(this->getSelectionIndexCount());
    }

    return 0;
}

qreal ImageLayoutElement::getXFromIndex(size_t index)
{
    if (index <= 0)
    {
        return this->getRect().left();
    }
    else if (index == 1)
    {
        // fourtf: remove space width
        return this->getRect().right();
    }
    else
    {
        return this->getRect().right();
    }
}

//
// LAYERED IMAGE
//

LayeredImageLayoutElement::LayeredImageLayoutElement(
    MessageElement &creator, std::vector<ImagePtr> images,
    std::vector<QSizeF> sizes, QSizeF largestSize)
    : MessageLayoutElement(creator, largestSize)
    , images_(std::move(images))
    , sizes_(std::move(sizes))
{
    assert(this->images_.size() == this->sizes_.size());
    this->trailingSpace = creator.hasTrailingSpace();
}

void LayeredImageLayoutElement::addCopyTextToString(QString &str, uint32_t from,
                                                    uint32_t to) const
{
    const auto *layeredEmoteElement =
        dynamic_cast<LayeredEmoteElement *>(&this->getCreator());
    if (layeredEmoteElement)
    {
        // cleaning is taken care in call
        str += layeredEmoteElement->getCleanCopyString();
        if (this->hasTrailingSpace() && to >= 2)
        {
            str += ' ';
        }
    }
}

size_t LayeredImageLayoutElement::getSelectionIndexCount() const
{
    return this->trailingSpace ? 2 : 1;
}

void LayeredImageLayoutElement::paint(QPainter &painter,
                                      const MessageColors & /*messageColors*/)
{
    auto fullRect = QRectF(this->getRect());
    const auto flags=layerEffects(this->getCreator());
    if(animatedEffects(flags))return;
    LayerTransform transform(painter,flags,fullRect,0,false);

    for (size_t i = 0; i < this->images_.size(); ++i)
    {
        auto &img = this->images_[i];
        if (img == nullptr)
        {
            continue;
        }

        auto pixmap = img->pixmapOrLoad();
        if (img->animated())
        {
            // As soon as we see an animated emote layer, we can stop rendering
            // the static emotes. The paintAnimated function will render any
            // static emotes layered on top of the first seen animated emote.
            return;
        }

        if (pixmap)
        {
            // Matching the web chat behavior, we center the emote within the overall
            // binding box. E.g. small overlay emotes like cvMask will sit in the direct
            // center of even wide emotes.
            auto &size = this->sizes_[i];
            QRectF destRect(0, 0, size.width(), size.height());
            alignRectBottomCenter(destRect, fullRect);

            painter.drawPixmap(destRect, effectPixmap(*pixmap,flags,0), QRectF());
        }
    }
}

bool LayeredImageLayoutElement::paintAnimated(QPainter &painter, qreal yOffset)
{
    auto fullRect = QRectF(this->getRect());
    fullRect.moveTop(fullRect.y() + yOffset);
    const auto flags=layerEffects(this->getCreator());
    const bool animate=animatedEffects(flags);
    const auto ms=animate?effectTime():0;
    LayerTransform transform(painter,flags,fullRect,ms,animate);
    bool animatedFlag = animate;

    for (size_t i = 0; i < this->images_.size(); ++i)
    {
        auto &img = this->images_[i];
        if (img == nullptr)
        {
            continue;
        }

        // If we have a static emote layered on top of an animated emote, we need
        // to render the static emote again after animating anything below it.
        if (img->animated() || animatedFlag)
        {
            if (auto pixmap = img->pixmapOrLoad())
            {
                // Matching the web chat behavior, we center the emote within the overall
                // binding box. E.g. small overlay emotes like cvMask will sit in the direct
                // center of even wide emotes.
                auto &size = this->sizes_[i];
                QRectF destRect(0, 0, size.width(), size.height());
                alignRectBottomCenter(destRect, fullRect);

                painter.drawPixmap(destRect, effectPixmap(*pixmap,flags,ms), QRectF());
                animatedFlag = true;
            }
        }
    }
    return animatedFlag;
}

int LayeredImageLayoutElement::getMouseOverIndex(QPointF abs) const
{
    if (abs.x() >= this->getRect().center().x())
    {
        return static_cast<int>(this->getSelectionIndexCount());
    }

    return 0;
}

qreal LayeredImageLayoutElement::getXFromIndex(size_t index)
{
    if (index <= 0)
    {
        return this->getRect().left();
    }
    else if (index == 1)
    {
        // fourtf: remove space width
        return this->getRect().right();
    }
    else
    {
        return this->getRect().right();
    }
}

//
// IMAGE WITH BACKGROUND
//
ImageWithBackgroundLayoutElement::ImageWithBackgroundLayoutElement(
    MessageElement &creator, ImagePtr image, QSizeF size, QColor color)
    : ImageLayoutElement(creator, std::move(image), size)
    , color_(color)
{
}

void ImageWithBackgroundLayoutElement::paint(
    QPainter &painter, const MessageColors & /*messageColors*/)
{
    if (this->image_ == nullptr)
    {
        return;
    }

    auto pixmap = this->image_->pixmapOrLoad();
    if (pixmap && !this->image_->animated())
    {
        painter.fillRect(QRectF(this->getRect()), this->color_);

        // fourtf: make it use qreal values
        painter.drawPixmap(QRectF(this->getRect()), *pixmap, QRectF());
    }
}

//
// IMAGE WITH CIRCLE BACKGROUND
//
ImageWithCircleBackgroundLayoutElement::ImageWithCircleBackgroundLayoutElement(
    MessageElement &creator, ImagePtr image, const QSize &imageSize,
    QColor color, int padding)
    : ImageLayoutElement(creator, image,
                         imageSize + QSize(padding, padding) * 2)
    , color_(color)
    , imageSize_(imageSize)
    , padding_(padding)
{
}

void ImageWithCircleBackgroundLayoutElement::paint(
    QPainter &painter, const MessageColors & /*messageColors*/)
{
    if (this->image_ == nullptr)
    {
        return;
    }

    auto pixmap = this->image_->pixmapOrLoad();
    if (pixmap && !this->image_->animated())
    {
        QRectF boxRect(this->getRect());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QBrush(this->color_, Qt::SolidPattern));
        painter.drawEllipse(boxRect);

        QRectF imgRect;
        imgRect.setTopLeft(boxRect.topLeft());
        imgRect.setSize(this->imageSize_);
        imgRect.translate(this->padding_, this->padding_);

        painter.drawPixmap(imgRect, *pixmap, QRectF());
    }
}

//
// TEXT
//

TextLayoutElement::TextLayoutElement(MessageElement &_creator, QString &_text,
                                     QSizeF size, QColor _color,
                                     FontStyle _style,
                                     MessageColor::Type messageColor,
                                     float _scale, float dpr)
    : MessageLayoutElement(_creator, size)
    , color_(_color)
    , style_(_style)
    , messageColor_(messageColor)
    , scale_(_scale)
    , dpr_(dpr)
{
    this->setText(_text);
}

void TextLayoutElement::addCopyTextToString(QString &str, uint32_t from,
                                            uint32_t to) const
{
    str += this->getText().mid(from, to - from);

    if (this->hasTrailingSpace() && to > this->getText().length())
    {
        str += ' ';
    }
}

size_t TextLayoutElement::getSelectionIndexCount() const
{
    return this->getText().length() + (this->trailingSpace ? 1 : 0);
}

void TextLayoutElement::paint(QPainter &painter,
                              const MessageColors & /*messageColors*/)
{
    auto *app = getApp();
    QString text = this->getText();
    if (text.isRightToLeft() || this->reversedNeutral)
    {
        text.prepend(RTL_EMBED);
    }

    auto font = app->getFonts()->getFont(this->style_, this->scale_);
    auto metrics = app->getFonts()->getFontMetrics(this->style_, this->scale_);

    bool isNametag = this->getLink().type == chatterino::Link::UserInfo ||
                     this->getLink().type == chatterino::Link::UserWhisper;
    bool drawPaint = isNametag && this->messageColor_ != MessageColor::System &&
                     getSettings()->displaySevenTVPaints;
    if (drawPaint)
    {
        auto paint = app->getSeventvPaints()->getPaint(
            this->getLink().value.toLower(),
            this->getCreator().getFlags().has(
                MessageElementFlag::KickUsername));
        if (paint)
        {
            if (paint->animated())
            {
                return;
            }

            auto paintPixmap = paint->getPixmap(
                this->getText(), font, this->color_, this->getRect().size(),
                this->scale_, this->dpr_);

            painter.drawPixmap(this->getRect().topLeft(), paintPixmap);
            return;
        }
    }

    painter.setPen(this->color_);
    painter.setFont(font);

    QPointF pivot(this->getRect().x(), this->getRect().y() + metrics.ascent());
    painter.drawText(pivot, text);
}

bool TextLayoutElement::paintAnimated(QPainter &painter, const qreal yOffset)
{
    if (this->getRect().isEmpty())
    {
        return false;
    }

    const auto font = getApp()->getFonts()->getFont(this->style_, this->scale_);

    const bool isNametag =
        this->getLink().type == chatterino::Link::UserInfo ||
        this->getLink().type == chatterino::Link::UserWhisper;
    const bool drawPaint = isNametag && getSettings()->displaySevenTVPaints;
    if (!drawPaint)
    {
        return false;
    }
    const auto paint = getApp()->getSeventvPaints()->getPaint(
        this->getLink().value.toLower(),
        this->getCreator().getFlags().has(MessageElementFlag::KickUsername));
    if (!paint || !paint->animated())
    {
        return false;
    }

    const auto paintPixmap =
        paint->getPixmap(this->getText(), font, this->color_,
                         this->getRect().size(), this->scale_, this->dpr_);

    auto rect = this->getRect();
    rect.moveTop(rect.y() + yOffset);
    painter.drawPixmap(rect, paintPixmap, QRectF());
    return true;
}

int TextLayoutElement::getMouseOverIndex(QPointF abs) const
{
    if (abs.x() < this->getRect().left())
    {
        return 0;
    }

    auto *app = getApp();

    auto metrics = app->getFonts()->getFontMetrics(this->style_, this->scale_);
    auto x = this->getRect().left();

    for (auto i = 0; i < this->getText().size(); i++)
    {
        auto &&text = this->getText();
        auto width = metrics.horizontalAdvance(this->getText()[i]);

        // accept mouse to be at only 50%+ of character width to increase index
        if (x + (width * 0.5) > abs.x())
        {
            if (text.size() > i + 1 &&
                QChar::isLowSurrogate(static_cast<char32_t>(text[i].unicode())))
            {
                i++;
            }

            return i;
        }

        x += width;
    }

    //    if (this->hasTrailingSpace() && abs.x() < this->getRect().right())
    //    {
    //        return this->getSelectionIndexCount() - 1;
    //    }

    return this->getSelectionIndexCount() - (this->hasTrailingSpace() ? 1 : 0);
}

qreal TextLayoutElement::getXFromIndex(size_t index)
{
    auto *app = getApp();

    auto metrics = app->getFonts()->getFontMetrics(this->style_, this->scale_);

    if (index <= 0)
    {
        return this->getRect().left();
    }
    else if (index < static_cast<size_t>(this->getText().size()))
    {
        qreal x = 0;
        for (size_t i = 0; i < index; i++)
        {
            x += metrics.horizontalAdvance(
                this->getText()[static_cast<QString::size_type>(i)]);
        }
        return x + this->getRect().left();
    }
    else
    {
        return this->getRect().right();
    }
}

// TEXT ICON
TextIconLayoutElement::TextIconLayoutElement(MessageElement &creator,
                                             const QString &_line1,
                                             const QString &_line2,
                                             float _scale, QSizeF size)
    : MessageLayoutElement(creator, size)
    , scale(_scale)
    , line1(_line1)
    , line2(_line2)
{
}

void TextIconLayoutElement::addCopyTextToString(QString &str, uint32_t from,
                                                uint32_t to) const
{
}

size_t TextIconLayoutElement::getSelectionIndexCount() const
{
    return this->trailingSpace ? 2 : 1;
}

void TextIconLayoutElement::paint(QPainter &painter,
                                  const MessageColors &messageColors)
{
    auto *app = getApp();

    QFont font = app->getFonts()->getFont(FontStyle::Tiny, this->scale);

    painter.setPen(messageColors.systemText);
    painter.setFont(font);

    QTextOption option;
    option.setAlignment(Qt::AlignHCenter);

    if (this->line2.isEmpty())
    {
        painter.drawText(this->getRect(), this->line1, option);
    }
    else
    {
        painter.drawText(
            QPointF{
                this->getRect().x(),
                this->getRect().y() + (this->getRect().height() / 2),
            },
            this->line1);
        painter.drawText(
            QPointF{
                this->getRect().x(),
                this->getRect().y() + this->getRect().height(),
            },
            this->line2);
    }
}

bool TextIconLayoutElement::paintAnimated(QPainter & /*painter*/,
                                          qreal /*yOffset*/)
{
    return false;
}

int TextIconLayoutElement::getMouseOverIndex(QPointF abs) const
{
    if (abs.x() >= this->getRect().center().x())
    {
        return static_cast<int>(this->getSelectionIndexCount());
    }

    return 0;
}

qreal TextIconLayoutElement::getXFromIndex(size_t index)
{
    if (index <= 0)
    {
        return this->getRect().left();
    }
    else if (index == 1)
    {
        // fourtf: remove space width
        return this->getRect().right();
    }
    else
    {
        return this->getRect().right();
    }
}

ReplyCurveLayoutElement::ReplyCurveLayoutElement(MessageElement &creator,
                                                 qreal width, float thickness,
                                                 float radius,
                                                 float neededMargin)
    : MessageLayoutElement(creator, QSizeF(width, 0))
    , pen_(QColor("#888"), thickness, Qt::SolidLine, Qt::RoundCap)
    , radius_(radius)
    , neededMargin_(neededMargin)
{
}

void ReplyCurveLayoutElement::paint(QPainter &painter,
                                    const MessageColors & /*messageColors*/)
{
    QRectF paintRect(this->getRect());
    QPainterPath path;

    QRectF curveRect = paintRect.marginsRemoved(QMarginsF(
        this->neededMargin_, this->neededMargin_, 0, this->neededMargin_));

    // Make sure that our curveRect can always fit the radius curve
    if (curveRect.height() < this->radius_)
    {
        curveRect.setTop(curveRect.top() -
                         (this->radius_ - curveRect.height()));
    }

    QPointF bStartPoint(curveRect.left(), curveRect.top() + this->radius_);
    QPointF bEndPoint(curveRect.left() + this->radius_, curveRect.top());
    QPointF bControlPoint(curveRect.topLeft());

    // Draw line from bottom left to curve
    path.moveTo(curveRect.bottomLeft());
    path.lineTo(bStartPoint);

    // Draw curve path
    path.quadTo(bControlPoint, bEndPoint);

    // Draw line from curve to top right
    path.lineTo(curveRect.topRight());

    // Render curve
    painter.setPen(this->pen_);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.drawPath(path);
}

bool ReplyCurveLayoutElement::paintAnimated(QPainter & /*painter*/,
                                            qreal /*yOffset*/)
{
    return false;
}

int ReplyCurveLayoutElement::getMouseOverIndex(QPointF abs) const
{
    if (abs.x() >= this->getRect().center().x())
    {
        return static_cast<int>(this->getSelectionIndexCount());
    }

    return 0;
}

qreal ReplyCurveLayoutElement::getXFromIndex(size_t index)
{
    if (index <= 0)
    {
        return this->getRect().left();
    }

    return this->getRect().right();
}

void ReplyCurveLayoutElement::addCopyTextToString(QString &str, uint32_t from,
                                                  uint32_t to) const
{
}

size_t ReplyCurveLayoutElement::getSelectionIndexCount() const
{
    return 1;
}

}  // namespace chatterino
