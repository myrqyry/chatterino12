// SPDX-FileCopyrightText: 2019 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "debug/AssertInGuiThread.hpp"
#include "util/AsyncRuntime.hpp"
#include <memory>
#include <type_traits>

#include <QCoreApplication>
#include <QMetaObject>

namespace chatterino {

static void postToThread(auto &&f, QObject *obj)
{
    QMetaObject::invokeMethod(obj, std::forward<decltype(f)>(f));
}

static void postToThread(auto &&f)
{
    using F = std::decay_t<decltype(f)>;
    if constexpr (std::is_copy_constructible_v<F>)
    {
        AsyncRuntime::post(std::forward<decltype(f)>(f));
    }
    else
    {
        AsyncRuntime::post([work = std::make_shared<F>(std::forward<decltype(f)>(f))] {
            (*work)();
        });
    }
}

static void runInGuiThread(auto &&fun)
{
    postToThread(std::forward<decltype(fun)>(fun));
}

inline void postToGuiThread(auto &&fun)
{
    assert(!isGuiThread() &&
           "postToGuiThread must be called from a non-GUI thread");

    postToThread(std::forward<decltype(fun)>(fun));
}

}  // namespace chatterino
