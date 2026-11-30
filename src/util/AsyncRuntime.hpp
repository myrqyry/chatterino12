// SPDX-License-Identifier: MIT
#pragma once

#include <QtCore/Qt>
#include <chrono>
#include <functional>

namespace chatterino {

// Chatterino's asynchronous work must not borrow the host's lifetime.
class AsyncRuntime
{
public:
    // Call on the GUI thread. This runtime is single-session for now.
    static void beginEmbedded();
    static void shutdownEmbedded();
    static void post(std::function<void()> work,
                     Qt::ConnectionType type = Qt::AutoConnection);
    static void schedule(std::chrono::milliseconds delay,
                         std::function<void()> work);
    static void background(std::function<void()> work);
};
}  // namespace chatterino
