// SPDX-License-Identifier: MIT

#include "common/Args.hpp"

#include <QDir>

#include <stdexcept>

namespace chatterino {

Args Args::forEmbeddedHost(const QString &configDirectory)
{
    if (configDirectory.isEmpty() || !QDir::isAbsolutePath(configDirectory))
    {
        throw std::invalid_argument("Embedded Chatterino requires an absolute configuration directory");
    }

    Args args;
    args.embeddedInHost = true;
    args.portableEnable = true;
    args.portableDirectory = QDir::cleanPath(configDirectory);
    return args;
}

}  // namespace chatterino
