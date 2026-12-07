// SPDX-License-Identifier: GPL-3.0-or-later
#include "providers/tiktok/TikTokProtocol.hpp"
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED: " #x "\n"; return 1; } } while(false)
using namespace chatterino;
static QByteArray varint(quint64 n){QByteArray out;while(n>=128){out.append(char((n&127)|128));n>>=7;}out.append(char(n));return out;}
static QByteArray num(int f,quint64 n){return varint(f*8)+varint(n);}
static QByteArray blob(int f,QByteArray b){return varint(f*8+2)+varint(b.size())+b;}
static QByteArray packet(QByteArray kind,QByteArray body,bool history=false){
 auto wrapper=blob(1,kind)+blob(2,body)+num(3,7260000000000000001ULL);
 auto response=blob(1,wrapper)+blob(5,"ack-token")+num(9,1)+num(11,history?1:0);
 return num(2,123)+blob(7,"msg")+blob(8,response);
}
int main(){
 const auto common=num(2,7260000000000000001ULL)+num(3,7260000000000000002ULL)+num(4,1796668800);
 const auto author=num(1,7260000000000000003ULL)+blob(3,"Viewer")+blob(38,"viewer");
 auto b=tiktok::decodeFrame(packet("WebcastChatMessage",blob(1,common)+blob(2,author)+blob(3,"hello")));
 CHECK(b&&b->roomTraffic&&b->events.size()==1&&!b->acknowledgement.isEmpty());
 const auto e=b->events.front();CHECK(e.id=="7260000000000000001"&&e.roomID=="7260000000000000002"&&e.author.id=="7260000000000000003"&&e.text=="hello"&&!e.historical);
 b=tiktok::decodeFrame(packet("WebcastChatMessage",blob(1,common)+blob(2,author)+blob(3,"history"),true));CHECK(b&&b->events[0].historical);
 b=tiktok::decodeFrame(packet("WebcastImDeleteMessage",blob(1,common)+blob(2,varint(7260000000000000001ULL))+num(3,7260000000000000003ULL)));CHECK(b&&b->events[0].deletedMessages[0]==e.id&&b->events[0].deletedUsers[0]=="7260000000000000003");
 const auto streak=blob(1,common)+blob(7,author)+num(2,123)+num(5,3)+blob(15,num(11,1)+blob(16,"Rose"));
 b=tiktok::decodeFrame(packet("WebcastGiftMessage",streak));CHECK(b&&b->events.empty());
 b=tiktok::decodeFrame(packet("WebcastGiftMessage",streak+num(9,1)));CHECK(b&&b->events.size()==1&&b->events[0].value==3);
 const auto unknown=blob(1,common)+blob(7,author)+num(5,3)+blob(15,blob(16,"Rose"));
 b=tiktok::decodeFrame(packet("WebcastGiftMessage",unknown));CHECK(b&&b->events.empty());
 CHECK(!tiktok::decodeFrame(QByteArray(2*1024*1024+1,'x')));
 CHECK(!tiktok::decodeFrame(QByteArray(1,char(0xff))));
 return 0;
}
