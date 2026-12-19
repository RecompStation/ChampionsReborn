#pragma once
#include "animation.hpp"
namespace champions {
inline bool visibleInView(const Bounds& box,const float (&view)[16],unsigned width,unsigned height){
    if(!box.lo.finite() || !box.hi.finite())return false;
    unsigned common=31;
    for(unsigned j=0;j<8;j++){
        auto v=box.corner(j);
        auto project=[&](unsigned axis){
            return view[axis]*v.x+view[axis+4]*v.y+view[axis+8]*v.z+view[axis+12];
        };
        float w=project(3),x=project(0),y=project(1);
        common&=(x<-float(width)*w?1:0)|(x>width*w?2:0)|(y<-float(height)*w?4:0)|(y>height*w?8:0)|(w<=0?16:0);
        if(!common)return true;
    }
    return false;
}
struct Lens {float x{},y{},scale{},bias{};};
struct Actor { Vec position; Id slot,model; std::uint64_t identity{}; };
struct Worn {Id signature,sample,width,height,slot;};
struct GameSnapshot {
    std::uint64_t interfaceId{};
    PlayerStatus status[4]{};
    unsigned viewWidth{},viewHeight{};
    Worn worn[64]{};
    unsigned wornCount{};
    Transform camera;
    Lens lens;
    Actor actors[260+128];
    std::uint64_t area{};
    Id records{},table{};
    Id count{};
    bool view{},nativeCamera{};
};
enum class EntityKind : std::uint8_t {
    scenery, player, actor, preview, equipment, prop, sky, npc, enemy, projectile,
    pickup, destructible, light, effect, camera
};
struct RenderEntity {
    EntityKind kind{};
    unsigned parent=~0u;
    Vec origin{};
    std::uint64_t owner{};
};
struct ModelFrame {
    RenderEntity entity[256]{};
    void classify(unsigned first,EntityKind kind,unsigned parent=~0u){
        for(unsigned i=first;i<poses;i++){
            entity[i].kind=kind;
            entity[i].parent=parent;
        }
    }
    // Poses and attachments have separate lifetimes. Rigid children
    // inherit a stable owner even if visibility changes their pose index.
    void link(){
        for(unsigned i=0;i<poses;i++){
            auto& item=entity[i];
            if(item.parent<i){
                item.owner=identity[item.parent];
                item.origin=entity[item.parent].origin;
            }
        }
    }
    std::uint64_t owner(unsigned i)const{
        if(i>=poses)return 0;
        return identity[i]?identity[i]:entity[i].owner;
    }
    struct Joint {std::int16_t m[12];};
    struct Pose {float base[16];unsigned first,count;};
    // Compose the simulation's local-to-world basis with the gameplay
    // camera before any draw preparation, including the shadow pass.
    static void project(Pose& out,const float (&local)[12],const float (&camera)[16]){
        for(unsigned i=0;i<4;i++)for(unsigned j=0;j<4;j++){
            float value=local[i*3]*camera[j]+local[i*3+1]*camera[j+4]+local[i*3+2]*camera[j+8];
            out.base[i*4+j]=i==3?value+camera[j+12]:value;
        }
    }
    // Weak perspective in character space. Keep the item panel independent of
    // world position, level camera, depth range and the current field.
    static void portrait(Pose& pose,float width,float height){
        auto& m=pose.base;
        std::fill_n(m,16,0.f);
        m[0]=width/144.f;
        m[6]=-std::ldexp(255.f,46);
        m[7]=.001f; // Forward basis for normal projection.
        m[9]=-height/55.f;
        m[12]=width*.5f;
        m[13]=height*.61f;
        m[14]=std::ldexp(32768.f,46);
        m[15]=1.f;
    }
    struct Part {std::uint64_t variant;unsigned pose,bytes;std::uint8_t prefix[64];};
    unsigned poses{},joints{},parts{},rejected{};
    std::uint64_t identity[256]{};
    animation::Foot feet[8]{};
    unsigned footCount{};
    Pose pose[256];
    Joint joint[1024];
    Part part[256];
};
}
