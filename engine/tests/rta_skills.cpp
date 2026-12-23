// Compile with the generated layout of either supported edition.
#include "ps2/rta_skill_effects.hpp"
#include <cassert>
namespace ps2 {
std::uint8_t g_ram[kRamSize]{},g_spr[kScratchpadSize]{};
bool g_watch_on=false;
std::uint32_t g_watch_base=0,g_watch_end=0;
void watch_hit(std::uint32_t,std::uint32_t,const char*){std::abort();}
void st8_other(unsigned,std::uint8_t){std::abort();}
void st16_other(unsigned,std::uint16_t){std::abort();}
void st32_other(unsigned,std::uint32_t){std::abort();}
std::uint8_t slow_ld8(unsigned){std::abort();}
std::uint16_t slow_ld16(unsigned){std::abort();}
unsigned slow_ld32(unsigned){std::abort();}
}
int main(){
    using namespace ps2;
    using namespace ps2::skills;
    Registry bad;
    assert(!bad.load("test.a,41,9,102,1,1,12,90,35,7,8"));
    assert(!bad.load("test.a,41,0,110,1,1,12,90,35,7,8"));
    assert(!bad.load("test.a,41,0,102,1,21,12,90,35,7,8"));
    const auto &r=registry();
    assert(r.count==5 && r.entries[0].title=="Flame Nova");
    assert(!install());
    for(unsigned i=1;i<=101;i++){
        unsigned obj=0x600000+i*104;
        st32(table+i*4,obj);
        st32(obj+96,0x440000+i*4);
    }
    st32(0x440000+58*4+60,0x123456);
    for(unsigned job=0;job<7;job++)st32(original(job)+nativeCount[job]*40,65535);
    st32(wizard+800,65535);
    st32(wizard+832,~0u);
    st32(bank,99);
    assert(!install());
    st32(bank,0);
    assert(install());
    for(unsigned job=0;job<7;job++){
        assert(branch(original(job))==page(job));
        assert(r.find(103)->allows(job) && r.find(102)->allows(job)==(job==4));
        st32(party+80,job);st8(party+88,1);st16(party+0x4b08,65535);
        assert(learn(0,103) && learn(0,102)==(job==4));
        assert(ld32(page(job)+r.branches[job].size*40)==65535);
    }
    st32(party+80,0);
    assert(ld32(table+408)==0 && ld32(wizard+800)==65535);
    assert(branch(wizard)==tree && ld32(tree+832)==17 && ld32(tree+1032)==~0u);
    for(unsigned i=0;i<5;i++){
        unsigned ptr=ld32(address(table+408+4*i));
        assert(lookup(ptr)==r.find(102+i));
        if(i)assert(ld32(ptr+96)==0x440000+4*r.entries[i].donor());
        else {
            assert(ld32(ld32(ptr+96)+60)==0x123456);
            assert(ld16(details(ptr,0))=='A');
        }
        assert(ld32(tree+808+40*i)==102+i);
    }
    assert(ld16(objects+24)==8 && ld16(objects+26)==35 && ld16(objects+32)==12);
    assert(std::bit_cast<float>(ld32(objects+40))==7);
    constexpr unsigned actor=0x900000;
    for(unsigned seat=0;seat<2;seat++){
        unsigned p=party+seat*0x4c30;
        st8(p+88,1);st16(p+0x4b08,65535);st32(actor+968,seat);
        assert(!learn(seat,102));
        st32(p+80,4);
        assert(learn(seat,102) && !learn(seat,107) && !ready(objects,actor));
        st16(p+0x4b08,102);st16(p+0x4b0a,1);st16(p+0x4b0c,65535);
        assert(!learn(seat,102));
        st32(prediction,actor);
        assert(ready(objects,actor));
        step(actor);
        assert(!ld32(bank+3600+seat*4));
        st32(prediction,0);
        assert(ready(objects,actor));
        for(int j=0;j<90;j++){assert(!ready(objects,actor));step(actor);}
        assert(ready(objects,actor));
        st8(p+88,20);assert(learn(seat,102));
        st16(p+0x4b0a,10);assert(!learn(seat,102));
    }
    constexpr unsigned w=0x910000,enemy=0x920000,packet=0x930000,damage=0x940000;
    st32(w+8,objects);st32(w+12,actor);st32(actor+968,0);
    st32(party+0x43d8,actor);put(party+172,40);put(party+176,60);
    st32(enemy+12,32);put(enemy+552,100);put(enemy+556,120);
    st32(damage,25);st32(damage+4,35);
    beginWave(w);
    hit(w,enemy,packet,damage);
    assert(ld16(packet+36)==22 && ld32(damage)==30 && ld32(damage+4)==40);
    assert(real(party+172)==46);
    hit(w,enemy,packet,damage);
    for(int i=0;i<24;i++)assert(control(enemy));
    assert(!control(enemy));
    Skill effect=r.entries[0];
    effect.stacking=2;
    for(int i=0;i<4;i++)apply(enemy,3,effect,6,actor);
    for(int i=0;i<12;i++)control(enemy);
    assert(real(enemy+200)==12 && ld32(enemy+740)==actor);
    apply(enemy,1,effect,1,actor);
    put(enemy+948,1);
    assert(!control(enemy));
}
