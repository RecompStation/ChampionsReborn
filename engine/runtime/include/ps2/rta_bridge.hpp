#pragma once
#include "champions/render.hpp"
#include "ps2/rta_visual.hpp"
#include <cstring>
#include <unordered_map>
namespace ps2::bridge {
using namespace champions;
struct Lens {float x{},y{},scale{},bias{};};
struct Actor { Vec position; Id slot,model; };
struct Input {
    Transform camera;
    Lens lens;
    Actor actors[260];
    Id count{};
    bool view{};
};
inline thread_local Lens optics;
inline Input pending;
inline const auto mode=os::env("RTA_NATIVE_SCENE");
inline bool enabled(){
    return mode=="1" || (mode!="0" && (visual::flags()&(visual::meshes|visual::renderer|visual::animation)));
}
// VU thread. For static geometry, columns X/Y contain pixel focal lengths.
// W is the unit view axis. XYZF depth is divided by 2^46 before truncation.
inline void calibrate(const unsigned char* ram){
    float m[4][4];
    std::memcpy(m,ram,sizeof m);
    auto axis=[&](int i){return Vec{m[0][i],m[1][i],m[2][i]};};
    auto w=axis(3);
    if(!(std::abs(w.dot(w)-1)<.002f && std::abs(m[3][3])<.01f))return;
    Lens l{std::sqrt(axis(0).dot(axis(0))),std::sqrt(axis(1).dot(axis(1))),
           std::ldexp(m[3][2],-46),std::ldexp(axis(2).dot(w),-46)};
    if(l.x>10 && l.x<10000 && l.y>10 && l.y<10000 &&
       l.scale>1 && l.scale<1.e9f && l.bias<=0 && l.bias>-65536)optics=l;
}
inline void finish(Input& input){input.lens=optics;optics={};}

// The native renderer consumes the same indexed group as the scene graph.
// Stream immediately, while the original texture and palette are resident.
// The command is valid only for the synchronous GPU submission below.
inline thread_local render::Triangle triangle;
inline thread_local bool submitted=false;
struct Builder {
    // Character draws replay XYZ in a second pass. Only transfer the
    // validated source-strip key on an exact, ordered three-vertex match.
    // Match native distances only to the same quantized XYZ in this frame.
    struct Distance {std::uint64_t key;float depth;Id epoch;};
    std::vector<Distance> distances;
    float pendingDepth{};
    void skin(unsigned x,unsigned y,unsigned z){
        if(!scene || !(pendingDepth>0))return;
        if(distances.empty())distances.resize(32768);
        auto key=(std::uint64_t(x)<<40)|(std::uint64_t(y)<<24)|z;
        distances[(key*0x9e3779b97f4a7c15ull)>>49]={key,pendingDepth,epoch};
        pendingDepth=0;
    }
    struct Match {std::array<std::uint64_t,3> xyz;Id key,epoch;};
    std::vector<Match> table;
    Id epoch{},source{};
    template<class V> Id match(const V* v,Id key){
        if(table.empty()){
            if(!key)return 0;
            table.resize(32768);
        }
        std::array<std::uint64_t,3> a;
        std::uint64_t hash=123;
        for(int i=0;i<3;i++){
            a[i]=(std::uint64_t(v[i].x)<<40)|(std::uint64_t(v[i].y)<<24)|v[i].z;
            hash=(hash^a[i])*0x9e3779b97f4a7c15ull;
        }
        for(unsigned j=0;j<12;++j){
            auto& slot=table[((hash>>49)+j)&32767];
            if(slot.epoch!=epoch){
                if(key)slot={a,key,epoch};
                return 0;
            }
            if(slot.xyz==a){
                if(key && slot.key!=key)slot.key=0;
                return slot.key;
            }
        }
        return 0;
    }
    Scene* scene{};
    std::unordered_map<std::uint64_t,Id> textures;
    Id halfW{},halfH{},last=none;
    std::uint64_t previous{};
    bool alpha{},full{};
    void begin(std::uint64_t frame,bool active){
        scene=active?scenes.begin(frame):nullptr;
        if(++epoch==0){table.clear();distances.clear();epoch=1;}
        textures.clear();halfW=halfH=0;last=none;full=false;
    }
    template<class Context,class VertexIn>
    void append(const Context& c,unsigned attr,const VertexIn* v,Id key){
        if(!scene || full)return;
        if(key && attr==0x35c){match(v,key);return;}
        // Only the main colour pass. Discard sprites, secondary skin passes,
        // blends, masked writes, depth-only draws and small offscreen targets.
        if((attr!=0x15c && attr!=0x11c) || (c.zbuf>>32&1) ||
           (c.test&0x70000)!=0x50000 || c.frame>>32 || ((c.frame>>24)&63)!=2)return;
        auto x=c.xyoffset&65535u,y=(c.xyoffset>>32)&65535u;
        if(x>=32768 || y>=32768)return;
        unsigned w=(32768-x)/16,h=(32768-y)/16;
        if(w<240 || w>768 || h<100 || h>320 || ((c.frame>>16)&63)*64!=w*2 ||
           (halfW && (halfW!=w || halfH!=h)))return;
        for(unsigned i=0;i<3;++i)if(!v[i].z || v[i].z>65535)return;
        int dx=int(v[1].x)-int(v[0].x),dy=int(v[1].y)-int(v[0].y);
        if(std::int64_t(dx)*(int(v[2].y)-int(v[0].y))==std::int64_t(dy)*(int(v[2].x)-int(v[0].x)))return;
        unsigned tw=1u<<((c.tex0>>26)&15),th=1u<<((c.tex0>>30)&15);
        if(tw>1024 || th>1024)return;
        auto& s=*scene;
        if(s.indices.size()>=3*131072 || s.meshes.size()>=32768){full=true;return;}
        halfW=w;halfH=h;
        bool cut=(c.test&1) && ((c.test>>1)&7)!=1;
        Id strip=match(v,0);
        if(last==none || previous!=c.tex0 || alpha!=cut || source!=strip){
            source=strip;
            auto [it,inserted]=textures.emplace(c.tex0,Id(textures.size()));
            last=2*it->second+unsigned(cut);
            if(inserted)for(bool test:{false,true})s.materials.push_back({it->second,tw,th,test,Id((c.tex0>>35)&3),bool((c.tex0>>34)&1)});
            previous=c.tex0;alpha=cut;
            s.meshes.push_back({Id(s.indices.size()),0,last,{},source});
        }
        auto& group=s.meshes.back();
        for(unsigned j=0;j<3;++j){
            auto& p=v[j];
            Vertex a{{float(int(p.x)-32768),float(int(p.y)-32768),float(p.z)},
                     p.u/(16.f*tw),p.v/(16.f*th),{p.r,p.g,p.b,255}};
            // Strip reuse without welding material or UV seams.
            Id id=Id(s.vertices.size());
            for(unsigned n=1;n<=std::min(6u,group.count);++n){
                Id k=s.indices[s.indices.size()-n];
                auto& b=s.vertices[k];
                if(a.position.x==b.position.x && a.position.y==b.position.y &&
                   a.position.z==b.position.z && a.u==b.u && a.v==b.v && a.color==b.color){id=k;break;}
            }
            if(id==s.vertices.size())s.vertices.push_back(a);
            s.indices.push_back(id);++group.count;
        }
        if(visual::flags()&visual::renderer){
            triangle.material=s.materials[group.material];
            for(unsigned j=0;j<3;++j){
                const auto& a=s.vertices[s.indices[s.indices.size()-3+j]];
                auto p=a.position;
                triangle.p[j]={{p.x/16+(32768.f-x)/16,p.y/16+(32768.f-y)/16,p.z},a.u,a.v,a.color,v[j].f};
                triangle.p[j].color[3]=v[j].a;
            }
            submitted=true;
        }
    }
    bool complete(const Input& in){
        if(!scene || full || !halfW || !in.view || !in.lens.scale)return false;
        Scene& s=*scene;
        s.camera={in.camera,in.lens.x/halfW,in.lens.y/halfH};
        if(!s.camera.valid())return false;
        unsigned skinned=0;
        for(auto& v:s.vertices){
            auto p=v.position;
            float d=in.lens.scale/(p.z+.5f-in.lens.bias);
            if(!distances.empty()){
                auto key=(std::uint64_t(p.x+32768)<<40)|(std::uint64_t(p.y+32768)<<24)|Id(p.z);
                auto& sample=distances[(key*0x9e3779b97f4a7c15ull)>>49];
                if(sample.epoch==epoch && sample.key==key &&
                   std::abs(in.lens.scale/sample.depth+in.lens.bias-p.z-.5f)<1.f){
                    d=sample.depth;
                    ++skinned;
                }
            }
            v.position=s.camera.unproject({(p.x+.5f)/(16*halfW),(p.y+.5f)/(16*halfH),d});
            if(!v.position.finite())return false;
        }
        static const bool stats=os::env("RTA_ENGINE_STATS")=="1";
        if(stats && skinned && s.frame%100==0)std::fprintf(stderr,"[native] skinned vertices=%u\n",skinned);
        for(Id i=0;i<s.meshes.size();++i){
            auto& m=s.meshes[i];
            for(Id j=m.first;j<m.first+m.count;++j)m.bounds.add(s.vertices[s.indices[j]].position);
            // Each group owns a disjoint, contiguous vertex range. Give it
            // a local pivot so rotating a mesh does not orbit the world origin.
            Node node{Kind::surface,0,i};
            Vec center=(m.bounds.lo+m.bounds.hi)*.5f;
            node.local.origin=center;
            Id end=i+1<s.meshes.size()?s.indices[s.meshes[i+1].first]:Id(s.vertices.size());
            for(Id j=s.indices[m.first];j<end;++j)s.vertices[j].position=s.vertices[j].position-center;
            m.bounds.lo=m.bounds.lo-center;
            m.bounds.hi=m.bounds.hi-center;
            s.nodes.push_back(node);
        }
        for(Id i=0;i<in.count && i<260;++i){
            auto& a=in.actors[i];
            if(!a.position.finite())continue;
            Node node{a.slot<4?Kind::player:Kind::enemy,0,none,a.slot<4?a.slot:a.slot-4,a.model};
            node.local.origin=a.position;
            s.nodes.push_back(node);
        }
        return true;
    }
};
}
