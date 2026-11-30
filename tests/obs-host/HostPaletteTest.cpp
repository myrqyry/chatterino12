// SPDX-License-Identifier: MIT
#include "util/HostPalette.hpp"

#include <QApplication>
#include <QWidget>
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QWidget widget;
    QPalette dark = app.palette();
    dark.setColor(QPalette::Window, Qt::black);
    dark.setColor(QPalette::WindowText, Qt::white);
    QPalette light = dark;
    light.setColor(QPalette::Window, Qt::white);
    light.setColor(QPalette::WindowText, Qt::black);
    CHECK(!chatterino::isLightHostPalette(dark));
    CHECK(chatterino::isLightHostPalette(light));
    app.setPalette(dark);
    int changes = 0;
    {
        chatterino::HostPaletteObserver observer([&] { ++changes; });
        app.setPalette(light);
        app.processEvents();
        CHECK(changes == 1);
        CHECK(app.palette() == light);
        app.setPalette(light);
        app.processEvents();
        CHECK(changes == 1);
    }
    app.setPalette(dark);
    app.processEvents();
    CHECK(changes == 1);
}
