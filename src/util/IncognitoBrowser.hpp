// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>

namespace chatterino::incognitobrowser::detail {

QString getPrivateSwitch(const QString &browserExecutable);

}  // namespace chatterino::incognitobrowser::detail

namespace chatterino {

bool supportsIncognitoLinks();
bool openLinkIncognito(const QString &link);
// Stream links honor the general preference and the stream-specific opt-out.
void openStreamUrl(const QString &url);

}  // namespace chatterino
