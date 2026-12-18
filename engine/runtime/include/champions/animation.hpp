#pragma once
#include "scene.hpp"
#include <span>

namespace champions::animation {
using Four=std::array<float,4>;
// Little-endian 16-bit words, most significant bit first within each word.
struct Bits {
    std::span<const std::uint8_t> bytes;
    unsigned pos=0;
    bool valid=true;
    unsigned take(unsigned n){
        if(!n || n>16 || (pos+n+15ull)/16*2>bytes.size()){valid=false;return 0;}
        unsigned i=pos/16*2,shift=pos%16;
        unsigned x=(unsigned(bytes[i])|unsigned(bytes[i+1])<<8)<<16;
        if(shift+n>16)x|=unsigned(bytes[i+2])|unsigned(bytes[i+3])<<8;
        pos+=n;
        return (x<<shift)>>(32-n);
    }
    Four vector(bool translation,float scale){
        unsigned width=take(4)+1,sign=1u<<(width-1);
        Four v{};
        for(int k=0;k<(translation?3:4);++k)v[k]=(int(take(width)^sign)-int(sign))*scale;
        return v;
    }
};
struct Key {
    Id frame,joint;
    bool translation;
    Four velocity;
};
inline Key next(Bits& bits,Id frame){
    bool t=bits.take(1)!=0;
    Id joint=bits.take(6);
    return {frame,joint,t,bits.vector(t,t?1.f/256:1.f/131072)};
}
struct Channel {
    Four value{},velocity{};
    unsigned frame{};
    Four sample(float time)const{
        Four v;
        for(int k=0;k<4;++k)v[k]=value[k]+velocity[k]*(time-frame);
        return v;
    }
    void apply(const Key& key){
        value=sample(float(key.frame));velocity=key.velocity;frame=key.frame;
    }
};
struct Joint {
    Id parent=none;
    Vec inverseBind;
    Channel translation,rotation;
};
inline Transform pose(Vec p,Four q){
    float w=q[0],x=q[1],y=q[2],z=q[3];
    float n=w*w+x*x+y*y+z*z;
    if(!(n>1.e-12f)){Transform t;t.origin=p;return t;}
    float s=2.f/n;
    return {{1-s*(y*y+z*z),s*(x*y+w*z),s*(x*z-w*y)},
            {s*(x*y-w*z),1-s*(x*x+z*z),s*(y*z+w*x)},
            {s*(x*z+w*y),s*(y*z-w*x),1-s*(x*x+y*y)},p};
}
struct Rig {
    std::vector<Joint> bones;
    std::vector<Key> keys;
    Id frames{};
    bool load(std::span<const std::uint8_t> data){
        if(data.size()<20 || data.size()>16777216)return false;
        auto word=[&](Id i){return unsigned(data[i])|(unsigned(data[i+1])<<8);};
        auto read=[&](Id i){return word(i)|(word(i+2)<<16);};
        auto n=read(0),length=read(4),start=read(8),bind=read(12),tree=read(16);
        if(!n || n>64 || !length || length>65535 || start>=data.size() ||
           bind+8ull*n>start || tree+std::uint64_t(n)>start || start%2)return false;
        Rig result;
        result.frames=length;
        Bits bits{data.subspan(start)};
        Id stack[64]{},depth=0;
        for(Id i=0;i<n;++i){
            Id level=data[tree+i];
            if(level>=64 || level>depth)return false;
            depth=level+1;
            stack[level]=i;
            auto offset=[&](Id j){return std::int16_t(word(bind+8*i+j*2))/64.f;};
            Joint bone;
            bone.parent=level?stack[level-1]:none;
            bone.inverseBind={offset(0),offset(1),offset(2)};
            bone.translation.value=bits.vector(true,1.f/64);
            bone.rotation.value=bits.vector(false,1.f/4096);
            result.bones.push_back(bone);
        }
        unsigned frame=0;
        while(bits.valid){
            frame+=bits.take(8);
            if(frame>=length && bits.valid){*this=std::move(result);return true;}
            Key key=next(bits,frame);
            if(key.joint>=n || result.keys.size()>=1048576)return false;
            result.keys.push_back(key);
        }
        return false;
    }
    bool evaluate(float time,std::span<Transform> palette)const{
        if(!frames || bones.empty() || bones.size()>64 || palette.size()<bones.size() || !std::isfinite(time))return false;
        time=std::clamp(time,0.f,float(frames-1));
        std::array<Joint,64> state;
        std::copy(bones.begin(),bones.end(),state.begin());
        for(auto& k:keys){
            if(k.frame>time)break;
            if(k.joint>=bones.size())return false;
            auto& b=state[k.joint];
            (k.translation?b.translation:b.rotation).apply(k);
        }
        for(Id i=0;i<bones.size();++i){
            auto& b=state[i];
            if(b.parent!=none && b.parent>=i)return false;
            auto t=b.translation.sample(time);
            Transform local=pose({t[0],t[1],t[2]},b.rotation.sample(time));
            palette[i]=b.parent==none?local:palette[b.parent].compose(local);
        }
        for(Id i=0;i<bones.size();++i)palette[i].origin=palette[i].point(bones[i].inverseBind);
        return true;
    }
};
struct Skin {
    struct Weight { Id bone;unsigned value; };
    Weight weights[4]{};
    unsigned count{},total{};
    bool add(Id bone,unsigned value){
        if(count==4 || value>255-total || bone>=64)return false;
        weights[count++]={bone,value};total+=value;return true;
    }
    bool deform(Vec position,std::span<const Transform> palette,Vec& result)const{
        if(total!=255)return false;
        Vec p{};
        for(unsigned i=0;i<count;++i){
            auto w=weights[i];
            if(w.bone>=palette.size())return false;
            p=p+palette[w.bone].point(position)*(w.value/255.f);
        }
        result=p;return result.finite();
    }
    // Same influences for a live palette already composed with projection.
    template<class Row> bool project(Four position,Row row,Four& out)const{
        if(total!=255)return false;
        out={};
        for(unsigned i=0;i<count;++i)for(unsigned j=0;j<4;++j){
            auto r=row(weights[i].bone,j);
            float factor=position[j]*weights[i].value;
            for(unsigned k=0;k<4;++k)out[k]+=r[k]*factor;
        }
        for(float x:out)if(!std::isfinite(x))return false;
        return true;
    }
};
}
