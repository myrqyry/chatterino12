// SPDX-License-Identifier: MIT
#include "util/DebugOptional.hpp"
#include <QString>
#include <iostream>

int main()
{
    using chatterino::debugOptional;
    QString text;
    {
        QDebug d(&text);
        d.nospace() << debugOptional(std::optional<bool>{})
                    << ',' << debugOptional(std::optional<bool>{false})
                    << ',' << debugOptional(std::optional<bool>{true});
    }
    if (text != "unset,false,true")
    {
        std::cerr << text.toStdString() << '\n';
        return 1;
    }
}
