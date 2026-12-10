// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QJsonObject>
#include <QString>

namespace chatterino::obschat {
// A private field becomes eligible for export only after explicit consent.
// Reject, rather than truncate, malformed or overlong inputs.
inline QString sanitizedRewardInput(const QString &input)
{
    if(input.size()>240||!input.isValidUtf16())return {};
    for(const auto ch:input)
        if(ch.category()==QChar::Other_Control||ch.category()==QChar::Other_Format||
           ch.category()==QChar::Separator_Line||ch.category()==QChar::Separator_Paragraph||
           ch==QChar::ReplacementCharacter)return {};
    return input.trimmed();
}
inline void applyRewardInput(QJsonObject &data,const QString &input,bool enabled)
{
    const auto value=enabled?sanitizedRewardInput(input):QString{};
    data.remove("userInput");
    if(!value.isEmpty())data["userInput"]=value;
}
}
