// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
namespace chatterino::hostbroadcast {
// -1 means standalone mode; 0/1 are published by the host on its GUI thread.
inline std::atomic<int> activity{-1};
inline void set(bool active)
{
    activity.store(active ? 1 : 0);
}
inline void clear()
{
    activity.store(-1);
}
inline int get()
{
    return activity.load();
}
}  // namespace chatterino::hostbroadcast
