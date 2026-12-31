#pragma once
#include "champions/lighting.hpp"
#include "champions/entities.hpp"
#include "ps2/rta_visual.hpp"
#include <cstring>
#include <unordered_map>
namespace ps2::bridge {
using namespace champions;
using Models=champions::ModelFrame;
using Input=champions::GameSnapshot;
inline thread_local Lens optics;
inline Input pending;
// A Select edge only requests fresh backing fields. The game alone
// decides whether a pane is accepted and can take display ownership.
inline unsigned inventoryFields{};
inline void inventoryInput(unsigned pressed){
    static unsigned previous{};
    if(pressed & ~previous)inventoryFields=2;
    previous=pressed;
}
inline const auto mode=os::env("RTA_NATIVE_SCENE");
inline bool enabled(){
    return visual::nativeStartup || mode=="1" ||
           (mode!="0" && (visual::flags()&(visual::meshes|visual::renderer|visual::animation|visual::enhanced)));
}
// VU thread. For static geometry, columns X/Y contain pixel focal lengths.
// W is the unit view axis. XYZF depth is divided by 2^46 before truncation.
inline void calibrate(const void* ram,bool placed=false){
    float m[4][4];
    std::memcpy(m,ram,sizeof m);
    auto axis=[&](int i){return Vec{m[0][i],m[1][i],m[2][i]};};
    // Some levels leave the unplaced matrix empty. A placed world strip
    // scales the basis by four and adds the translated W times the depth
    // bias. Remove both without depending on the instance rotation.
    float unit=placed?.25f:1.f;
    auto w=axis(3)*unit;
    float norm=w.dot(w);
    if(!(std::abs(norm-1)<.002f && (placed || std::abs(m[3][3])<.01f)))return;
    float bias=std::ldexp((axis(2)*unit).dot(w)/norm,-46);
    Lens l{std::sqrt(axis(0).dot(axis(0)))*unit,std::sqrt(axis(1).dot(axis(1)))*unit,
           std::ldexp(m[3][2],-46)-(placed?m[3][3]*bias:0),bias};
    if(l.x>10 && l.x<10000 && l.y>10 && l.y<10000 &&
       l.scale>1 && l.scale<1.e9f && l.bias<=0 && l.bias>-65536)optics=l;
}
// Numeric camera record from the gameplay thread. The first three
// rows contain the view axes scaled by the horizontal/vertical focal
// lengths, reverse depth slope and forward axis. No VU state is required.
inline Lens sceneLens(const float (&matrix)[16]){
    for(float x:matrix)if(!std::isfinite(x))return {};
    auto column=[&](unsigned j){return Vec{matrix[j],matrix[4+j],matrix[8+j]};};
    auto x=column(0),y=column(1),z=column(2),w=column(3);
    float fx=std::sqrt(x.dot(x)),fy=std::sqrt(y.dot(y));
    if(!(fx>10 && fx<10000 && fy>10 && fy<10000 &&
         std::abs(w.dot(w)-1)<.002f && std::abs(x.dot(y))<.002f*fx*fy &&
         std::abs(x.dot(w))<.002f*fx && std::abs(y.dot(w))<.002f*fy))return {};
    float bias=z.dot(w)/w.dot(w);
    float scale=matrix[14]-bias*matrix[15];
    if(!(scale>1 && scale<6.e7f && bias<=0 && bias>-4096))return {};
    return {fx,fy,scale*16,bias*16};
}
inline void finish(Input& input){
    if(!input.nativeCamera)input.lens=optics;
    optics={};
}

// The native renderer consumes the same indexed group as the scene graph.
// Stream immediately, while the original texture and palette are resident.
// The command is valid only for the synchronous GPU submission below.
inline thread_local render::Triangle triangle;
inline thread_local bool submitted=false;
inline thread_local Vec clipPoints[3];
inline thread_local Id viewport=0,drawKey=0,drawSlot=0;
struct Builder {
    // Character draws replay XYZ in a second pass. Only transfer the
    // validated source-strip key on an exact, ordered three-vertex match.
    // Match native distances only to the same quantized XYZ in this frame.
    // Key clip coordinates by the exact fixed-point vertex consumed by
    // the main pass. This also handles the character's second texture pass.
    struct Clip {std::uint64_t key; Id epoch; Vec point;};
    std::vector<Clip> clips;
    Vec nextClip{};
    static std::uint64_t clipKey(unsigned x,unsigned y,unsigned z){
        return (std::uint64_t(x)<<40)|(std::uint64_t(y)<<24)|z;
    }
    Clip& clipAt(std::uint64_t key){
        return clips[(key*0x9e3779b97f4a7c15ull)>>48];
    }
    void remember(unsigned x,unsigned y,unsigned z){
        if(!scene || !(nextClip.z>0))return;
        if(clips.empty())clips.resize(65536);
        auto key=clipKey(x,y,z);
        clipAt(key)={key,epoch,nextClip};
        nextClip={};
    }
    template<class V> void project(const V* v,unsigned w,unsigned h){
        if(clips.empty())return;
        for(unsigned i=0;i<3;++i){
            auto key=clipKey(v[i].x,v[i].y,v[i].z);
            const auto& a=clipAt(key);
            if(a.epoch!=epoch || a.key!=key || !a.point.finite() || !(a.point.z>0))return;
            // Leave vertices near a rounding boundary on the exact CPU path
            // so different GPU division precision cannot affect coverage.
            for(unsigned j=0;j<2;++j){
                float d=32768.f+16.f*((j?a.point.y:a.point.x)/a.point.z);
                float f=d-float(j?v[i].y:v[i].x);
                if(!(f>.025f && f<.975f))return;
            }
            clipPoints[i]=a.point;
        }
        viewport=0x00800000u|(w<<3)|(h<<13);
    }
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
    struct Match {std::array<std::uint64_t,3> xyz;Id key,epoch,slot;};
    std::vector<Match> table;
    Id epoch{},source{};
    template<class V> Id match(const V* v,Id key,Id index=0){
        drawSlot=0;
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
                if(key)slot={a,key,epoch,index};
                return 0;
            }
            if(slot.xyz==a){
                if(key && slot.key!=key)slot.key=0;
                if(key && slot.slot!=index)slot.slot=0;
                drawSlot=slot.slot;
                return slot.key;
            }
        }
        return 0;
    }
    Scene* scene{};
    std::unordered_map<std::uint64_t,Id> textures;
    Id halfW{},halfH{},last=none;
    std::uint64_t previous{};
    lighting::Frame lightingFrame;
    lighting::Light emitters[48]{};
    unsigned emitterCount=0;
    void effects(const Input *in,const Scene* terrain=nullptr,std::span<const render::Image> images={},
                 std::uint64_t revision=0,lighting::Environment sky={}){
        auto flags=visual::flags();
        lightingFrame.ready=false;
        if(in && (flags&visual::enhanced)){
            lightingFrame.build(*scene,in->lens.scale,in->lens.bias,{-.48f,-.37f,.78f},
                (flags&visual::reflections) || ((flags&visual::castShadows) && !(flags&visual::gpuShadows)),flags&visual::economy,terrain,images,revision,sky,flags&visual::renderer);
            for(unsigned j=0;j<emitterCount;++j){
                auto light=emitters[j];
                light.position=lightingFrame.position(light.position,float(halfW),float(halfH));
                lightingFrame.add(light);
            }
        }
        emitterCount=0;
    }
    // Additive textured particles give a light for one frame. Discard UI,
    // full-screen effects, uncoloured quads and the secondary character pass.
    template<class C,class V> void emitter(const C& c,unsigned attr,const V* v){
        if(!(visual::flags()&visual::dynamic) || emitterCount>=48 || !halfW ||
           (attr&0x50)!=0x50 || (attr&7)==6 || (c.test&0x70000)!=0x50000 ||
           ((c.alpha&255)!=0x48 && (c.alpha&255)!=0x68) ||
           c.frame>>32 || ((c.frame>>16)&63)*64!=halfW*2)return;
        Vec center{};
        for(int i=0;i<3;++i){
            if(v[i].z<64 || v[i].z>65535)return;
            center=center+Vec{float(int(v[i].x)-32768)/16+halfW,float(int(v[i].y)-32768)/16+halfH,float(v[i].z)};
        }
        auto& a=v[0];
        if(std::max({a.r,a.g,a.b})<65 || std::max({a.r,a.g,a.b})-std::min({a.r,a.g,a.b})<12)return;
        emitters[emitterCount++]={center*(1.f/3),Vec{float(a.r),float(a.g),float(a.b)}*.13f,48.f};
    }
    bool alpha{},full{};
    void begin(std::uint64_t frame,bool active){
        scene=active?scenes.begin(frame):nullptr;
        if(++epoch==0){table.clear();distances.clear();clips.clear();epoch=1;}
        textures.clear();halfW=halfH=0;last=none;full=false;
    }
    template<class Context,class VertexIn>
    void append(const Context& c,unsigned attr,const VertexIn* v,Id key,Id instance=0,Id index=0){
        if(!scene || full)return;
        emitter(c,attr,v);
        if(key && attr==0x35c){match(v,key,index);return;}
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
        if(last==none || previous!=c.tex0 || alpha!=cut || source!=strip || s.meshes.back().instance!=(instance&0xfffff) || s.meshes.back().tint!=(instance>>20)){
            source=strip;
            auto [it,inserted]=textures.emplace(c.tex0,Id(textures.size()));
            last=2*it->second+unsigned(cut);
            if(inserted)for(bool test:{false,true})s.materials.push_back({it->second,tw,th,test,Id((c.tex0>>35)&3),bool((c.tex0>>34)&1)});
            previous=c.tex0;alpha=cut;
            s.meshes.push_back({Id(s.indices.size()),0,last,{},source,instance&0xfffff,instance>>20});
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
        auto flags=visual::flags();
        if(flags&(visual::renderer|visual::enhanced)){
            triangle.material=s.materials[group.material];
            for(unsigned j=0;j<3;++j){
                const auto& a=s.vertices[s.indices[s.indices.size()-3+j]];
                auto p=a.position;
                triangle.p[j]={{p.x/16+(32768.f-x)/16,p.y/16+(32768.f-y)/16,p.z},a.u,a.v,a.color,v[j].f};
                triangle.p[j].color[3]=v[j].a;
            }
            if(flags&visual::enhanced)
                lightingFrame.shade(triangle,float(w),float(h),strip!=0,flags&visual::dynamic,
                                    flags&visual::castShadows,flags&visual::reflections,flags&visual::mist);
            drawKey=strip;
            viewport=0;
            // Preserve the half-line field offset on interlaced frames.
            if(!(x&15) && !(y&7))project(v,w,(32768-y)/8);
            submitted=true;
        }
    }
    // Native actor geometry contributes to shadows, lights and scene export
    // even when neither legacy skin pass reaches append().
    template<class Batch> void appendActor(const Batch& b,Id w,Id h,Id image,Id tw,Id th){
        if(!scene || full || b.sky || b.count<3 || b.count>83 || !tw || !th ||
           !w || !h || (halfW && (halfW!=w || halfH!=h)))return;
        auto& s=*scene;
        if(s.indices.size()+3*b.count>3*131072 || s.meshes.size()>=32768){full=true;return;}
        Id first=Id(s.indices.size());
        Id indices[84];
        std::fill_n(indices,84,none);
        for(Id i=2;i<b.count;++i){
            if(b.corners[i].restart)continue;
            for(Id j:{i-2+(i&1),i-1-(i&1),i}){
                auto& v=b.corners[j];
                if(indices[j]==none){
                    indices[j]=Id(s.vertices.size());
                    s.vertices.push_back({{float(int(v.x)-32768),float(int(v.y)-32768),float(v.z)},
                        (v.u&16383)/(16.f*tw),(v.v&16383)/(16.f*th),{128,128,128,255}});
                }
                s.indices.push_back(indices[j]);
            }
        }
        if(s.indices.size()==first)return;
        halfW=w;halfH=h;
        last=none;
        auto [it,added]=textures.emplace(0xffffabcd00000000ull|image,Id(textures.size()));
        if(added)for(bool cut:{false,true})s.materials.push_back({it->second,tw,th,cut,0,false});
        s.meshes.push_back({first,Id(s.indices.size())-first,2*it->second,{},b.key});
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
        for(Id i=0;i<in.count && i<260+128;++i){
            auto& a=in.actors[i];
            if(!a.position.finite())continue;
            Node node{a.slot<4?Kind::player:a.slot<260?Kind::enemy:Kind::pickup,
                      0,none,a.slot<4?a.slot:a.slot<260?a.slot-4:a.slot-260,a.model};
            node.local.origin=a.position;
            node.identity=a.identity;
            s.nodes.push_back(node);
        }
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
        return true;
    }
};
}
