#pragma once
#include "ps2/rta_five.hpp"
#include "champions/entities.hpp"
#include "champions/content.hpp"
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace ps2::room::five {
// The owner plays a normal native hero. Only visual selectors for the
// omitted hero cross the snapshot channel. No RAM addresses, item pointers,
// joint palettes or disc payloads are accepted from another console.
namespace outfit {
using Frame=champions::ModelFrame;
constexpr unsigned payload=24,limit=96;
struct Stream {
    std::array<unsigned char,payload*limit> data{};
    unsigned cursor{};
    template<class T> bool field(T& value,bool read){
        if(cursor+sizeof(value)>data.size())return false;
        if(read)std::memcpy(&value,data.data()+cursor,sizeof(value));
        else std::memcpy(data.data()+cursor,&value,sizeof(value));
        cursor+=sizeof(value);
        return true;
    }
    unsigned packets()const{return (cursor+payload-1)/payload;}
    unsigned signature()const{return champions::content::check(data.data(),packets()*payload);}
};
struct Grip {
    engine::render::Socket socket{};
    unsigned slot{};
    std::uint64_t asset{};
};
struct Visual {
    unsigned race{},stance{},parts{},grips{};
    float scale{},shift{};
    Frame::Part part[32]{};
    Grip grip[12]{};
    bool transfer(Stream& stream,bool reading){
        auto io=[&](auto& value){return stream.field(value,reading);};
        if(!io(race)||race>=12||!io(stance)||stance>=8||!io(scale)||!(scale>0 && scale<100)||
           !io(shift)||!(std::abs(shift)<1000)||!io(parts)||!parts||parts>std::size(part)||
           !io(grips)||grips>std::size(grip))return false;
        for(unsigned i=0;i<grips;++i){
            auto& g=grip[i];
            if(!io(g.slot)||g.slot>=128||!io(g.socket.joint)||!io(g.socket.local)||
               !g.socket.valid(64))return false;
            for(float v:g.socket.local)if(std::abs(v)>1024)return false;
            for(unsigned j=0;j<i;++j)if(g.slot==grip[j].slot)return false;
        }
        for(unsigned i=0;i<parts;++i){
            auto& p=part[i];
            if(!selector(stream,reading,p,grips))return false;
            if(p.pose)grip[p.pose-1].asset=p.variant;
        }
        return true;
    }
    static bool selector(Stream& stream,bool reading,Frame::Part& p,unsigned grips){
            auto io=[&](auto& value){return stream.field(value,reading);};
            if(!io(p.pose)||p.pose>grips||!io(p.variant)||!io(p.bytes)||p.bytes<64||p.bytes>1048576||
               !io(p.appearanceMesh)||!io(p.tailOffset)||p.tailOffset>p.bytes-64||
               !io(p.tailSignature)||!io(p.artModel)||!io(p.artTexture))return false;
            // The model resolver indexes strips by count and first-edge deltas,
            // then verifies a signature of the full first 64 bytes.
            unsigned char n=p.prefix[0];
            unsigned signature=reading?0:champions::content::check(p.prefix,64);
            if(!io(n)||n<3||n>41||!io(signature))return false;
            if(reading){
                p.castSeat=5;
                p.prefix[0]=n;
                std::memcpy(p.prefix+4,&signature,4);
            }
            for(unsigned j=0;j<3;++j){
                auto first=p.prefix+8+2*j;
                unsigned short a{},b{};
                std::memcpy(&a,first,2);std::memcpy(&b,first+6,2);
                unsigned short delta=static_cast<unsigned short>(b-a);
                if(!io(delta))return false;
                if(reading)std::memcpy(first+6,&delta,2);
            }
        return true;
    }
};
// A peer can finish streaming the resident heroes' weapons before the
// local console. Only send strip selectors. The receiver supplies its
// own equipped-item identity, grip transform, art and animation.
struct Hand {
    unsigned key{},socket{},count{};
    Frame::Part part[4]{};
};
using Hands=std::array<Hand,12>;
inline Hands resident{};
inline Hands shared[5]{};
inline bool transferHands(Stream& stream,bool reading,Hands& hands){
    unsigned mask=0;
    if(!reading)for(unsigned i=0;i<hands.size();++i)if(hands[i].key)mask|=1u<<i;
    if(!stream.field(mask,reading) || mask>=1u<<hands.size())return false;
    for(unsigned i=0;i<hands.size();++i)if(mask&(1u<<i)){
        auto& h=hands[i];
        if(!stream.field(h.key,reading) || !h.key || !stream.field(h.socket,reading) ||
           h.socket>6 || !stream.field(h.count,reading) || !h.count || h.count>std::size(h.part))return false;
        for(unsigned j=0;j<h.count;++j){
            auto& p=h.part[j];
            if(!Visual::selector(stream,reading,p,0) || !p.variant || p.appearanceMesh ||
               p.artModel || p.artTexture || p.tailOffset || p.tailSignature)return false;
        }
    }
    return true;
}
inline Stream outgoing;
inline unsigned sentHash{},nextPacket{},localPose{};
// A native blend may keep a walk/jog layer ticking at zero weight.
// Sample horizontal travel once per network tick, independent of draw rate.
struct Travel {
    float x{},y{};
    unsigned grace{};
    bool seen{};
    unsigned pose(const Snapshot& s,unsigned motion){
        const float dx=s.x-x,dy=s.y-y;
        const float distance2=dx*dx+dy*dy;
        if(!seen || distance2>32.f*32.f)grace=0;
        else if(distance2>.01f*.01f)grace=2;
        else if(grace)--grace;
        x=s.x;y=s.y;seen=true;
        const unsigned action=motion&15;
        // Preserve the clip clock for idle breathing and leave attacks,
        // blocks, hits and evades alone even when the actor is stationary.
        return !grace && action>=1 && action<=3 ? motion&~15u : motion;
    }
};
struct Peer {
    Visual visible{};
    unsigned expectedRace=12,receivedHash{},pendingHash{},pendingCount{},remotePose{};
    Stream incoming{};
    Travel travel{};
    std::bitset<limit> seen{};
};
inline Peer peers[5]{};
inline auto& visible=peers[0].visible;
inline auto& remotePose=peers[0].remotePose;
inline void publish(const Frame& frame,unsigned parent,unsigned start,unsigned race,unsigned stance,
                    float scale,float shift,unsigned motion){
    localPose=motion;
    if(parent>=frame.poses||start>=frame.parts||frame.poses>parent+13||frame.parts-start>32)return;
    Visual v{};
    v.race=race;v.stance=stance;v.scale=scale;v.shift=shift;
    for(unsigned i=parent+1;i<frame.poses;++i){
        auto& item=frame.entity[i];
        v.grip[v.grips++]={item.socket,item.gripSlot,item.gripAsset};
    }
    for(unsigned i=start;i<frame.parts;++i){
        auto& p=v.part[v.parts++];
        p=frame.part[i];p.pose-=parent;
    }
    Stream next;
    if(!v.transfer(next,false))return;
    if(active && scheduledActor && local>=3){
        Stream extended=next;
        if(transferHands(extended,false,resident))next=extended;
    }
    unsigned hash=next.signature();
    if(hash==sentHash)return;
    outgoing=next;sentHash=hash;nextPacket=0;
}
}
inline void install(const std::string& record,unsigned k=0){
    auto& peer=outfit::peers[k];
    peer={};
    peer.expectedRace=record.size()==0x4c30?static_cast<unsigned char>(record[84]):12;
    if(!k){
        outfit::resident={};
        for(auto& h:outfit::shared)h={};
        outfit::peers[4]={};
        outfit::peers[4].expectedRace=12;
        outfit::outgoing={};
        outfit::sentHash=outfit::nextPacket=outfit::localPose=0;
    }
}
inline void capture(Snapshot& sample,unsigned nativeIndex){
    using namespace outfit;
    if(nativeIndex!=3 || !sentHash)return;
    const unsigned count=outgoing.packets();
    sample.equipment[0]=sentHash;
    sample.equipment[1]=nextPacket|(count<<8)|(localPose<<16);
    std::memcpy(sample.equipment+2,outgoing.data.data()+nextPacket*payload,payload);
    nextPacket=(nextPacket+1)%count;
}
inline void receive(const Snapshot& sample,unsigned k=0){
    auto& [visible,expectedRace,receivedHash,pendingHash,pendingCount,remotePose,incoming,travel,seen]=outfit::peers[k];
    using namespace outfit;
    const unsigned hash=sample.equipment[0],meta=sample.equipment[1],index=meta&255,count=(meta>>8)&255;
    if(!sample.valid() || !hash || index>=count || count>outfit::limit)return;
    remotePose=travel.pose(sample,meta>>16);
    if(hash==receivedHash)return;
    if(hash!=pendingHash || count!=pendingCount){
        pendingCount=count;pendingHash=hash;seen.reset();
    }
    std::memcpy(incoming.data.data()+index*payload,sample.equipment+2,payload);
    seen.set(index);
    if(seen.count()!=count)return;
    seen.reset();
    incoming.cursor=count*payload;
    if(incoming.signature()!=hash)return;
    incoming.cursor=0;
    Visual next;
    if(!next.transfer(incoming,true) || next.race!=expectedRace)return;
    Hands hands{};
    if(incoming.cursor+4<=count*payload && !transferHands(incoming,true,hands))return;
    if(incoming.packets()!=count)return;
    shared[k]=hands;
    visible=next;receivedHash=hash;
    std::fprintf(stderr,"[room] P%u appearance race=%u parts=%u attachments=%u fragments=%u\n",
                 k==4?4:omitted(k)+1,next.race,next.parts,next.grips,count);
}
}
