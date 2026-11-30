// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QLatin1String>
#include <QString>
#include <QStringView>
#include <QtGlobal>
#include <QUtf8StringView>

namespace chatterino {

template <Qt::CaseSensitivity CS>
struct QCompareTransparentBase {
    using is_transparent = void;

    // clang-format off
    bool operator()(const QString & a, const QString & b) const noexcept;
    bool operator()(QStringView     a, QStringView     b) const noexcept;
    bool operator()(QLatin1String   a, QLatin1String   b) const noexcept;

    bool operator()(const QString & a, QStringView     b) const noexcept;
    bool operator()(const QString & a, QLatin1String   b) const noexcept;

    bool operator()(QStringView     a, const QString & b) const noexcept;
    bool operator()(QLatin1String   a, const QString & b) const noexcept;

    bool operator()(QStringView     a, QLatin1String   b) const noexcept;
    bool operator()(QLatin1String   a, QStringView     b) const noexcept;

    bool operator()(QUtf8StringView a, QUtf8StringView b) const noexcept;

    bool operator()(const QString & a, QUtf8StringView b) const noexcept;
    bool operator()(QStringView     a, QUtf8StringView b) const noexcept;
    bool operator()(QLatin1String   a, QUtf8StringView b) const noexcept;

    bool operator()(QUtf8StringView a, const QString & b) const noexcept;
    bool operator()(QUtf8StringView a, QStringView     b) const noexcept;
    bool operator()(QUtf8StringView a, QLatin1String   b) const noexcept;
    // clang-format on
};

/// Case insensitive transparent comparator for Qt's string types
using QCompareCaseInsensitive = QCompareTransparentBase<Qt::CaseInsensitive>;

/// Case sensitive transparent comparator for Qt's string types
using QCompareTransparent = QCompareTransparentBase<Qt::CaseSensitive>;

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    const QString &a, const QString &b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QStringView a, QStringView b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QLatin1String a, QLatin1String b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    const QString &a, QStringView b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    const QString &a, QLatin1String b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QStringView a, const QString &b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QLatin1String a, const QString &b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QStringView a, QLatin1String b) const noexcept
{
    return a.compare(b, CS) < 0;
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QLatin1String a, QStringView b) const noexcept
{
    return a.compare(b, CS) < 0;
}

namespace detail {

// Older Qt releases expose these mixed UTF-8 comparisons through the
// exported string algorithms rather than the public view member functions.
// Preserve the original allocation-free comparison and case sensitivity.
template <Qt::CaseSensitivity CS, typename A, typename B>
inline bool compareUtf8Views(A a, B b) noexcept
{
    if constexpr (requires { a.compare(b, CS); })
    {
        return a.compare(b, CS) < 0;
    }
    else
    {
        return QtPrivate::compareStrings(a, b, CS) < 0;
    }
}

}  // namespace detail

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QUtf8StringView a, QUtf8StringView b) const noexcept
{
    return detail::compareUtf8Views<CS>(a, b);
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    const QString &a, QUtf8StringView b) const noexcept
{
    return detail::compareUtf8Views<CS>(QStringView{a}, b);
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QStringView a, QUtf8StringView b) const noexcept
{
    return detail::compareUtf8Views<CS>(a, b);
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QLatin1String a, QUtf8StringView b) const noexcept
{
    return detail::compareUtf8Views<CS>(a, b);
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QUtf8StringView a, const QString &b) const noexcept
{
    return detail::compareUtf8Views<CS>(a, QStringView{b});
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QUtf8StringView a, QStringView b) const noexcept
{
    return detail::compareUtf8Views<CS>(a, b);
}

template <Qt::CaseSensitivity CS>
inline bool QCompareTransparentBase<CS>::operator()(
    QUtf8StringView a, QLatin1String b) const noexcept
{
    return detail::compareUtf8Views<CS>(a, b);
}

}  // namespace chatterino
