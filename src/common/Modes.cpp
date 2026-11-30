// SPDX-FileCopyrightText: 2019 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "common/Modes.hpp"

#include "common/Args.hpp"
#include "util/CombinePath.hpp"

#include <QCoreApplication>

namespace chatterino {

Modes::Modes(const Args &args)
{
    if (args.embeddedInHost)
    {
        // The host executable's adjacent "modes" file is not ours.
        this->embeddedInHost = true;
        this->isPortable = true;
        this->isExternallyPackaged = true;
        return;
    }

    if (args.portableEnable)
    {
        this->isPortable = true;
    }

    QFile file(combinePath(QCoreApplication::applicationDirPath(), "modes"));
    if (!file.open(QIODevice::ReadOnly))
    {
        return;
    }

    while (!file.atEnd())
    {
        auto line = QString(file.readLine()).trimmed();

        if (line == "portable")
        {
            this->isPortable = true;
        }
        else if (line == "externally-packaged")
        {
            this->isExternallyPackaged = true;
        }
    }
}

}  // namespace chatterino
