#pragma once
#include <cmath>
#include <array>
#include <cstring>

namespace ps2::room::five {
// The four-slot presentation maps P5 to slot 3 on P5's client.
// Native simulation restores P4 before each frame and schedules P5 separately.
// Never use a logical seat as a disc record index.
inline bool active=false,extendedLobby=false;
inline unsigned local=0,capacity=5;
inline constexpr unsigned limit=8;
inline unsigned scheduledActors[limit-4]{};
// Actor pointers retain the fourth seat's EE addresses. Move its writable
// stance table and clip headers with the hero whenever that seat is borrowed.
struct MotionBank {
    static constexpr unsigned base=0xe0000, size=0x20000, magic=0x53424d31;
    unsigned char bytes[size]{};
    void exchange(unsigned char* ram){
        auto p=ram+base;
        unsigned tag;
        std::memcpy(&tag,p,4);
        // CON can use this range for an enemy module. Never relocate it.
        if(tag!=magic){
            if(tag || !bytes[0])return;
            for(unsigned i=0;i<size;++i)if(p[i])return;
        }
        static thread_local unsigned char tmp[size];
        std::memcpy(tmp,p,size);
        std::memcpy(p,bytes,size);
        if(!p[0])std::memcpy(p,&magic,4);
        std::memcpy(bytes,tmp,size);
    }
};
inline MotionBank parkedMotion[limit-4]{};
struct BorrowMotion {
    unsigned char* ram;
    MotionBank& bank;
    BorrowMotion(unsigned char* memory,unsigned seat):ram(memory),bank(parkedMotion[seat-4]){bank.exchange(ram);}
    ~BorrowMotion(){bank.exchange(ram);}
};
inline unsigned omitted(unsigned k){
    return local==4+k?3:4+k;
}
// The native actor outside the four visible records. Zero in fallback rooms.
inline unsigned scheduledActor=0;
inline unsigned remoteIndex(){return local>=4?3:4;}
inline unsigned logical(unsigned index){return active && index==3 && local>=4?local:index;}
struct Snapshot {
    float x{},y{},z{},hp{},maxHp{},mana{},maxMana{};
    unsigned short heading{},action{};
    unsigned equipment[8]{};
    bool valid()const{
        return std::abs(x)<1e6f && std::abs(y)<1e6f && std::abs(z)<1e6f &&
               hp>=0 && maxHp>0 && maxHp<=1e7f && hp<=maxHp &&
               mana>=0 && mana<=maxMana && maxMana<=1e7f;
    }
};
static_assert(sizeof(Snapshot)==64);
inline Snapshot remote;
inline std::array<Snapshot,limit> party{};
// Draw from the restored simulation rows when available. The owner's
// wire sample can lag a hit, or stop entirely after a guest disconnects.
inline std::array<Snapshot,limit> presentation{};
inline const Snapshot& displaySnapshot(unsigned seat){
    return presentation[seat].valid()?presentation[seat]:party[seat];
}
inline void reset(){
    scheduledActor=0;
    for(auto& actor:scheduledActors)actor=0;
    capacity=5;
    active=extendedLobby=false;
    local=0;
    remote={};
    party={};
    presentation={};
}
}
