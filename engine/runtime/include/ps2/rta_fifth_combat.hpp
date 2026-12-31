#pragma once
#include "ps2/rta_skill_geometry.hpp"
#include "ps2/system.hpp"
#include <algorithm>
#include <array>

namespace ps2::fifth {
namespace melee {
// EE thread only. A friendly Creature target, never a player index. The
// native reference manager owns word 0 and both halves of every target link.
constexpr unsigned body=0x74000, tag=body+0x500, signature=0x35545243;
static_assert(body>=skill_geometry::waveBase+skill_geometry::waveCount*skill_geometry::waveStride &&
              tag+4<=0x80000);
inline float value(unsigned a){return std::bit_cast<float>(ld32(a));}
inline void put(unsigned a,float x){st32(a,std::bit_cast<unsigned>(x));}
inline unsigned player(unsigned i,unsigned party=0x4d8af0){return ld32(party+i*0x4c30+0x43d8);}
inline bool valid(unsigned a){return a>=0x100000 && a<=0x2000000-1280 && !(a&3);}
inline bool hostile(unsigned p,unsigned party=0x4d8af0){
    // Exclude party members, allies, pets and retired or untargetable actors.
    if(!valid(p) || (ld32(p+12)&0x24029)!=32 || ld16(p+562)==20 ||
       (ld32(p+168)&0x04000800) ||
       !(value(p+552)>0 && value(p+552)<=10000000))return false;
    unsigned table=ld32(p+72);
    if(table<0x500000 || table>=0x520000 || (table&3))return false;
    for(unsigned i=0;i<4;++i)if(p==player(i,party))return false;
    return true;
}
inline bool current(){
    return hero.active && hero.hp>0 && frame_count()-hero.frame<=4 &&
           ld32(tag)==signature && valid(player(0));
}
inline bool targeted(unsigned p){
    unsigned link=ld32(p+564);
    return valid(link) && ld32(link+12)==body;
}
struct Enemy {
    unsigned actor{},type{},x{},y{},clip{},state{};
    std::uint64_t seen{};
    struct Layer { unsigned action{};float clock{}; };
    std::array<Layer,8> layers{};
    bool matches(unsigned p)const{
        return p && p==actor && ld32(p+72)==type && ld32(p+948)==x && ld32(p+952)==y;
    }
};
inline std::array<Enemy,256> enemies{};
inline bool trace(){
    static const bool on=os::env("RTA_FIFTH_TRACE")=="1";
    return on;
}
// ANM event 1 marks the strike. Ignore spell, idle, flinch and death
// animations, and test reach at impact so a sidestep can evade the blow.
inline bool strike(unsigned p,unsigned clip,float before,float now){
    if(!valid(clip))return false;
    bool hit=false;
    for(unsigned i=20;i<52;i+=8){
        float t=value(clip+i)*60.f;
        if(ld32(clip+i+4)==1 && before<t && now>=t)hit=true;
    }
    if(!hit)return false;
    unsigned archive=ld32(p+36);
    if(!valid(archive))return false;
    for(unsigned i=8;i<=512;i+=8)if(ld32(archive+i+4)==clip){
        unsigned name=ld32(archive+i);
        if(!valid(name))return false;
        constexpr char prefix[]="attack";
        for(unsigned j=0;j<6;++j)if((ld8(name+j)|32)!=unsigned(prefix[j]))return false;
        return true;
    }
    return false;
}
inline void observe(unsigned p){
    if(!current() || !hostile(p))return;
    auto& e=enemies[ld8(p+560)];
    if(!e.matches(p))e={p,ld32(p+72),ld32(p+948),ld32(p+952)};
    e.seen=frame_count();
    auto clip=ld32(p+284);
    unsigned state=ld16(p+562);
    if(trace() && (e.clip!=clip || state!=e.state || e.seen%30==0) &&
       std::hypot(value(p+16)-hero.x,value(p+20)-hero.y)<500)
        std::fprintf(stderr,"[fifth-ai] frame=%llu actor=%x state=%u clip=%x clock=%.2f target5=%d delta=%.1f,%.1f dir=%04x hp=%.1f\n",
            (unsigned long long)e.seen,p,state,clip,value(p+308),targeted(p),
            value(p+16)-hero.x,value(p+20)-hero.y,ld16(p+56),value(p+552));
    e.clip=clip;e.state=state;
    // The base layer can be idle throughout an upper-body swing. Track
    // clocks even when another player is targeted so retargeting cannot
    // replay a strike that already passed its marker.
    bool hit=false,aimed=targeted(p);
    unsigned count=std::min(unsigned(ld8(p+280)),unsigned(e.layers.size()));
    for(unsigned i=0;i<count;++i){
        unsigned layer=p+284+32*i;
        auto& previous=e.layers[i];
        unsigned action=ld32(layer);
        float now=value(layer+24);
        float before=previous.action==action && previous.clock<=now?previous.clock:-1.f;
        if(aimed && strike(p,action,before,now))hit=true;
        previous={action,now};
    }
    for(unsigned i=count;i<e.layers.size();++i)e.layers[i]={};
    if(hero.hurt || !hit)return;
    float x=hero.x-value(p+16),y=hero.y-value(p+20);
    float heading=ld16(p+56)*.00009587379924f;
    if(!(std::abs(hero.z-value(p+24))<42 && std::hypot(x,y)<84 &&
         skill_geometry::cone(x,y,std::cos(heading),std::sin(heading),140)))return;
    // Prototype melee balance, independent of the four players' stats.
    float power=std::clamp(value(p+556)*.12f,6.f,25.f);
    if(!std::isfinite(power))return;
    float damage=power*100.f/(100.f+hero.armor);
    hero.hp=std::max(0.f,hero.hp-damage);
    hero.hurt=20;
    put(body+552,hero.hp);
    if(!hero.hp)st32(body+12,ld32(body+12)|8);
    std::fprintf(stderr,"[fifth-combat] enemy=%x hit P5 damage=%.1f armor=%u remaining=%.1f\n",
                 p,damage,hero.armor,hero.hp);
}
inline bool chooseBody(unsigned p,unsigned candidate,unsigned records){
    if(ld32(tag)!=signature || !(value(body+552)>0) || !hostile(p,records))return false;
    float dx=value(p+16),dy=value(p+20);
    float range=std::hypot(dx-value(body+16),dy-value(body+20));
    if(!(range<360 && std::abs(value(p+24)-value(body+24))<60))return false;
    if(candidate && candidate!=body){
        bool party=false;
        for(unsigned i=0;i<4;++i)if(candidate==player(i,records))party=true;
        if(!party || !valid(candidate) ||
           range>=std::hypot(dx-value(candidate+16),dy-value(candidate+20)))return false;
    }
    if(!ld32(body)){
        // Use the local Creature dispatch table, not a player vtable. No
        // inventory, links, script pointers or animation state are copied.
        for(unsigned offset:{36u,72u,76u})st32(body+offset,ld32(p+offset));
        // Creature::team and Player::team read different fields.
        st8(body+784,ld8(records+0x4c24));
    }
    if(trace() && !targeted(p))std::fprintf(stderr,"[fifth-combat] enemy=%x targets P5 distance=%.1f\n",p,range);
    return true;
}
inline bool choose(unsigned p,unsigned candidate){
    return current() && chooseBody(p,candidate,0x4d8af0);
}
// Only the disc owns target references. Update position and vitals in place
// while the owner continues to resolve attacks in its native player slot.
inline void placeBody(float x,float y,float z,float hp,float maxHp){
    if(ld32(tag)!=signature){
        for(unsigned i=body;i<=tag;i+=4)if(ld32(i))return;
        st32(tag,signature);
        enemies={};
    }
    st32(body+12,hp>0?0x8c020u:0x8c028u);
    put(body+16,x);put(body+20,y);put(body+24,z);
    put(body+28,12);put(body+32,72);put(body+60,z);
    put(body+552,hp);put(body+556,maxHp);
}
}
inline void combat(){
    using namespace melee;
    if(!enabled() || !hero.active || ld32(0x403a20)!=1280 || ld32(0x403a24)!=512)return;
    placeBody(hero.x,hero.y,hero.z,hero.hp,hero.maxHp);
    if(!current() || hero.attackFrame!=10)return;
    unsigned victim=0;
    float closest=84;
    for(const auto& e:enemies){
        unsigned p=e.actor;
        if(!p || hero.frame-e.seen>4 || !e.matches(p) || !hostile(p))continue;
        float dx=value(p+16)-hero.x,dy=value(p+20)-hero.y;
        float distance=std::hypot(dx,dy);
        if(!(std::abs(value(p+24)-hero.z)<42))continue;
        if(distance<closest &&
           skill_geometry::cone(dx,dy,std::cos(hero.direction),std::sin(hero.direction),130)){
            victim=p;closest=distance;
        }
    }
    if(victim){
        // Same HP and pending hit as 0x116750. Native AI consumes the
        // pending damage on its next update. Do not forge a player credit.
        float amount=float(hero.damage);
        put(victim+552,value(victim+552)-amount);
        put(victim+200,value(victim+200)+amount);
        std::fprintf(stderr,"[fifth-combat] P5 hit enemy=%x damage=%.1f remaining=%.1f\n",
                     victim,amount,value(victim+552));
    }
}
}
