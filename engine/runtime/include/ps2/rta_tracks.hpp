#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <span>

namespace ps2::sandbox_motion {
// Read-only compressed tracks in otherwise unmapped guest space. Only
// generated RTA units install pages. Stores still use normal EE handling.
inline constexpr unsigned trackBase=0x16000000, pageSize=0x4000;
struct Page { const char *data; unsigned size; };
inline Page pages[512]{};
inline const char *track(std::uint32_t address,unsigned bytes){
    unsigned offset=address-trackBase;
    if(offset>=sizeof(pages)/sizeof(Page)*pageSize)return nullptr;
    auto page=pages[offset/pageSize];
    unsigned pos=offset%pageSize;
    return page.data && pos<=page.size && bytes<=page.size-pos ? page.data+pos : nullptr;
}

struct Clip {
    unsigned model,job,offset,size;
    const char *name,*data;
};
// Only the generated game module owns these tables. Treat the simulation's
// writable event headers as selectors, never as a source of track addresses.
inline std::span<const Clip> skills,stances,portraits;
inline const unsigned (*templates)[4][13]{};
using Bytes=std::span<const std::uint8_t>;
// Both draw paths use the same bind-space transform. Only fill completely
// blank player sockets. Hand-held items follow the wearer's own hand, while
// the arrow bundle uses the common spine joint and its back offset.
inline bool missingGrip(Bytes sockets,unsigned slot,unsigned model,unsigned bones,unsigned& joint,float (&local)[12]){
    if(model>=12 || !templates || slot<3 || slot>6 || sockets.size()<(slot+1)*52)return false;
    for(auto byte:sockets.subspan(slot*52,52))if(byte)return false;
    const auto& donor=templates[model<10 && (model&1)][slot-3];
    const auto* anchor=slot==4?reinterpret_cast<const std::uint8_t*>(donor):sockets.data()+(slot==5?52:0);
    unsigned index;
    std::memcpy(&index,anchor,4);
    if(!index || index>=64 || index>=bones)return false;
    float matrix[12];
    std::memcpy(matrix,donor+1,36);
    std::memcpy(matrix+9,anchor+40,12);
    for(auto v:matrix)if(!std::isfinite(v))return false;
    joint=index;
    std::memcpy(local,matrix,sizeof matrix);
    return true;
}
inline Bytes nativeClip(Bytes ram,unsigned slot,unsigned model,unsigned job,unsigned address,Bytes parked={}){
    if(slot>=4 || model>=12 || job>=7 || (address&3))return {};
    unsigned bank=0x80000+slot*0x20000;
    if(ram.size()<bank+0x20000 || address<bank+16 || address>bank+0x20000-112)return {};
    auto read=[](const void* p){unsigned v;std::memcpy(&v,p,4);return v;};
    if(!parked.empty() && (slot!=3 || parked.size()!=0x20000))return {};
    auto data=parked.empty()?ram.data()+bank:parked.data();
    if(read(data)!=0x53424d31 || read(data+4)!=1+model*8+job)return {};
    unsigned offset=address-bank;
    bool paged=offset>=0x1e000;
    auto table=paged?stances:skills;
    for(unsigned i=0;i<table.size();++i){
        const auto& src=table[i];
        if(src.offset!=offset || src.model!=model || (!paged && src.job!=7 && src.job!=job))continue;
        if(!src.data || src.size<112)return {};
        unsigned base=address;
        if(paged){
            if(i>=std::size(pages) || src.size>pageSize || pages[i].data!=src.data ||
               pages[i].size<src.size)return {};
            base=trackBase+i*pageSize;
        }else if(offset>=0x1dc00 || src.size>0x1dc00-offset)return {};
        auto header=data+offset;
        if(std::memcmp(header,src.data,8) || std::memcmp(header+60,src.data+60,(paged?112:src.size)-60))return {};
        for(unsigned a:{8u,12u,16u}){
            auto rel=read(src.data+a);
            if(rel>=src.size || read(header+a)!=base+rel)return {};
        }
        return {reinterpret_cast<const std::uint8_t*>(src.data),src.size};
    }
    return {};
}
}
