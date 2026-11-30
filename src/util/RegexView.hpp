// SPDX-License-Identifier: MIT
#pragma once

#include <QRegularExpression>
#include <QStringView>

namespace chatterino {

// Qt 6.4 provides view overloads under the old method names. No string
// allocation is needed and match offsets remain relative to the supplied view.
inline QRegularExpressionMatch matchRegexView(const QRegularExpression &regex,
                                              QStringView subject)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return regex.matchView(subject);
#else
    return regex.match(subject);
#endif
}

inline QRegularExpressionMatchIterator globalMatchRegexView(
    const QRegularExpression &regex, QStringView subject)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return regex.globalMatchView(subject);
#else
    return regex.globalMatch(subject);
#endif
}

}  // namespace chatterino
