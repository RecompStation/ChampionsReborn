#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

namespace ps2::fifth {
// Owned by the offline test hero for the session. No native inventory
// pointers or seat indices survive the initial copy from the party.
struct Gear {
    struct Item {
        std::string name;
        unsigned slot{},damage{},armor{},stance{};
        bool equipped{};
    };
    static constexpr unsigned capacity=8;
    std::array<Item,capacity> items{};
    unsigned count{},cursor{},held{};
    bool open{};
    const Item* worn(unsigned slot)const{
        for(unsigned i=0;i<count;++i)
            if(items[i].equipped && items[i].slot==slot)return &items[i];
        return nullptr;
    }
    unsigned damage()const{
        auto weapon=worn(0);
        return weapon?weapon->damage:2u;
    }
    unsigned armor()const{
        unsigned total=0;
        for(unsigned i=0;i<count;++i)if(items[i].equipped)total+=items[i].armor;
        return total;
    }
    void tick(std::uint64_t frame,unsigned keys){
        const unsigned tap=keys&~held;
        held=keys;
        if(tap&64){
            open=!open;
            std::fprintf(stderr,"[fifth-gear] frame=%llu open=%u items=%u\n",
                         (unsigned long long)frame,unsigned(open),count);
            return;
        }
        if(!open || !count)return;
        if(tap&4)cursor=(cursor+count-1)%count;
        if(tap&8)cursor=(cursor+1)%count;
        if(!(tap&16))return;
        auto& next=items[cursor];
        const bool equip=!next.equipped;
        for(unsigned i=0;i<count;++i)if(items[i].slot==next.slot)items[i].equipped=false;
        next.equipped=equip;
        std::fprintf(stderr,"[fifth-gear] frame=%llu item=%s equipped=%u damage=%u armor=%u\n",
                     (unsigned long long)frame,next.name.c_str(),unsigned(equip),damage(),armor());
    }
};
inline Gear gear;
}
