#pragma once
#include <string>
#include <atomic>
#include <mutex>
#include <deque>
#include <cstring>
namespace ps2 {

namespace room {
inline std::atomic<bool> enteringAddress{false}, disconnected{false};
inline std::atomic<unsigned> pastedIP{0};
enum Phase { idle, waiting, connecting, approve, aligning, playing, failed };
Phase phase();
std::string address();
inline std::atomic<bool> enteringCode{false};
// SDL produces text on the window thread. Consume edits in order on the game thread.
struct TextKeys {
    std::mutex lock;
    std::deque<unsigned> pending;
    void push(unsigned key){
        std::lock_guard guard(lock);
        if(pending.size()<64)pending.push_back(key);
    }
    unsigned take(){
        std::lock_guard guard(lock);
        if(pending.empty())return 0;
        auto key=pending.front();pending.pop_front();return key;
    }
    void clear(){std::lock_guard guard(lock);pending.clear();}
};
inline bool drewPause=false;
inline TextKeys codeKeys, nameKeys;
inline std::atomic<int> naming{-1};
inline unsigned long long lastNameFrame=0;
inline std::deque<unsigned> syncedNames;
inline bool nameChar(unsigned c){
    return c==8 || c==13 || c==32 || (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c==39 || c=='-';
}
inline void expireName(unsigned long long frame){
    if(naming>=0 && frame-lastNameFrame>3){
        naming=-1;nameKeys.clear();syncedNames.clear();
    }
}
// Encode one edit as a tagged sample so all online peers edit the same name.
inline void sendName(unsigned char *sample){
    if(naming<0)return;
    if(unsigned c=nameKeys.take()){
        std::memcpy(sample,"RTANAM",6);
        sample[6]=static_cast<unsigned char>(naming.load());
        sample[7]=static_cast<unsigned char>(c);
    }
}
inline void receiveName(unsigned char *sample,unsigned seat){
    if(std::memcmp(sample,"RTANAM",6)!=0)return;
    if(naming==int(seat) && sample[6]==seat && nameChar(sample[7]) && syncedNames.size()<64)
        syncedNames.push_back(sample[7]);
    const unsigned char neutral[]={0,0,128,128,128,128,255,255};
    std::memcpy(sample,neutral,8);
}
void openRoom(unsigned players,unsigned code);
unsigned size();
unsigned joined();
unsigned seat();
inline unsigned nextName(unsigned player,unsigned long long frame){
    if(player>=4)return 0;
    if(naming!=int(player)){
        nameKeys.clear();syncedNames.clear();naming=int(player);
    }
    lastNameFrame=frame;
    if(phase()!=playing)return nameKeys.take();
    if(syncedNames.empty())return 0;
    unsigned c=syncedNames.front();syncedNames.pop_front();return c;
}
unsigned code();
void host();
void join(const std::string &ip);
void poll();
void align(unsigned long long frame);
inline unsigned destinationAddress=0;
bool needsCheckpoint();
void checkpoint();
void beginArea();
void finishArea();
inline std::atomic<bool> areaFailed{false};
void acceptGuest();
void close();
bool sync(unsigned char (&pads)[4][8]);
} // namespace room
} // namespace ps2
