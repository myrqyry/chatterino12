// SPDX-License-Identifier: MIT
#include "util/RegexView.hpp"
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while (false)
int main()
{
    const QString subject = QString::fromUtf8("xx äbc 123 äbc yy");
    const QStringView sub = QStringView(subject).sliced(3, 11);
    const QRegularExpression re(QString::fromUtf8("äbc"));
    auto match = chatterino::matchRegexView(re, sub);
    CHECK(match.hasMatch());
    CHECK(match.capturedStart() == 0);
    CHECK(match.capturedLength() == 3);
    auto it = chatterino::globalMatchRegexView(re, sub);
    CHECK(it.hasNext());
    CHECK(it.next().capturedStart() == 0);
    CHECK(it.hasNext());
    CHECK(it.next().capturedStart() == 8);
    CHECK(!it.hasNext());
}
