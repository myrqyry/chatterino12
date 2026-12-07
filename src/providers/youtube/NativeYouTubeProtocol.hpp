// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <optional>
#include <vector>
namespace chatterino::youtube {
struct Page {QString video,key,continuation; QJsonObject context;};
struct Batch {QString next; int delay=1000; std::vector<QJsonObject> events;};
QString liveContinuation(const QString &token);
std::optional<Page> parsePage(const QByteArray &html,const QString &room);
std::optional<Batch> parseBatch(const QJsonObject &response,const QString &room);
}
