#pragma once

#include "providers/seventv/paints/Paint.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <shared_mutex>
#include <chrono>
#include <deque>
#include <span>
#include <unordered_map>
#include <variant>

namespace chatterino {

namespace seventv::eventapi {
struct TwitchUser;
struct KickUser;
using User = std::variant<TwitchUser, KickUser>;
}  // namespace seventv::eventapi

class SeventvPaints
{
public:
    SeventvPaints();

    void addPaint(const QJsonObject &paintJson);
    void assignPaintToUsers(const QString &paintID,
                            std::span<const seventv::eventapi::User> users);
    void clearPaintFromUsers(const QString &paintID,
                             std::span<const seventv::eventapi::User> users);

    std::shared_ptr<Paint> getPaint(const QString &userName, bool kick) const;
    QJsonObject getNamePaint(const QString &userName, bool kick) const;
    // GUI-thread-only, bounded lookup of richer definitions for known public
    // entitlements. Does not change assignment state or fetch an inventory.
    void requestV4Paint(const QString &paintId,const QString &platform,const QString &userId);


private:
    // Mutex for both `paintMap_` and `knownPaints_`
    mutable std::shared_mutex mutex_;

    // normalized user-name => paint ID (may arrive before its definition)
    std::unordered_map<QString, QString> kickPaintMap_;
    // normalized user-name => paint ID (may arrive before its definition)
    std::unordered_map<QString, QString> twitchPaintMap_;
    // paint-id => paint
    std::unordered_map<QString, std::shared_ptr<Paint>> knownPaints_;
    std::unordered_map<QString, QJsonObject> knownNamePaints_;
    struct V4Request { QString paintId,platform,userId; };
    std::deque<V4Request> v4Queue_;
    std::unordered_map<QString,std::chrono::steady_clock::time_point> v4RetryAt_;
    bool v4Busy_=false;
    void drainV4Queue();

};

}  // namespace chatterino
