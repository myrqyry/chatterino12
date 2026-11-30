// SPDX-License-Identifier: MIT
#pragma once

#include <QDebug>
#include <optional>

namespace chatterino {

template <typename T>
struct DebugOptional {
    const std::optional<T> &value;
};

template <typename T>
DebugOptional<T> debugOptional(const std::optional<T> &value)
{
    return {value};
}

template <typename T>
QDebug operator<<(QDebug dbg, DebugOptional<T> optional)
{
    if (optional.value)
    {
        dbg << *optional.value;
    }
    else
    {
        dbg << "unset";
    }
    return dbg;
}

}  // namespace chatterino
