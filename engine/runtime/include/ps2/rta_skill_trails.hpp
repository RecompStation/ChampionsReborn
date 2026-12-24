#pragma once
#include "ps2/memory.hpp"
#include "ps2/rta_skill_geometry.hpp"
#include <bit>
#include <algorithm>

namespace ps2::skill_geometry {
// Read-only presentation of the simulation's active wave records. Lane
// transforms use the same origin, angle and travelled distance as hit tests.
template<class Draw> inline void trails(Draw emit){
    auto valid=[](unsigned p,unsigned size){return p>=0x100000 && !(p&3) && p<=0x2000000-size;};
    auto value=[](unsigned p){return std::bit_cast<float>(ld32(p));};
    for(unsigned seat=0;seat<4;seat++){
        unsigned start=liveRecords(seat);
        for(unsigned a=start;a<start+3072;a+=64){
            if(!ld32(a) || ld32(a+4)!=shotTag)continue;
            unsigned style=ld32(a+20),owner=ld32(a+12);
            if(!style || style>5 || !valid(owner,28))continue;
            float x=value(a+32),y=value(a+36),dx=value(a+40)-x,dy=value(a+44)-y;
            float len=std::max(1.f,std::sqrt(dx*dx+dy*dy));
            for(int j=0;j<8;j++){
                emit(style,x-2*j*dx/len,y-2*j*dy/len,value(owner+24)+12,1.f-j*.117f);
            }
        }
    }
    for(unsigned index=0;index<waveCount;index++){
        unsigned a=waveBase+index*waveStride;
        unsigned w=ld32(a),info=ld32(a+56),color=info&15,shape=(info>>4)&15,count=(info>>8)&15;
        if(!color || color>13 || !count || count>8 || shape>4 || !valid(w,40))continue;
        unsigned owner=ld32(w+12);
        if(!valid(owner,976) || ld32(owner+968)>=4)continue;
        float length=value(a+24),dx=value(a+40),dy=value(a+44);
        if(!(length>=0 && length<2000 && std::abs(dx)<=1 && std::abs(dy)<=1))continue;
        float spread=((info>>12)&1023)*.01745329252f;
        auto draw=[&](float x,float y,float z,float fade){
            emit(color,x,y,value(owner+24)+z,fade);
        };
        if(shape==2 || shape==3){
            for(unsigned i=0;i<count;i++){
                if(count>1 && ld8(a+48+i)>(info>>24))continue;
                auto [vx,vy]=lane(dx,dy,i,count,(info>>12)&1023);
                float x=count>1?value(a+32)+length*vx:value(w+28);
                float y=count>1?value(a+36)+length*vy:value(w+32);
                for(int j=0;j<9 && 2*j<=length;j++)draw(x-2*j*vx,y-2*j*vy,13.f,1-j*.1f);
            }
        }else{
            float arc=shape==1?spread:6.2831853f;
            unsigned steps=std::clamp(unsigned(length*arc/5),8u,128u);
            for(unsigned j=0;j<=steps;j++){
                float angle=(float(j)/steps-.5f)*arc;
                float dist=shape==4?length*(.7f+.3f*std::sin(j*3.f+ld32(a+4)*.08f)):length;
                draw(value(w+28)+dist*(dx*std::cos(angle)-dy*std::sin(angle)),
                     value(w+32)+dist*(dy*std::cos(angle)+dx*std::sin(angle)),5.f+j%5,.85f);
            }
        }
    }
}
}
