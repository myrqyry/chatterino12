// SPDX-License-Identifier: MIT
#pragma once
#include "widgets/settingspages/SettingsPage.hpp"
#include <functional>

namespace chatterino {
class HostSettingsPage : public SettingsPage
{
public:
    inline static std::function<HostSettingsPage *()> factory;
    std::function<bool()> commit;
    std::function<void()> discard;
    std::function<void()> reload;
    std::function<void(const QString &)> addRoomToDraft;
    void onShow() override { if (reload) reload(); }
};
}
