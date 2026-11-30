// SPDX-License-Identifier: MIT
#include "widgets/helper/SvgWidget.hpp"

#include <QApplication>
#include <QEventLoop>
#include <QImage>
#include <QSvgRenderer>
#include <QTimer>
#include <iostream>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    chatterino::SvgWidget widget;
    widget.resize(64, 64);
    const QByteArray xml = R"(<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32"><rect width="10" height="10" fill="red"><animateTransform attributeName="transform" type="translate" from="0 0" to="10 10" dur="1s" repeatCount="indefinite"/></rect></svg>)";
    widget.load(xml);
    if (!widget.renderer()->isValid() || widget.sizeHint() != QSize(32, 32))
        return 1;
    const auto first = widget.grab().toImage();
    bool paintedRed = false;
    for (int y = 0; y < first.height(); ++y)
        for (int x = 0; x < first.width(); ++x)
        {
            const auto c = first.pixelColor(x, y);
            paintedRed |= c.red() > 200 && c.green() < 30 && c.blue() < 30;
        }
    if (!paintedRed)
    {
        std::cerr << "Expected SVG content was not rendered\n";
        return 1;
    }
    QEventLoop loop;
    QTimer::singleShot(250, &loop, &QEventLoop::quit);
    loop.exec();
    if (first != widget.grab().toImage())
    {
        std::cerr << "SVG changed between paints\n";
        return 1;
    }
    widget.load(QByteArray(R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16"><rect width="16" height="16" fill="blue"/></svg>)"));
    if (widget.sizeHint() != QSize(16, 16) || widget.grab().toImage().pixelColor(32, 32).blue() < 200)
    {
        std::cerr << "Static SVG reload failed\n";
        return 1;
    }
    return 0;
}
