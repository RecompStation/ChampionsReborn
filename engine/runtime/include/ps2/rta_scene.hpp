#pragma once
#include "ps2/os.hpp"
#include "ps2/rta_campaign.hpp"
#include "ps2/rta_speech.hpp"
#include "ps2/disc.hpp"
#include "ps2/rta_archive.hpp"
#include "ps2/rta_drop.hpp"
#include "champions/content.hpp"
#include "ps2/cpu.hpp"
#include "ps2/memory.hpp"
#include "ps2/system.hpp"
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <locale>
#include <map>
#include <unordered_set>
#include "ps2/rta_bridge.hpp"
#include "ps2/rta_mesh.hpp"
#include "ps2/rta_ui.hpp"
#include "ps2/rta_tracks.hpp"
#include "ps2/rta_motion_reads.hpp"
#include "ps2/rta_skill_trails.hpp"
#include "ps2/rta_pack_art.hpp"
#include "ps2/rta_skills.hpp"
#include "ps2/rta_items.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_fifth_hero.hpp"
#include "ps2/rta_fifth.hpp"
#include "ps2/rta_fifth_ui.hpp"
#include "ps2/rta_achievements.hpp"

// Scene inputs and the optional native queue handoff run on the EE thread.
// The GS consumes queued work independently and joins by vblank number on disk.
namespace ps2::scene {
// Read only the query copy on the caller's stack, before the epilogue.
// Retain exact float bits so a disc test can replay boundary coordinates.
inline void traceSupport(unsigned stack,unsigned radiusSquared,unsigned result){
    static const bool trace=os::env("RTA_HEIGHT_TRACE")=="1";
    if(trace)std::fprintf(stderr,"[floor-reference] %08x %08x %08x %08x %08x\n",
        ld32(stack),ld32(stack+4),ld32(stack+8),radiusSquared,result);
}
inline void traceHeight(unsigned stack,unsigned result){
    static const bool trace=os::env("RTA_HEIGHT_TRACE")=="1";
    if(trace)std::fprintf(stderr,"[height-reference] %08x %08x %08x\n",ld32(stack),ld32(stack+4),result);
}
inline const unsigned target=[]{
    auto s=os::env("RTA_SCENE_FRAME");
    unsigned n=0;
    auto end=s.data()+s.size();
    auto result=std::from_chars(s.data(),end,n);
    return result.ec==std::errc{} && result.ptr==end && !os::env("RTA_SCENE_DIR").empty()?n:0u;
}();
inline auto output(const char *suffix){
    return os::path(os::env("RTA_SCENE_DIR"))/("scene-"+std::to_string(target)+suffix);
}
inline bool valid(unsigned p,unsigned bytes){
    if(p>=campaign::cthuluResources && p<campaign::cthuluResources+0x600 && campaign::cthuluInstalled && campaign::kelethin.selected.load())
        return !(p&3) && bytes<=campaign::cthuluResources+0x600-p;
    if(p>=campaign::orcResources && p<(campaign::orcVtable+0x200) && campaign::orcInstalled && campaign::kelethin.selected.load())
        return !(p&3) && bytes<=(campaign::orcVtable+0x200)-p;
    return p>=0x100000 && !(p&3) && p<=0x2000000-bytes;
}
template<size_t N> struct Vector {
    std::array<float,N> data{};
    bool present=false;
    void read(unsigned p){
        if(!valid(p,N*4))return;
        for(unsigned i=0;i<N;++i)data[i]=std::bit_cast<float>(ld32(p+4*i));
        present=true;
    }
    void write(std::ostream &out) const {
        if(!present){out<<"null";return;}
        for(float x:data)if(!std::isfinite(x)){out<<"null";return;}
        out<<'[';
        for(unsigned i=0;i<N;++i)out<<(i?",":"")<<data[i];
        out<<']';
    }
};
struct Object {
    unsigned address=0,model=0;
    Vector<3> position;
    void observe(unsigned p){
        address=p;
        position.read(p+16);
    }
};
// Transient EE addresses identify instances only within this capture.
struct Binding {
    unsigned caller,packet,texture,width,height,mesh,signature,slot,textureSample;
};
inline unsigned signature(unsigned p,unsigned length=40){
    unsigned hash=2166136261u;
    for(unsigned i=0;i<length;++i)hash=(hash^ld8(p+i))*16777619u;
    return hash;
}
struct Scene {
    std::array<Binding,2048> bindings{};
    unsigned count=0;
    Vector<12> camera;
    Vector<4> projection;
    unsigned viewFrame=0,projectionFrame=0;
    std::array<Object,4> players{};
    std::array<Object,256> enemies{};
    void save(unsigned records,const char* edition){
        std::ofstream out(output(".json"));
        out.imbue(std::locale::classic());
        out.precision(9);
        out<<R"({"schema":1,"edition":")"<<edition<<R"(","frame":)"<<target
           <<R"(,"viewFrame":)"<<viewFrame<<R"(,"camera":)";
        camera.write(out);
        out<<R"(,"projectionFrame":)"<<projectionFrame<<R"(,"projection":)";
        projection.write(out);
        out<<R"(,"objects":[)";
        bool first=true;
        auto emit=[&](const char *kind,unsigned slot,const Object &o){
            if(!o.address)return;
            if(!first)out<<',';
            first=false;
            out<<R"({"kind":")"<<kind<<R"(","slot":)"<<slot<<R"(,"address":)"<<o.address
               <<R"(,"model":)"<<o.model<<R"(,"position":)";
            o.position.write(out);
            out<<'}';
        };
        for(unsigned i=0;i<4;++i){
            unsigned record=records+i*0x4c30,p=ld32(record+0x43d8);
            if(valid(p,972) && ld32(p+968)==i){
                players[i].observe(p);
                players[i].model=ld32(record+0x54);
                emit("player",i,players[i]);
            }
        }
        for(unsigned i=0;i<256;++i)emit("enemy",i,enemies[i]);
        out<<R"(],"bindings":[)";
        for(unsigned i=0;i<count;++i){
            auto &b=bindings[i];
            if(i)out<<',';
            out<<R"({"caller":)"<<b.caller<<R"(,"packet":)"<<b.packet
               <<R"(,"texture":)"<<b.texture<<R"(,"width":)"<<b.width
               <<R"(,"height":)"<<b.height<<R"(,"mesh":)"<<b.mesh
               <<R"(,"textureSample":)"<<b.textureSample<<R"(,"signature":)"<<b.signature<<R"(,"player":)";
            if(b.slot<4)out<<b.slot;
            else out<<"null";
            out<<'}';
        }
        out<<"]}\n";
        out.close();
        if(!out)std::fprintf(stderr,"[scene] cannot write scene metadata\n");
    }
};
inline Scene scene;
// EE-only registry. Placed loot may sleep between updates. Revalidate
// the descriptor on each snapshot and retire the object on destruction.
struct Pickup {
    unsigned object{},table{},base{},model{};
    std::uint64_t identity{},seen{};
    static unsigned type(unsigned p,unsigned vtable,unsigned items){
        if(!valid(p,580) || ld32(p+72)!=vtable)return champions::none;
        unsigned offset=ld32(p+328)-items;
        return offset<607*64 && !(offset&63)?offset/64:champions::none;
    }
};
inline Pickup pickups[128]{};
// The direct scene enumerates simulation pools. Preserve observation for
// the optional diagnostic export and the hybrid comparison path only.
inline bool simulationOnly(){return !target && mesh::terrainPass=="native-only";}
inline void forgetPickup(unsigned p){
    if(!simulationOnly() && p)for(auto& item:pickups)if(item.object==p)item={};
}
inline void observePickup(unsigned p,unsigned table,unsigned base){
    if(simulationOnly() || (!bridge::enabled() && !target))return;
    unsigned model=Pickup::type(p,table,base);
    if(model==champions::none){forgetPickup(p);return;}
    Pickup* empty=nullptr;
    for(auto& item:pickups){
        if(item.object==p){
            if(item.model==model && item.table==table){item.seen=frame_count();return;}
            empty=&item;break;
        }
        if(!item.object && !empty)empty=&item;
    }
    static std::uint64_t serial=1ull<<32;
    if(empty)*empty={p,table,base,model,++serial,frame_count()};
}

inline bridge::Worn worn[64]{};
inline unsigned wornCount=0;
inline bridge::Models models{};
inline unsigned firstJoint{},jointCount{},currentPose{};
inline void identifyTail(bridge::Models::Part& part,unsigned start,unsigned bytes){
    if((part.variant>>32) && !unsigned(part.variant)){
        for(unsigned off=(bytes-64)&~15u;off && bytes-off<=2048;off-=16){
            unsigned n=ld8(start+off);
            if(n>=3 && n<=41 && ld32(start+off)==(0x04000000u|n) &&
               ld32(start+off+4)==(0x69008000u|(n<<16))){
                part.tailOffset=off;
                part.tailSignature=champions::content::check(g_ram+start+off,64);
                break;
            }
        }
    }
}
inline unsigned appearanceMesh(unsigned start,unsigned bytes,bool appearance){
    return appearance?champions::content::check(g_ram+start,std::min(bytes,bridge::Models::Part::appearanceBytes)):0;
}
// Relocated model offsets describe ISO mesh sections in LOD-major order.
inline void selectParts(unsigned model,std::uint64_t visible,unsigned pose,std::uint64_t variant=0,bool appearance=false){
    if(!pose || !valid(model,40))return;
    unsigned n=ld8(model+18),levels=ld8(model+38);
    if(!n || n>64 || !levels || levels>127)return;
    // Use the full-detail ISO mesh. The mask identifies equipped body sections.
    unsigned row=model+40;
    if(!valid(row,4*(n+1)))return;
    unsigned start=ld32(row);
    for(unsigned i=0;i<=n;i++){
        if(i<n && (visible&(1ull<<i)))continue;
        unsigned end=ld32(row+4*i),bytes=end-start;
        if(bytes && bytes<=(1u<<20) && bytes>=64 && valid(start,bytes)){
            if(models.parts>=256){++models.rejected;return;}
            auto& part=models.part[models.parts++];
            part.variant=variant;part.pose=pose-1;part.bytes=bytes;
            std::memcpy(part.prefix,g_ram+start,64);
            part.appearanceMesh=appearanceMesh(start,bytes,appearance);
            // Character variants can share an identical first strip and
            // texture but have different strip boundaries near the crown.
            part.artModel=part.artTexture=part.castSeat=0;part.tailOffset=part.tailSignature=0;
            identifyTail(part,start,bytes);
        }
        if(i<n)start=ld32(row+4*(i+1));
    }
}
inline bool directModels(){
    return mesh::terrainPass=="native-only" && bridge::enabled() && (visual::flags()&visual::renderer);
}
// Sample the action's clock directly. Rendering must not advance the
// simulation or run gameplay events when a second pass needs the pose.
inline unsigned sampled{},unsupported{};
using PreviewInput=engine::render::Preview<champions::Transform>;
inline bool storePalette(std::span<const champions::Transform> palette){
    if(palette.empty() || palette.size()>64 || models.joints>std::size(models.joint)-palette.size())return false;
    for(unsigned i=0;i<palette.size();i++){
        auto& t=palette[i];
        if(!t.rigid())return false;
        auto& m=models.joint[models.joints+i].m;
        float values[]={t.x.x,t.y.x,t.z.x,t.origin.x,t.x.y,t.y.y,t.z.y,t.origin.y,t.x.z,t.y.z,t.z.z,t.origin.z};
        for(unsigned k=0;k<12;k++){
            float v=values[k]*(k%4==3?64.f:4096.f);
            if(!(v>=-32768 && v<=32767))return false;
            m[k]=std::int16_t(std::round(v));
        }
    }
    return true;
}
struct MotionClip {
    unsigned address{};
    champions::animation::Rig rig;
    std::vector<std::uint8_t> source;
    std::uint64_t waiting{};
};
inline MotionClip motionClips[32];
inline MotionReads motionReads;
struct RaceStage {
    unsigned actor{},model{};
    std::uint64_t frame{};
    float xyz[3]{};
    bool picker{};
    unsigned job=~0u,gesture{};
    static constexpr unsigned introFlags=0x0e;
    std::uint64_t gestureStart{};
    // Out-of-view actors enqueue the voiced intro but never advance
    // its fade or clock. Only drive this parked, non-looping layer.
    void intro(unsigned clip,float& clock,float& fade){
        const auto now=frame_count();
        if(gesture!=clip || now<gestureStart){gesture=clip;gestureStart=now;}
        float elapsed=float(now-gestureStart)*(g_options.pal?1.2f:1.f);
        float duration=float(ld32(clip+4));
        clock=std::min(elapsed,duration);
        fade=std::clamp(std::min(elapsed,duration-elapsed)/12.f,0.f,1.f);
    }
    // Some carousel actors stop ticking outside their original camera stop.
    // Preserve live gestures, but continue a parked idle on the preview clock.
    std::uint64_t changed{};
    bool pending{};
    bool waiting()const{return pending && frame_count()-changed<(g_options.pal?50u:60u);}
    unsigned sampledActor{},sampledClip{};
    std::uint64_t tick{},epoch{};
    float source{},phase{};
    float sample(unsigned clip,float clock,unsigned frames){
        const auto now=frame_count();
        const double rate=g_options.pal?.6:.5;
        const bool same=actor==sampledActor && clip==sampledClip && restoreSerial==epoch &&
                        now>=tick && now-tick<=1;
        if(picker)phase=float(std::fmod(double(now)*rate,frames));
        else if(same && clock==source)
            phase=float(std::fmod(double(phase)+(now-tick)*rate,frames));
        else phase=clock;
        sampledActor=actor;sampledClip=clip;tick=now;epoch=restoreSerial;source=clock;
        return phase;
    }
    bool live()const{return actor && frame_count()-frame<=1;}
    bool active(unsigned p)const{return p==actor && live();}
};
inline RaceStage raceStage;
// The disc restores its default template before the return flight clears the stage.
inline std::uint64_t raceExitFrame{};
inline const champions::animation::Rig* roomRig(unsigned,unsigned,unsigned);
inline unsigned creationIdle(PreviewInput& view,unsigned skeleton);
inline unsigned actionPose(unsigned skeleton,const float* root=nullptr,unsigned slot=4,unsigned race=~0u,unsigned job=~0u,PreviewInput* preview=nullptr,unsigned npc=0,sandbox_motion::Bytes parked={}){
    if(!valid(skeleton,40))return 0;
    unsigned layers=ld8(skeleton+4);
    if(!layers || layers>16 || !valid(skeleton,8+layers*32))return 0;
    using Rig=champions::animation::Rig;
    // A clip address can be recycled on travel, costume changes and
    // state loads. Validate all bytes consumed by the decoder on reuse.
    auto& clips=motionClips;
    static unsigned next{};
    const Rig* base=nullptr;
    Rig::Local state[64],local[64];
    auto number=[](unsigned p){return std::bit_cast<float>(ld32(p));};
    for(unsigned i=0;i<layers;i++){
        unsigned layer=skeleton+8+32*i,clip=ld32(layer);
        float clock=number(layer+24);
        if(i && clock<0)continue;
        auto generated=valid(clip,80)?sandbox_motion::Bytes{}:
            sandbox_motion::nativeClip({g_ram,0x2000000},slot,race,job,clip,parked);
        if((generated.empty() && !valid(clip,80)) || !std::isfinite(clock))return 0;
        auto flags=ld16(layer+28);
        float weight=1;
        if(i){
            float a=number(layer+8),b=number(layer+16);
            if(!std::isfinite(a) || !std::isfinite(b))return 0;
            if(preview && raceStage.active(skeleton-276) && !raceStage.picker &&
               flags==RaceStage::introFlags && clock==0 && a==0 && valid(clip,80))
                raceStage.intro(clip,clock,a);
            weight=std::clamp(std::min(a,b),0.f,1.f);
            if(weight<.001f)continue;
            if(flags&256)weight=weight*weight*(3-2*weight);
        }
        const Rig* action=nullptr;
        // Generated tracks are immutable and already use relative offsets.
        // Never walk beyond a writable header into the next clip's events.
        if(!generated.empty()){
            static std::unordered_map<const std::uint8_t*,Rig> decoded;
            auto it=decoded.find(generated.data());
            if(it==decoded.end()){
                Rig r;
                if(!r.load(generated))return 0;
                it=decoded.emplace(generated.data(),std::move(r)).first;
                if(os::env("RTA_ENGINE_STATS")=="1")
                    std::fprintf(stderr,"[retarget] model=%u job=%u bones=%zu bytes=%zu\n",
                                 race,job,it->second.bones.size(),generated.size());
            }
            action=&it->second;
        }
        if(!action)for(auto& entry:clips)if(entry.address==clip &&
            !std::memcmp(g_ram+clip,entry.source.data(),entry.source.size())){
            action=&entry.rig;break;
        }
        if(!action){
            Rig decoded;
            namespace db=champions::content;
            db::Clip::Span data{g_ram+clip,std::min(0x2000000u-clip,262144u)};
            db::Clip source;
            db::Key waiting{};
            bool imported=false;
            if(visual::nativeStartup){
                if(source.identify(data,clip))imported=motionReads.resolve(source,decoded,waiting);
            }else{
                // Preserve the existing synchronous compatibility path.
                static MotionSource legacy;
                static const bool content=os::env("RTA_CONTENT")!="0";
                if(content && !legacy.attempted)legacy.dir=os::path(g_options.game_dir);
                if(content && legacy.open() && source.identify(data,clip)){
                    db::Blob blob;
                    for(unsigned i=0;i<256 && legacy.library.read(source.variant(i),blob);++i){
                        if(source.restore(blob,decoded)){imported=true;break;}
                    }
                }
            }
            if(imported){
                static bool logged=false;
                if(!logged && os::env("RTA_ENGINE_STATS")=="1"){
                    std::fprintf(stderr,"[content] sampled imported animation (%s)\n",
                                 visual::nativeStartup?"background":"compatibility");
                    logged=true;
                }
            }else if(!decoded.load(data,clip))return 0;
            if(base==&clips[next%32].rig)++next;
            auto& entry=clips[next++%32];
            entry.source.assign(g_ram+clip,g_ram+clip+decoded.encodedBytes);
            entry.address=clip;entry.waiting=waiting;
            entry.rig=std::move(decoded);
            action=&entry.rig;
        }
        // Confirm can add a gesture layer without waking the base loop.
        // Advance only the latter. The game's blend weights and gestures stay live.
        if(!i && preview && raceStage.active(skeleton-276) && action->frames)
            clock=raceStage.sample(clip,clock,action->frames);
        if(preview && raceStage.active(skeleton-276) && flags==RaceStage::introFlags &&
           clock>0 && frame_count()%30==0 && os::env("RTA_ENTITY_TRACE")=="1")
            std::fprintf(stderr,"[creation-intro] race=%u clock=%.2f weight=%.2f\n",raceStage.model,clock,weight);
        if(!base)base=action;
        if(action->bones.size()!=base->bones.size() || !action->sample(clock,local))return 0;
        Rig::blend(state,local,unsigned(action->bones.size()),ld64(clip+72),weight,!i,flags&2048);
    }
    if(!base || !models.fits(unsigned(base->bones.size()),preview!=nullptr))return 0;
    auto& rig=*base;
    // Use the speaker's authored motion only on its matching skeleton.
    // Keep the simulation root so a looping gesture cannot move the NPC.
    auto& speech=campaign::speech;
    if(npc && speech.speaker && campaign::kelethin.selected.load()){
        const auto& t=*speech.speaker;
        auto match=[&](unsigned offset,const char* key){
            return !std::strncmp(reinterpret_cast<const char*>(g_ram+npc+offset),key,32);
        };
        if(match(1076,t.name) && match(968,t.archive) &&
           std::equal(rig.bones.begin(),rig.bones.end(),t.rig.bones.begin(),t.rig.bones.end(),
                      [](auto& a,auto& b){return a.parent==b.parent;}) &&
           t.rig.sample(float(speech.ticks%t.rig.frames),local)){
            Rig::blend(state,local,unsigned(rig.bones.size()),1,std::min(1.f,speech.ticks/6.f),false,false);
            if(!speech.ticks)std::fprintf(stderr,"[campaign] talk %.32s\n",t.name);
        }
    }
    champions::Transform world[64];
    auto palette=preview?preview->palette:std::span<champions::Transform>(world);
    if(!rig.compose(state,palette))return 0;
    // Only the two known tail hierarchies. Clothing names also identify
    // rigid armor and never authorize secondary deformation.
    if(root && slot<4 && rig.bones.size()==64 && (race==10 || race==11) &&
       (visual::flags()&visual::animation)){
        static champions::animation::Sway tails[4];
        unsigned first=race==10?58:57;
        if(rig.bones[first].parent==1 && rig.bones.back().inverseBind.y<-12)
            tails[slot].apply(models.identity[models.poses],frame_count(),{root[9],root[10],root[11]},
                              {root[0],root[1],root[2]},g_options.pal?1.f/50:1.f/60,rig,palette,first);
    }
    if(!storePalette(std::span(palette).first(rig.bones.size())))return 0;
    if(root && models.footCount<=6 && rig.bones.size()>=12 && (visual::flags()&visual::animation)){
        unsigned stride=rig.bones[6].parent==5?5:4;
        auto chain=[&](unsigned j){
            if(rig.bones[j].parent!=1)return false;
            for(unsigned i=1;i<stride;i++)if(rig.bones[j+i].parent!=j+i-1)return false;
            return true;
        };
        if(chain(2) && chain(2+stride))for(unsigned j:{2u,2+stride}){
            auto& f=models.feet[models.footCount++];
            f.pose=models.poses;f.first=j;f.end=j+stride-1;
            auto axis=[&](unsigned k){return champions::Vec{root[k],root[k+1],root[k+2]};};
            f.model={axis(0),axis(3),axis(6),axis(9)};
            for(unsigned i=0;i<stride;i++)f.rest[i]=rig.bones[j+i].inverseBind*(-1);
        }
    }
    ++sampled;
    return unsigned(rig.bones.size());
}
// Inputs live for one frame. Never carry a slot or a pose over a load.
inline unsigned actorRoots[std::size(models.pose)]{};
inline bool characterRoot(unsigned p,float (&local)[12],bool staged=false){
    auto number=[&](unsigned offset){return std::bit_cast<float>(ld32(p+offset));};
    float heading=staged?0.f:ld16(p+56)*(6.28318530718f/65536.f);
    float scale=number(220),shift=number(224);
    if(!(scale>0 && scale<100 && std::abs(shift)<1000))return false;
    float x=std::cos(heading),y=std::sin(heading);
    float basis[]={-y*scale,x*scale,0,-x*scale,-y*scale,0,0,0,scale,
        number(16)+x*shift,number(20)+y*shift,number(60)};
    if(staged)std::copy_n(raceStage.xyz,3,basis+9);
    for(float value:basis)if(!std::isfinite(value))return false;
    std::copy_n(basis,12,local);
    return true;
}
// Both editions keep live characters and their streamed equipment in
// per-player simulation records. Previews use separate temporary actors.
struct Roster {
    unsigned records,gear,world,pane;
    static Roster from(unsigned matrix){
        switch(matrix){
            case 0x44f1c0:return {0x4d8af0,0x8659e8,0x44fdc8,0x4f4074};
            case 0x450ac0:return {0x4da3f0,0x8683e8,0x4516c8,0x4f5974};
            default:return {};
        }
    }
    unsigned player(unsigned slot)const{
        if(!records || slot>=4 || !valid(ld32(world),56))return 0;
        unsigned p=ld32(records+slot*0x4c30+0x43d8);
        if(!valid(p,1372) || ld32(p+968)!=slot || !valid(ld32(p+1348),40) ||
           !ld8(p+280))return 0;
        const auto record=records+slot*0x4c30;
        auto clip=ld32(p+284);
        if(!valid(clip,80) && sandbox_motion::nativeClip({g_ram,0x2000000},slot,
                ld32(record+84),ld32(record+80),clip).empty())return 0;
        return p;
    }
};
// The object allocator exposes start and high-water pointers, not a list
// of visible actors. A recycled slot must still own its simulation node.
struct ActorPool {
    unsigned start{},end{};
    champions::PoolOccupancy slots{};
    static ActorPool read(unsigned matrix){
        unsigned a=matrix==0x44f1c0?0x403a20:matrix==0x450ac0?0x405320:0;
        if(!a || ld32(a)!=1280 || ld32(a+4)!=512)return {};
        unsigned first=ld32(a+8),last=ld32(a+12);
        if(!valid(first,512*1280))return {};
        ActorPool pool{first,last};
        if(pool.slots.read(first,1280,last,[](unsigned p){return ld32(p);}))
            pool.end=first+pool.slots.limit*1280;
        else if(last-first>512*1280 || (last-first)%1280)return {};
        return pool;
    }
    static bool combatActor(unsigned p,unsigned archive){
        if(ld16(p+562) || archive==campaign::orcResources || archive==campaign::cthuluResources)return true;
        // CON uses action state zero for live, idle actors too. The caller
        // still validates pool ownership, the VIF archive and its mesh.
        if(!campaign::kelethin.selected.load())return false;
        float hp=std::bit_cast<float>(ld32(p+552)),maximum=std::bit_cast<float>(ld32(p+556));
        return hp>0 && maximum>0 && std::isfinite(hp) && std::isfinite(maximum);
    }
    unsigned model(unsigned p)const{
        if(p<start || p>=end || (p-start)%1280 || slots.vacant[(p-start)/1280])return 0;
        unsigned node=ld32(p+8);
        if(!valid(node,8) || ld32(node+4)!=p+8 || !valid(ld32(p+72),48) ||
           !ld8(p+280) || ld8(p+280)>16 || !valid(ld32(p+284),80))return 0;
        auto mesh=[](unsigned m){
            return valid(m,48) && ld8(m+18) && ld8(m+18)<=64 && ld8(m+38) &&
                valid(ld32(m+40),64) && ld32(m+40)>=m+40 && ld32(m+40)-m<1048576;
        };
        auto vif=[](unsigned name,unsigned length){
            if(!valid(name,length))return false;
            auto str=reinterpret_cast<const char*>(g_ram+name);
            auto end=static_cast<const char*>(std::memchr(str,0,length));
            return end && std::string_view(str,end-str).ends_with(".vif");
        };
        unsigned archive=ld32(p+36);
        if(valid(archive,16) && ActorPool::combatActor(p,archive) && vif(ld32(archive+8),80) && mesh(ld32(archive+12)))
            return ld32(archive+12);
        // Scripted characters store the archive names inline. Smaller
        // animated ambient actors have a resident mesh/texture pair.
        if(vif(p+1000,32) && mesh(ld32(p+1064)))return ld32(p+1064);
        if(ld32(p+968)==p+16 && valid(ld32(p+1048),768) && mesh(ld32(p+1044)))
            return ld32(p+1044);
        return 0;
    }
};
// Short-lived props share the small-object allocator. Class identity is
// edition-specific, but the simulation fields have the same layout.
// Unlisted script subclasses sometimes inherit a standard resident
// mesh/texture pair. Accept only a complete LOD table whose first section
// begins with a position stream, never arbitrary words in an object slot.
inline bool residentPair(unsigned m,unsigned tex,unsigned maxSections=32){
    if(!valid(m,48) || !valid(tex,32) || !ld16(tex) || !ld16(tex+2) ||
       ld16(tex)>1024 || ld16(tex+2)>1024 || !ld16(tex+6))return false;
    unsigned n=ld8(m+18),lod=ld8(m+38);
    if(!n || n>maxSections || !lod || lod>127 || !valid(m+40,4*(n+1)))return false;
    auto start=ld32(m+40);
    if(start<m+40+4*(n+1) || start-m>1048576 || !valid(start,64) ||
       ld8(start)<3 || ld8(start)>41 || ld32(start)!=(0x04000000u|ld8(start)) ||
       ld32(start+4)!=(0x69008000u|(unsigned(ld8(start))<<16)))return false;
    unsigned prev=start;
    for(unsigned i=1;i<=n;i++){
        auto end=ld32(m+40+4*i);
        if(end<prev || end-start>1048576 || !valid(start,end-start))return false;
        prev=end;
    }
    return prev-start>=64;
}
struct PropPool {
    // US 23E430 / EU 23F634. Scripted crates stay linked after breaking.
    // State 4 retires the intact model while the debris has its own slots.
    static bool broken(unsigned p,unsigned type){
        return type==0x513330 && ld32(p+316)==4;
    }
    static bool debris(unsigned p){
        if(!(ld16(p+320)&4))return false;
        constexpr char suffix[]="_explode.vif";
        auto name=reinterpret_cast<const char*>(g_ram+p+100);
        auto end=static_cast<const char*>(std::memchr(name,0,32));
        return end && end-name>=int(sizeof suffix) &&
               !std::memcmp(end+1-sizeof suffix,suffix,sizeof suffix) &&
               // The ammo cart has 47 sections. Both debris pools use a 64-bit mask.
               residentPair(ld32(p+76),ld32(p+80),64);
    }
    unsigned start{},end{},delta{};
    champions::PoolOccupancy slots{};
    static PropPool read(unsigned matrix){
        unsigned a=matrix==0x44f1c0?0x403a10:matrix==0x450ac0?0x405310:0;
        if(!a || ld32(a)!=384 || ld32(a+4)!=512)return {};
        unsigned first=ld32(a+8),last=ld32(a+12);
        if(!valid(first,512*384))return {};
        PropPool pool{first,last,matrix==0x44f1c0?0u:0x2240u};
        if(pool.slots.read(first,384,last,[](unsigned p){return ld32(p);}))
            pool.end=first+pool.slots.limit*384;
        else if(last-first>512*384 || (last-first)%384)return {};
        return pool;
    }
    struct Item {
        unsigned mesh;
        std::uint64_t mask;
        unsigned action;
        bool quarterTurn,physics,pickup{};
    };
    Item lookup(unsigned p)const{
        if(p<start || p>=end || (p-start)%384 || slots.vacant[(p-start)/384])return {};
        auto node=ld32(p+8);
        if(!valid(node,8) || ld32(node+4)!=p+8)return {};
        unsigned type=ld32(p+72)-delta;
        if(broken(p,type))return {};
        switch(type){
            case 0x511a88:{
                // Gold lives in a small prop slot. Its mesh and texture are
                // cached FX resources, independent of the inventory table.
                unsigned ref=delta?0x6e2bc0:0x6e01c0;
                unsigned epoch=ld32(delta?0x41d878:0x41bf78);
                unsigned mesh=ld32(ref+12),amount=ld32(p+128);
                if(!amount || ld32(ref)!=epoch || ld32(ref+16)!=epoch ||
                   !valid(mesh,300) || ld8(mesh+18)!=64 ||
                   !residentPair(mesh,ld32(ref+28),64))return {};
                // Both editions draw the first min(amount,62)+1 sections.
                auto mask=(1ull<<(std::min(amount,62u)+1))-1;
                return {mesh,mask,p+88,true,false,true};
            }
            // Read the same mask width as each disc draw routine. Scripted
            // scenery (US 23AA20 / EU 23BC28) can use all 64 sections.
            case 0x511728:return {ld32(p+76),ld64(p+352),0,true,false};
            case 0x511848:return {ld32(p+92),ld32(p+144),ld8(p+104)?p+100:0,true,false};
            case 0x5118d8:{
                // US 29288C / EU 293A04. Stock chests share their art via
                // the class resource table. Each instance owns its lid
                // animation and section mask, including after looting.
                unsigned resources=ld32(p+36);
                if(!valid(resources,24))return {};
                unsigned mesh=ld32(resources+12);
                if(!residentPair(mesh,ld32(resources+20)))return {};
                return {mesh,ld32(p+84),ld8(p+96)?p+92:0,true,false};
            }
            case 0x5117b8:return {ld32(p+88),~0u,0,true,false};
            case 0x50d178:return {ld32(p+260),~0u,0,false,false};
            case 0x512bc8:return {ld32(p+76),ld64(p+352),0,false,false};
            case 0x511968:
            case 0x5119f8:return {ld32(p+96),~0u,0,true,false};
            case 0x511cc8:
            case 0x511d58:return {ld32(p+76),ld64(p+232),0,true,bool(ld16(p+320)&1)};
            case 0x513468:return {ld32(p+144),ld64(p+200),ld8(p+156)?p+152:0,false,false};
            case 0x50dc78:return {ld32(p+272),ld64(p+120),ld32(p+128)?p+76:0,false,false};
            case 0x50dbe8:return {ld32(p+348),~0u,ld8(p+77)?p+216:0,false,false};
            default:
                if(residentPair(ld32(p+144),ld32(p+148),64) && ld8(p+156)<=16)
                    return {ld32(p+144),ld64(p+200),ld8(p+156)?p+152:0,false,false};
                return {};
        }
    }
};
// The animated ring object has the same action layout as a portal,
// but lives in a large slot alongside NPCs.
inline PropPool::Item largeProp(const ActorPool& pool,unsigned p,unsigned matrix){
    if(p<pool.start || p>=pool.end || (p-pool.start)%1280 || pool.slots.vacant[(p-pool.start)/1280])return {};
    auto link=ld32(p+8);
    if(!valid(link,8) || ld32(link+4)!=p+8)return {};
    auto table=ld32(p+72);
    bool us=matrix==0x44f1c0;
    // Scripted scenery shares the portal mesh, mask and animation layout.
    if(PropPool::broken(p,table-(us?0u:0x2240u)))return {};
    switch(table-(us?0u:0x2240u)){
    case 0x50e5a0:case 0x50e470:case 0x516038:
        return {ld32(p+448),~0u,0,false,false};
    case 0x512ad0:return {ld32(p+112),ld64(p+392),0,false,false};
    case 0x50f328:case 0x511b18:return {ld32(p+76),ld64(p+232),0,false,false};
    case 0x513330:case 0x5133c0:case 0x513468:case 0x5134f8:case 0x513588:
    case 0x5136d8:case 0x5138c8:case 0x513970:case 0x513a18:case 0x513ac0:
    case 0x513b68:case 0x513c10:case 0x513d60:
        return {ld32(p+144),ld64(p+200),ld8(p+156)?p+152:0,false,false};
    }
    if(table!=(us?0x511ba8u:0x513de8u) && table!=(us?0x511c38u:0x513e78u)){
        if(!pool.model(p) && residentPair(ld32(p+144),ld32(p+148),64) && ld8(p+156)<=16)
            return {ld32(p+144),ld64(p+200),ld8(p+156)?p+152:0,false,false};
        return {};
    }
    // While airborne, debris occupies a large physics slot. The game
    // transfers it to a small prop only once it settles.
    if(table==(us?0x511ba8u:0x513de8u) && PropPool::debris(p))
        return {ld32(p+76),ld64(p+232),0,true,true};
    if(Pickup::type(p,table,us?0x3f7650:0x3f8f50)==champions::none)return {};
    return {ld32(p+76),ld64(p+232),0,true,bool(ld16(p+320)&1),true};
}
// An airborne drop stores its physical basis in rows. Apply the mesh
// scale and local pivot without touching the simulation's cached transform.
inline void dropTransform(unsigned p,float (&local)[12]){
    auto scalar=[](unsigned a){return std::bit_cast<float>(ld32(a));};
    float scale=scalar(p+576);
    for(unsigned i=0;i<3;i++){
        local[9+i]=scalar(p+416+i*4);
        for(unsigned j=0;j<3;j++){
            local[3*j+i]=scalar(p+468+i*12+j*4)*scale;
            local[9+i]-=scalar(p+240+j*4)*local[3*j+i];
        }
    }
}
struct Dome {
    unsigned table{},count{};
    static Dome read(unsigned matrix){
        auto ptr=matrix==0x44f1c0?0x86af54:matrix==0x450ac0?0x86d954:0;
        if(!ptr)return {};
        unsigned p=ld32(ptr);
        if(!valid(p,4))return {};
        unsigned n=ld32(p);
        if(n>512 || !valid(p+4,n*12))return {};
        return {p+4,n};
    }
    unsigned model(unsigned i)const{
        unsigned entry=table+i*12,name=ld32(entry);
        // LMP names are packed strings, with no word alignment.
        if(name<0x100000 || name>0x2000000-64)return 0;
        auto s=reinterpret_cast<const char*>(g_ram+name);
        auto end=static_cast<const char*>(std::memchr(s,0,64));
        if(!end || !std::string_view(s,end-s).ends_with(".vif"))return 0;
        return ld32(entry+4);
    }
};
inline void skyDome(unsigned desc){
    if(!desc || !directModels() || !valid(ld32(desc),56))return;
    auto matrix=desc-0xc08;
    auto dome=Dome::read(matrix);
    if(!dome.count || models.poses>=std::size(models.pose))return;
    // Rotate with simulation time. A distant sky has no camera parallax.
    auto area=reinterpret_cast<const char*>(g_ram+desc+0x50);
    bool rotating=std::string_view(area,8).find("torment")!=std::string_view::npos;
    unsigned ticks=rotating?ld32(desc+4):0;
    float a=std::uint16_t(ticks*3)*(6.28318530718f/65536.f);
    float x=std::cos(a),y=std::sin(a);
    float local[]={x,y,0,-y,x,0,0,0,1,0,0,0},view[16]{};
    std::memcpy(local+9,g_ram+matrix-0x188,3*sizeof(float));
    for(float v:local)if(!std::isfinite(v))return;
    std::memcpy(view,g_ram+matrix,sizeof view);
    for(float v:view)if(!std::isfinite(v))return;
    auto& pose=models.pose[models.poses];
    bridge::Models::project(pose,local,view);
    pose.first=pose.count=0;
    ++models.poses;
    for(unsigned i=0;i<dome.count;i++)if(auto mesh=dome.model(i))selectParts(mesh,~0u,models.poses);
}
inline champions::EntitySet entities;
inline const bool lifecycleTrace=os::env("RTA_LIFECYCLE")=="1";
struct ActorHistory {
    unsigned model{};
    std::uint64_t id{};
    bool released{},allocated{};
};
inline ActorHistory history[512]{};
inline unsigned poolSlot(unsigned p){
    unsigned a=g_options.pal?0x405320:0x403a20;
    if(ld32(a)!=1280 || ld32(a+4)!=512)return 512;
    unsigned base=ld32(a+8),offset=p-base;
    return valid(base,512*1280) && !(offset%1280)?std::min(offset/1280,512u):512u;
}
inline void poolChange(unsigned p,bool allocated){
    if(mesh::terrainPass!="native-only" || !valid(p,4))return;
    // Boundary notifications are idempotent. Invalidate even if the new
    // occupant uses the same model before the next scene sample.
    auto old=entities.invalidate(p);
    entities.invalidate((1ull<<32)|p);
    if(!lifecycleTrace)return;
    auto slot=poolSlot(p);
    if(slot>=512){
        auto desc=g_options.pal?0x405310u:0x403a10u;
        unsigned start=ld32(desc+8),offset=p-start;
        if(ld32(desc)==384 && valid(start,512*384) && offset<512*384 && !(offset%384))
            std::fprintf(stderr,"[prop-life] frame=%llu slot=%u event=%s retired=%llu\n",
                (unsigned long long)frame_count(),offset/384,allocated?"allocate":"release",(unsigned long long)old);
        return;
    }
    auto& h=history[slot];
    if(allocated)h.allocated=true;
    else {h.released=true;h.allocated=false;}
    std::fprintf(stderr,"[pool-life] frame=%llu slot=%u event=%s retired=%llu\n",
        (unsigned long long)frame_count(),slot,allocated?"allocate":"release",(unsigned long long)old);
}
inline std::uint64_t actorIdentity(unsigned p,unsigned model){
    auto id=entities.observe(p,model);
    if(lifecycleTrace){
        unsigned slot=poolSlot(p);
        if(slot<512){
            auto& h=history[slot];
            if(h.id!=id || h.allocated || h.released || frame_count()%100==0)
                std::fprintf(stderr,"[actor-life] frame=%llu slot=%u id=%llu prior=%llu sameModel=%u released=%u allocated=%u\n",
                    (unsigned long long)frame_count(),slot,(unsigned long long)id,(unsigned long long)h.id,
                    unsigned(h.model==model),unsigned(h.released),unsigned(h.allocated));
            h={model,id};
        }
    }
    return id;
}
enum class Presentation { world,inventory,selection };
inline unsigned idlePortrait(PreviewInput& preview,unsigned slot,unsigned race,unsigned skeleton){
    if(slot>=4 || race>=12 || !valid(skeleton,12))return 0;
    static champions::animation::Rig rigs[12];
    static engine::render::PreviewClock clocks[4];
    auto& rig=rigs[race];
    if(!rig.frames){
        for(auto& src:sandbox_motion::portraits)if(src.model==race){
            if(!rig.load({reinterpret_cast<const std::uint8_t*>(src.data),src.size}))return 0;
            break;
        }
    }
    // During equipment swaps the active skeleton may still be changing.
    auto clip=ld32(skeleton+8);
    // Roster::player already checked this address, including private stance banks.
    if(!rig.frames || clip>0x2000000-4 || ld32(clip)!=rig.bones.size())return 0;
    float time=clocks[slot].sample(race,frame_count(),g_options.pal?.6f:.5f,rig.frames);
    if(!models.fits(unsigned(rig.bones.size()),true) || !preview.sample(rig,time) || !storePalette(preview.palette.first(rig.bones.size())))return 0;
    if(frame_count()%100==0 && os::env("RTA_ENGINE_STATS")=="1")
        std::fprintf(stderr,"[portrait] model=%u idle=%.2f joints=%zu slot=%u\n",race,time,rig.bones.size(),slot);
    return unsigned(rig.bones.size());
}
inline champions::Vec statusLight(unsigned p){
    // Actor draw (US 10b2dc): signed ambient offsets, then cold, then
    // poison. The simulation owns the decay and the disease fly sprites.
    auto strength=[](float seconds){
        return seconds>0 && std::isfinite(seconds)?float(int(100*std::min(1.f,seconds))):0.f;
    };
    auto value=[](unsigned a){return std::bit_cast<float>(ld32(a));};
    if(float n=strength(value(p+844)))return {-n,std::floor(n*.5f),-n};
    if(float n=strength(value(p+836)))return {-n,-n,n};
    auto channel=[](unsigned addr){return float(std::int16_t(ld16(addr)));};
    champions::Vec light{channel(p+152),channel(p+154),channel(p+156)};
    if(light.x || light.y || light.z)return light;
    // Extended skills store ticks separately. Never initialise a timer
    // from the renderer or inherit a previous occupant's status.
    if(ld32(skills::marker)==skills::magic && (ld32(p+12)&41)==32 && value(p+552)>0){
        unsigned base=skills::effects+ld8(p+560)*160;
        if(ld32(base)==p && ld32(base+4)==ld32(p+948) && ld32(base+8)==ld32(p+952) && ld32(base+12)==ld32(p+72)){
            auto amount=[&](unsigned k){return strength(ld32(base+16+k*28)/60.f);};
            if(float n=amount(4))return {-n,std::floor(n*.5f),-n};
            if(float n=amount(1))return {-n,-n,n};
            if(float n=amount(2)*.5f)return {-n,-n,n};
            if(float n=amount(3))return {n,0,-n};
        }
    }
    return light;
}
inline void selectCharacter(unsigned p,unsigned model,const float (&local)[12],const float (&camera)[16],std::uint64_t mask,unsigned texture=0,unsigned slot=4,unsigned race=~0u,unsigned job=~0u,Presentation mode=Presentation::world){
    auto& pose=models.pose[models.poses];
    if(mode!=Presentation::inventory){
        bridge::Models::project(pose,local,camera);
        for(float v:pose.base)if(!std::isfinite(v))return;
    }
    pose.first=models.joints;
    models.identity[models.poses]=actorIdentity(p,model);
    models.entity[models.poses].origin={local[9],local[10],local[11]};
    if(mode==Presentation::world){
        if(slot<4 || ActorPool::combatActor(p,ld32(p+36)) || ld32(p+1064)==model)
            models.entity[models.poses].statusLight=statusLight(p);
        pose.count=actionPose(p+276,slot<4?local:nullptr,slot,race,job,nullptr,
                              slot==4 && ld32(p+1064)==model?p:0);
    }else{
        // Selection actors supply their own scripted entrance and camera.
        // Inventory uses an isolated idle clock and a character-space view.
        champions::Transform bones[64];
        PreviewInput view{};
        view.palette=bones;
        view.light={{.83f,.80f,.78f},{.52f,.51f,.48f},{-.32f,-.48f,-.81f},true};
        if(mode==Presentation::inventory){
            bridge::Models::portrait(view.camera,bridge::pending.viewWidth,bridge::pending.viewHeight);
            pose.count=idlePortrait(view,slot,race,p+276);
            models.entity[models.poses].portraitIdle=pose.count!=0;
        }else{
            pose.count=raceStage.active(p)?creationIdle(view,p+276):0;
            std::copy_n(pose.base,16,view.camera);
        }
        std::copy_n(view.camera,16,pose.base);
        if(!pose.count)pose.count=actionPose(p+276,nullptr,slot,race,job,&view);
        models.previewJoints+=pose.count;
        models.entity[models.poses].previewLight=view.light;
    }
    if(!pose.count)++unsupported;
    models.joints+=pose.count;
    currentPose=++models.poses;
    // SELECT shares one VIF extent between multiple skin textures.
    auto variant=valid(texture,768)?std::uint64_t(signature(texture+512,256))<<32:0;
    selectParts(model,mask,currentPose,variant);
}
// Placed objects have a separate placement transform and signed Q15
// orientation. Read the placement before the game builds any strip tags.
inline void place(unsigned object,unsigned model,const float (&view)[16]){
    if(!valid(model,40) || models.poses>=std::size(models.pose))return;
    std::int32_t xyz[3];
    std::memcpy(xyz,g_ram+object+40,sizeof xyz);
    unsigned flags=ld32(object+36),orientation=ld32(object+52);
    float cosine=std::int16_t(ld16(object+54))/32767.f,sine=std::int16_t(ld16(object+56))/32767.f;
    auto& pose=models.pose[models.poses];
    for(unsigned i=0;i<4;i++){
        auto x=view[i],y=view[i+4],z=view[i+8];
        if(flags&1){
            if(orientation&0x40000)std::swap(x,y);
            pose.base[i]=orientation&0x10000?-x:x;
            pose.base[i+4]=orientation&0x20000?-y:y;
        }else{
            pose.base[i]=x*cosine+y*sine;
            pose.base[i+4]=(y*cosine-x*sine)*(flags&64?-1.f:1.f);
        }
        pose.base[i+8]=z;
        pose.base[i+12]=view[i+12]+view[i]*(xyz[0]*.25f)+view[i+4]*(xyz[1]*.25f)+z*(xyz[2]*.25f);
    }
    for(float v:pose.base)if(!std::isfinite(v))return;
    pose.first=pose.count=0;
    models.entity[models.poses].origin={xyz[0]*.25f,xyz[1]*.25f,xyz[2]*.25f};
    models.identity[models.poses]=entities.observe(object,model);
    auto skeleton=ld32(object+4);
    models.entity[models.poses].rigidScenery=!skeleton;
    if(!skeleton){
        auto& node=models.entity[models.poses];
        node.placed=true;
        auto& m=node.placement;
        m=engine::render::identity;
        if(flags&1){
            if(orientation&0x40000){std::swap(m[0],m[1]);std::swap(m[4],m[5]);}
            if(orientation&0x10000){m[0]=-m[0];m[1]=-m[1];}
            if(orientation&0x20000){m[4]=-m[4];m[5]=-m[5];}
        }else{
            float sign=flags&64?-1.f:1.f;
            m[0]=cosine;m[1]=sine;m[4]=-sine*sign;m[5]=cosine*sign;
        }
        for(unsigned k=0;k<3;++k)m[12+k]=xyz[k]*.25f;
        std::copy_n(view,16,models.sceneryCamera.begin());
    }
    if(auto n=actionPose(skeleton)){
        pose.first=models.joints;pose.count=n;models.joints+=n;
    }else if(skeleton)++unsupported;
    selectParts(model,~0u,++models.poses);
}
// WORLD contains interleaved terrain and linked model records. Enumerate
// the latter even when the old spatial traversal skipped their cells.
struct FifthAsset {
    unsigned hide{},socket{};
    std::vector<bridge::Models::Part> parts;
};
// Streaming can temporarily withdraw a hand bank while the hero still
// has the same item equipped. Cache immutable selectors, never RAM meshes.
struct HandVisual {
    unsigned actor{},race{},item{},definition{},variant{};
    unsigned key{},reports{};
    bool waiting{};
    FifthAsset asset;
    bool report(){
        if(reports>=4)return false;
        ++reports;
        return true;
    }
    void match(unsigned p,unsigned model,unsigned address,unsigned def,unsigned slot){
        // A weapon's model can change in place. Stack size and allocator
        // residue at item+4 are unrelated to the visible variant.
        unsigned flags=def && (ld8(address+12)&16)?(ld8(address+9)>>3)&31:0;
        flags|=slot<<8;
        if(actor!=p || race!=model || item!=address || definition!=def || variant!=flags){
            actor=p;race=model;item=address;definition=def;variant=flags;
            waiting=false;reports=key=0;
            asset.parts.clear();
            if(def && valid(ld32(def),32)){
                auto name=g_ram+ld32(def);
                auto end=static_cast<const unsigned char*>(std::memchr(name,0,32));
                if(end && end!=name)
                    key=champions::content::check(name,unsigned(end-name)) ^ (race<<24) ^ flags;
            }
        }
    }
    bool recover(unsigned player,unsigned slot){
        if(!asset.parts.empty())return true;
        // P1-P3 are resident on every console. The fourth physical row
        // belongs to P4 on some clients and a different hero on others.
        if(!room::five::active || !key || (player==3 && room::five::local>=3))return false;
        for(const auto& source:room::five::outfit::shared){
            const auto& h=source[player*3+std::min(slot,2u)];
            if(h.key!=key || !h.count || h.count>std::size(h.part))continue;
            asset.socket=h.socket;
            asset.hide=0;
            asset.parts.assign(h.part,h.part+h.count);
            if(report())std::fprintf(stderr,"[room] P%u recovered hand slot=%u from peer selectors\n",player+1,slot);
            return true;
        }
        return false;
    }
};
inline void attach(unsigned,unsigned,unsigned,unsigned,unsigned,unsigned=~0u,bool=false,const FifthAsset* =nullptr);
inline bool attachHand(unsigned mesh,unsigned texture,unsigned body,unsigned grip,unsigned mask,unsigned race,
                       HandVisual& hand,unsigned player,unsigned slot){
    const auto first=models.parts,poses=models.poses;
    if(mesh){
        attach(mesh,texture,body,grip,mask,race);
        if(models.parts>first)return true;
        // A grip may be allocated before the strip table is ready. Do
        // not publish an empty grip or duplicate it in the cached retry.
        models.poses=poses;
    }
    if(hand.recover(player,slot))attach(0,0,body,grip,mask,race,false,&hand.asset);
    return false; // Never republish a compressed peer selector as local.
}
struct ItemArt {unsigned model{},texture{};};
inline ItemArt resolveArt(unsigned base,const std::uint8_t* item,unsigned race,unsigned variant=0){
    if(!art::library().empty()){
        static const auto collection=[]{
            room::items::Collection c;
            auto raw=std::getenv("RTA_CONTENT_V1");
            std::string_view data=raw?raw:"";
            data=data.substr(0,data.find('~'));
            auto bar=data.find('|',2);
            if(bar!=data.npos)c.load(data.substr(bar+1));
            return c;
        }();
        std::uint8_t starter[72]{};
        if(variant && collection.applyStartingItem(variant,base,starter))item=starter;
        if(!item)return {};
        if(auto v=collection.identify(base,item)){
            auto pick=[&](const char* slot,unsigned type){
                auto p=race>=12?nullptr:art::get(v->assetId,slot+std::to_string(race),type);
                return art::index(p?p:art::get(v->assetId,slot,type));
            };
            return {pick("model",3),pick("texture",1)};
        }
    }
    return {};
}
inline ItemArt itemArt(unsigned item,unsigned race){
    if(!item || !valid(item,68))return {};
    unsigned base=ld32(item)-(g_options.pal?0x3f8f50:0x3f7650);
    return resolveArt(base/64,g_ram+item,race);
}
// Creation previews share the inventory's disc directory. Cache selectors,
// not EE addresses, and resolve the current grip on every animated pose.
struct CreationKit {
    FifthAsset main,off;
    unsigned stance{},weapon{};
    static FifthAsset load(unsigned id,unsigned race,unsigned variant){
        constexpr unsigned count=607;
        if(id>=count)return {};
        unsigned def=(g_options.pal?0x3f8f50:0x3f7650)+64*id;
        unsigned name=ld32(def+48);
        if(!valid(name,64))return {};
        std::string key;
        for(unsigned i=0;i<64 && ld8(name+i);++i)key+=char(std::tolower(ld8(name+i)));
        static const auto weapons=[]{
            lmp::Directory d;
            d.load("BG/DATA/WCACHE");
            return d;
        }();
        auto pair=weapons.find(key,false);
        if(!pair)return {};
        auto mesh=pair->read(true),tex=pair->read(false);
        if(mesh.size()<48 || tex.size()<768 || !mesh[18] || mesh[18]>32)return {};
        FifthAsset asset;
        asset.socket=mesh[19];
        asset.hide=lmp::word(mesh,0);
        unsigned hidden=~lmp::word(mesh,8);
        if(ld8(def+28)==3 && (mesh[16]&2)){
            constexpr unsigned styles[]={1,0,9,8,7,6,5,4,3,2,1,9};
            auto row=16*mesh[33]+16*styles[race];
            hidden=(hidden|lmp::word(mesh,row))&~lmp::word(mesh,row+8);
        }
        auto hash=std::uint64_t(champions::content::check(tex.data()+512,256))<<32;
        for(unsigned i=0;i<mesh[18];++i){
            if(i+1<mesh[18] && (hidden&(1u<<i)))continue;
            unsigned first=lmp::word(mesh,40+4*i),end=lmp::word(mesh,44+4*i);
            if(end>mesh.size() || end<first || end-first<64)continue;
            auto& part=asset.parts.emplace_back();
            part.bytes=end-first;
            part.variant=hash|champions::content::check(mesh.data(),40);
            std::memcpy(part.prefix,mesh.data()+first,64);
        }
        if(variant && !asset.parts.empty()){
            auto art=resolveArt(id,nullptr,race,variant);
            if(art.model)asset.parts.resize(1);
            for(auto& part:asset.parts){part.artTexture=art.texture;part.artModel=art.model;}
        }
        return asset;
    }
    static const CreationKit* current(){
        unsigned job=raceStage.job,race=raceStage.model;
        if(job>=skills::classEnd || race>=12 || raceStage.picker)return nullptr;
        // Stock allocator 1B16A8. Ranger and Berserker own two sets.
        constexpr unsigned starter[]={36,75,15,0,112,36,70};
        auto profile=skills::registry().profile(job);
        unsigned base=skills::registry().base(job);
        if(base>=std::size(starter))return nullptr;
        unsigned id=profile && profile->weapon?profile->weapon:starter[base];
        if(id==607)id=0;
        unsigned shield=profile?profile->armor[0]:0;
        unsigned weaponArt=profile?profile->startingItems[0]:0;
        unsigned shieldArt=profile?profile->startingItems[1]:0;
        static std::map<std::array<unsigned,5>,CreationKit> kits;
        auto [it,inserted]=kits.try_emplace(std::array{race,id,shield,weaponArt,shieldArt});
        auto& kit=it->second;
        if(inserted){
            kit.weapon=id;
            kit.main=load(id,race,weaponArt);
            unsigned kind=ld8((g_options.pal?0x3f8f50:0x3f7650)+64*id+30);
            kit.stance=kind>=1 && kind<=4?kind:0;
            if(!kit.stance && shield && shield<607)kit.off=load(shield,race,shieldArt);
        }
        return kit.main.parts.empty()?nullptr:&kit;
    }
};
inline unsigned creationIdle(PreviewInput& view,unsigned skeleton){
    auto kit=CreationKit::current();
    if(!kit)return 0;
    auto rig=roomRig(raceStage.model,kit->stance,0);
    auto clip=ld32(skeleton+8);
    if(!rig || !valid(clip,4) || ld32(clip)!=rig->bones.size() ||
       !models.fits(unsigned(rig->bones.size()),true))return 0;
    float time=float(std::fmod(double(frame_count())*(g_options.pal?.6:.5),rig->frames));
    if(!view.sample(*rig,time) || !storePalette(view.palette.first(rig->bones.size())))return 0;
    return unsigned(rig->bones.size());
}
// Character creation keeps five cached outfits, with eight part records
// per outfit. Their keys are race descriptors, independent of actor order.
struct Preview {
    unsigned row{},styles{},outfit{},record{},modelIndex{~0u};
    bool ready(bool staged=false)const{
        // A cold carousel slot can have a body several ticks before its
        // outfit. Never submit that body through the world actor path.
        if(staged && (!outfit || record))return false;
        // During a save check the selection actor already has its new
        // body but may still be blending from the previous race's rig.
        if(!record && !staged)return true;
        // The disc outfit builder requests body, leggings and boots in
        // slots 3..5. Weapon streaming is handled during stage handoff.
        for(unsigned j=staged?3:0;j<(staged?6u:8u);j++){
            unsigned part=outfit+100*j;
            if(!staged && !ld32(part+96))continue;
            if(!valid(ld32(part),40) || !valid(ld32(part+4),768))return false;
            if(staged && (!ld32(part+96) || !ld8(ld32(part)+18) || ld8(ld32(part)+18)>32))return false;
        }
        return true;
    }
    static bool hidden(unsigned record,unsigned detail){
        if(!record)return false;
        auto name=[](unsigned addr){
            if(addr<0x100000 || addr>0x2000000-64)return std::string_view{};
            const char* s=reinterpret_cast<const char*>(g_ram+addr);
            auto end=static_cast<const char*>(std::memchr(s,0,64));
            return end?std::string_view(s,end-s):std::string_view{};
        };
        unsigned race=ld32(record+84);
        auto definition=[&](unsigned slot){
            unsigned item=ld32(record+17392+4*slot);
            return valid(item,4)?ld32(item):0u;
        };
        if(!detail && (race==11 || (race==10 && ld8(record+35)==4)))return false;
        auto head=definition(11);
        if(valid(head,64)){
            auto id=name(ld32(head));
            if(detail)return race!=11 && race!=6 && id.find("leatherhelmet")==std::string_view::npos;
            if(id.find("circlet")==std::string_view::npos &&
               (race!=7 || name(ld32(head+48)).find("cloth1")==std::string_view::npos))return true;
        }
        auto body=definition(4);
        if(detail || !valid(body,64))return false;
        auto mesh=name(ld32(body+48));
        if(race==7)return mesh.find("cloth3body")!=std::string_view::npos;
        return race==9 && (mesh.find("chainbody")!=std::string_view::npos ||
                           name(ld32(body)).find("chain")!=std::string_view::npos);
    }
    static Preview read(unsigned actor,unsigned matrix){
        if(!valid(actor,1084) || std::memcmp(g_ram+actor+968,"select.lmp",11))return {};
        if(matrix!=0x44f1c0 && matrix!=0x450ac0)return {};
        unsigned offset=matrix==0x44f1c0?0:0x1900;
        unsigned cache=ld32(0x4fdb7c+offset);
        if(!ld32(0x4fbbdc+offset) || !valid(cache,4040))return {};
        for(unsigned i=0;i<5;i++){
            unsigned race=ld8(cache+4000+i*8);
            if(race>12)continue;
            unsigned row=0x4fbbf8+offset+620*race;
            unsigned key=ld32(row);
            if(!valid(key,4) || std::strncmp(reinterpret_cast<const char*>(g_ram+key),
                reinterpret_cast<const char*>(g_ram+actor+1076),4))continue;
            unsigned styles=offset?0x8e55c0u:0x8e2bc0u;
            // Slot zero holds the imported outfit. The save's race
            // selects the hair and facial details, independent of class.
            unsigned look=race?(race<=2?12-race:race-3):ld8(styles+0xd1);
            if(!race){
                if(look>=12)return {};
                row+=620*(look==11?1:look==10?2:look+3);
            }
            unsigned slot=ld8(styles+65);
            unsigned record=!race && slot<4?Roster::from(matrix).records+slot*0x4c30:0;
            return {row,styles+race,cache+800*i,record,look};
        }
        return {};
    }
    // Cache the fixed selection kit per template, never the carousel's
    // reusable pointers or a pose from the previous actor.
    FifthAsset* selectionHand()const{
        if(record || !outfit || modelIndex>=12)return nullptr;
        static std::map<unsigned,FifthAsset> hands;
        static auto epoch=restoreSerial;
        if(epoch!=restoreSerial){hands.clear();epoch=restoreSerial;}
        return &hands[modelIndex];
    }
    static bool loaded(unsigned mesh,unsigned image){
        return valid(mesh,40) && valid(image,768) && ld8(mesh+18) && ld8(mesh+18)<=32;
    }
    bool handPending()const{
        if(!outfit || !ld32(outfit+96) || loaded(ld32(outfit),ld32(outfit+4)))return false;
        auto hand=selectionHand();
        return hand && hand->parts.empty();
    }
    unsigned parts(unsigned body,bool draw)const{
        if(!outfit)return 0;
        unsigned mask=~0u;
        auto add=[&](unsigned model,unsigned texture,bool appearance=false){
            if(!loaded(model,texture))return;
            mask&=~ld32(model);
            if(draw)attach(model,texture,body,~0u,~0u,modelIndex,appearance);
        };
        unsigned tint=ld8(styles+16);
        for(unsigned j=0;j<2;j++){
            unsigned style=ld8(styles+32*j);
            if(style<8 && tint<8 && !hidden(record,j))add(ld32(row+28+32*j+style*4),
                                     ld32(row+92+j*256+32*style+4*tint),true);
        }
        auto kit=!record && raceStage.live() && raceStage.model==modelIndex?CreationKit::current():nullptr;
        if(kit){
            for(auto hand:{&kit->main,&kit->off})if(!hand->parts.empty()){
                mask&=~hand->hide;
                if(draw)attach(0,0,body,~0u,~0u,modelIndex,false,hand);
            }
        }
        for(unsigned j=kit?3:0;j<8;j++){
            unsigned part=outfit+100*j;
            if(!ld32(part+96))continue;
            auto hand=!j && raceStage.live() && raceStage.model==modelIndex?selectionHand():nullptr;
            unsigned mesh=ld32(part),image=ld32(part+4);
            if(hand && !hand->parts.empty() && !loaded(mesh,image)){
                mask&=~hand->hide;
                if(draw)attach(0,0,body,~0u,~0u,modelIndex,false,hand);
                continue;
            }
            const auto first=models.parts;
            add(mesh,image);
            if(hand && hand->parts.empty() && models.parts>first){
                hand->socket=ld8(mesh+19);
                hand->hide=ld32(mesh);
                hand->parts.assign(models.part+first,models.part+models.parts);
            }
        }
        return mask;
    }
};
inline void bindItemArt(unsigned first,unsigned item,unsigned race=~0u){
    if(first>=models.parts)return;
    auto art=itemArt(item,race);
    if(art.model)models.parts=first+1;
    for(unsigned j=first;j<models.parts;j++){
        models.part[j].artTexture=art.texture;
        models.part[j].artModel=art.model;
    }
}
inline std::shared_ptr<ui::Texture> effectTexture(unsigned texture);
inline void fifthRing(unsigned desc,float x,float y,float z,unsigned seat,unsigned tint){
    // Player halo handle and simulation tick from the US / EU marker routine.
    if(desc!=0x44fdc8 && desc!=0x4516c8)return;
    auto texture=ld32(desc==0x4516c8?0x451704:0x4f8498);
    if(!valid(texture,24) || ld32(texture)!=0x00c000c0)return;
    float field[16];
    std::memcpy(field,g_ram+desc-0xc88,sizeof field);
    champions::display::playerMarker(ui::source.pending.effects,effectTexture(texture),
                                    field,x,y,z,ld32(desc+4),seat,tint);
}
// Only the rendered native owner can publish an outfit. The gameplay
// character continues using normal weapon, armor and inventory routines.
inline unsigned roomMotion(unsigned actor,unsigned stance){
    auto table=ld32(actor+36);
    if(stance>=8 || (!valid(table,0x388) && table!=0xfdc00))return 0;
    for(unsigned n=std::min(8u,unsigned(ld8(actor+280)));n;--n){
        unsigned layer=actor+284+32*(n-1),clip=ld32(layer);
        float clock=std::bit_cast<float>(ld32(layer+24));
        if(!clip || !(clock>=0 && clock<65536))continue;
        for(unsigned i=0;i<13;++i)
            if(clip==ld32(table+104*stance+0x44+8*i))
                return i|(unsigned(clock*2.f)<<4);
    }
    return 0;
}
inline const champions::animation::Rig* roomRig(unsigned race,unsigned stance,unsigned action){
    static constexpr const char* files[]={"RAGNAR2","SONYA2","ELF_MWO2","ELF_FWO2",
        "HEM_HIGH","ELF_FHI2","ERU_MALE","ERU_FEM","ELF_MDK","ELF_FDK2","VASHIR","IKSAR"};
    static constexpr const char* sets[]={"ohw","dhs","dha","l","b","nw","nw","dw"};
    static constexpr const char* clips[]={"idlea","walk","jog","jog","idlea","idlea","atakseq1",
        "hitreaction","block","blockhit","blockop","blockgo","evade","death"};
    if(race>=std::size(files)||stance>=std::size(sets)||action>=std::size(clips))return nullptr;
    static unsigned loaded=~0u;
    static lmp::Archive archive("");
    static std::map<unsigned,champions::animation::Rig> cache;
    if(loaded!=race){
        archive=lmp::Archive(files[race]);
        cache.clear();
        loaded=race;
    }
    auto [it,inserted]=cache.try_emplace(stance*16+action);
    auto& rig=it->second;
    if(inserted){
        auto name=std::string(sets[stance])+"_"+(stance==4 && action==6?"attacka":clips[action])+".anm";
        auto bytes=archive.get(name);
        if(bytes.empty())for(auto& src:sandbox_motion::stances)
            if(src.model==race && src.job==stance && src.name==name){
                bytes={reinterpret_cast<const std::uint8_t*>(src.data),src.size};break;
            }
        if(bytes.empty())bytes=archive.get(std::string("nw_")+clips[action]+".anm");
        if(bytes.empty())bytes=archive.get("nw_idlea.anm");
        if(!rig.load(bytes))return nullptr;
    }
    return rig.frames?&rig:nullptr;
}
inline unsigned partyTint(unsigned seat){
    constexpr unsigned tints[]={champions::display::fourthMarker,champions::display::fifthMarker,0xbd00df,0x002eff,0xeee8ee};
    return tints[seat-3];
}
// Only the marker producer still knows the actor. By the time the halo
// batch is submitted every multiplexed player has the same blue RGB.
inline std::uint64_t nativeMarkerFrame[room::five::limit]{};
inline void nativePartyMarker(Cpu& c){
    namespace five=room::five;
    if(!five::active)return;
    const unsigned actor=c.r[16].w[0];
    if(!valid(actor,972))return;
    const unsigned slot=ld32(actor+968);
    if(slot<3){nativeMarkerFrame[slot]=frame_count()+1;return;}
    if(slot!=3)return;
    const unsigned seat=room::markerSeat(actor);
    if(seat<3 || seat>=five::capacity || seat>=five::limit)return;
    nativeMarkerFrame[seat]=frame_count()+1;
    const auto& hero=five::displaySnapshot(seat);
    const bool flash=hero.valid()?hero.hp<hero.maxHp*.3333f && (ld32(g_options.pal?0x4516cc:0x44fdcc)&2):
                                  !(c.r[21].w[0]|c.r[19].w[0]|c.r[20].w[0]);
    const unsigned tint=flash?0:partyTint(seat);
    c.r[21].d[0]=tint&255;
    c.r[19].d[0]=(tint>>8)&255;
    c.r[20].d[0]=tint>>16;
}
// Dialogue suppresses the native halo pass independently of actor rendering.
inline bool needsPartyMarker(unsigned seat){
    const auto frame=frame_count()+1;
    if(nativeMarkerFrame[seat]==frame)return false;
    for(auto stamp:nativeMarkerFrame)if(stamp==frame)return true;
    return false;
}
inline bool omittedActor(const float (&camera)[16],unsigned desc,unsigned k){
    namespace five=room::five;
    auto s=five::displaySnapshot(five::omitted(k));
    const auto& v=five::outfit::peers[k].visible;
    if(!s.valid()||!v.parts||models.poses+v.grips>=std::size(models.pose)||
       models.parts+v.parts>std::size(models.part))return false;
    float root[12]{};
    unsigned bones{};
    if(auto p=five::scheduledActors[k]){
        if(!valid(p,0x590) || !characterRoot(p,root) || !models.fits(64,false))return false;
        std::memcpy(&s.x,g_ram+p+16,12);
        const auto& bank=five::parkedMotion[k];
        unsigned id{};
        std::memcpy(&id,bank.bytes+4,4);
        bones=actionPose(p+276,nullptr,3,v.race,(id-1)%8,nullptr,0,bank.bytes);
        if(!bones || !s.valid())return false;
        actorRoots[models.poses]=p;
    }else{
        const auto motion=five::outfit::peers[k].remotePose;
        auto rig=roomRig(v.race,v.stance,s.hp>0?motion&15:13);
        if(!rig || !models.fits(unsigned(rig->bones.size()),false))return false;
        champions::Transform palette[64];
        float clock=s.hp>0?std::fmod(float(motion>>4)*.5f,float(rig->frames)):float(rig->frames-1);
        if(!rig->evaluate(clock,palette)||!storePalette(std::span(palette).first(rig->bones.size())))return false;
        bones=unsigned(rig->bones.size());
        float angle=s.heading*(6.28318530718f/65536.f),x=std::cos(angle),y=std::sin(angle);
        root[0]=root[4]=-y*v.scale;root[1]=x*v.scale;root[3]=-root[1];root[8]=v.scale;
        root[9]=s.x+x*v.shift;root[10]=s.y+y*v.shift;root[11]=s.z;
    }
    unsigned index=models.poses++;
    auto& pose=models.pose[index];
    bridge::Models::project(pose,root,camera);
    pose.count=bones;pose.first=models.joints;
    models.joints+=pose.count;
    models.identity[index]=entities.observe((3ull<<32)|five::omitted(k),v.race+1);
    auto& entity=models.entity[index];
    entity.kind=champions::EntityKind::player;
    entity.origin={s.x,s.y,s.z};entity.lightOrigin={s.x,s.y,s.z+36};entity.sampleCrystal=true;
    if(auto p=five::scheduledActors[k])entity.statusLight=statusLight(p);
    for(unsigned i=0;i<v.grips;++i){
        auto& g=v.grip[i];
        auto& child=models.entity[models.poses];
        auto& target=models.pose[models.poses++];
        target={};
        if(!g.socket.valid(pose.count))continue;
        child.kind=champions::EntityKind::equipment;
        child.parent=index;child.socket=g.socket;child.gripSlot=g.slot;child.gripAsset=g.asset;
        float bone[12];
        auto joint=models.joint[pose.first+g.socket.joint].m;
        for(unsigned j=0;j<12;++j)bone[j]=joint[j]/(j%4==3?64.f:4096.f);
        child.socket.compose(pose.base,bone,target.base);
    }
    for(unsigned i=0;i<v.parts;++i){
        auto part=v.part[i];
        part.pose+=index;
        if(part.pose!=index && models.entity[part.pose].parent!=index)continue;
        models.part[models.parts++]=part;
    }
    // Project a marker only when this actor didn't submit one natively.
    if(s.hp>0 && needsPartyMarker(five::omitted(k))){
        auto seat=five::omitted(k);
        unsigned tint=partyTint(seat);
        if(s.hp<s.maxHp*.3333f && (ld32(desc+4)&2))tint=0;
        fifthRing(desc,s.x,s.y,s.z,seat,tint);
    }
    return true;
}
inline void rosterActors(unsigned desc,bool inventory){
    if(!desc || !directModels())return;
    auto roster=Roster::from(desc-0xc08);
    unsigned owner=4;
    if(inventory && roster.records){
        // The pause owner and controller assignment are separate from the
        // active pane. Resolve it once before reading any equipment banks.
        unsigned ready=0;
        for(unsigned i=0;i<4;++i)if(roster.player(i))ready|=1u<<i;
        owner=champions::inventorySlot(ld32(roster.records-16),ready,ld32(roster.pane));
    }
    const bool portrait=owner<4;
    if(inventory && models.parts){
        if(portrait && frame_count()%100==0 && os::env("RTA_ENGINE_STATS")=="1")
            std::fprintf(stderr,"[inventory-owner] model=%u slot=%u\n",
                         ld32(roster.records+owner*0x4c30+84),owner);
        // The turntable submits its own skinned pose, grips and rigid plinth.
        // Do not add a second standing portrait on top of those parts.
        // Use interpolated character-space normals on the turntable.
        // World triangle lighting assumes a terrain camera and sun.
        for(unsigned i=0;i<models.poses;i++)
            if(models.pose[i].count)
                models.entity[i].previewLight={{.83f,.80f,.78f},{.52f,.51f,.48f},{-.32f,-.48f,-.81f},true};
        return;
    }
    float camera[16]{};
    if(!portrait){
        std::memcpy(camera,g_ram+desc-0xc08,sizeof camera);
        for(float v:camera)if(!std::isfinite(v))return;
    }
    unsigned players=0,gear=0;
    const bool cacheHands=!inventory && (room::five::active || (room::joined() && room::phase()==room::playing));
    // Smaller rooms can reuse their own known-good strips. Keep those
    // separate from any compressed selectors received in a larger room.
    static HandVisual handCache[2][4][3];
    auto& hands=handCache[room::five::active?1:0];
    for(unsigned i=0;i<4 && models.poses<std::size(models.pose);i++){
        if(portrait && i!=owner)continue;
        unsigned p=roster.player(i);
        float local[12]{};
        if(!p || (!portrait && !characterRoot(p,local)))continue;
        unsigned body=ld32(p+1348),record=roster.records+i*0x4c30;
        // Ten banks, each with four 88-byte resident asset descriptors.
        // Mesh data follows the texture within the same allocation.
        static constexpr unsigned slots[]={4,10,9,11,12,13,2,0,1,3};
        struct Asset {unsigned model,texture,grip,mask;unsigned item{};HandVisual* hand{};unsigned slot{};};
        Asset assets[12];
        unsigned count=0,mask=~0u;
        auto add=[&](unsigned m,unsigned t,unsigned grip,unsigned hidden){
            if(!valid(m,40) || !valid(t,768) || !ld8(m+18) || ld8(m+18)>32)return;
            mask&=~ld32(m);
            assets[count++]={m,t,grip,hidden};
        };
        for(unsigned bank=0;bank<10;++bank){
            unsigned slot=slots[bank],item=ld32(record+17392+slot*4);
            const bool equipped=valid(item,13) && valid(ld32(item),56);
            // Two-handed weapons and bows (bank 6) occupy slot 2 instead
            // of the shield (bank 9). Preserve the three-selector format.
            const unsigned channel=std::min(slot,2u);
            const bool handSlot=slot<2 || (slot==2 && equipped) ||
                                (slot==3 && !valid(ld32(record+17392+8),13));
            auto hand=cacheHands && handSlot?&hands[i][channel]:nullptr;
            const unsigned handIndex=i*3+channel;
            if(hand){
                hand->match(p,ld32(record+84),item,equipped?ld32(item):0,slot);
                if(room::five::active){
                    auto& published=room::five::outfit::resident[handIndex];
                    if(published.key!=hand->key)published={};
                }
            }
            if(!equipped)continue;
            unsigned a=roster.gear+bank*352+i*88;
            unsigned t=ld32(a),bytes=ld32(a+4),off=ld32(a+76);
            if(!ld16(a+10) || !ld8(a+12) || off<768 || off>=bytes ||
               bytes>0x2000000 || bytes-off<40 || !valid(t,bytes) || !valid(t+off,40) ||
               !ld8(t+off+18) || ld8(t+off+18)>32){
                if(hand){
                    hand->recover(i,slot);
                    if(!hand->waiting && hand->report())std::fprintf(stderr,"[room] P%u hand slot=%u race=%u stream unavailable cached=%u\n",
                        room::five::logical(i)+1,slot,hand->race,unsigned(!hand->asset.parts.empty()));
                    hand->waiting=true;
                    if(!hand->asset.parts.empty()){
                        mask&=~hand->asset.hide;
                        assets[count++]={0,0,slot==1?1u:~0u,~0u,item,hand,slot};
                    }
                }
                continue;
            }
            unsigned m=t+off;
            if(!valid(m,40))continue;
            unsigned hidden=~ld32(m+8);
            if(ld8(ld32(item)+28)==3 && (ld16(m+16)&2)){
                static constexpr unsigned styles[]={1,0,9,8,7,6,5,4,3,2,1,9};
                unsigned race=ld32(record+84);
                unsigned style=race<12?styles[race]:0;
                unsigned row=m+16*ld8(m+33)+16*style;
                if(valid(row,16))hidden=(hidden|ld32(row))&~ld32(row+8);
            }
            auto previous=count;
            add(m,t,slot==1?1u:~0u,hidden);
            if(count>previous){
                assets[previous].item=item;
                assets[previous].hand=hand;
                assets[previous].slot=slot;
            }
        }
        unsigned race=ld32(record+84);
        // The race exceptions override headgear. All uncovered heads can
        // use the two resident models, just as in the import portrait.
        const unsigned worn=count;
        if(!Preview::hidden(record,0))add(ld32(p+1352),ld32(p+1368),~0u,~0u);
        if(!Preview::hidden(record,1))add(ld32(p+1356),ld32(p+1364),~0u,~0u);
        currentPose=0;
        actorRoots[models.poses]=p;
        unsigned firstBody=models.parts;
        selectCharacter(p,body,local,camera,mask,ld32(p+1360),i,race,ld32(record+80),
                        portrait?Presentation::inventory:Presentation::world);
        if(!currentPose)continue;
        for(unsigned j=firstBody;j<models.parts;j++)models.part[j].castSeat=i+1;
        models.classify(currentPose-1,champions::EntityKind::player);
        if(!inventory){
            // The original light sample uses the centre of the standing
            // volume, independent of the animated root and equipment grips.
            auto value=[&](unsigned off){return std::bit_cast<float>(ld32(p+off));};
            auto& player=models.entity[currentPose-1];
            float height=value(32);
            if(campaign::kelethin.selected.load() && !i && frame_count()%50==0)
                std::fprintf(stderr,"[campaign] frame=%llu player=%.2f,%.2f,%.2f\n",
                    (unsigned long long)frame_count(),value(16),value(20),value(24));
            player.lightOrigin={value(16),value(20),value(24)+height*.5f};
            player.sampleCrystal=height>0 && height<512 && player.lightOrigin.finite();
        }
        auto start=models.poses;
        ++players;
        for(unsigned k=0;k<count;k++){
            auto& a=assets[k];
            unsigned first=models.parts;
            bool native=false;
            if(a.hand)native=attachHand(a.model,a.texture,body,a.grip,a.mask,race,*a.hand,i,a.slot);
            else attach(a.model,a.texture,body,a.grip,a.mask,race,k>=worn);
            bindItemArt(first,a.item,race);
            if(a.hand && a.model){
                auto& cached=a.hand->asset;
                if((a.hand->waiting!=(models.parts==first) || (!a.hand->waiting && cached.parts.empty())) && a.hand->report())
                        std::fprintf(stderr,"[room] P%u hand bank=%u race=%u socket=%u parts=%u\n",
                            room::five::logical(i)+1,a.slot==2?6:7+unsigned(a.hand-hands[i]),race,ld8(a.model+19),models.parts-first);
                a.hand->waiting=!native;
                if(native){
                    cached.hide=ld32(a.model);
                    cached.socket=ld8(a.model+19);
                    cached.parts.assign(models.part+first,models.part+models.parts);
                    if(room::five::active && room::five::local>=3 && (i<3 || room::five::local==3)){
                        auto& h=room::five::outfit::resident[i*3+unsigned(a.hand-hands[i])];
                        h.key=0;
                        if(cached.socket<=6 && cached.parts.size()<=std::size(h.part)){
                            h.key=a.hand->key;h.socket=cached.socket;h.count=unsigned(cached.parts.size());
                            for(unsigned j=0;j<h.count;++j){
                                h.part[j]=cached.parts[j];h.part[j].pose=0;
                                h.part[j].artTexture=h.part[j].artModel=0;
                            }
                        }
                    }
                }
            }
            ++gear;
        }
        models.classify(start,champions::EntityKind::equipment,currentPose-1);
        if(room::five::active && !inventory && i==3 && room::five::local>=3){
            unsigned stance=ld8(record+0x4a86);
            room::five::outfit::publish(models,currentPose-1,firstBody,race,stance,
                local[8],std::bit_cast<float>(ld32(p+224)),roomMotion(p,stance));
        }
    }
    if(room::five::active && !inventory && players)
        for(unsigned k=0;k<room::five::capacity-4;++k)if(omittedActor(camera,desc,k)){
            ++players;gear+=room::five::outfit::peers[k].visible.grips;
        }
    currentPose=0;
    static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
    if(stats && players && frame_count()%100==0)
        std::fprintf(stderr,"[roster] players=%u attachments=%u\n",players,gear);
}
// Enemy equipment is a separate object linked from the combat record.
// Its two visibility bits select VIF/TEX pairs in the active weapon bank.
inline void enemyGear(unsigned p,unsigned body,unsigned archive,bool pal){
    const bool cleaver=archive==campaign::orcResources && ld32(p+72)==campaign::orcVtable;
    unsigned gear=ld32(p+80);
    if(!currentPose || (!cleaver && (gear<p+968 || gear>p+1280-12 || !valid(gear,12))))return;
    const unsigned type=cleaver?0:ld32(gear)-(pal?0x2240u:0u);
    const bool paired=type==0x50ce70 || type==0x50cda0;
    if(!cleaver && !paired && type!=0x50cf40)return;
    unsigned delta=pal?0x1900:0;
    // Goblins and orcs load weapons separately. Ogres and other
    // single-bank enemies keep the weapons alongside the body.
    switch(archive-delta){
    case 0x500298:case 0x500370:
        if(ld8(p+1168)>1)return;
        archive=delta+0x500448+128*ld8(p+1168);break;
    case 0x501c80:case 0x501df8:
        archive=ld32(p+1152);
        if(archive!=delta+0x501f70 && archive!=delta+0x502090)return;
        break;
    }
    auto hand=[&](unsigned index){
        if(!index || models.poses>=std::size(models.pose) || models.parts>=256)return;
        if(!valid(archive,8*index+16))return;
        unsigned row=archive+8*index;
        auto named=[](unsigned name,const char* suffix){
            if(!valid(name,80))return false;
            auto s=reinterpret_cast<const char*>(g_ram+name);
            auto end=static_cast<const char*>(std::memchr(s,0,80));
            return end && std::string_view(s,end-s).ends_with(suffix);
        };
        unsigned mesh=ld32(row+4),texture=ld32(row+12);
        if(!named(ld32(row),".vif") || !named(ld32(row+8),".tex") ||
           mesh==body || !valid(texture,768) || !residentPair(mesh,texture))return;
        unsigned slot=ld8(mesh+19);
        unsigned grip=body+16*ld8(body+34)+52*slot;
        if(slot>=128 || !valid(grip,52) || ld32(grip)>=models.pose[currentPose-1].count)return;
        unsigned before=models.parts;
        attach(mesh,texture,body,slot,~0u);
        static const bool trace=os::env("RTA_ENTITY_TRACE")=="1";
        if(trace && models.parts>before && frame_count()%100==0)
            std::fprintf(stderr,"[room] enemy grip %u %s slot %u joint %u\n",unsigned(frame_count()),
                         reinterpret_cast<const char*>(g_ram+ld32(row)),slot,ld32(grip));
    };
    if(cleaver){hand(15);return;}
    unsigned flags=ld8(gear+4);
    if(flags&1)hand(ld8(gear+8));
    if(paired && (flags&2) && gear+152<p+1280)hand(ld8(gear+152));
}
#include "ps2/rta_companion_models.hpp"
inline void residentActors(unsigned desc,unsigned width,unsigned height){
    if(!desc || !directModels() || !valid(ld32(desc),56))return;
    float camera[16];
    std::memcpy(camera,g_ram+desc-0xc08,sizeof camera);
    for(float v:camera)if(!std::isfinite(v))return;
    auto pool=ActorPool::read(desc-0xc08);
    unsigned visited=0,drawn=0;
    for(unsigned p=pool.start;p<pool.end;p+=1280){
        unsigned member=companions::record(p);
        // A companion owns a separate rig. Missing or switching native animation
        // layers must not hide its model between the rise, idle and attack clips.
        unsigned model=member && !pool.slots.vacant[(p-pool.start)/1280]?ld32(p+72):pool.model(p);
        if(!model || std::find(actorRoots,actorRoots+models.poses,p)!=actorRoots+models.poses)continue;
        float local[12];
        // A live pool record can temporarily lack a renderable transform.
        // Retain its identity without submitting stale geometry.
        bool staged=raceStage.active(p);
        if(!staged && (raceStage.live() || (raceExitFrame && frame_count()-raceExitFrame<90)) &&
           !std::memcmp(g_ram+p+968,"select.lmp",11))continue;
        if(!characterRoot(p,local,staged)){entities.retain(p,model);continue;}
        // Keep the simulation lifetime independent of frustum membership.
        actorIdentity(p,model);
        // Uniform cosmetic scale applies to the whole animated rig, including gear.
        if(member){
            unsigned scale=ld32(member+36);
            if(scale>=50 && scale<=175)for(unsigned j=0;j<9;j++)local[j]*=scale*.01f;
        }
        ++visited;
        champions::Vec center{local[9],local[10],local[11]};
        float radius=std::abs(std::bit_cast<float>(ld32(p+32)));
        float r=std::isfinite(radius)?std::clamp(radius,24.f,160.f):160.f;
        champions::Vec extent{r,r,r};
        if(!member && !champions::visibleInView({center-extent,center+extent},camera,width,height))continue;
        if(member){
            unsigned firstPart=models.parts;
            if(models.poses<std::size(models.pose) && models.parts<256 &&
               companions::submit(member,p,model,local,camera)){
                if(firstPart<models.parts && !art::library().empty()){
                    if(auto skill=skills::registry().find(ld32(member+12))){
                        auto id=art::index(art::get(skill->id,"companion",6));
                        if(id)models.parts=firstPart+1;
                        for(unsigned j=firstPart;j<models.parts;j++){
                            models.part[j].artModel=id;
                            models.part[j].artTexture=art::index(art::get(skill->id,"texture",1));
                        }
                    }
                }
                ++drawn;continue;
            }
            model=pool.model(p);
            if(!model)continue;
        }
        auto preview=Preview::read(p,desc-0xc08);
        if(staged){
            // Cold outfits can stream the weapon last. Bound the Gate wait
            // to one second, even if a requested asset never arrives.
            raceStage.pending=preview.modelIndex!=raceStage.model || !preview.ready(true) || preview.handPending();
            if(raceStage.waiting() || preview.modelIndex!=raceStage.model)continue;
        }
        if(!preview.ready(staged))continue;
        if(models.poses>=std::size(models.pose) || models.parts>=256 ||
           !models.fits(ld32(ld32(p+284)),preview.outfit!=0)){
            ++models.rejected;continue;
        }
        currentPose=0;
        // Enemy variants can share a mesh prefix across archives. Use the
        // resident model's paired TEX to disambiguate the imported material.
        unsigned texture=ld32(p+1064)==model?ld32(p+1068):0;
        unsigned archive=ld32(p+36);
        if(!texture && !preview.outfit && ActorPool::combatActor(p,archive) && valid(archive,24) && ld32(archive+12)==model){
            unsigned name=ld32(archive+16),image=ld32(archive+20);
            if(valid(name,80) && valid(image,768)){
                auto s=reinterpret_cast<const char*>(g_ram+name);
                auto end=static_cast<const char*>(std::memchr(s,0,80));
                if(end && std::string_view(s,end-s).ends_with(".tex"))texture=image;
            }
        }
        selectCharacter(p,model,local,camera,preview.outfit?preview.parts(model,false):ld64(p+544),texture,
                        4,~0u,~0u,preview.outfit?Presentation::selection:Presentation::world);
        if(!currentPose)continue;
        ++drawn;
        unsigned before=models.parts;
        preview.parts(model,true);
        unsigned first=currentPose-1;
        using champions::EntityKind;
        auto kind=preview.outfit?EntityKind::preview:
            ld32(p+1064)==model?EntityKind::npc:
            ActorPool::combatActor(p,archive) && valid(ld32(p+36),16)?EntityKind::enemy:EntityKind::actor;
        if(kind==EntityKind::enemy && ld32(archive+12)==model)enemyGear(p,model,archive,desc==0x4516c8);
        static const bool trace=os::env("RTA_ENTITY_TRACE")=="1";
        static const bool audit=os::env("RTA_ENGINE_STATS")=="1";
        if(kind==EntityKind::enemy && (target || trace || audit) &&
           campaign::kelethin.selected.load() && frame_count()%10==0){
            const auto name=ld32(archive+8);
            const char* mesh=ld32(archive+12)==model && valid(name,64)
                ?reinterpret_cast<const char*>(g_ram+name):"unknown";
            std::fprintf(stderr,"[campaign-actor] frame=%llu actor=%x serial=%u hp=%.2f max=%.2f mesh=%.64s state=%u xyz=%.1f,%.1f,%.1f\n",
                (unsigned long long)frame_count(),p,ld32(p+72),std::bit_cast<float>(ld32(p+552)),
                std::bit_cast<float>(ld32(p+556)),mesh,ld16(p+562),std::bit_cast<float>(ld32(p+16)),
                std::bit_cast<float>(ld32(p+20)),std::bit_cast<float>(ld32(p+24)));
        }
        models.classify(first,kind);
        if(models.poses>first+1)models.classify(first+1,EntityKind::equipment,first);
        if(trace && staged && frame_count()%10==0){
            auto kit=CreationKit::current();
            std::fprintf(stderr,"[creation-kit] frame=%u race=%u class=%u weapon=%u stance=%u grips=%u\n",
                unsigned(frame_count()),raceStage.model,raceStage.job,kit?kit->weapon:~0u,
                kit?kit->stance:~0u,models.poses-first-1);
        }
        if(trace && frame_count()%50==0 && valid(p+1000,32)){
            auto tex=ld32(p+1068);
            std::fprintf(stderr,"[entity] frame=%u actor=%x mask=%x body=%x hidden=%x texture=%x sig=%x row=%x styles=%x parts=%u joints=%u\n",unsigned(frame_count()),p,ld32(p+544),model,preview.outfit?preview.parts(model,false):0,tex,valid(tex,768)?signature(tex+512,256):0,preview.row,preview.styles,models.parts,models.pose[first].count);
        }
        if(audit && preview.record && frame_count()%100==0)
            std::fprintf(stderr,"[import-preview] frame=%u race=%u bones=%u parts=%u\n",
                         unsigned(frame_count()),ld32(preview.record+84),
                         models.pose[currentPose-1].count,models.parts-before);
    }
    static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
    if(stats && frame_count()%100==0)
        std::fprintf(stderr,"[resident] active=%u visible=%u\n",visited,drawn);
}
inline void residentProps(unsigned desc,unsigned width,unsigned height,champions::TerrainLights& lights){
    if(!desc || !directModels() || !valid(ld32(desc),56))return;
    float camera[16];
    std::memcpy(camera,g_ram+desc-0xc08,sizeof camera);
    for(float v:camera)if(!std::isfinite(v))return;
    auto pool=PropPool::read(desc-0xc08);
    unsigned drawn=0;
    auto actors=ActorPool::read(desc-0xc08);
    for(unsigned stride:{384u,1280u}){
      for(unsigned p=stride==384?pool.start:actors.start;p<(stride==384?pool.end:actors.end);p+=stride){
        auto item=stride==384?pool.lookup(p):largeProp(actors,p,desc-0xc08);
        unsigned type=ld32(p+72)-pool.delta;
        // Observe scripted containers before culling. An offscreen model
        // must not count as a successful break in the lifecycle test.
        if(lifecycleTrace && frame_count()%5==0 && stride==384 && !pool.slots.vacant[(p-pool.start)/384]){
            if(type==0x513330 && (item.mesh || PropPool::broken(p,type)))
                std::fprintf(stderr,"[container-life] frame=%llu slot=%u model=%.32s state=%u mesh=%x\n",
                    (unsigned long long)frame_count(),(p-pool.start)/384,
                    reinterpret_cast<const char*>(g_ram+p+76),ld32(p+316),item.mesh);
            if(type==0x511d58 && item.physics && PropPool::debris(p))
                std::fprintf(stderr,"[container-debris] frame=%llu model=%.32s\n",
                    (unsigned long long)frame_count(),reinterpret_cast<const char*>(g_ram+p+100));
        }
        // The save point carries a live local light. Its signed colour and
        // inverse squared radius feed the original terrain vertex program.
        if(stride==384 && type==0x50dc78 && item.mesh && lights.count<std::size(lights.sources)){
            auto value=[&](unsigned offset){return std::bit_cast<float>(ld32(p+offset));};
            champions::Vec pos{value(184),value(188),value(192)};
            float radius=value(164),inverse=value(168);
            auto channel=[&](unsigned offset){return float(std::int16_t(ld16(p+offset)));};
            champions::Vec rgb{channel(146),channel(148),channel(150)};
            if(pos.finite() && radius>0 && inverse>0 && std::abs(radius*radius*inverse-1.f)<.001f &&
               std::min({rgb.x,rgb.y,rgb.z})>=0 && std::max({rgb.x,rgb.y,rgb.z})<=512)
                lights.sources[lights.count++]={pos,rgb,inverse};
        }
        // The ring has a separately animated companion with its own
        // position, scale and action. Cull it independently of the base.
        if(stride==1280 && type==0x5136d8 && item.mesh && ld32(p+1096) &&
           valid(ld32(p+1120),40) && valid(ld32(p+1124),64)){
            float scale=std::bit_cast<float>(ld32(p+1104));
            float angle=ld16(p+56)*(6.28318530718f/65536.f);
            float x=std::cos(angle)*scale,y=std::sin(angle)*scale;
            float basis[]={x,y,0,-y,x,0,0,0,scale,0,0,0};
            std::memcpy(basis+9,g_ram+p+1108,12);
            champions::Vec pos{basis[9],basis[10],basis[11]},extent{40,40,80};
            auto childId=entities.observe((1ull<<32)|p,ld32(p+1120));
            if(std::isfinite(scale) && scale>0 && champions::visibleInView({pos-extent,pos+extent},camera,width,height)){
                if(models.poses>=std::size(models.pose)){++models.rejected;break;}
                auto& child=models.pose[models.poses];
                bridge::Models::project(child,basis,camera);
                models.entity[models.poses].kind=champions::EntityKind::effect;
                models.entity[models.poses].origin=pos;
                models.identity[models.poses]=childId;
                child.first=models.joints;
                child.count=ld8(p+1136)?actionPose(p+1132):0;
                if(ld8(p+1136) && !child.count)++unsupported;
                models.joints+=child.count;
                selectParts(ld32(p+1120),~0u,++models.poses);
                ++drawn;
            }
        }
        if(!valid(item.mesh,40))continue;
        auto objectId=entities.observe(p,item.mesh);
        float local[12];
        if(stride==1280 && (type==0x511ba8 || type==0x50f328 || type==0x511b18))
            dropTransform(p,local);
        else if(item.physics)std::memcpy(local,g_ram+p+272,sizeof local);
        else{
            float a=ld16(p+56)*(6.28318530718f/65536.f)+(item.quarterTurn?1.57079632679f:0.f);
            float x=std::cos(a),y=std::sin(a);
            float basis[]={x,y,0,-y,x,0,0,0,1};
            std::copy_n(basis,9,local);
            std::memcpy(local+9,g_ram+p+16,12);
        }
        if(!std::all_of(std::begin(local),std::end(local),[](float v){return std::isfinite(v);}))continue;
        champions::Vec center{local[9],local[10],local[11]},extent{40,40,80};
        if(!champions::visibleInView({center-extent,center+extent},camera,width,height))continue;
        if(models.poses>=std::size(models.pose) || models.parts>=256){++models.rejected;break;}
        auto& pose=models.pose[models.poses];
        bridge::Models::project(pose,local,camera);
        pose.first=models.joints;
        models.entity[models.poses].origin=center;
        models.identity[models.poses]=objectId;
        models.entity[models.poses].kind=item.pickup?champions::EntityKind::pickup:champions::EntityKind::prop;
        auto& entity=models.entity[models.poses];
        // Keep tiny coins legible in dark areas using the per-model
        // lighting override. Other pickups retain the level lighting.
        if(stride==384 && type==0x511a88)
            entity.previewLight={{1.f,1.f,1.f},{.55f,.5f,.35f},{-.32f,-.48f,-.81f},true};
        if(stride==384 && type==0x50dc78){
            entity.sampleCrystal=entity.pedestal=true;
            entity.lightOrigin=center;
        }
        entity.rigidScenery=!item.action && !item.physics && !item.pickup;
        // Only observed projectile and breakable layouts. Keep other script
        // subclasses and unknown texture pairs on their previous paths.
        auto named=[](unsigned at,const char* name){
            auto n=unsigned(std::strlen(name)+1);
            // Script strings can begin at any byte, unlike word-aligned mesh records.
            return at>=0x100000 && at<=0x2000000-n && !std::memcmp(g_ram+at,name,n);
        };
        if(stride==1280 && type==0x50e5a0 && residentPair(item.mesh,ld32(p+452)))
            entity.kind=champions::EntityKind::projectile;
        if((stride==384 && ((type==0x5119f8 && named(ld32(p+80),"barrel.vif") &&
            residentPair(item.mesh,ld32(p+100))) || (type==0x511d58 && item.physics &&
            PropPool::debris(p)))) ||
           (stride==1280 && type==0x511ba8 && item.physics && !item.pickup))
            entity.kind=champions::EntityKind::destructible;
        if(lifecycleTrace && entity.transient() && frame_count()%5==0)
            std::fprintf(stderr,"[transient-life] frame=%llu role=%s slot=%u id=%llu\n",
                (unsigned long long)frame_count(),entity.kind==champions::EntityKind::projectile?"shot":item.physics?"fragment":"barrel",
                (p-(stride==1280?actors.start:pool.start))/stride,(unsigned long long)objectId);
        if(entity.rigidScenery || entity.transient()){
            entity.placed=true;
            entity.placement=engine::render::identity;
            for(unsigned col=0;col<4;++col)
                std::copy_n(local+3*col,3,entity.placement.begin()+4*col);
            std::copy_n(camera,16,models.sceneryCamera.begin());
        }
        pose.count=actionPose(item.action);
        if(item.action && !pose.count)++unsupported;
        models.joints+=pose.count;
        unsigned firstPart=models.parts;
        selectParts(item.mesh,item.mask,++models.poses);
        if(item.pickup && stride==1280)bindItemArt(firstPart,p+328);
        ++drawn;
      }
    }
    static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
    if(stats && frame_count()%100==0)std::fprintf(stderr,"[props] visible=%u\n",drawn);
}
inline void waterSurface(unsigned p,unsigned material,const float (&view)[16]);
inline void placements(unsigned desc,unsigned width,unsigned height){
    if(!desc || !directModels())return;
    unsigned world=ld32(desc);
    if(!valid(world,56))return;
    unsigned count=ld32(world),table=ld32(world+36);
    if(!count || count>65536 || !valid(table,60*count))return;
    float view[16];
    std::memcpy(view,g_ram+desc-0xc08,sizeof view);
    for(float v:view)if(!std::isfinite(v))return;
    unsigned linked=0,inside=0,ready=0;
    for(unsigned i=0;i<count;i++){
        unsigned p=table+60*i;
        unsigned flags=ld32(p+36);
        if(!(flags&(2048|128)))continue;
        ++linked;
        champions::Bounds box;
        std::memcpy(&box.lo,g_ram+p+8,12);
        std::memcpy(&box.hi,g_ram+p+20,12);
        if(!champions::visibleInView(box,view,width,height)){
            if(!(flags&128)){
                unsigned ref=ld32(p);
                if(valid(ref,176))entities.retain(p,ld32(ref+160));
            }
            continue;
        }
        ++inside;
        if(flags&128){
            // Both editions place the ripple material 0xd54 bytes before
            // the WORLD descriptor. Its texture pointer is at byte 152.
            waterSurface(p,desc-0xd54,view);
            continue;
        }
        unsigned ref=ld32(p);
        if(!valid(ref,176))continue;
        unsigned model=ld32(ref+160);
        if(!valid(model,40))continue;
        ++ready;
        place(p,model,view);
    }
    static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
    if(stats && frame_count()%100==0)
        std::fprintf(stderr,"[placement] linked=%u inside=%u ready=%u\n",linked,inside,ready);
}
inline unsigned materialSample(unsigned texture,bool appearance){
    // Some facial-hair palettes share the entire old 256-byte sample.
    return appearance && valid(texture,1616)?champions::appearanceSample(g_ram+texture):
                          valid(texture,768)?signature(texture+512,256):0;
}
inline void attach(unsigned model,unsigned texture,unsigned owner,unsigned slot,unsigned mask,unsigned race,bool appearance,const FifthAsset* asset){
    if(!currentPose)return;
    if(!asset && !valid(model,40))return;
    // Identical meshes can occur in several armour sets. Bind the instance
    // to its ISO pair before batching, never infer ownership from positions.
    const unsigned sample=materialSample(texture,appearance);
    std::uint64_t variant=asset?asset->parts.front().variant:sample?signature(model)|(std::uint64_t(sample)<<32):0;
    unsigned pose=currentPose;
    unsigned socketIndex=asset?asset->socket:ld8(model+19);
    if(socketIndex!=255 && valid(owner,36) && models.poses<std::size(models.pose)){
        const bool automatic=slot==~0u;
        if(slot==~0u)slot=socketIndex;
        if(slot>=128)return;
        unsigned grip=owner+16*ld8(owner+34)+52*slot;
        if(!valid(grip,52))return;
        auto& parent=models.pose[currentPose-1];
        bool borrowed=false;
        engine::render::Socket socket{ld32(grip)};
        std::memcpy(socket.local,g_ram+grip+4,sizeof socket.local);
        if(automatic && race<12 && slot>=3 && slot<=6 && ld8(owner+34)){
            unsigned base=grip-52*slot;
            borrowed=sandbox_motion::missingGrip({g_ram+base,(slot+1)*52},slot,race,parent.count,
                                                  socket.joint,socket.local);
            static bool reported[7]{};
            if(borrowed && !reported[slot] && os::env("RTA_ENGINE_STATS")=="1"){
                std::fprintf(stderr,"[%s-socket] model=%u joint=%u grip=%u\n",
                             slot==5?"bow":"weapon",race,socket.joint,slot);
                reported[slot]=true;
            }
        }
        unsigned index=socket.joint;
        if(index<parent.count && parent.first+index<models.joints){
            auto& target=models.pose[models.poses];
            auto joint=models.joint[parent.first+index].m;
            if(!socket.valid(parent.count))return;
            float bone[12];
            for(unsigned i=0;i<12;i++)bone[i]=joint[i]/(i%4==3?64.f:4096.f);
            // On the Iksar neutral idle the borrowed bow points into the
            // screen. Turn its basis about the hand to match the Wood Elf
            // portrait yaw, preserving the grip position and gameplay socket.
            if(borrowed && slot==5 && race==11 && models.entity[currentPose-1].portraitIdle){
                constexpr float yaw=-.60f;
                float c=std::cos(yaw),s=std::sin(yaw);
                for(unsigned k=0;k<9;k+=3){
                    auto v=socket.local+k;
                    auto axis=[&](const float* row){return row[0]*v[0]+row[1]*v[1]+row[2]*v[2];};
                    float x=axis(bone),y=axis(bone+4);
                    float dx=(c-1)*x-s*y,dy=s*x+(c-1)*y;
                    for(unsigned j=0;j<3;++j)v[j]+=bone[j]*dx+bone[4+j]*dy;
                }
            }
            models.entity[models.poses].socket=socket;
            models.entity[models.poses].gripSlot=slot;
            models.entity[models.poses].gripAsset=variant;
            socket.compose(parent.base,bone,target.base);
            target.first=target.count=0;
            pose=++models.poses;
        }
    }
    if(asset){
        for(auto part:asset->parts){
            if(models.parts>=std::size(models.part)){++models.rejected;return;}
            part.pose=pose-1;
            models.part[models.parts++]=part;
        }
    }else selectParts(model,mask,pose,variant,appearance);
}
inline unsigned packetReads{};
inline void modelPacket(unsigned packet,std::uint64_t variant=0,bool appearance=false){
    ++packetReads;
    // At the game-side scene builder the root, packed local bones and
    // immutable mesh references can be separate calls. Follow only inline
    // records and bounded references. Never execute a tag or follow a jump.
    unsigned at=packet&0x1ffffff;
    bool rootInPacket=false;
    unsigned attachment=0;
    // Hand props supply a bone row offset followed by a local 3x4 grip.
    // Compose the grip separately so it cannot replace the wearer's pose.
    if(currentPose && models.poses<std::size(models.pose) && valid(at,160) && ld32(at)==0x10000009 &&
       ld32(at+96)==0x6001c000 && ld32(at+104)==0x6c03c001 && ld32(at+156)==0x1400001a){
        auto& parent=models.pose[currentPose-1];
        auto index=ld32(at+100)/4;
        if(index<parent.count && parent.first+index<models.joints){
            auto& target=models.pose[models.poses];
            auto joint=models.joint[parent.first+index].m;
            float local[12];
            std::memcpy(local,g_ram+at+108,sizeof local);
            for(auto v:local)if(!std::isfinite(v))return;
            for(unsigned k=0;k<4;k++)for(unsigned a=0;a<4;a++){
                float v=k==3?parent.base[12+a]:0;
                for(unsigned j=0;j<3;j++){
                    float component=k==3?joint[j*4+3]/64.f:0;
                    for(unsigned l=0;l<3;l++)component+=joint[j*4+l]/4096.f*local[l*4+k];
                    v+=parent.base[j*4+a]*component;
                }
                target.base[k*4+a]=v;
            }
            target.first=target.count=0;
            attachment=++models.poses;
        }
    }
    for(unsigned step=0;step<32 && valid(at,16);step++){
        auto tag=ld32(at);
        unsigned type=(tag>>28)&7,size=(tag&65535)*16;
        if(type==6 || type==7)return;
        if(type==1){
            if(size>4096 || !valid(at+16,size))return;
            if(ld32(at+8)==0x1400001e){
                jointCount=0;
                if(rootInPacket && currentPose)models.pose[currentPose-1].count=0;
            }
            for(unsigned off=16;off+68<=size+16;off+=4){
                if(ld32(at+off)!=0x6c04c000)continue;
                // The world placement program uses a different matrix scale.
                if(off+76>size+16 || ld32(at+off+72)!=0x14000002)continue;
                currentPose=0;
                if(models.poses>=std::size(models.pose)){++models.rejected;return;}
                auto& pose=models.pose[models.poses];
                std::memcpy(pose.base,g_ram+at+off+4,64);
                for(float v:pose.base)if(!std::isfinite(v))return;
                pose.first=firstJoint;pose.count=jointCount;
                currentPose=++models.poses;rootInPacket=true;
                break;
            }
            at+=size+16;
        }else if(type==3){
            unsigned src=ld32(at+4)&0x1ffffff;
            if(size>=16 && valid(src,size)){
                auto start=ld32(src),format=ld32(src+4);
                if(!start && (format&0xff00ffff)==0x6d008000){
                    unsigned count=ld32(src+8);
                    jointCount=0;
                    if(count && count<=64 && 16+24*count<=size && models.fits(count)){
                        firstJoint=models.joints;
                        jointCount=count;
                        std::memcpy(models.joint+firstJoint,g_ram+src+16,24*count);
                        models.joints+=count;
                        if(rootInPacket && currentPose){
                            auto& pose=models.pose[currentPose-1];
                            pose.first=firstJoint;pose.count=count;
                        }
                    }
                }else if(size>=64 && (format&0xff00ffff)==0x69008000 &&
                         (start>>24)==4 && (start&255)==((format>>16)&255)){
                    if(!currentPose || models.parts>=256){++models.rejected;return;}
                    auto& part=models.part[models.parts++];
                    part.variant=variant;part.pose=(attachment?attachment:currentPose)-1;part.bytes=size;
                    part.artModel=part.artTexture=part.castSeat=0;part.tailOffset=part.tailSignature=0;
                    std::memcpy(part.prefix,g_ram+src,64);
                    part.appearanceMesh=appearanceMesh(src,size,appearance);
                    identifyTail(part,src,size);
                }
            }
            at+=16;
        }else return;
    }
}
// Reconstruct billboard motion from the game particle pool. The age,
// velocity, acceleration and per-channel rates belong to the simulation.
// Twelve independent rings use up to 64 linked 4 KiB pages. Only visit
// live pages and never follow a pointer outside the allocator's link array.
struct ParticleInput {
    float basis[16]{};
    unsigned table{},count{};
    struct Range {unsigned data,bytes,ring;} ranges[64]{};
    void read(unsigned rings){
        count=0;
        unsigned links=table-400;
        std::uint64_t visited=0;
        for(unsigned r=0;r<12;++r){
            auto head=rings+r*16;
            auto first=ld32(head),last=ld32(head+4);
            unsigned begin=ld32(head+8),end=ld32(head+12);
            // Both cursors include the block header. A full final page
            // can report 257 until the next append links a new page.
            if(!first || begin>=256 || end>257)continue;
            for(unsigned p=first;count<64;){
                unsigned offset=p-links;
                if(offset>=256 || offset%4)break;
                auto bit=1ull<<(offset/4);
                if(visited&bit)break;
                visited|=bit;
                unsigned lo=p==first?(begin&~31u):0;
                unsigned hi=p==last?((end+30)&~31u):256;
                if(hi>lo)ranges[count++]={links-0x40000+offset*1024+16*lo,16*(hi-lo),r};
                if(p==last)break;
                p=ld32(p);
            }
        }
    }
};
struct ParticleStats {
    unsigned slots{},sampled{},definitions{};
};
inline void particles(const ParticleInput& pool,const std::shared_ptr<ui::Texture>& image,ParticleStats* stats=nullptr){
    if(!image || !pool.table)return;
    auto real=[](unsigned p){return std::bit_cast<float>(ld32(p));};
    auto table=pool.table;
    unsigned now=ld16(table+2048);
    auto& effects=ui::source.pending.effects;
    const std::shared_ptr<const ui::Texture> atlas=image;
    // Only the age, initial position, velocity and ring vary per slot.
    // Never reuse a decoded definition across pool reads or ticks.
    champions::display::Particle definitions[32];
    unsigned loaded=0;
    for(unsigned i=0;i<pool.count && effects.size()<8192;i++){
        auto [data,bytes,ring]=pool.ranges[i];
        for(unsigned j=0;j+32<=bytes;j+=512){
            auto block=data+j;
            if((ld32(block+12)&0xff000000)!=0x6d000000)continue;
            unsigned count=(ld32(block+12)>>16&255)/2;
            if(count>30 || (count+1)*16>bytes-j)continue;
            for(unsigned n=0;n<count && effects.size()<8192;n++){
                if(stats)++stats->slots;
                unsigned pt=block+16+n*16,kind=ld16(pt+14);
                // The VU index already includes the reserved first definition.
                // A zero index is padding in a partially consumed page.
                if(!kind || kind>124 || kind%4)continue;
                auto def=table+16*kind;
                float age=std::uint16_t(now-ld16(pt+6));
                if(age>256)continue;
                if(stats)++stats->sampled;
                auto& particle=definitions[kind/4];
                unsigned bit=1u<<(kind/4);
                if(!(loaded&bit)){
                    loaded|=bit;
                    for(unsigned k=0;k<4;k++){
                        particle.tint[k]=real(def+32+k*4)-8388608.f;
                        particle.fade[k]=real(def+48+k*4);
                    }
                    for(unsigned a=0;a<3;a++)particle.acceleration[a]=real(def+a*4);
                    // VU sprite extents are twice the projected radius horizontally
                    // and one radius vertically in field coordinates.
                    particle.radius=2*real(def+28);particle.growth=2*real(def+12);
                    for(unsigned k=0;k<2;k++){
                        particle.u[k]=ld16(def+k*16)/16.f;
                        particle.v[k]=ld16(def+4+k*16)/16.f;
                    }
                }
                // Ring 1 uses source-over for impacts. Preserve additive fire
                // and the existing fallback for unverified rings.
                particle.additive=ring!=1;
                for(unsigned a=0;a<3;a++){
                    particle.origin[a]=std::int16_t(ld16(pt+a*2));
                    particle.velocity[a]=std::int16_t(ld16(pt+8+a*2))/4096.f;
                }
                particle.sample(age,pool.basis,atlas,ui::source.pending);
            }
        }
    }
    if(stats)stats->definitions+=std::popcount(loaded);
}
// Inventory textures are stored in fixed-size linked chunks instead of
// one contiguous TEX payload. Copy a bounded, complete chain on the EE.
// The skill tree, class medallions and HUD share the private sprite pool.
inline bool skillSprite(unsigned p){
    if(drop::icon(p))return ld32(p+16)==p+128 &&
        ((ld32(p)==0x160010 && ld16(p+6)==110) || (ld32(p)==0x140014 && ld16(p+6)==130));
    if(p<0x10000 || p>0x40000-0x2900 || (p-0x10000)%0x2900 || ld32(p+16)!=p+128)return false;
    unsigned bytes=128+16*ld16(p+6);
    return bytes==10384 || bytes==9840 || (ld32(p)==0x200020 && bytes==1024) ||
           (ld32(p)==0x240019 && bytes==1152);
}
inline ui::Bytes interfaceTexture(unsigned texture,std::vector<std::uint8_t>& joined){
    if(!valid(texture,24) && !skillSprite(texture))return {};
    unsigned pixels=ld32(texture+16),length=ld16(texture+6)*16;
    if(!length)return {};
    if(valid(pixels,length) || skillSprite(texture))return {g_ram+pixels,length};
    auto p=ld32(texture+20);
    for(unsigned i=0;i<256 && valid(p,16);++i){
        auto tag=ld32(p),n=(tag&65535)*16;
        if(!n || n>length-joined.size() || !valid(p+16,n))return {};
        joined.insert(joined.end(),g_ram+p+16,g_ram+p+16+n);
        if(tag>>28==6 && joined.size()==length)return joined;
        if(tag>>28!=2)return {};
        p=ld32(p+4);
    }
    return {};
}
// The simulation keeps pairs of blade endpoints in half-unit coordinates.
// Retain continuity across chunks, but break the ribbon at the near plane.
inline unsigned trailCamera{};
inline std::shared_ptr<ui::Texture> effectTexture(unsigned texture){
    if(!valid(texture,24) && !skillSprite(texture))return {};
    std::vector<std::uint8_t> joined;
    return ui::source.decode(interfaceTexture(texture,joined),ld32(texture));
}
// The automap is a 216-cell-wide exploration grid. Project the visible
// section directly from the map camera and the edition's display scale.
inline void mapGrid(const Cpu& c,unsigned grid,bool pal){
    if(!directModels())return;
    unsigned sp=c.r[29].w[0],left=c.r[23].w[0],cols=c.r[30].w[0];
    if(!valid(sp,288) || left>=216 || cols<2 || cols>64 || left+cols>216)return;
    unsigned top=ld32(sp+280),bottom=ld32(sp+284),world=ld32(sp+252);
    if(top>=bottom || bottom>216 || bottom-top>128 || !valid(world,112) || !valid(grid,432*bottom))return;
    auto image=effectTexture(ld32(world+108));
    auto f=[&](unsigned i){return std::bit_cast<float>(c.f[i]);};
    float ux=f(pal?29:30),vx=f(pal?30:29),uy=f(31),vy=std::bit_cast<float>(ld32(sp+272));
    float sx=pal?1.6f:2.f,sy=pal?8.f/7.f:1.f;
    auto rows=g_ram+grid+432*top;
    std::vector<std::uint8_t> overlay;
    campaign::kelethin.mapOverlay(rows,top,bottom,overlay);
    ui::source.mapRows({overlay.empty()?rows:overlay.data(),432*(bottom-top)},image,left,cols,
        sx*(f(26)+left*ux+top*vx),sy*(f(27)+left*uy+top*vy),sx*ux,sy*uy,sx*vx,sy*vy);
}
// A WORLD water cell owns a simulation grid only while the ripple
// allocator has a page for it. Unallocated surfaces are flat.
inline void waterSurface(unsigned p,unsigned material,const float (&view)[16]){
    auto ref=ld32(p);
    if(!valid(ref,12))return;
    auto page=ld32(ref+8);
    if(page && !valid(page,4768))return;
    unsigned variant=(ld32(p+36)&4096)?4:0;
    unsigned blend=ld32(material+variant);
    if(blend>>31)blend=0u-blend;
    unsigned rgb=ld32(material+8+variant);
    auto real=[](unsigned at){return std::bit_cast<float>(ld32(at));};
    float local[12]={0,0,real(material+16+variant),1,0,0,0,1,0,
        std::floor(real(p+8)+.5f),std::floor(real(p+12)+.5f),std::int32_t(ld32(p+48))*.25f};
    bridge::Models::Pose pose{};
    bridge::Models::project(pose,local,view);
    static constexpr std::uint8_t flat[2560]{};
    auto rows=page?ui::Bytes{g_ram+page+64,2560}:ui::Bytes{flat};
    ui::source.surface(rows,pose.base,(rgb&0xffffff)|(blend<<24),effectTexture(ld32(material+152)));
}
// Weapon trails live in circular buffers of 128 signed position samples.
inline void trail(unsigned data,unsigned trailUV,const std::shared_ptr<ui::Texture>& image){
    if(!image || !valid(trailCamera,64))return;
    float m[16];
    std::memcpy(m,g_ram+trailCamera,sizeof m);
    unsigned start=ld8(data+1028)&127,n=champions::display::trailCount(start,ld8(data+1029));
    auto uv=trailUV+4*std::int8_t(ld8(data+1030));
    int length=std::int16_t(ld16(data+1032));
    if(n<2 || length<=0 || !valid(uv,8))return;
    float offset=std::bit_cast<float>(ld32(uv)),step=128.f/length;
    float span=std::bit_cast<float>(ld32(uv+4))-offset-1.f;
    if(!(std::abs(offset)<4096 && std::abs(span)<4096))return;
    offset+=.5f;
    auto& out=ui::source.pending.effects;
    ui::LayerQuad q{};q.image=image;q.additive=true;
    auto project=[&](unsigned index,ui::LayerQuad::Corner& p){
        unsigned src=data+8*index;
        float x=int16_t(ld16(src)),y=int16_t(ld16(src+2)),z=int16_t(ld16(src+4));
        auto axis=[&](unsigned k){return x*m[k]+y*m[k+4]+z*m[k+8]+2*m[k+12];};
        float d=axis(3);
        if(!(d>1 && d<20000))return false;
        p.x=axis(0)/d;p.y=axis(1)/d;p.z=axis(2)/d*16/65535;
        return std::abs(p.x)<4096 && std::abs(p.y)<4096 && p.z>=0 && p.z<=1;
    };
    // US 151354 / 1524d4 append one position via 192550. The native
    // expiry loop (192890) advances by two only when flag 2 is set.
    if(!(ld8(data+1031)&2)){
        champions::display::projectileTrail(out,q,start,n,offset,span,step,project);
        return;
    }
    bool previous=false;
    for(unsigned sample=0;sample<n/2;sample++){
        bool visible=true;
        for(unsigned j=0;j<2;++j){
            auto& p=q.p[j+2];
            if(!project((start+2*sample+j)&127,p)){visible=false;break;}
            unsigned alpha=unsigned(std::max(0,8-int(sample*8/22)));
            p.u=(10.f-sample)*step;p.v=offset+j*span;p.color=0x808080u|(alpha<<24);
        }
        if(previous && visible && out.size()<8192)out.push_back(q);
        if(visible){q.p[0]=q.p[2];q.p[1]=q.p[3];}
        previous=visible;
    }
}
// Small, world-space bursts from confirmed summon events. Read-only on the
// rendering side, so frame interpolation cannot consume a gameplay event.
inline void companionNumbers(unsigned seat,unsigned now,const float (&camera)[16]){
    static const auto digits=[]{
        constexpr unsigned rows[10][7]={
            {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
            {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
            {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14}};
        auto image=std::make_shared<ui::Texture>();
        image->width=128;image->height=16;
        for(int y=0;y<16;y++)for(int x=0;x<128;x++){
            auto lit=[&](int u,int v){
                u-=2;v-=2;
                return x/10<10 && u>=0 && u<5 && v>=0 && v<7 && (rows[x/10][v]&(16>>u));
            };
            bool edge=false;
            for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++)edge|=lit(x%10+i,y+j);
            if(lit(x%10,y))image->rgba.push_back({255,235,161,255});
            else image->rgba.push_back({25,14,5,static_cast<std::uint8_t>(edge?245:0)});
        }
        return image;
    }();
    auto& effects=ui::source.pending.effects;
    for(unsigned i=0;i<7;i++){
        unsigned a=0x5b000+1024*seat+852+i*24,age=now-ld32(a+4);
        if(ld32(a)!=0x48495431 || age>=55)continue;
        champions::display::Particle q{};
        for(unsigned k=0;k<3;k++)q.origin[k]=std::bit_cast<float>(ld32(a+12+4*k));
        q.origin[2]+=64+age*.45f;
        q.tint[0]=q.tint[1]=q.tint[2]=128;q.tint[3]=std::min(128u,(55-age)*9);
        q.radius=3000;q.additive=false;
        auto value=std::to_string(ld32(a+8));
        constexpr float advance=15.f;
        float dx=-float(value.size()-1)*advance*.5f+(int(i%3)-1)*14.f;
        for(char digit:value){
            q.u[0]=(digit-'0')*10+.5f;q.u[1]=q.u[0]+8.f;
            q.v[0]=.5f;q.v[1]=10.5f;
            auto size=effects.size();
            q.sample(0,camera,digits,ui::source.pending);
            if(effects.size()==size)break;
            auto& quad=effects.back();
            float x=(quad.p[0].x+quad.p[3].x)*.5f+dx,y=(quad.p[0].y+quad.p[3].y)*.5f-18*(i%2);
            for(unsigned j=0;j<4;j++){
                quad.p[j].x=x+(j&1?9.f:-9.f);
                quad.p[j].y=y+(j&2?9.f:-9.f);
            }
            dx+=advance;
        }
    }
}
inline const auto& skillSpark(){
    static const auto spark=[]{
        auto tex=std::make_shared<ui::Texture>();
        tex->width=tex->height=32;
        for(int y=-31;y<32;y+=2)for(int x=-31;x<32;x+=2){
            auto t=std::max(0.f,1.f-(x*x+y*y)/960.f);
            tex->rgba.push_back({255,255,255,static_cast<std::uint8_t>(128*t*t)});
        }
        return tex;
    }();
    return spark;
}
inline void skillTrails(const float (&camera)[16]){
    art::particles([&](float x,float y,float z,const unsigned char* rgb,float size,float fade){
        champions::display::Particle q{};
        q.origin[0]=x;q.origin[1]=y;q.origin[2]=z;
        for(unsigned k=0;k<3;k++)q.tint[k]=rgb[k];
        q.tint[3]=120*fade;q.radius=1350.f*size;q.u[1]=q.v[1]=31.f;
        q.sample(0,camera,skillSpark(),ui::source.pending);
    });
    constexpr unsigned palette[]={0,0xff8b42,0x5de1ff,0xc388ff,0x79ff96,0xffd978,
        0xff6428,0x8de8ff,0xab92ff,0x83d334,0x47ffc4,0x599fff,0xffaf42,0xffefda};
    skill_geometry::trails([&](unsigned color,float x,float y,float z,float fade){
        champions::display::Particle q{};
        q.origin[0]=x;q.origin[1]=y;q.origin[2]=z;
        for(unsigned k=0;k<3;k++)q.tint[k]=float(palette[color]>>(16-8*k)&255);
        q.tint[3]=120*fade;q.radius=1350.f*fade+420.f;q.u[1]=q.v[1]=31.f;
        q.sample(0,camera,skillSpark(),ui::source.pending);
    });
}
inline void companionBursts(const float (&camera)[16]){
    if(ld32(0x40400)!=0x314b4252)return;
    for(unsigned seat=0;seat<4;seat++){
        unsigned now=ld32(0x40000+3600+4*seat);
        companionNumbers(seat,now,camera);
        if(!seat)skillTrails(camera);
        for(unsigned i=0;i<12;i++){
            unsigned a=0x5b000+seat*1024+560+i*24;
            if(ld32(a)!=0x50455431)continue;
            unsigned age=now-ld32(a+4),kind=ld32(a+8);
            unsigned duration=kind>>8;
            kind&=255;
            if(age>=(duration?duration:40) || !kind || kind>5)continue;
            if(duration)age%=40;
            constexpr unsigned colors[]={0,0xff8b42,0x5de1ff,0xc388ff,0x79ff96,0xffd978};
            for(unsigned j=0;j<14;j++){
                champions::display::Particle q{};
                float angle=j*2.39996f+age*.04f;
                float radius=4+age*(.18f+.1f*(j%4));
                for(unsigned k=0;k<3;k++){
                    q.origin[k]=std::bit_cast<float>(ld32(a+12+4*k));
                    q.tint[k]=float(colors[kind]>>(16-8*k)&255);
                }
                q.origin[0]+=std::cos(angle)*radius;
                q.origin[1]+=std::sin(angle)*radius;
                q.origin[2]+=5+age*(.25f+.13f*(j%5));
                q.tint[3]=115-age*2.85f;
                q.radius=850.f+200.f*(j%3);
                q.u[1]=q.v[1]=31.f;
                q.sample(0,camera,skillSpark(),ui::source.pending);
            }
        }
    }
}
inline void lootBeam(unsigned p,unsigned ink,const float (&camera)[16],unsigned tick,
                     champions::display::Interface& layer){
    // Project both ends so the shaft follows world Z as the camera moves.
    float pos[3];
    std::memcpy(pos,g_ram+p+16,sizeof pos);
    float bottom[4],top[4];
    for(unsigned k=0;k<4;k++){
        bottom[k]=camera[12+k]+pos[0]*camera[k]+pos[1]*camera[4+k]+pos[2]*camera[8+k];
        top[k]=bottom[k]+82.f*camera[8+k];
        if(!std::isfinite(bottom[k]) || !std::isfinite(top[k]))return;
    }
    float d=bottom[3],t=top[3];
    if(!(d>12 && t>12 && d<10000) || layer.effects.size()>=8192)return;
    float x=bottom[0]/d,y=bottom[1]/d,X=top[0]/t,Y=top[1]/t;
    if(std::abs(x)>800 || std::abs(y)>350 || std::abs(X)>1200 || std::abs(Y)>700)return;
    static const auto shaft=[]{
        auto tex=std::make_shared<ui::Texture>();
        tex->width=32;tex->height=64;
        for(int j=0;j<64;j++)for(int i=0;i<32;i++){
            float u=std::abs(i-15.5f)/15.5f,v=j/63.f;
            float halo=1-u,core=std::max(0.f,1-4*u);
            float a=(.38f*halo*halo+.62f*core)*v*(2-v);
            tex->rgba.push_back({255,255,255,static_cast<std::uint8_t>(250*a)});
        }
        return tex;
    }();
    // Inventory colours are packed ABGR with 128 as full intensity.
    champions::display::Particle spark{};
    unsigned color=0x80000000u;
    for(unsigned k=0;k<3;k++){
        unsigned value=(ink>>(8*k))&255;
        spark.tint[k]=float(value);
        color|=value<<(8*k);
    }
    champions::display::LayerQuad q{};
    q.image=shaft;q.additive=true;
    // The far side of the floor otherwise occludes a flat billboard.
    float z0=std::clamp(bottom[2]/d*16.f/65535.f+.0001f,0.f,1.f);
    float z1=std::clamp(top[2]/t*16.f/65535.f+.0001f,0.f,1.f);
    for(unsigned i=0;i<4;i++){
        bool base=i&2;
        float width=base?3550.f/d:2100.f/t;
        q.p[i]={(base?x:X)+(i&1?width:-width),base?y:Y,i&1?31.f:0.f,base?63.f:0.f,color,base?z0:z1};
    }
    layer.effects.push_back(q);
    spark.u[1]=spark.v[1]=31.f;
    std::copy_n(pos,3,spark.origin);
    spark.radius=4450.f;spark.tint[3]=110;
    spark.sample(0,camera,skillSpark(),layer);
    // Offset each item's cycle without touching gameplay RNG.
    for(unsigned i=0;i<5;i++){
        float age=((tick+p/1280*37+i*18)%90)/90.f;
        float angle=i*2.4f+age*3.f;
        spark.origin[0]=pos[0]+3.f*std::cos(angle);
        spark.origin[1]=pos[1]+3.f*std::sin(angle);
        spark.origin[2]=pos[2]+age*74.f;
        spark.radius=1350.f-470.f*age;
        spark.tint[3]=650.f*age*(1-age);
        spark.sample(0,camera,skillSpark(),layer);
    }
}
template<class Draw>
inline void eachLoot(unsigned desc,Draw draw){
    if(!room::lootBeams())return;
    auto pool=ActorPool::read(desc-0xc08);
    for(unsigned p=pool.start;p<pool.end;p+=1280){
        if(pool.slots.vacant[(p-pool.start)/1280])continue;
        unsigned link=ld32(p+8);
        if(!valid(link,8) || ld32(link+4)!=p+8)continue;
        if(unsigned ink=room::groundItemColor(p))
            draw(p,ink);
    }
}
inline void lootEffects(unsigned desc,const float (&camera)[16],champions::display::Interface& layer){
    eachLoot(desc,[&](unsigned p,unsigned ink){lootBeam(p,ink,camera,unsigned(frame_count()),layer);});
}
// Original mode has no native effect pass. Use the HUD rectangle primitive
// with the same projected shaft endpoints and spark positions.
inline void originalLoot(const Cpu &cpu,bool pal){
    static thread_local std::uint64_t last=~0ull;
    auto tick=frame_count();
    if(last==tick)return;
    last=tick;
    unsigned desc=pal?0x4516c8:0x44fdc8;
    float camera[16];
    std::memcpy(camera,g_ram+desc-0xc88,sizeof camera);
    if(!bridge::sceneLens(camera).scale)return;
    champions::display::Interface layer;
    unsigned count=0;
    eachLoot(desc,[&](unsigned p,unsigned ink){
        if(count>=24)return;
        layer.effects.clear();
        lootBeam(p,ink,camera,unsigned(tick),layer);
        if(layer.effects.empty())return;
        ++count;
        auto &q=layer.effects.front();
        float sx=pal?.625f:.5f,sy=pal?.875f:1.f;
        float x=320+sx*(q.p[2].x+q.p[3].x)*.5f,y=224+sy*q.p[2].y;
        float X=320+sx*(q.p[0].x+q.p[1].x)*.5f,Y=224+sy*q.p[0].y;
        unsigned rgb=0;
        for(int k=0;k<24;k+=8)rgb|=std::min(255u,2*((ink>>k)&255))<<k;
        auto rect=[&](float u,float v,int width,int height,unsigned alpha){
            room::beamRect(cpu,int(std::round(u))-width/2,int(std::round(v)),width,height,
                           rgb|(std::min(alpha,128u)<<24));
        };
        int steps=std::clamp(int((y-Y)/4),1,14);
        for(int j=0;j<steps;j++){
            float a=float(j)/steps,b=float(j+1)/steps;
            float u=x+(X-x)*(a+b)*.5f,v=std::round(y+(Y-y)*b);
            int h=int(std::round(y+(Y-y)*a)-v);
            if(h<=0)continue;
            rect(u,v,8,h,unsigned(33*(1-a)));
            rect(u,v,2,h,unsigned(123*(1-a)));
        }
        for(unsigned i=2;i<layer.effects.size();i++){
            auto &s=layer.effects[i];
            rect(320+sx*(s.p[0].x+s.p[3].x)*.5f,224+sy*(s.p[0].y+s.p[3].y)*.5f,
                 2,2,s.p[0].color>>24);
        }
    });
}
// At sceneSubmit the effect routine still owns its projected matrix at
// sp, the VIF in s4 and the texture in a2. Only the three Gate calls
// have the casting routine's faded RGB values above this stack frame.
inline void submitGate(const Cpu& c,bool pal){
    unsigned sp=c.r[29].w[0],mesh=c.r[20].w[0],tex=c.r[6].w[0];
    if(!valid(sp,182))return;
    unsigned caller=ld32(sp+152);
    if(pal ? (caller!=0x1f3ea4 && caller!=0x1f3f2c && caller!=0x1f3fd8)
           : (caller!=0x1f311c && caller!=0x1f31a4 && caller!=0x1f3250))return;
    if(!valid(mesh,4992) || !valid(tex,24) || ld32(tex)!=0x00320050)return;
    auto image=effectTexture(tex);
    auto& effects=ui::source.pending.effects;
    if(!image || effects.size()+96>8192)return;
    float m[16];
    std::memcpy(m,g_ram+sp,sizeof m);
    unsigned color=0x80000000u;
    for(unsigned i=0;i<3;i++)color|=std::min(255u,unsigned(ld16(sp+176+2*i)))<<(8*i);
    // cylinder.vif has six stacked strips, each with sixteen pairs of
    // vertices. The seam reuses the first pair with the final U coordinate.
    // UV slot 33 repeats the previous corner to restart the strip.
    for(unsigned band=0;band<6;band++){
        unsigned strip=mesh+384+band*768;
        if(ld32(strip)!=0x04000020 || ld32(strip+4)!=0x69208000 || ld32(strip+556)!=0x6523c081)return;
        champions::display::LayerQuad q{};
        q.image=image;q.additive=true;
        for(unsigned j=0;j<34;j++){
            // The scatter table puts vertex 2 at the far side of the seam.
            unsigned index=j>=32?j-32:j==31?2:j<2?j:j+1;
            unsigned v=strip+8+6*index,uv=strip+560+4*(j==33?34:j);
            auto project=[&](int k){
                float f=m[12+k];
                for(unsigned a=0;a<3;a++)f+=std::int16_t(ld16(v+a*2))*m[a*4+k]/16.f;
                return f;
            };
            float d=project(3);
            if(!(d>1 && d<10000))return;
            float x=project(0)/d,y=project(1)/d,z=std::ldexp(project(2)/d,-46)/65535.f;
            if(!(std::abs(x)<2400 && std::abs(y)<1400 && std::isfinite(z)))return;
            q.p[2+(j&1)]={x,y,ld16(uv)/16.f,ld16(uv+2)/16.f,color,std::clamp(z,0.f,1.f)};
            if(j&1){
                if(j>1)effects.push_back(q);
                q.p[0]=q.p[2];q.p[1]=q.p[3];
            }
        }
    }
}
inline void sceneEffects(unsigned desc){
    if(!directModels() || !desc || !valid(ld32(desc),56))return;
    unsigned delta=desc==0x4516c8?0x2a00:0;
    unsigned textures=0x7d8a80+delta;
    ParticleInput pool;
    pool.table=0x82c490+delta;
    float camera[16];
    std::memcpy(camera,g_ram+desc-0xc88,sizeof camera);
    if(!bridge::sceneLens(camera).scale)return;
    std::shared_ptr<ui::Texture> atlas;
    unsigned pages=0;
    static const bool trace=os::env("RTA_PARTICLE_STATS")=="1";
    using Clock=std::chrono::steady_clock;
    ParticleStats counts;
    Clock::duration extraction{};
    auto& layer=ui::source.pending;
    auto before=layer.effects.size();
    for(unsigned i=0;i<=16;++i){
        unsigned set=i?0x7e1d50+delta+(i-1)*312:desc-0x330;
        if(i && !ld32(set+304))continue;
        pool.read(set);
        if(!pool.count)continue;
        if(!atlas)atlas=effectTexture(ld32(textures+12));
        if(!atlas)break;
        if(!i)std::copy_n(camera,16,pool.basis);
        else{
            float local[12];
            std::memcpy(local,g_ram+set+256,sizeof local);
            bridge::Models::Pose pose{};
            bridge::Models::project(pose,local,camera);
            std::copy_n(pose.base,16,pool.basis);
        }
        pages+=pool.count;
        auto start=trace?Clock::now():Clock::time_point{};
        particles(pool,atlas,trace?&counts:nullptr);
        if(trace)extraction+=Clock::now()-start;
    }
    auto emitted=layer.effects.size()-before;
    companionBursts(camera);
    lootEffects(desc,camera,layer);
    room::effectCount.store(unsigned(layer.effects.size()),std::memory_order_relaxed);
    auto start=trace?Clock::now():Clock::time_point{};
    if(layer.effects.size()>layer.authoredEffects)
        champions::display::orderParticles(std::span(layer.effects).subspan(layer.authoredEffects));
    if(trace){
        auto ordering=Clock::now()-start;
        unsigned alpha=0,additive=0;
        // Sum the billboard rectangles, including overlap and offscreen area.
        // Field Y is half-height. This is a proxy, not a GPU fragment count.
        double area=0;
        for(auto j=layer.authoredEffects;j<layer.effects.size();++j){
            auto& q=layer.effects[j];
            if(q.additive)++additive;else ++alpha;
            area+=2.*std::abs(q.p[3].x-q.p[0].x)*std::abs(q.p[3].y-q.p[0].y);
        }
        using Us=std::chrono::duration<double,std::micro>;
        std::fprintf(stderr,"[particles] frame=%u pages=%u slots=%u sampled=%u definitions=%u emitted=%zu alpha=%u additive=%u area=%.0f extract_us=%.2f order_us=%.2f\n",
            unsigned(frame_count()),pages,counts.slots,counts.sampled,counts.definitions,emitted,
            alpha,additive,area,Us(extraction).count(),Us(ordering).count());
    }
    std::shared_ptr<ui::Texture> ribbon;
    unsigned active=0;
    for(unsigned i=0;i<64;++i){
        unsigned p=0x82cd00+delta+i*1040;
        if(!ld16(p+1024) || ld8(p+1028)==ld8(p+1029))continue;
        if(!ribbon)ribbon=effectTexture(ld32(textures+28));
        if(!ribbon)break;
        trail(p,desc-0x120,ribbon);
        ++active;
    }
    static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
    if(stats && frame_count()%100==0)
        std::fprintf(stderr,"[simulation-effects] pages=%u trails=%u quads=%zu\n",
                     pages,active,ui::source.pending.effects.size());
}

// Capture the layout helper's resolved corners before the caller recycles
// its registers. An interlaced sprite has two sets of texture coordinates.
struct Layout {
    unsigned caller{},color{},count{};
    std::uint64_t clip{};
    ui::Sprite quads[2]{};
};
inline Layout layout;
inline void beginQuad(unsigned color,unsigned caller,std::uint64_t clip=0x07ff000007ff0000ull){
    if(!directModels())return;
    layout.caller=caller;layout.count=0;layout.color=color;layout.clip=clip;
}
inline void finishQuad(const Cpu& c){
    if(!directModels() || !layout.caller)return;
    auto reg=[&](unsigned i){return c.r[i].w[0];};
    auto add=[&](unsigned a,unsigned b,unsigned u,unsigned v){
        unsigned x=reg(a),y=reg(b),st=reg(u),end=reg(v);
        unsigned l=unsigned(layout.clip),t=unsigned(layout.clip>>32);
        layout.quads[layout.count++]={{},layout.color,x&65535,x>>16,st&16383,(st>>16)&16383,
            y&65535,y>>16,end&16383,(end>>16)&16383,l&2047,t&2047,((l>>16)&2047)+1,((t>>16)&2047)+1};
    };
    layout.count=0;
    if(reg(7)==5 && reg(8)==34){
        add(5,6,10,11); // A progressive target samples the source once.
    }else if(reg(7)==reg(6)+64)add(3,4,8,9);
    else add(5,7,8,9);
}
inline void drawLayout(unsigned texture){
    auto& list=ui::source.pending;
    layout.caller=0;
    if(!layout.count || list.sprites.size()+layout.count>8192){++list.dropped;return;}
    std::shared_ptr<const ui::Texture> image=texture?effectTexture(texture):ui::white();
    if(!image && valid(texture,8)){
        bool second=texture>=0x100040 && ld32(texture-64)==ld32(texture) && ld16(texture-58)==ld16(texture+6);
        image=ui::loading.match(ld32(texture),ld16(texture+6)*16,second);
    }
    if(!image){++list.dropped;return;}
    for(unsigned i=0;i<layout.count;++i){
        auto q=layout.quads[i];q.image=image;list.sprites.push_back(ui::widget(q));
        auto& sprite=list.sprites.back();
        sprite.compactDrop=drop::icon(texture);
        if(drop::slice.X>drop::slice.x){
            auto s=drop::slice;
            sprite.x=s.x;sprite.X=s.X;sprite.y=s.y;sprite.Y=s.Y;
            sprite.u=0;sprite.U=float(image->width);
            sprite.compactDrop=true;
        }
    }
}
// Text colour and scissor can change within a single font run.
struct TextRun {
    unsigned caller{},color{0x80808080},uv{};
    bool leftAligned{};
    std::uint64_t clip{0x07ff000007ff0000ull};
    std::vector<champions::display::Widget> glyphs;
};
inline TextRun run;
inline void ink(unsigned color,unsigned caller){
    if(!directModels())return;
    // The save browser can emit title glyphs after closing the previous
    // text run. Its next colour command starts a fresh nine-qword header,
    // replacing those unsubmitted glyphs before the original draw.
    if(!run.glyphs.empty() && (caller==0x180628 || caller==0x180bd0)){
        const bool pal=caller==0x180bd0;
        const unsigned browser=ld32(pal?0x88fda0:0x88d3a0);
        if((browser==3 || browser==4) && ld32(pal?0x7d5fcc:0x7d35cc)==9)
            run.glyphs.clear();
    }
    run.color=color;run.caller=caller;
}
inline void scissor(std::uint64_t rect){if(directModels())run.clip=rect;}
inline void firstUV(unsigned uv){if(directModels())run.uv=uv;}
inline void glyph(unsigned xy,unsigned end,unsigned last,unsigned packet){
    if(drop::text.active){
        xy=drop::text(xy);
        last=drop::text(last);
        st32(packet+8,xy);
        st32(packet+24,last);
    }
    if(!directModels() || run.glyphs.size()>=8192)return;
    unsigned l=unsigned(run.clip),t=unsigned(run.clip>>32);
    run.glyphs.push_back(ui::widget({{},run.color,xy&65535,xy>>16,run.uv&16383,(run.uv>>16)&16383,
        last&65535,last>>16,end&16383,(end>>16)&16383,l&2047,t&2047,((l>>16)&2047)+1,((t>>16)&2047)+1}));
    run.glyphs.back().compactDrop=drop::text.active;
    run.glyphs.back().leftAligned=run.leftAligned;
}
void typeset(unsigned texture,std::span<champions::display::Widget> glyphs);
float hdBodyWidth(std::string_view text,bool pal);
bool hdFontReady(unsigned rows);
void hdFontPage(unsigned rows,std::span<std::uint32_t> page);
bool hdHeading(unsigned color,bool medium,float y);
inline void drawText(unsigned texture){
    auto& list=ui::source.pending;
    auto image=effectTexture(texture);
    auto first=list.sprites.size();
    if(!list.text(run.glyphs,image))++list.dropped;
    else if(visual::flags()&visual::scalable)
        typeset(texture,std::span(list.sprites).subspan(first));
    run.glyphs.clear();run.clip=0x07ff000007ff0000ull;
}
// These primitives come from the minimap and effect layout routines.
// Hold corners until the shared texture lookup has completed.
struct Shape {
    unsigned caller{},color{},uv{},n{},size{};
    bool additive{};
    ui::LayerQuad q{};
    std::vector<ui::LayerQuad> ready;
    void start(unsigned end,unsigned tint,unsigned vertices){
        if(!directModels())return;
        if(caller!=end)ready.clear();
        map=vertices==4 || vertices==3;
        caller=end;color=tint;size=vertices;n=uv=0;
    }
    void corner(std::uint64_t pos,unsigned st,unsigned vertices){
        uv=st;size=vertices;point(pos);
    }
    void point(std::uint64_t pos){
        if(!caller || n>=size || ready.size()>=8192)return;
        q.p[n++]={float(int(pos&65535)-32768)/16,float(int((pos>>16)&65535)-32768)/16,
                  float(uv&16383)/16,float((uv>>16)&16383)/16,color};
        if(n!=size)return;
        n=0;
        if(size==3)q.p[3]=q.p[2];
        if(size==2){
            q.p[3]=q.p[1];q.p[2]=q.p[0];
            std::swap(q.p[1].y,q.p[2].y);std::swap(q.p[1].v,q.p[2].v);
        }
        q.depth=float((pos>>32)&65535)/65535;
        ready.push_back(q);
    }
    void draw(unsigned texture){
        auto& list=ui::source.pending;
        auto& dest=map?list.map:list.effects;
        std::shared_ptr<const ui::Texture> image=size==3?ui::white():effectTexture(texture);
        if(image && dest.size()+ready.size()<=8192){
            for(auto& part:ready){
                part.image=image;part.additive=!map && additive;
                if(map)part.depth=0;
                dest.push_back(part);
            }
        }else if(!ready.empty())++list.dropped;
        ready.clear();caller=0;
    }
    bool map{};
};
inline Shape shape;
inline void rectangle(unsigned caller,unsigned color,unsigned a,unsigned b,unsigned uv,unsigned end){
    if(!directModels())return;
    beginQuad(color,caller);
    layout.count=1;
    layout.quads[0]={{},color,a&65535,a>>16,uv&16383,(uv>>16)&16383,b&65535,b>>16,
                      end&16383,(end>>16)&16383,0,0,2048,2048};
}
inline void backdrop(const Cpu& c,unsigned caller){
    if(!directModels() || !valid(c.r[29].w[0],28))return;
    rectangle(caller,ld32(c.r[29].w[0]+24),c.r[5].w[0],c.r[4].w[0],0x80008,c.r[10].w[0]);
}
inline void fill(const Cpu& c,unsigned caller){
    rectangle(caller,c.r[21].w[0],c.r[2].w[0],c.r[4].w[0],0,0x100010);
}
inline std::atomic<bool> directDevice{false};
inline unsigned detached{};
inline bool linkedPane{},linkedLoad{};
// The accepted inventory transition outlives the pane on close. The disc
// then raises the world RGB multipliers from black to 0x80. Follow those
// signals only for a confirmed inventory, never an unrelated area fade.
struct InventoryTransition {
    unsigned world{};
    bool released{},hadPanel{};
    std::uint64_t epoch{},first{},last{};
    // The two display buffers drain after the final world gain update.
    static constexpr unsigned fields=2;
    unsigned gains[fields]{};
    unsigned presentedGain(const Roster& r,bool returning){
        // The display banks trail the world multiplier by two fields.
        if(!returning){
            gains[0]=gains[1]=0;
            return 128;
        }
        auto& slot=gains[frame_count()%fields];
        unsigned previous=slot;
        slot=std::min(128u,ld32(r.world-60));
        return previous;
    }
    bool active(const Roster& r) {
        if(!world || epoch!=restoreSerial || world!=ld32(r.world))return false;
        // Closing a pane clears freeze before the RGB ramp finishes.
        // A second freeze without a new pane belongs to Pause. Release
        // both the GS links and the native scene on that very field.
        const bool frozen=ld32(r.pane+0x4994)==1;
        if(released && frozen)return false;
        unsigned gain=ld32(r.world-60);
        if(frozen || (gain<128 && gain==ld32(r.world-56) && gain==ld32(r.world-52)))
            last=frame_count();
        return frame_count()-last<=fields;
    }
    bool observe(const Roster& r,bool turntable){
        // Sell leaves the owner and tab set even after closing. Pause also
        // freezes the world. Require a fresh request or a live inventory
        // before latching the transition, then follow its normal close.
        const bool requested=bridge::inventoryFields || turntable || ld32(r.pane-0x12c);
        if(requested && ld32(r.pane)<4 && ld32(r.pane+24)==0 && ld32(r.pane+0x4994)==1){
            if(released || world!=ld32(r.world) || epoch!=restoreSerial)first=frame_count();
            released=false;
            world=ld32(r.world);
            epoch=restoreSerial;
        }
        if(active(r)){
            if(!ld32(r.pane+0x4994))released=true;
            return true;
        }
        world=0;
        return false;
    }
};
inline InventoryTransition inventoryTransition;

// Sell borrows the inventory owner and pane flags, but keeps the merchant
// artwork. Track that artwork across the borrowed pane and the exit fade.
struct MerchantTransition {
    // Keep just the last complete menu during the disc's closing feedback.
    // Widgets share immutable textures with the in-flight display lists.
    std::vector<champions::display::Widget> menu;
    unsigned world{};
    std::uint64_t epoch{},last{},closing{};
    bool active(const Roster& roster)const{
        return world && world==ld32(roster.world) && epoch==restoreSerial &&
               frame_count()-last<=1 && ld32(roster.pane+0x4994)==1;
    }
    bool observe(const Roster& roster,ui::List& list,unsigned width,unsigned height){
        const auto now=frame_count();
        const bool frozen=ld32(roster.pane+0x4994)==1;
        const bool continuing=active(roster);
        if(!continuing && world)*this={};
        if(!frozen || (!continuing && ld32(roster.pane+24)!=2))return false;
        if(list.merchantBackdrop(float(width),float(height))){
            world=ld32(roster.world);
            epoch=restoreSerial;
            last=now;
            // The last field drops the plaque and both arrows while the labels
            // and divider are still present. Retain the complete composition
            // for that field, never the contents of a Buy or Sell grid.
            auto plaque=[&](const auto& q){
                return !q.layer && q.image && !q.label && q.x<-.75f*width &&
                       q.X<0 && q.X-q.x>.6f*width && q.y<0 && q.Y>0 &&
                       q.Y-q.y>.5f*height;
            };
            if(std::any_of(list.sprites.begin(),list.sprites.end(),plaque))
                menu=list.sprites;
            else if(list.sprites.size()+3==menu.size())
                list.sprites=menu;
            else menu.clear();
            closing=0;
            return true;
        }
        if(!continuing)return false;
        if(!closing)closing=now;
        if(now-closing>=48){*this={};return false;}
        if(!menu.empty()){
            list.sprites=menu;
            list.map.clear();
        }
        last=now;
        return true;
    }
};
inline MerchantTransition merchantTransition;
// The disc also sets its freeze flag for the pause menu. Only follow it
// directly out of a HUD-free movie in the same world and restore epoch.
struct CinematicReturn {
    std::uint64_t epoch{},last{},first{};
    unsigned world{};
    bool movie{},blank{};
    bool observe(unsigned current,bool cinematic,bool frozen,bool skipping){
        const auto now=frame_count();
        const bool follows=current && current==world && epoch==restoreSerial && now==last+1;
        if(skipping || (follows && movie && frozen))first=now;
        blank=skipping || (follows && frozen && (movie || blank) && now-first<90);
        movie=cinematic && !frozen && !skipping;
        world=current;
        last=now;
        epoch=restoreSerial;
        return blank;
    }
};
inline CinematicReturn cinematicReturn;
// Preserve the caller's allocation and writable return address. Native
// rendering has already consumed its inputs before this compatibility stub.
inline bool consumeRecord(Cpu& c,bool pal){
    if(!directModels() || !directDevice.load(std::memory_order_relaxed))return false;
    const unsigned counter=pal?0x6f6a68:0x6f4068;
    unsigned index=ld32(counter),bank=ld32(pal?0x41cdd4:0x41b4d4);
    // The inventory turntable and item highlight share one ordered draw
    // list. Keep the original links while a local pane is being built.
    const auto roster=Roster::from(pal?0x450ac0:0x44f1c0);
    // The archive loader first drains the world for two display fields.
    // Linking world packets into a pane before that fence can strand the
    // producer waiting for GS completion. Only link a resident pane.
    if(linkedPane || (!detached && !merchantTransition.active(roster) &&
       ld32(roster.pane-0x12c) && (ld32(roster.pane)<4 || inventoryTransition.active(roster)))){
        linkedPane=true;
        return false;
    }
    // The loading thread owns its GS list through the final semaphore
    // handshake (USA 3224d8, PAL 3236e4). Keep both banks linked.
    if(!detached && (!ld32(roster.world) || ld8(pal?0x508268:0x506094)==1))linkedLoad=true;
    if(linkedLoad)return false;
    if(bank>1)return false;
    c.r[2].d[0]=0;
    c.budget-=7;
    if(index>=2048)return true;
    auto& layer=ui::source.pending;
    // Widget construction can precede its first link. Use the counts at
    // the previous link so the new run keeps its leading sprites.
    if(detached && bank!=layer.bank)layer.prefix=layer.last;
    layer.bank=bank;
    layer.last={unsigned(layer.map.size()),unsigned(layer.effects.size()),unsigned(layer.sprites.size())};
    unsigned entry=counter-65536+bank*32768+index*16;
    unsigned texture=c.r[6].w[0];
    c.budget-=12;
    if(texture){
        c.budget-=4;
        if((!valid(texture,8) && !skillSprite(texture)) || ld16(texture+4)>=ld32(pal?0x41da90:0x41c190))texture=0;
    }
    st32(counter,index+1);
    st32(entry,c.r[4].w[0]&0x0fffffff);
    st32(entry+4,c.r[8].w[0]);
    st32(entry+8,texture);
    st32(entry+12,0);
    c.r[2].d[0]=entry;
    ++detached;
    return true;
}
// Direct layout receives only the material, logical UI depth and producer.
// The draw pointer is deliberately absent from this interface.
inline void finishLayout(unsigned caller,unsigned texture,unsigned depth){
    auto& sprites=ui::source.pending.sprites;
    auto first=sprites.size();
    if(layout.caller && caller==layout.caller)drawLayout(texture);
    else if(shape.caller && caller==shape.caller)shape.draw(texture);
    else if(run.caller && caller==run.caller)drawText(texture);
    for(auto i=first;i<sprites.size();i++)sprites[i].layer=depth;
    static const bool trace=os::env("RTA_LAYOUT_TRACE")=="1";
    if(trace && first<sprites.size() && frame_count()%100<2){
        const auto& q=sprites[first];
        std::fprintf(stderr,"[layout] frame=%u order=%zu depth=%u label=%u count=%zu xy=%d,%d size=%d,%d tex=%u,%u y=%.3f,%.3f v=%.3f,%.3f\n",
            unsigned(frame_count()),first,depth,unsigned(q.label),sprites.size()-first,
            int(q.x),int(q.y),int(q.X-q.x),int(q.Y-q.y),
            q.image->width,q.image->height,q.y,q.Y,q.v,q.V);
    }
}
inline void submit(const Cpu &c,unsigned equipmentReturn,unsigned playerReturn,unsigned records){
    if((c.r[31].w[0]==0x178bf4 || c.r[31].w[0]==0x178f34) && directModels())
        submitGate(c,c.r[31].w[0]==0x178f34);
    if(linkedPane && directModels()){
        // Read the menu's live transforms and immutable mesh references.
        // Reborn owns material lookup, skinning, lighting and rasterization.
        unsigned first=models.parts;
        // The packet identifies geometry only. Several skins and armour
        // tiers share those strips, so use the same resident pair as gameplay.
        const unsigned tex=c.r[6].w[0],mesh=c.r[16].w[0];
        const bool gear=c.r[31].w[0]==equipmentReturn && valid(mesh,40);
        // Inventory packets bypass attach(). Identify the resident hair or
        // beard pair before resolving shared meshes with multiple colours.
        const auto roster=Roster::from(g_options.pal?0x450ac0:0x44f1c0);
        bool appearance=false;
        if(gear && tex)for(unsigned i=0;i<4 && !appearance;++i){
            const unsigned p=roster.player(i);
            appearance=p && ((mesh==ld32(p+1352) && tex==ld32(p+1368)) ||
                             (mesh==ld32(p+1356) && tex==ld32(p+1364)));
        }
        const auto variant=valid(tex,768)?(std::uint64_t(materialSample(tex,appearance))<<32) |
                                           (gear?signature(mesh):0u):0;
        modelPacket(c.r[4].w[0],variant,appearance);
        if(first<models.parts && !art::library().empty() && c.r[31].w[0]==equipmentReturn){
            constexpr unsigned slots[]={4,10,9,11,12,13,2,0,1,3};
            for(unsigned bank=0;bank<std::size(slots);++bank)for(unsigned i=0;i<4;++i){
                unsigned a=roster.gear+bank*352+i*88,t=ld32(a);
                if(!t || t+ld32(a+76)!=c.r[16].w[0])continue;
                unsigned record=roster.records+i*0x4c30;
                bindItemArt(first,ld32(record+17392+slots[bank]*4),ld32(record+84));
            }
        }
    }else if(!directModels() && mesh::nativeFrame && bridge::enabled() && (visual::flags()&visual::renderer)){
        // Developer comparison with the original overlay.
        modelPacket(c.r[4].w[0]);
    }
    bool capture=target && frame_count()==target && scene.count<scene.bindings.size();
    if(!capture && (directModels() || !bridge::enabled() || c.r[31].w[0]!=equipmentReturn))return;
    Binding temp{};
    auto &b=capture?scene.bindings[scene.count++]:temp;
    b.caller=c.r[31].w[0];
    b.packet=c.r[4].w[0];
    b.texture=c.r[6].w[0];
    b.slot=4;
    if(valid(b.texture,8)){
        b.width=ld16(b.texture);
        b.height=ld16(b.texture+2);
    }
    // The equipment routine retains its VIF in s0 until packet submission.
    if(b.caller==equipmentReturn && valid(c.r[16].w[0],40)){
        b.mesh=c.r[16].w[0];
        b.signature=signature(b.mesh);
        if(valid(b.texture,768))b.textureSample=signature(b.texture+512,256);
        // s5 was saved at sp+56 by this routine before reusing it for TEX.
        unsigned sp=c.r[29].w[0];
        if(valid(sp,80) && ld32(sp+72)==playerReturn){
            unsigned delta=ld32(sp+56)-records;
            if(delta%0x4c30==0 && delta/0x4c30<4)b.slot=delta/0x4c30;
            if(!directModels() && b.slot<4 && b.textureSample && wornCount<64)
                worn[wornCount++]={b.signature,b.textureSample,b.width,b.height,b.slot};
        }
    }
}
inline void view(unsigned p){
    if(!simulationOnly() && (bridge::enabled() || target) && valid(p,48)){
        scene.camera.read(p);
        scene.viewFrame=frame_count();
    }
}
inline void project(const Cpu &c){
    if(!target || frame_count()>target)return;
    for(unsigned i=0;i<4;++i)scene.projection.data[i]=std::bit_cast<float>(c.f[12+i]);
    scene.projection.present=true;
    scene.projectionFrame=frame_count();
}
inline void enemy(unsigned p){
    if(!simulationOnly() && (bridge::enabled() || (target && frame_count()==target)) && valid(p,968))
        scene.enemies[ld8(p+560)].observe(p);
}
// Emulation thread. Convert the row-vector view to a camera pose and
// copy only numeric actor data into the ordered render queue.
inline void snapshot(unsigned records,const char* edition){
    auto& in=bridge::pending;
    unsigned desc=!std::strcmp(edition,"usa-2.00")?0x44fdc8:
                  !std::strcmp(edition,"eu-1.01")?0x4516c8:0;
    if(desc && campaign::kelethin.selected.load() && !campaign::kelethin.onlineSimulation.load() &&
       !std::memcmp(g_ram+desc+0x50,"fay1",5)){
        if(auto p=Roster::from(desc-0xc08).player(0))
            campaign::kelethin.forestPosition(std::bit_cast<float>(ld32(p+16)),std::bit_cast<float>(ld32(p+20)));
    }
    trailCamera=desc?desc-0xcb8+48:0;
    // Logical half extents of the main gameplay camera, before presentation
    // crops the interlaced fields. Unknown editions never claim the frame.
    bool pal=!std::strcmp(edition,"eu-1.01");
    in.terrainLights={};
    in.viewWidth=desc?(pal?512:640):0;
    in.viewHeight=desc?(pal?256:224):0;
    if(mesh::nativeFrame){
        if(visual::nativeStartup)motionReads.begin(desc?ld32(desc):0,frame_count(),restoreSerial,motionClips);
        entities.begin(desc?ld32(desc):0,frame_count(),restoreSerial);
        using champions::EntityKind;
        const auto roster=Roster::from(pal?0x450ac0:0x44f1c0);
        const bool merchant=desc && directModels() && merchantTransition.observe(
            roster,ui::source.pending,in.viewWidth,in.viewHeight);
        const bool inventory=!merchant && ui::source.pending.turntable(float(in.viewWidth),float(in.viewHeight));
        // The first world list after the pane still has the menu camera.
        const bool handoff=inventoryTransition.hadPanel && !inventory && !merchant &&
            desc && inventoryTransition.epoch==restoreSerial && inventoryTransition.world==ld32(roster.world);
        const bool fading=desc && !merchant && inventoryTransition.observe(roster,inventory);
        // The world resumes submitting geometry while still frozen. Keep
        // fading the complete turntable until the game starts its RGB ramp,
        // even when those world packets are detached from the GS.
        inventoryTransition.hadPanel=inventory || (handoff && fading && ld32(roster.pane+0x4994));
        const auto age=frame_count()-inventoryTransition.first;
        unsigned dead=0;
        if(desc && valid(ld32(desc),56))for(unsigned i=0;i<4;i++){
            unsigned hp=roster.records+i*0x4c30+172;
            if(std::bit_cast<float>(ld32(hp+4))>0 && std::bit_cast<float>(ld32(hp))<=0)
                dead|=1u<<i;
        }
        if(room::five::active && room::five::local<room::five::capacity){
            // A parked P4 must not suppress rumble on the local controller.
            const auto& owner=room::five::displaySnapshot(room::five::local);
            dead=owner.valid() && owner.hp<=0;
        }else if(room::joined() && room::seat()<=4 && room::seat())
            dead=(dead>>(room::seat()-1))&1;
        room::deadPads.store(dead,std::memory_order_relaxed);
        auto& uiLayer=ui::source.pending;
        // Keep the ordered inventory pass for the turntable and its closing
        // feedback. Once the disc releases the pane, resume the Reborn world
        // under the disc's rising RGB gain.
        const bool returning=fading && !inventory && !ld32(roster.pane+0x4994);
        uiLayer.worldGain=inventoryTransition.presentedGain(roster,returning);
        // With no active pane the disc blanks the display while a skipped
        // cinematic resets the camera. Apply its subsequent uniform fade
        // to the same native frame instead of switching renderers mid-load.
        const unsigned activeWorld=desc && !fading && !inventory && !linkedLoad &&
            valid(ld32(roster.world),56)?ld32(roster.world):0;
        // The game advances the CUT clock in large steps to drain cues.
        // Hide those poses only after the disc accepts a skip. Keep the
        // original event processing, cleanup and camera fade running.
        const unsigned cut=pal?0x4515e0:0x44fce0;
        const bool skipping=activeWorld && ld8(cut-16) && ld8(cut+12);
        const bool blank=cinematicReturn.observe(activeWorld,
            !detached && uiLayer.sprites.empty() && uiLayer.map.empty(),
            activeWorld && ld32(roster.pane)==~0u && ld32(roster.pane+0x4994)==1,skipping);
        static const bool auditCuts=os::env("RTA_FRAME_AUDIT")=="1";
        if(auditCuts && activeWorld && (ld8(cut-16) || blank))
            std::fprintf(stderr,"[cut-frame] frame=%u clock=%u skip=%d blank=%d\n",
                         unsigned(frame_count()),ld32(cut),int(skipping),int(blank));
        if(activeWorld){
            unsigned gain=ld32(roster.world-60);
            if(blank)
                uiLayer.worldGain=0;
            else if(gain<128 && gain==ld32(roster.world-56) && gain==ld32(roster.world-52))
                uiLayer.worldGain=gain;
        }
        // The game pauses simulation before setting RGB to zero. Fade the
        // exposed world during that interval instead of flashing a full-bright
        // frozen frame followed by black. The disc owns the return ramp.
        if(merchant && merchantTransition.closing){
            auto elapsed=frame_count()-merchantTransition.closing;
            uiLayer.worldGain=std::min(uiLayer.worldGain,128u-4u*unsigned(std::min<std::uint64_t>(32,elapsed+1)));
        }
        uiLayer.opening=fading && !returning && !inventory && !detached;

        ui::source.pending.primeInventory=!merchant && (bridge::inventoryFields || (fading && age<InventoryTransition::fields));
        if(bridge::inventoryFields)--bridge::inventoryFields;
        ui::source.pending.inventoryActive= ((fading && !returning && age>=InventoryTransition::fields) || (inventory && linkedPane)) && !detached &&
            directModels() && directDevice.load(std::memory_order_relaxed);
        // Pane ownership spans the opening and closing world frames too.
        // Those frames already have a native world roster.
        if(!inventory && linkedPane){
            models.poses=models.parts=models.joints=models.previewJoints=models.rejected=0;
            firstJoint=jointCount=currentPose=0;
        }
        // The last inventory list can still contain both background
        // halves after the disc has already released its pose and plinth.
        // Keep the previous complete field through that handoff. Building
        // a portrait from the world rig here changes stance and projection.
        if(((inventory && !models.parts) || (handoff && !returning)) &&
           directModels() && directDevice.load(std::memory_order_relaxed)){
            uiLayer.opening=true;
            uiLayer.primeInventory=true;
        }else rosterActors(desc,inventory);
        if(!inventory){
            auto start=models.poses;
            skyDome(desc);
            models.classify(start,EntityKind::sky);
            residentActors(desc,in.viewWidth,in.viewHeight);
            residentProps(desc,in.viewWidth,in.viewHeight,in.terrainLights);
            start=models.poses;
            placements(desc,in.viewWidth,in.viewHeight);
            models.classify(start,EntityKind::scenery);
        }
        std::fill_n(actorRoots,std::size(actorRoots),0u);
        static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
        if(stats && (packetReads || ui::source.pending.dropped || (detached && frame_count()%100==0)))
            std::fprintf(stderr,"[native-input] frame=%u detached=%u ui=%zu dropped=%u modelPackets=%u\n",
                unsigned(frame_count()),detached,ui::source.pending.sprites.size(),ui::source.pending.dropped,packetReads);
        if(stats && (unsupported || (sampled && frame_count()%100==0)))
            std::fprintf(stderr,"[actions] frame=%u clips=%u unsupported=%u\n",unsigned(frame_count()),sampled,unsupported);
        sampled=unsupported=0;
        packetReads=0;
        // Match each edition's visible game area without sampling DISPLAY2.
        ui::source.pending.outputHeight=desc?(pal?509:447):0;
        ui::source.pending.detached=detached;
        detached=0;
        shape.caller=0;shape.ready.clear();
        run.glyphs.clear();layout.caller=0;
        auto& layer=ui::source.pending;
        const auto prefix=layer.prefix;
        if(!inventory && !linkedPane && !layer.primeInventory && layer.repeatedLayout(float(in.viewHeight))){
            if(os::env("RTA_FRAME_AUDIT")=="1")
                std::fprintf(stderr,"[layout-restart] tick=%llu map=%u/%zu effects=%u/%zu widgets=%u/%zu\n",
                    (unsigned long long)frame_count(),prefix.map,layer.map.size(),prefix.effects,layer.effects.size(),prefix.widgets,layer.sprites.size());
            layer.map.erase(layer.map.begin(),layer.map.begin()+prefix.map);
            layer.effects.erase(layer.effects.begin(),layer.effects.begin()+prefix.effects);
            layer.sprites.erase(layer.sprites.begin(),layer.sprites.begin()+prefix.widgets);
            layer.restarted=true;
        }
        // Resolve split-list offsets before removing any highlight copies.
        layer.compactHighlights(inventory);
        layer.loading=linkedLoad && !layer.detached && !layer.inventoryActive;
        linkedLoad=false;
        linkedPane=false;
        ui::source.pending.authoredEffects=unsigned(ui::source.pending.effects.size());
        if(!inventory)sceneEffects(desc);
        if(stats && frame_count()%300==0)
            std::fprintf(stderr,"[native-art] images=%zu hits=%u resident=%zu\n",
                         ui::source.art.size(),ui::source.artHits,ui::source.cache.size());
        models.link();
        // Inventory suppresses the world pass without despawning the world.
        if(!inventory)entities.finish();
        // Hidden objects can still own a render handle. Send only identity
        // values across the mailbox, never source addresses.
        models.liveIdentities.clear();
        for(auto& item:entities.items)models.liveIdentities.push_back(item.second.identity);
        std::sort(models.liveIdentities.begin(),models.liveIdentities.end());
        ui::source.pending.models=models;
        std::fill_n(models.entity,std::size(models.entity),champions::RenderEntity{});
        std::fill_n(models.identity,std::size(models.identity),0);
        // US logo callback 0x321788 latches startup. The movie service
        // sets completion on normal exit. Start instead sets the skip word.
        // Carry ownership with this exact frame, never poll RAM on the GPU.
        ui::source.pending.scriptedVideo=desc && !pal &&
            ld32(0x506088)==1 && !ld32(0x506084) && !ld32(0x50602c);
        if(desc && ld32(pal?0x4f8a20:0x4f7120)==1)
            ui::source.pending.orderArenaText();
        // The automap camera indexes the large, corner and off presets.
        if(desc)ui::source.pending.mapMode(ld32(pal?0x4f9d00:0x4f8400));
        if(activeWorld && !merchant && !blank && !layer.scriptedVideo){
            fifth::drawCapacity(layer,in.viewWidth,in.viewHeight,room::hudWeight);
            // Focus and pause stop playtime, but the visible HUD still owns
            // the equipped title. Only consume unlock notices during play.
            const bool titled=!layer.loading && !achievements::profile.equipped.empty();
            const bool below=titled && achievements::profile.below;
            if(!layer.loading)
                fifth::drawAchievements(layer,in.viewWidth,in.viewHeight,achievements::title,[]{
                    return comfort::playClock.last==comfort::PlayClock::Clock::time_point{}?
                        std::string{}:achievements::notification();
                },below);
            if(room::five::active)fifth::drawParty(layer,in.viewWidth,in.viewHeight,titled?int(below):-1);
        }
        in.interfaceId=ui::exchange.publish(ui::source.pending);
        models.footCount=models.poses=models.joints=models.previewJoints=models.parts=models.rejected=0;
        firstJoint=jointCount=currentPose=0;
    }
    in.count=0;
    in.wornCount=wornCount;
    std::copy_n(worn,wornCount,in.worn);
    wornCount=0;
    // Area descriptor and relocated WORLD table. Keep guest pointers on the
    // emulation thread. Match both the name and layout against the disc index.
    in.area=0;
    unsigned world=desc?ld32(desc):0;
    if(valid(world,56)){
        in.records=ld32(world);
        in.table=ld32(world+36)-world;
        if(in.records && in.records<=65536 && in.table<=(0x2000000-world) &&
           in.records<=(0x2000000-world-in.table)/60){
            for(unsigned i=0;i<8;i++){
                unsigned ch=ld8(desc+0x50+i);
                if(!ch)break;
                if(ch>='A' && ch<='Z')ch+=32;
                in.area|=std::uint64_t(ch)<<(8*i);
            }
        }
    }
    in.nativeCamera=mesh::nativeFrame;
    auto m=scene.camera.data;
    if(in.nativeCamera){
        // Both supported WORLD descriptors follow the view matrix by
        // 0xcb8 bytes. The CPU projection immediately follows the view.
        in.lens={};
        if(desc){
            unsigned addr=desc-0xcb8;
            float matrix[16];
            std::memcpy(matrix,g_ram+addr+48,sizeof matrix);
            in.lens=bridge::sceneLens(matrix);
            std::memcpy(m.data(),g_ram+addr,48);
        }
    }
    auto& t=in.camera;
    t={{m[0],m[3],m[6]},{m[1],m[4],m[7]},{m[2],m[5],m[8]},{}};
    t.origin=t.rotate({-m[9],-m[10],-m[11]});
    in.view=(in.nativeCamera?in.lens.scale>0:(scene.camera.present && scene.viewFrame+1==frame_count())) &&
            t.rigid() && t.origin.finite();
    // Only the emulation thread sees addresses. A fresh, session-local ID
    // prevents a recycled enemy slot inheriting the previous creature's pose.
    struct Life {unsigned address{};std::uint64_t id{};};
    static Life live[260]{};
    static std::uint64_t serial=0,area=0,lastFrame=0;
    auto frame=frame_count();
    bool reset=area!=in.area || lastFrame+1!=frame;
    if(reset)std::fill_n(live,260,Life{});
    area=in.area;lastFrame=frame;
    bool seen[260]{};
    auto actor=[&](unsigned slot,unsigned model,const Vector<3>& position,unsigned address){
        auto& p=position.data;
        if(!position.present)return;
        seen[slot]=true;
        auto& life=live[slot];
        if(life.address!=address)life={address,++serial};
        in.actors[in.count++]={{p[0],p[1],p[2]},slot,model,life.id};
    };
    for(unsigned i=0;i<4;++i){
        unsigned record=records+i*0x4c30,p=ld32(record+0x43d8);
        in.status[i]={};
        if(valid(p,972) && ld32(p+968)==i){
            auto fraction=[&](unsigned offset){
                float value=std::bit_cast<float>(ld32(record+offset));
                float cap=std::bit_cast<float>(ld32(record+offset+4));
                return std::isfinite(value) && std::isfinite(cap) && cap>0?
                    std::clamp(value/cap,0.f,1.f):0.f;
            };
            in.status[i]={fraction(172),fraction(192),ld8(record+88),1};
            Vector<3> pos;
            pos.read(p+16);
            actor(i,ld32(record+0x54),pos,p);
        }
    }
    if(simulationOnly())return;
    for(unsigned i=0;i<256;++i){
        auto& e=scene.enemies[i];
        if(e.address)actor(i+4,champions::none,e.position,e.address);
        e={};
    }
    for(unsigned i=0;i<260;i++)if(!seen[i])live[i]={};
    for(unsigned i=0;i<128;i++){
        auto& item=pickups[i];
        if(!item.object)continue;
        if(!area || (reset && item.seen+1!=frame && item.seen!=frame) ||
           Pickup::type(item.object,item.table,item.base)!=item.model){
            item={};continue;
        }
        Vector<3> pos;
        pos.read(item.object+16);
        auto& p=pos.data;
        in.actors[in.count++]={{p[0],p[1],p[2]},260+i,item.model,item.identity};
    }
}
} // namespace ps2::scene
