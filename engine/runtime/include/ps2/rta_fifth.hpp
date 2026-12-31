#pragma once
#include "ps2/os.hpp"
#include "ps2/memory.hpp"
#include "champions/heightfield.hpp"
#include <atomic>
#include <mutex>
#include <bit>
#include "ps2/rta_fifth_gear.hpp"

// Offline US prototype. No fifth index is ever passed to the four-seat ABI.
namespace ps2::fifth {
inline bool enabled(){
    static const bool test=os::env("RTA_FIFTH_PROTOTYPE")=="1" &&
        os::env("RTA_ROOM_PIPE").empty() && os::env("RTA_ROOM").empty();
    return test;
}
enum Key : unsigned { left=1,right=2,up=4,down=8,attack=16,regroup=32,pack=64,battle=128 };
struct Hero {
    bool active{},inventory{};
    float x{},y{},z{},direction{},hp=100,maxHp=100;
    unsigned damage=10,armor=0,attackFrame=0,hurt=0;
    std::uint64_t frame{};
};
inline Hero hero;
inline void combat();
inline std::atomic<unsigned> controls{};
inline std::atomic<bool> needPartyFloor{};
// Copy once per world on the render thread. Never read its live terrain while
// the graphics thread is unloading it.
inline std::mutex surfaceLock;
inline champions::HeightField surface;
inline unsigned revision=0;
inline void terrain(const champions::HeightField& data){
    if(!enabled() && !needPartyFloor.load())return;
    std::lock_guard lock(surfaceLock);
    surface=data;
    ++revision;
}
struct Pose {
    bool active{},moving{},attack{};
    float dx{},dy{},dz{},angle{};
    unsigned attackFrame{};
};
struct Walker {
    std::uint64_t last{},first{};
    unsigned donor{},world{},swing{},previous{};
    float x{},y{},z{},direction{};
    Pose pose{};
};
inline Pose update(std::uint64_t frame,unsigned p){
    if(!enabled() || !p || ld32(0x4d8af0+0x43d8)!=p)return {};
    static Walker w;
    std::lock_guard lock(surfaceLock);
    if(w.donor==p && w.last==frame && revision==w.world)return w.pose;
    auto read=[](unsigned addr){return std::bit_cast<float>(ld32(addr));};
    float x=read(p+16),y=read(p+20),z=read(p+24);
    if(!(std::abs(x)<1e6f && std::abs(y)<1e6f && std::abs(z)<1e6f))return {};
    float heading=ld16(p+56)*(6.28318530718f/65536.f);
    unsigned keys=controls.load();
    static const bool demo=os::env("RTA_FIFTH_SCRIPT")=="1";
    static const bool duel=os::env("RTA_FIFTH_SCRIPT")=="duel";
    if(demo && frame==23060)keys=battle;
    // Project the camera's horizontal axis onto the ground plane.
    float rx=read(0x44f1c0),ry=read(0x44f1c4);
    float norm=std::hypot(rx,ry);
    if(!std::isfinite(norm) || norm<.00001f)return {};
    rx/=norm;ry/=norm;
    bool recall=(keys&regroup) && !(w.previous&regroup);
    if(recall && hero.hp<=0){hero.hp=hero.maxHp;hero.hurt=90;}
    // One trip from the disposable US hub via the game's next-level field.
    static bool traveled=false;
    if(!traveled && (keys&battle) && !(w.previous&battle) && !ld8(0x41b6d0) &&
       os::env("RTA_READONLY")=="1" && ld8(0x41b6d1)=='u' && ld8(0x41b6d2)=='b'){
        constexpr char level[]="blood1";
        for(unsigned i=0;i<sizeof(level);++i)st8(0x41b6d0+i,level[i]);
        traveled=true;
    }
    bool reset=w.donor!=p || w.world!=revision || frame<w.last || frame-w.last>120 ||
        std::hypot(w.x-x,w.y-y)>350 || std::abs(w.z-z)>120 ||
        recall;
    if(reset){
        w={};w.first=frame;w.donor=p;w.world=revision;w.direction=heading;
        // The other three party members start below and left of P1.
        // Place P5 on the free side of the platform, away from Firiona.
        w.x=x-rx*172+ry*46;w.y=y-ry*172-rx*46;w.z=z;
        if(duel){w.x=x-105;w.y=y;w.direction=0;}
        if(!surface.patches.empty() && !duel){
            // A camera-relative offset can land outside the playable floor
            // after travel. Search back toward the party, then around it.
            auto place=[&](float dx,float dy){
                auto floor=surface.floorAt(x+dx,y+dy,z,10);
                if(!floor || std::abs(*floor-z)>12)return false;
                w.x=x+dx;w.y=y+dy;w.z=float(*floor);return true;
            };
            if(!place(w.x-x,w.y-y)){
                w.x=x;w.y=y;
                for(int i=0;i<24;++i){
                    float a=i*.78539816f,r=96.f-32.f*(i/8);
                    if(place(r*std::cos(a),r*std::sin(a)))break;
                }
            }
        }
    }
    unsigned elapsed=unsigned(frame-w.first);
    if(demo)keys=elapsed==10 || elapsed==50?pack:elapsed==16?down:elapsed==22?attack:
        elapsed>=60 && elapsed<100?up:elapsed>=166 && elapsed<190?attack:0;
    if(duel)keys=elapsed<400?0:attack;
    if(hero.hp<=0)gear.open=false;
    gear.tick(frame,hero.hp>0?keys:0);
    hero.inventory=gear.open;
    hero.damage=gear.damage();
    hero.armor=gear.armor();
    unsigned input=keys;
    if(hero.inventory || hero.hp<=0){w.swing=0;keys=0;}
    if((keys&attack) && !w.swing)w.swing=24;
    float h=int(bool(keys&right))-int(bool(keys&left));
    float v=int(bool(keys&up))-int(bool(keys&down));
    float length=std::hypot(h,v);
    bool moving=false;
    if(length>0 && !w.swing){
        float vx=(rx*h-ry*v)/length,vy=(ry*h+rx*v)/length;
        w.direction=std::atan2(vy,vx);
        float nx=w.x+vx*2.6f,ny=w.y+vy*2.6f;
        auto floor=surface.floorAt(nx,ny,w.z,10);
        if(std::hypot(nx-x,ny-y)<310 && (surface.patches.empty() ||
            (floor && std::abs(*floor-w.z)<=12))){
            w.x=nx;w.y=ny;if(floor)w.z=float(*floor);
            moving=true;
        }
    }
    hero.active=true;hero.frame=frame;
    hero.x=w.x;hero.y=w.y;hero.z=w.z;hero.direction=w.direction;
    hero.attackFrame=w.swing?25-w.swing:0;
    if(hero.hurt)--hero.hurt;
    combat();
    w.pose={true,moving,w.swing!=0,w.x-x,w.y-y,w.z-z,w.direction-heading,w.swing?24-w.swing:0};
    if(demo && (elapsed==6 || elapsed==30 || elapsed==90))
        std::fprintf(stderr,"[fifth-gear] age=%u open=%d damage=%u armor=%u hp=%.1f\n",
            elapsed,hero.inventory,hero.damage,hero.armor,hero.hp);
    if(reset || (duel && elapsed%30==0) || (demo && (elapsed==90 || elapsed==176 || elapsed==240)))
        std::fprintf(stderr,"[fifth] frame=%llu age=%u pos=%.1f,%.1f,%.1f base=%.1f,%.1f,%.1f walk=%d attack=%d patches=%zu\n",
            (unsigned long long)frame,elapsed,w.x,w.y,w.z,x,y,z,moving,int(w.swing!=0),surface.patches.size());
    if(w.swing)--w.swing;
    w.last=frame;w.previous=input;
    return w.pose;
}
}
#include "ps2/rta_fifth_combat.hpp"
