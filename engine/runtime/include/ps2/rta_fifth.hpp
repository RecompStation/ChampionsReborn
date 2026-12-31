#pragma once
#include "ps2/os.hpp"
#include "ps2/memory.hpp"
#include "champions/heightfield.hpp"
#include <atomic>
#include <mutex>
#include <bit>
#include "ps2/rta_skill_geometry.hpp"
#include "ps2/system.hpp"

namespace ps2::fifth {
namespace melee {
inline float value(unsigned a){return std::bit_cast<float>(ld32(a));}
inline void put(unsigned a,float x){st32(a,std::bit_cast<unsigned>(x));}
inline unsigned player(unsigned i,unsigned party=0x4d8af0){return ld32(party+i*0x4c30+0x43d8);}
inline bool valid(unsigned a){return a>=0x100000 && a<=0x2000000-1280 && !(a&3);}
inline bool trace(){
    static const bool on=os::env("RTA_FIFTH_TRACE")=="1";
    return on;
}
}
inline std::atomic<bool> needPartyFloor{};
// Copy once per world on the render thread. Never read its live terrain while
// the graphics thread is unloading it.
inline std::mutex surfaceLock;
inline champions::HeightField surface;
inline void terrain(const champions::HeightField& data){
    if(!needPartyFloor.load())return;
    std::lock_guard lock(surfaceLock);
    surface=data;
}
} // namespace ps2::fifth
