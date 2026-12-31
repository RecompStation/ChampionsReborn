#pragma once
#include "champions/animation.hpp"
#include "ps2/rta_visual.hpp"
#include "ps2/memory.hpp"
#include "ps2/cpu.hpp"
#include <bit>
#include <cmath>
#include <cstdio>

namespace ps2::motion_player {
using namespace champions::animation;
// These loops take one full turn towards a reference on each iteration.
// Retain the EE result (and flags) for ordinary steps. A bad pose can be
// so large that even a whole turn is below its representable precision.
inline unsigned angleStep(unsigned value, unsigned& reference, unsigned next,
                          unsigned turn, unsigned pc){
    const float angle=std::bit_cast<float>(value), target=std::bit_cast<float>(reference);
    const float step=std::bit_cast<float>(turn), candidate=std::bit_cast<float>(next);
    const double delta=double(angle)-target;
    if(std::abs(delta)<=1024.*step &&
       ((delta>0 && candidate<angle) || (delta<0 && candidate>angle)))return next;
    static thread_local unsigned reports=0;
    if(reports<8){
        ++reports;
        std::fprintf(stderr,"[room] recovered angle wrap pc=%x value=%x reference=%x turn=%x\n",
                     pc,value,reference,turn);
    }
    // Reset an unusable reference too, otherwise the next comparison can
    // send a finite replacement straight back around the loop.
    if((reference&0x7fffffffu)>=0x7f800000u)reference=0;
    if(!std::isfinite(delta) || !(step>0) || !std::isfinite(step))return reference;
    const double phase=std::remainder(delta,double(step));
    const float result=float(target+phase);
    return std::abs(double(result)-target)<=0.5*step ? std::bit_cast<unsigned>(result) : reference;
}
// The disc wraps looping clips by repeated subtraction. Yielding the EE
// won't terminate that loop if the duration is zero or below clock precision.
// Preserve normal EE rounding, including the original final comparison.
inline bool wrapAgain(Cpu& c, bool repeat){
    const float period=std::bit_cast<float>(c.f[0]);
    const float time=std::bit_cast<float>(c.f[21]);
    if(period>0 && std::isfinite(time) && time<1024.f*period &&
       (!repeat || std::bit_cast<float>(c.f[1])<time))return repeat;
    const float phase=period>0 && std::isfinite(time) && time>0 ? std::fmod(time,period) : 0.f;
    static thread_local unsigned reported=0;
    if(reported<8){
        ++reported;
        std::fprintf(stderr,"[room] recovered animation wrap layer=%x clip=%x duration=%g clock=%g phase=%g\n",
                     c.r[17].w[0],c.r[18].w[0],period,time,phase);
    }
    c.f[1]=std::bit_cast<unsigned>(phase);
    return false;
}
inline bool memory(unsigned p,unsigned size){
    return p>=0x80000 && p<=0x2000000-size && !(p&1);
}
// Read one bounded window, including a key straddling two halfwords.
struct Window {
    std::array<std::uint8_t,18> data{};
    Bits bits{data};
    unsigned base{};
    bool open(unsigned stream,unsigned offset){
        if(offset>=0x800000 || stream>0x2000000)return false;
        base=offset&~15u;
        auto p=stream+base/8;
        if(!memory(p,data.size()))return false;
        for(unsigned i=0;i<data.size();i+=2){
            auto w=ld16(p+i);
            data[i]=w;data[i+1]=w>>8;
        }
        bits.pos=offset%16;
        return true;
    }
};
inline void trace(bool initial){
    static const bool report=os::env("RTA_ENGINE_STATS")=="1";
    if(!report)return;
    static unsigned starts=0,keys=0;
    auto n=initial?++starts:++keys;
    if(!(n&(n-1)))std::fprintf(stderr,"[native] poses=%u keys=%u\n",starts,keys);
}
// Initialize only complete, unpreempted pose loops. The game's special
// root-motion branch keeps its own XY components and remains in the caller.
inline bool initial(Cpu& c){
    auto sp=c.r[29].w[0],dst=c.r[20].w[0],src=c.r[25].w[0];
    if(!memory(sp,176) || (sp&3) || (dst&3) || c.r[19].w[0])return false;
    unsigned n=ld32(sp+56),actor=ld32(sp+48);
    if(!n || n>64 || !memory(dst,28+60*n) || !memory(actor,30) ||
       (ld16(actor+28)&2048) || ld32(sp+60) || c.budget<int(179*n+1))return false;
    std::array<Joint,64> pose;
    unsigned offset=0;
    for(unsigned i=0;i<n;++i){
        Window window;
        if(!window.open(src,offset))return false;
        pose[i].translation.value=window.bits.vector(true,1.f/64);
        pose[i].rotation.value=window.bits.vector(false,1.f/4096);
        if(!window.bits.valid)return false;
        offset=window.base+window.bits.pos;
    }
    for(unsigned i=0;i<n;++i){
        unsigned p=dst+28+60*i;
        st32(p,0);
        for(unsigned j=0;j<3;++j){
            st32(p+4+j*4,std::bit_cast<unsigned>(pose[i].translation.value[j]));
            st32(p+16+j*4,0);
        }
        for(unsigned j=0;j<4;++j){
            st32(p+28+j*4,std::bit_cast<unsigned>(pose[i].rotation.value[(j+1)%4]));
            st32(p+44+j*4,0);
        }
    }
    st32(sp,offset);
    c.budget-=179*n+1;
    trace(true);
    return true;
}
// Commit a single velocity key. The existing loop still owns scheduling,
// event timing, interpolation between actions and the save-state layout.
inline bool step(Cpu& c){
    auto sp=c.r[29].w[0],dst=c.r[20].w[0],src=c.r[25].w[0];
    if(!memory(sp,176) || !memory(dst,12) || ((dst|sp)&3) || ld32(dst)!=src)return false;
    Window window;
    if(!window.open(src,ld32(dst+4)))return false;
    auto& bits=window.bits;
    unsigned previous=ld32(dst+8),frame=previous+bits.take(8);
    if(previous>32767 || frame>32767 || frame>ld32(sp+52))return false;
    auto key=next(bits,frame);
    if(!bits.valid || key.joint>=ld32(sp+56))return false;
    unsigned joint=dst+28+60*key.joint;
    if(!memory(joint,60))return false;
    unsigned stamp=joint+(key.translation?0:2);
    unsigned value=joint+(key.translation?4:28);
    unsigned count=key.translation?3:4;
    Channel ch;
    ch.frame=ld16(stamp);
    if(ch.frame>frame)return false;
    for(unsigned i=0;i<count;++i){
        unsigned index=key.translation?i:(i+3)%4;
        ch.value[i]=std::bit_cast<float>(ld32(value+index*4));
        ch.velocity[i]=std::bit_cast<float>(ld32(value+(index+count)*4));
    }
    ch.apply(key);
    for(unsigned i=0;i<count;++i)if(!std::isfinite(ch.value[i]))return false;
    for(unsigned i=0;i<count;++i){
        unsigned index=key.translation?i:(i+3)%4;
        st32(value+index*4,std::bit_cast<unsigned>(ch.value[i]));
        st32(value+(index+count)*4,std::bit_cast<unsigned>(ch.velocity[i]));
    }
    st16(stamp,frame);st32(dst+8,frame);
    c.r[24].d[0]=window.base+bits.pos;
    c.budget-=key.translation?141:163;
    trace(false);
    return true;
}
}
