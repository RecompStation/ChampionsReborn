#pragma once
#include "ps2/os.hpp"
#include "ps2/cpu.hpp"
#include "ps2/memory.hpp"
#include "ps2/system.hpp"
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <fstream>
#include <locale>
#include "ps2/rta_bridge.hpp"

// Read-only scene probes. Guest memory belongs exclusively to the EE thread.
// The GS consumes queued work independently and joins by vblank number on disk.
namespace ps2::scene {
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
inline void submit(const Cpu &c,unsigned equipmentReturn,unsigned playerReturn,unsigned records){
    if(!target || frame_count()!=target || scene.count>=scene.bindings.size())return;
    auto &b=scene.bindings[scene.count++];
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
        }
    }
}
inline void view(unsigned p){
    if((bridge::enabled() || target) && valid(p,48)){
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
    if((bridge::enabled() || (target && frame_count()==target)) && valid(p,968))
        scene.enemies[ld8(p+560)].observe(p);
}
// Emulation thread. Convert the row-vector view to a camera pose and
// copy only numeric actor data into the ordered render queue.
inline void snapshot(unsigned records){
    auto& in=bridge::pending;
    in.count=0;
    auto& m=scene.camera.data;
    auto& t=in.camera;
    t={{m[0],m[3],m[6]},{m[1],m[4],m[7]},{m[2],m[5],m[8]},{}};
    t.origin=t.rotate({-m[9],-m[10],-m[11]});
    in.view=scene.camera.present && scene.viewFrame+1==frame_count() && t.rigid();
    auto actor=[&](unsigned slot,unsigned model,const Vector<3>& position){
        auto& p=position.data;
        if(position.present)in.actors[in.count++]={{p[0],p[1],p[2]},slot,model};
    };
    for(unsigned i=0;i<4;++i){
        unsigned record=records+i*0x4c30,p=ld32(record+0x43d8);
        if(valid(p,972) && ld32(p+968)==i){
            Vector<3> pos;
            pos.read(p+16);
            actor(i,ld32(record+0x54),pos);
        }
    }
    for(unsigned i=0;i<256;++i){
        auto& e=scene.enemies[i];
        if(e.address)actor(i+4,champions::none,e.position);
        e={};
    }
}
} // namespace ps2::scene
