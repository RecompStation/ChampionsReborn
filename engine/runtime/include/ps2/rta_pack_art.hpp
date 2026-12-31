#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace ps2::art {
using Pixel=std::array<std::uint8_t,4>;
using Bytes=std::vector<std::uint8_t>;
struct Entry {
    unsigned id{},w{},h{};
    Bytes b;
    std::vector<Pixel> pixels;
    unsigned u(size_t i)const{unsigned x;std::memcpy(&x,b.data()+i,4);return x;}
    float f(size_t i)const{float x;std::memcpy(&x,b.data()+i,4);return x;}
    bool decode(){
        if(b.size()<48 || b[0]>9)return false;
        for(unsigned i=4;i<40;i+=4)if(!std::isfinite(f(i))||std::abs(f(i))>10000)return false;
        if(b[0]<3){
            w=u(40);h=u(44);
            if(!w || !h || w>2048 || h>2048 || b.size()!=48+4*w*h)return false;
            pixels.resize(w*h);
            for(size_t i=0;i<pixels.size();i++){
                for(unsigned k=0;k<3;k++)pixels[i][k]=b[48+4*i+k]*b[k+1]/255;
                pixels[i][3]=b[51+4*i];
            }
        }else if(b[0]==8){
            if(u(40)<8000 || u(40)>96000 || (u(44)!=1 && u(44)!=2) || (b.size()-48)%(2*u(44)) || f(32)<0 || f(32)>2)return false;
        }else{
            unsigned step=b[0]==9?28:24;
            if((b.size()-40)%step || b.size()>40+49152*step)return false;
            if(b[0]<7 && (b.size()-40)%72)return false;
            for(size_t i=40;i<b.size();i+=step){
                if(b[0]==7 && (i>=40+8*24 || !u(i+4) || u(i+4)>64 || !(f(i+16)>0)))return false;
                if(b[0]==9 && (u(i)>=64 || u(i+4)>1))return false;
                if(b[0]<7){
                    // Joint byte followed by a signed unit normal. Old packs
                    // stored the joint as a little-endian 32-bit integer.
                    if(b[i+20]>=64)return false;
                    int length2=0;
                    for(unsigned k=21;k<24;k++){
                        int x=std::int8_t(b[i+k]);
                        length2+=x*x;
                    }
                    if(length2 && (length2<126*126 || length2>128*128))return false;
                }
                for(unsigned j=b[0]>=7?8:0;j<(b[0]<7?20:step);j+=4)
                    if(!std::isfinite(f(i+j))||std::abs(f(i+j))>10000)return false;
            }
        }
        return true;
    }
};
using Library=std::map<std::string,Entry,std::less<>>;
inline Library read(std::istream& s){
    char magic[4];
    if(!s.read(magic,4)||std::memcmp(magic,"RBA1",4))return {};
    Library result;
    size_t budget=64u<<20;
    while(s.peek()!=EOF){
        unsigned n[2];
        if(!s.read(reinterpret_cast<char*>(n),8)||!n[0]||n[0]>=128||n[1]>budget||result.size()>=4096)return {};
        budget-=n[1];
        std::string key(n[0],0);
        if(!s.read(key.data(),key.size())||result.contains(key))return {};
        auto& e=result[key];
        e.id=unsigned(result.size());
        e.b.resize(n[1]);
        if(!s.read(reinterpret_cast<char*>(e.b.data()),n[1])||!e.decode())return {};
    }
    return result;
}
inline const Library& library(){
    static const Library loaded=[](){
        // A read-only Native Party card lives in an isolated temporary
        // directory. Its art stays beside the launcher's import library.
        const auto party=std::getenv("RTA_NATIVE_PARTY");
        const auto readOnly=std::getenv("RTA_READONLY");
        const bool isolated=party && *party && readOnly && std::strcmp(readOnly,"1")==0;
#ifdef _WIN32
        auto root=isolated?_wgetenv(L"RTA_LOBBY_LIBRARY"):nullptr;
        if(!root || !*root)root=_wgetenv(L"RTA_SAVES");
#else
        auto root=isolated?std::getenv("RTA_LOBBY_LIBRARY"):nullptr;
        if(!root || !*root)root=std::getenv("RTA_SAVES");
#endif
        if(!root || !*root)return Library{};
        std::ifstream file(std::filesystem::path(root).parent_path()/"Reborn.assets",std::ios::binary);
        return read(file);
    }();
    return loaded;
}
inline const Entry* get(const std::string& id,const std::string& slot,unsigned kind){
    if(id.empty()||library().empty())return nullptr;
    auto it=library().find(id+"/"+slot);
    if(it==library().end())return nullptr;
    unsigned type=it->second.b[0];
    return (kind==3?(type>=3&&type<=5):kind==type)?&it->second:nullptr;
}
inline double now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Voice {std::atomic<const Entry*> data{};double cursor{};};
inline Voice voices[12];
inline void play(const Entry* sound){
    if(sound)for(auto& v:voices){
        const Entry* empty=nullptr;
        if(v.data.compare_exchange_strong(empty,sound))break;
    }
}
template<class Mix> inline void audio(Mix& mix){
    for(auto& v:voices)if(auto a=v.data.load(std::memory_order_acquire)){
        unsigned ch=a->u(44);
        size_t pos=48+size_t(v.cursor)*2*ch;
        if(pos+2*ch>a->b.size()){v.cursor=0;v.data.store(nullptr);continue;}
        auto sample=[&](size_t i){int16_t x;std::memcpy(&x,a->b.data()+i,2);return int(x*a->f(32));};
        mix.add(sample(pos),sample(pos+2*(ch-1)));
        v.cursor+=a->u(40)/48000.;
    }
}
struct Burst {const Entry *fx{},*sound{};double start{};float x{},y{},z{};};
inline Burst bursts[32];
struct Clip {std::atomic<const Entry*> anim{};std::atomic<double> start{};};
inline Clip clips[4];
inline void trigger(const std::string& id,unsigned seat,const std::string& phase,float x,float y,float z){
    if(library().empty())return;
    bool cast=phase=="cast";
    auto anim=cast?get(id,"animation",9):nullptr;
    double t=now();
    if(anim && seat<4){clips[seat].start.store(t);clips[seat].anim.store(anim);}
    auto fx=get(id,phase,7);
    auto sound=get(id,cast?"sound":phase+"Sound",8);
    double delay=anim?anim->f(36):0;
    if(!delay){play(sound);sound=nullptr;}
    static unsigned next;
    if(fx||sound)bursts[next++%32]={fx,sound,t+delay,x,y,z};
}
template<class Draw> inline void particles(Draw draw){
    double t=now();
    unsigned budget=2048;
    for(auto& event:bursts){
        float age=float(t-event.start);
        if(age<0)continue;
        play(event.sound);event.sound=nullptr;
        auto a=event.fx;
        if(!a)continue;
        if(age>10){event={};continue;}
        for(unsigned i=40;i<a->b.size();i+=24){
            float fade=1-age/a->f(i+16);
            if(fade<=0)continue;
            unsigned count=a->u(i+4);
            for(unsigned k=0;k<count;k++){
                if(!budget)return;
                --budget;
                float angle=6.2831853f*k/count,r=age*a->f(i+12);
                draw(event.x+std::cos(angle)*r,event.y+std::sin(angle)*r,event.z+age*a->f(i+20),
                     a->b.data()+i,a->f(i+8),fade);
            }
        }
    }
}

