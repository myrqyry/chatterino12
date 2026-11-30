// SPDX-License-Identifier: MIT
#pragma once

#include <QApplication>
#include <QEvent>
#include <QPalette>

#include <functional>
#include <utility>

namespace chatterino {

inline bool isLightHostPalette(const QPalette &palette)
{
    return palette.color(QPalette::Active, QPalette::Window).lightness() >
           palette.color(QPalette::Active, QPalette::WindowText).lightness();
}

// Qt 6.4 has no QStyleHints::colorSchemeChanged. Observe host palette
// changes without replacing the QApplication palette or the event loop.
class HostPaletteObserver final : public QObject
{
public:
    explicit HostPaletteObserver(std::function<void()> changed,
                                 QObject *parent = nullptr, bool allChanges = false)
        : QObject(parent)
        , changed_(std::move(changed))
        , light_(isLightHostPalette(QApplication::palette()))
        , lastPalette_(QApplication::palette())
        , allChanges_(allChanges)
    {
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange)
        {
            const auto palette = QApplication::palette();
            const bool light = isLightHostPalette(palette);
            if (light != light_ || (allChanges_ && palette != lastPalette_))
            {
                light_ = light;
                lastPalette_ = palette;
                changed_();
            }
        }
        return false;
    }

private:
    std::function<void()> changed_;
    bool light_;
    QPalette lastPalette_;
    bool allChanges_;
};

}  // namespace chatterino
