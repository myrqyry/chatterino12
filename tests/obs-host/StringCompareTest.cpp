// SPDX-License-Identifier: MIT
#include "util/QCompareTransparent.hpp"
#include <map>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
int main()
{
    using namespace chatterino;
    const QString lower = QString::fromUtf8("äbc");
    const QString upper = QString::fromUtf8("ÄBC");
    const QUtf8StringView utf8("äbc");
    const QUtf8StringView utf8Upper("ÄBC");
    const QStringView sv(lower);
    const QLatin1String latin("\xe4" "bc");
    const QCompareTransparent less;
    const QCompareCaseInsensitive ci;
    CHECK(!less(utf8, lower) && !less(lower, utf8));
    CHECK(!less(utf8, sv) && !less(sv, utf8));
    CHECK(!less(utf8, latin) && !less(latin, utf8));
    CHECK(!less(utf8, utf8));
    CHECK(less(upper, utf8) && !less(utf8, upper));
    CHECK(!ci(utf8, utf8Upper) && !ci(utf8Upper, utf8));
    CHECK(!ci(upper, utf8) && !ci(utf8, upper));
    std::map<QString,int,QCompareCaseInsensitive> map{{upper, 1}};
    CHECK(map.find(utf8) != map.end());
    CHECK(map.find(QUtf8StringView("zzz")) == map.end());
}
