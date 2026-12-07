// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/tiktok/TikTokPacket.hpp"
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
int main(){
 using namespace chatterino::tiktok;
 CHECK(normalizeRoom("@Creator.Name")=="creator.name");
 CHECK(normalizeRoom("https://www.tiktok.com/@Creator.Name/live")=="creator.name");
 CHECK(normalizeRoom("https://example.com/@creator/live").isEmpty());
 CHECK(normalizeRoom("creator;other").isEmpty());
 auto p=parsePacket(R"({"type":"event","event":{"type":"message","platform":"tiktok","channelName":"creator","origin":"live","message":{"id":"7260000000000000001","user":{"platform":"tiktok","id":"7260000000000000002","username":"viewer"},"text":"Hello"}}})","creator");
 CHECK(p.kind==PacketKind::Event);
 CHECK(p.event["message"].toObject()["id"].toString()=="7260000000000000001");
 CHECK(parsePacket(R"({"type":"event","event":{"type":"message","platform":"twitch","channelName":"creator","origin":"live"}})","creator").kind==PacketKind::Invalid);
 CHECK(parsePacket(R"({"type":"event","event":{"type":"message","platform":"tiktok","channelName":"other","origin":"live"}})","creator").kind==PacketKind::Invalid);
 CHECK(parsePacket(R"({"type":"event","event":{"type":"message","platform":"tiktok","channelName":"creator","origin":"replay"}})","creator").kind==PacketKind::Invalid);
 CHECK(parsePacket(R"({"type":"state","state":"connected"})","creator").kind==PacketKind::State);
 CHECK(parsePacket(QByteArray(262145,'x'),"creator").kind==PacketKind::Invalid);
 return 0;
}