inline const Entry* byId(unsigned id){
    if(!id)return nullptr;
    static const auto table=[]{
        std::vector<const Entry*> entries(library().size()+1);
        for(auto& pair:library())entries[pair.second.id]=&pair.second;
        return entries;
    }();
    return id<table.size()?table[id]:nullptr;
}
inline unsigned index(const Entry* e){return e?e->id:0;}
// Apply additive translation and rotation relative to the evaluated game pose.
template<class Rig> bool animate(Rig& rig,unsigned seat){
    if(seat>=4)return false;
    auto a=clips[seat].anim.load();
    if(!a)return false;
    float t=float(now()-clips[seat].start.load());
    bool active=false;
    for(unsigned i=40;i<a->b.size();){
        unsigned joint=a->u(i),rot=a->u(i+4),j=i;
        while(j<a->b.size() && a->u(j)==joint && a->u(j+4)==rot)j+=28;
        unsigned start=i;
        i=j;
        if(joint>=rig.count || t<a->f(start+8) || t>a->f(j-20))continue;
        active=true;
        while(start+28<j && a->f(start+36)<t)start+=28;
        unsigned end=std::min(start+28,j-28);
        float mix=(t-a->f(start+8))/std::max(.00001f,a->f(end+8)-a->f(start+8));
        float q[4]{},dot=0;
        for(unsigned k=0;k<4;k++)dot+=a->f(start+12+k*4)*a->f(end+12+k*4);
        float norm=0;
        for(unsigned k=0;k<4;k++){
            q[k]=(1-mix)*a->f(start+12+k*4)+mix*(rot&&dot<0?-1:1)*a->f(end+12+k*4);
            norm+=q[k]*q[k];
        }
        auto m=rig.bones[joint];
        if(!rot){
            for(unsigned k=0;k<4;k++)for(unsigned l=0;l<3;l++)m[12+k]+=m[l*4+k]*q[l];
        }else if(norm>1e-8f){
            for(float& v:q)v/=std::sqrt(norm);
            auto [x,y,z,w]=q;
            float r[]={1-2*(y*y+z*z),2*(x*y+w*z),2*(x*z-w*y),
                2*(x*y-w*z),1-2*(x*x+z*z),2*(y*z+w*x),
                2*(x*z+w*y),2*(y*z-w*x),1-2*(x*x+y*y)};
            float old[12];std::copy_n(m,12,old);
            for(unsigned k=0;k<12;k++)m[k]=r[k/4*3]*old[k%4]+r[k/4*3+1]*old[k%4+4]+r[k/4*3+2]*old[k%4+8];
        }
    }
    return active;
}
}
