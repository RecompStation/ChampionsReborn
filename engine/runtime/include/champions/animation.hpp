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
// Solve a two-link chain in the authored bend plane. Preserve both lengths
// and reject singular or unreachable targets instead of stretching the skin.
inline bool bend(Vec hip,Vec knee,Vec ankle,Vec goal,Vec& result){
    auto a=knee-hip,b=ankle-knee,line=goal-hip;
    float d=std::sqrt(line.dot(line));
    if(!(d>.001f))return false;
    auto axis=line*(1/d);
    float x=(a.dot(a)-b.dot(b)+d*d)/(2*d);
    float h=a.dot(a)-x*x;
    auto plane=a-axis*a.dot(axis);
    if(!(h>.0001f && plane.dot(plane)>.0001f))return false;
    result=hip+axis*x+plane.unit()*std::sqrt(h);
    return result.finite();
}
inline Transform swing(Vec origin,Vec dest,Vec from,Vec to){
    Vec a=from.unit(),b=to.unit(),v=a.cross(b);
    auto rotation=pose({},Four{1+a.dot(b),v.x,v.y,v.z});
    rotation.origin=dest-rotation.rotate(origin);
    return rotation;
}
struct Foot {
    Id pose{},first{},end{};
    Transform model;
    Vec rest[5]{};
    template<class Joints,class Height> bool place(Joints* joints,Height height)const{
        if(end<first+3 || end>first+4 || end>=64)return false;
        Transform old[5];
        Vec anchor[5];
        unsigned last=end-first;
        for(unsigned i=0;i<=last;i++){
            auto m=joints[first+i].m;
            auto column=[&](int j,float s){return Vec{m[j]*s,m[j+4]*s,m[j+8]*s};};
            old[i]={column(0,1.f/4096),column(1,1.f/4096),column(2,1.f/4096),column(3,1.f/64)};
            anchor[i]=old[i].point(rest[i]);
        }
        auto toe=model.point(anchor[last]);
        float scale=model.z.z;
        if(!(scale>0 && toe.finite() && std::abs(anchor[last].z)<5))return false;
        float lift=(height(toe,model.origin.z,scale)-model.origin.z)/scale;
        if(!(std::abs(lift)>.1f && std::abs(lift)<4))return false;
        lift*=std::clamp(1-std::abs(anchor[last].z)/5,0.f,1.f);
        Vec hip=anchor[0],knee=anchor[1],ankle=anchor[2],solved;
        Vec offset{0,0,lift};
        if(!bend(hip,knee,ankle,ankle+offset,solved))return false;
        old[0]=swing(hip,hip,knee-hip,solved-hip).compose(old[0]);
        old[1]=swing(knee,solved,ankle-knee,ankle+offset-solved).compose(old[1]);
        for(unsigned i=2;i<=last;i++)old[i].origin=old[i].origin+offset;
        std::int16_t adjusted[5][12];
        for(unsigned i=0;i<=last;i++){
            auto& t=old[i];
            float a[]={t.x.x,t.y.x,t.z.x,t.origin.x,t.x.y,t.y.y,t.z.y,t.origin.y,t.x.z,t.y.z,t.z.z,t.origin.z};
            for(unsigned k=0;k<12;k++){
                auto v=a[k]*(k%4==3?64.f:4096.f);
                if(!(v>=-32768 && v<=32767))return false;
                adjusted[i][k]=std::int16_t(std::round(v));
            }
        }
        for(unsigned i=0;i<=last;i++)std::copy_n(adjusted[i],12,joints[first+i].m);
        return true;
    }
};
struct Rig {
    std::vector<Joint> bones;
    std::vector<Key> keys;
    Id frames{},encodedBytes{};
    bool load(std::span<const std::uint8_t> data,Id relocation=0){
        if(data.size()<20 || data.size()>16777216)return false;
        auto word=[&](Id i){return unsigned(data[i])|(unsigned(data[i+1])<<8);};
        auto read=[&](Id i){return word(i)|(word(i+2)<<16);};
        auto n=read(0),length=read(4),start=read(8)-relocation,bind=read(12)-relocation,tree=read(16)-relocation;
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
            // Long static single-joint effects have a terminal 0xff
            // followed by zero padding, with no channel update.
            bool hold=false;
            if(n==1 && result.keys.empty() && frame==255 && length>255){
                auto tail=bits;
                hold=tail.take(16)==0 && tail.valid;
                if(hold)bits=tail;
            }
            if((hold || frame>=length) && bits.valid){
                result.encodedBytes=start+2*((bits.pos+15)/16);
                *this=std::move(result);
                return true;
            }
            Key key=next(bits,frame);
            if(key.joint>=n || result.keys.size()>=1048576)return false;
            result.keys.push_back(key);
        }
        return false;
    }
    struct Local {Four t{},q{};};
    bool sample(float time,std::span<Local> palette)const{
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
            palette[i]={b.translation.sample(time),b.rotation.sample(time)};
        }
        return true;
    }
    static void blend(Local* state,Local* local,unsigned count,std::uint64_t mask,
                      float weight,bool first,bool lockRoot){
        if(!count || count>64)return;
        if(lockRoot)local[0].t[0]=local[0].t[1]=0;
        for(unsigned k=0;k<count;k++){
            if(first)state[k]=local[k];
            else if(!(mask&(1ull<<k)))mix(state[k],local[k],weight);
        }
    }
    static void mix(Local& dst,Local src,float weight){
        float dot=0;
        for(unsigned j=0;j<4;j++)dot+=dst.q[j]*src.q[j];
        for(unsigned j=0;j<4;j++){
            dst.t[j]+=weight*(src.t[j]-dst.t[j]);
            dst.q[j]+=weight*((dot<0?-src.q[j]:src.q[j])-dst.q[j]);
        }
    }
    bool compose(std::span<const Local> state,std::span<Transform> palette)const{
        if(state.size()<bones.size() || palette.size()<bones.size())return false;
        for(Id i=0;i<bones.size();++i){
            auto& b=bones[i];
            if(b.parent!=none && b.parent>=i)return false;
            auto t=state[i].t;
            Transform local=pose({t[0],t[1],t[2]},state[i].q);
            palette[i]=b.parent==none?local:palette[b.parent].compose(local);
        }
        for(Id i=0;i<bones.size();++i)palette[i].origin=palette[i].point(bones[i].inverseBind);
        return true;
    }
    bool evaluate(float time,std::span<Transform> palette)const{
        std::array<Local,64> state;
        return sample(time,state) && compose(state,palette);
    }
};
// Column-major parent and socket, row-major affine joint.
inline void attach(const float (&parent)[16],const float (&joint)[12],
                   const float (&local)[12],float (&target)[16]){
    for(unsigned k=0;k<4;k++)for(unsigned a=0;a<4;a++){
        float v=k==3?parent[12+a]:0;
        for(unsigned j=0;j<3;j++){
            float component=k==3?joint[j*4+3]:0;
            for(unsigned l=0;l<3;l++)component+=joint[j*4+l]*local[3*k+l];
            v+=parent[j*4+a]*component;
        }
        target[k*4+a]=v;
    }
}
// Secondary bend on a verified chain, in model space. Each rotation
// pivots at its transformed joint and carries the complete distal chain.
struct Sway {
    std::uint64_t owner{},tick{};
    Vec position{},direction{};
    float bend{},speed{};
    bool apply(std::uint64_t id,std::uint64_t frame,Vec pos,Vec axis,float dt,
               const Rig& rig,std::span<Transform> palette,unsigned first){
        if(!id || !pos.finite() || !axis.finite() || dt<=0 || dt>.05f ||
           rig.bones.size()>palette.size() || first>=rig.bones.size() || !first)return false;
        for(unsigned i=first+1;i<rig.bones.size();i++)if(rig.bones[i].parent!=i-1)return false;
        Vec delta=pos-position;
        axis=axis.unit();
        float turn=direction.cross(axis).z;
        if(owner!=id || frame!=tick+1 || delta.dot(delta)>400 || direction.dot(axis)<.5f){
            bend=speed=0;
        }else{
            float goal=std::clamp(-turn*.018f/dt-delta.dot(axis)*.0004f/dt,-.18f,.18f);
            speed+=dt*(150*(goal-bend)-17*speed);
            bend=std::clamp(bend+dt*speed,-.20f,.20f);
        }
        owner=id;tick=frame;position=pos;direction=axis;
        if(std::abs(bend)<.0001f)return true;
        unsigned count=unsigned(rig.bones.size())-first;
        for(unsigned i=first;i<rig.bones.size();i++){
            float angle=bend*2*(i-first+1)/(count*(count+1));
            auto pivot=palette[i].point(rig.bones[i].inverseBind*(-1));
            auto rotation=pose({},Four{std::cos(angle/2),0,0,std::sin(angle/2)});
            rotation.origin=pivot-rotation.rotate(pivot);
            for(unsigned j=i;j<rig.bones.size();j++)palette[j]=rotation.compose(palette[j]);
        }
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
