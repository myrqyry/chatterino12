// SPDX-License-Identifier: MIT
#include "util/Backup.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QResource>
#include <QTemporaryDir>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
int main(int argc, char **argv)
{
    QCoreApplication host(argc, argv);
    CHECK(QResource(":/chatterino7/icon.ico").isValid());
    CHECK(QResource(":/chatterino7/themes/Dark.json").isValid());
    CHECK(QResource(":/chatterino7/sounds/ping2.wav").isValid());
    CHECK(!QResource(":/icon.ico").isValid());
    CHECK(!QResource(":/qt/etc/qt.conf").isValid());
    QTemporaryDir dir;
    CHECK(dir.isValid());
    chatterino::backup::FileData file{"settings.json", dir.path(), "Settings", "test"};
    auto fail = []() -> chatterino::ExpectedStr<void> {
        return chatterino::makeUnexpected(QString("bad settings"));
    };
    using chatterino::backup::LoadPolicy;
    // Missing file on first run is normal.
    chatterino::backup::loadWithBackups(file, fail, LoadPolicy::EmbeddedHost);
    QFile data(dir.filePath(file.fileName));
    CHECK(data.open(QIODevice::WriteOnly));
    CHECK(data.write("not JSON") == 8);
    data.close();
    QFile backup(dir.filePath("settings.json.bkp-1"));
    CHECK(backup.open(QIODevice::WriteOnly));
    backup.write("{}");
    backup.close();
    bool refused = false;
    try {
        chatterino::backup::loadWithBackups(file, fail, LoadPolicy::EmbeddedHost);
    } catch (const std::runtime_error &) { refused = true; }
    CHECK(refused);
    CHECK(data.open(QIODevice::ReadOnly));
    CHECK(data.readAll() == "not JSON");
    std::cout << "Embedded recovery refuses corrupt settings without terminating host\n";
}
