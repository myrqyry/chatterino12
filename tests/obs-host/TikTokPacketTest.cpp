// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/chatbus/PublicLivePacket.hpp"
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
int main(){
 using namespace chatterino::publiclive;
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
 CHECK(normalizeYouTubeRoom("https://youtu.be/AbcdEF12_34?t=2")=="AbcdEF12_34");
 CHECK(normalizeYouTubeRoom("https://www.youtube.com/@Creator/live")=="@creator");
 const QString uc="UCabcdefghijklmnopqrstuv";
 CHECK(normalizeYouTubeRoom(youtubeRoomUrl(uc))==uc);
 CHECK(normalizeYouTubeRoom("https://www.youtube.com/channel/"+uc+"/")==uc);
 CHECK(normalizeYouTubeRoom("https://www.youtube.com/channel/AbcdEF12_34/live").isEmpty());

 CHECK(normalizeYouTubeRoom("https://www.youtube.com/watch?v=AbcdEF12_34")=="AbcdEF12_34");
 CHECK(normalizeYouTubeRoom("https://youtube.com:444/watch?v=AbcdEF12_34").isEmpty());
 CHECK(normalizeYouTubeRoom("https://youtube.com/watch?v=AbcdEF12_34&v=xxxxxxxxxxx").isEmpty());
 CHECK(parsePacket(R"({"type":"event","event":{"type":"message","platform":"youtube","channelName":"AbcdEF12_34","origin":"live"}})","AbcdEF12_34","youtube").kind==PacketKind::Event);
 CHECK(parsePacket(R"({"type":"event","event":{"type":"message","platform":"tiktok","channelName":"AbcdEF12_34","origin":"live"}})","AbcdEF12_34","youtube").kind==PacketKind::Invalid);
 return 0;
}
