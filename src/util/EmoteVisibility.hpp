// SPDX-License-Identifier: MIT
#pragma once
#include <QStringView>

namespace chatterino {
inline bool isIgnoredEmoteCode(QStringView rules, QStringView provider, QStringView code)
{
    for (auto entry : rules.tokenize(u',', Qt::SkipEmptyParts))
    {
        entry = entry.trimmed();
        if (entry == code)
            return true;
        const auto colon = entry.indexOf(u':');
        if (colon >= 0 && entry.first(colon) == provider &&
            entry.sliced(colon + 1) == code)
            return true;
    }
    return false;
}
}  // namespace chatterino
