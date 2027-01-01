#pragma once
#include <atomic>

namespace ps2::checkpoint {
inline std::atomic<bool> waiting{false};
inline std::atomic<bool> timedOut{false};
}

#ifdef RTA_CHECKPOINT_GAME
#include "ps2/generated.hpp"
#include "ps2/rta_scene.hpp"
#include "rta_layout.hpp"

namespace ps2::checkpoint {
constexpr bool pal=rta_layout::pal;
constexpr unsigned party=pal?0x4da3f0:0x4d8af0;
constexpr unsigned world=pal?0x4516c8:0x44fdc8;
struct Request {
    unsigned point,seat,player,level,table,started;
};
inline Request pending{};

inline bool unsettled(){
    // newDamageHandler consumes the damage flags at +732 before publishing
    // kill credit. State 20 is a settled corpse. Ignore free pool slots.
    auto pool=scene::ActorPool::read(world-0xc08);
    for(unsigned p=pool.start;p<pool.end;p+=1280){
        if(pool.slots.vacant[(p-pool.start)/1280] || !(ld32(p+732)&13) ||
           ld16(p+562)>=20 || !(std::bit_cast<float>(ld32(p+556))>0) ||
           !(std::bit_cast<float>(ld32(p+552))<=0))continue;
        unsigned node=ld32(p+8);
        if(scene::valid(node,8) && ld32(node+4)==p+8)return true;
    }
    return false;
}

inline bool defer(unsigned point,unsigned seat){
    // The resurrection scan is independent of this save interaction.
    // Guest replicas receive their own invitation after host validation.
    if(room::saveAccess.network && seat && !room::guestCheckpointRequested()){
        if(seat==room::saveAccess.local)
            room::roomNotice.store("Only the host can save a checkpoint");
        return true;
    }
    if(ld32(rta_layout::browser)==3)return true;
    if(!campaign::kelethin.selected.load() || !campaign::kelethin.checkpoints || seat>=4)return false;
    if(waiting)return true;
    if(!scene::valid(point,76) || !unsettled())return false;
    pending={point,seat,ld32(party+seat*19504+0x43d8),ld32(world),ld32(point+72),ld32(world+4)};
    waiting=true;
    std::fprintf(stderr,"[checkpoint] waiting for kill credit P%u\n",seat+1);
    return true;
}

inline void update(Cpu& cpu,unsigned actor){
    if(!waiting)return;
    const auto q=pending;
    unsigned hero=party+q.seat*19504;
    unsigned elapsed=ld32(world+4)-q.started;
    // Expanded rooms page several heroes through row 3. Another actor's
    // turn cannot validate (or cancel) this hero's deferred interaction.
    if(room::five::active && q.seat==3 && actor!=q.player &&
       ld32(world)==q.level && elapsed<=300)return;
    if(!campaign::kelethin.selected.load() || ld32(world)!=q.level ||
       ld32(hero+0x43d8)!=q.player || ld32(q.point+72)!=q.table ||
       !(std::bit_cast<float>(ld32(hero+172))>0) || ld32(rta_layout::browser)!=~0u){
        waiting=false;
        return;
    }
    if(elapsed>300){
        waiting=false;
        timedOut=true;
        return;
    }
    if(actor!=q.player)return;
    unsigned pad=(pal?0x41d8d8:0x41bfd8)+88*q.seat;
    if(ld32(pad+12)&ld32(rta_layout::back)){
        waiting=false;
        std::fprintf(stderr,"[checkpoint] wait cancelled\n");
        return;
    }
    if(elapsed<30 || unsettled())return;
    waiting=false;
    // Resume the original interaction, including its own eligibility checks.
    Cpu c=cpu;
    c.budget=200000;
    set32(c.r[4],q.point);
    set32(c.r[5],q.seat);
    set32(c.r[31],0x100000);
    std::fprintf(stderr,"[checkpoint] kill credit settled after %u ticks\n",elapsed);
    call(c,pal?0x28eda4:0x28dc30,0);
}
}
#endif
