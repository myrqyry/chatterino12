// SPDX-License-Identifier: MIT
#include "util/HostStyle.hpp"
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
int main(int argc, char **argv)
{
    QApplication app(argc,argv);
    const QString css = "QPushButton { background: #116633; border: 1px solid #116633; border-radius: 8px; } QPushButton:hover { background: #993311; } QTabBar::tab { background: #333399; border: 1px solid #333399; border-radius: 6px; } QTabBar::tab:selected { background: #7744bb; } QLineEdit { background: #225588; border: 1px solid #225588; border-radius: 7px; } QScrollBar:vertical { background: transparent; width: 12px; margin: 0px; } QScrollBar::handle:vertical { background: #aa7755; min-height: 10px; border-radius: 4px; } QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }";
    app.setStyleSheet(css);
    chatterino::HostStyle style;
    auto draw = [&](auto f) {
        QImage image(80,30,QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        f(p,image.rect());
        p.end();
        return image;
    };
    auto normal = draw([&](auto &p, auto r){style.button(p,r,true,false,false);});
    CHECK(normal.pixelColor(40,15) == QColor("#116633"));
    CHECK(normal.pixelColor(0,0).alpha() == 0);
    auto hover = draw([&](auto &p, auto r){style.button(p,r,true,true,false);});
    CHECK(hover.pixelColor(40,15) == QColor("#993311"));
    auto tab = draw([&](auto &p, auto r){style.tab(p,r,true,false,QTabBar::RoundedNorth);});
    CHECK(tab.pixelColor(40,15) == QColor("#7744bb"));
    auto input = draw([&](auto &p, auto r){style.input(p,r,false,false);});
    CHECK(input.pixelColor(40,15) == QColor("#225588"));
    auto thumb = draw([&](auto &p, auto r){style.scrollbar(p,QRect(30,0,12,30),false,false);});
    CHECK(thumb.pixelColor(36,15) == QColor("#aa7755"));
    app.setStyleSheet(css + " QPushButton { background: #446677; }");
    auto changed = draw([&](auto &p, auto r){style.button(p,r,true,false,false);});
    CHECK(changed.pixelColor(40,15) == QColor("#446677"));
    std::cout << "Host native QSS surfaces and live style change passed\n";
}
