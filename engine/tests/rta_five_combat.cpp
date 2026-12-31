// Run via rta_five_combat.py to isolate the projection functions from
// launcher, device and network dependencies.
#include "ps2/rta_fifth.hpp"
#include "ps2/rta_five.hpp"
#include <cassert>

namespace ps2 {
std::uint8_t g_ram[kRamSize],g_spr[kScratchpadSize];
bool g_watch_on=false;
unsigned g_watch_base{},g_watch_end{};
void watch_hit(unsigned,unsigned,const char*){std::abort();}
uint8_t slow_ld8(unsigned){std::abort();}
uint16_t slow_ld16(unsigned){std::abort();}
uint32_t slow_ld32(unsigned){std::abort();}
void st8_other(unsigned,uint8_t){std::abort();}
void st16_other(unsigned,uint16_t){std::abort();}
void st32_other(unsigned,uint32_t){std::abort();}
}

namespace ps2::room {
unsigned sequence=100;
namespace discAddr { unsigned party(){return 0x4d8af0;} }
#include "projection.inc"
}

int main(){
    using namespace ps2;
    using namespace ps2::room;
    using namespace ps2::room::projection;
    using namespace ps2::fifth::melee;
    constexpr unsigned obj=0x670000, hero=0x680000;
    auto partyBase=discAddr::party();
    st32(partyBase+3*0x4c30+0x43d8,hero);
    st32(obj+12,32);
    st32(obj+72,0x500100);
    st8(obj+560,7);
    put(obj+552,20);put(obj+556,20);
    put(obj+948,500);
    put(hero+16,200);
    placeBody(20,0,0,50,50);
    assert(chooseBody(obj,hero,partyBase));
    put(hero+16,10);
    assert(!chooseBody(obj,hero,partyBase));
    placeBody(20,0,0,0,50);
    assert(!chooseBody(obj,0,partyBase));

    five::local=4;
    session.tick=100;
    projection::observe(obj);
    Cpu cpu{};
    cpu.r[16].w[0]=obj;
    cpu.r[17].w[0]=hero;
    cpu.f[20]=std::bit_cast<unsigned>(12.f);
    projection::strike(cpu);
    assert(session.queued==1);
    auto hit=session.hits[0];
    five::Snapshot owner{20,0,0,50,50};
    put(obj+552,8);
    auto old=hit;
    old.position[0]=200;
    session.tick+=4;
    projection::apply(old,owner,false);
    assert(value(obj+552)==8 && value(obj+16)==6);
    old.position[0]=10;
    old.hp=8;
    projection::apply(old,owner,false);
    assert(value(obj+16)==6 && !session.tracked[7].lastHit);

    five::local=0;
    hit.id=13;
    projection::apply(hit,{},true);
    assert(value(obj+552)==8);
    projection::apply(hit,owner,true);
    assert(value(obj+552)==-4 && value(obj+200)==12);
    projection::apply(hit,owner,true);
    assert(value(obj+200)==12);
    put(obj+552,20);
    std::memcpy(g_ram+obj+2048,g_ram+obj,1280);
    st8(obj+2048+560,8);
    projection::observe(obj+2048);
    projection::apply(hit,owner,true);
    assert(value(obj+552)==20 && value(obj+2048+552)==20);
    hit.id=7;
    sequence+=46;
    auto stale=hit;
    stale.maximum+=1;
    projection::apply(stale,owner,true);
    assert(value(obj+552)==20);
    stale=hit;
    stale.spawn[0]+=1;
    projection::apply(stale,owner,true);
    assert(value(obj+552)==20);
    projection::apply(hit,owner,true);
    assert(value(obj+552)==8);
    sequence+=75;
    projection::apply(hit,owner,true);
    assert(value(obj+552)==8);
    std::puts("P5 aggro, delayed damage, bounded correction, lethal remap and ambiguous spawn passed");
}
