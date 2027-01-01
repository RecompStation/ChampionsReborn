#pragma once
#include "animation.hpp"
#include "engine/scene.hpp"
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
// Champions grants one turntable to the accepted inventory request. A
// disconnected or stale seat must never borrow another party member's kit.
constexpr unsigned inventorySlot(unsigned members,unsigned ready,unsigned owner){
    if(members==1 && ready==1)return 0;
    return members<=4 && owner<members && (ready&(1u<<owner))?owner:4u;
}
// SELECT hair and beard TEX packets have upload addresses patched at
// runtime, including inside the packet at 308 or 1268. Sample only data
// shared by the archive and the resident texture, including palette bytes
// that distinguish beard colours with identical middle samples.
inline unsigned appearanceSample(const std::uint8_t* tex){
    unsigned hash=2166136261u;
    auto add=[&](unsigned first,unsigned end){
        for(unsigned i=first;i<end;++i)hash=(hash^tex[i])*16777619u;
    };
    add(224,288);
    add(512,768);
    add(1408,1616);
    return hash;
}
struct Lens {float x{},y{},scale{},bias{};};
struct Actor { Vec position; Id slot,model; std::uint64_t identity{}; };
struct Worn {Id signature,sample,width,height,slot;};
struct TerrainLights {
    struct Source { Vec position, rgb; float inverseRadiusSquared; };
    Source sources[4]{};
    unsigned count{};
};
struct GameSnapshot {
    TerrainLights terrainLights{};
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
// The game stores a linked free list, not a dense prefix of live slots.
// Validate a complete walk before using it. No guest memory access here.
struct PoolOccupancy {
    std::array<bool,512> vacant{};
    unsigned limit{};
    template<class Next>
    bool read(unsigned base,unsigned stride,unsigned firstFree,Next next){
        if(!base || !stride)return false;
        PoolOccupancy result;
        for(auto p=firstFree;p;p=next(p)){
            unsigned delta=p-base,index=delta/stride;
            if(p<base || delta%stride || index>=512 || result.vacant[index])return false;
            result.vacant[index]=true;
        }
        result.limit=512;
        while(result.limit && result.vacant[result.limit-1])--result.limit;
        *this=result;
        return true;
    }
};
struct RenderEntity {
    bool transient()const{return kind==EntityKind::projectile || kind==EntityKind::destructible;}
    EntityKind kind{};
    bool rigidScenery{},portraitIdle{},placed{};
    bool sampleCrystal{},pedestal{};
    Vec lightOrigin{};
    Vec statusLight{};
    engine::render::Matrix placement{};
    engine::render::PreviewLight previewLight{};
    engine::render::Socket socket{};
    unsigned gripSlot=~0u;
    std::uint64_t gripAsset{};
    unsigned parent=~0u;
    Vec origin{};
    std::uint64_t owner{};
};
struct ModelFrame {
    RenderEntity entity[256]{};
    engine::render::Matrix sceneryCamera{};
    std::vector<std::uint64_t> liveIdentities;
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
                item.previewLight=entity[item.parent].previewLight;
                item.sampleCrystal=entity[item.parent].sampleCrystal;
                item.lightOrigin=entity[item.parent].lightOrigin;
                item.statusLight=entity[item.parent].statusLight;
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
    static void portrait(float (&m)[16],float width,float height){
        std::fill_n(m,16,0.f);
        m[0]=width/82.f;
        m[6]=-std::ldexp(255.f,46);
        m[7]=.001f; // Forward basis for normal projection.
        m[9]=-height/51.f;
        m[12]=width*.5f;
        m[13]=height*.67f;
        m[14]=std::ldexp(32768.f,46);
        m[15]=1.f;
    }
    struct Part {
        std::uint64_t variant;
        unsigned pose,bytes;
        std::uint8_t prefix[64];
        unsigned tailOffset{},tailSignature{},artModel{},artTexture{},castSeat{};
        // Include the first strip's skin weights, beyond the position prefix.
        static constexpr unsigned appearanceBytes=1024;
        unsigned appearanceMesh{};
    };
    unsigned poses{},joints{},parts{},rejected{};
    std::uint64_t identity[256]{};
    animation::Foot feet[8]{};
    unsigned footCount{};
    Pose pose[256];
    // Five selection actors can overlap while the animated backdrop is live.
    // Reserve their palettes separately from the normal scene budget.
    static constexpr unsigned worldJoints=1024,previewSlots=5;
    Joint joint[worldJoints+previewSlots*64];
    unsigned previewJoints{};
    bool fits(unsigned count,bool preview=false)const{
        if(count>64 || previewJoints>joints || joints>std::size(joint))return false;
        return count<=std::size(joint)-joints &&
            (preview ? previewJoints+count<=previewSlots*64 : joints-previewJoints+count<=worldJoints);
    }
    bool validPalette(const Pose& p)const{
        return joints<=std::size(joint) && p.count<=64 && p.first<=joints && p.count<=joints-p.first;
    }
    Part part[256];
};
}
