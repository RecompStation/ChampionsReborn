#pragma once
#include "rta_layout.hpp"
#include "ps2/rta_options.hpp"
#include <cstring>
#include "ps2/rta_tracks.hpp"

namespace ps2::sandbox_motion {
struct Clip {
    unsigned model,job,offset,size;
    const char *name,*data;
};
#include "rta_clips.hpp"

inline std::string name(unsigned addr){
    std::string key;
    if(addr) for(unsigned i=0;i<48;++i){
        unsigned ch=ld8(addr+i);
        if(!ch)break;
        key+=char(ch>='A' && ch<='Z'? ch+32:ch);
    }
    return key;
}

inline unsigned prepare(unsigned slot,unsigned model,unsigned job){
    // Both verified ELFs start at 1 MiB. Keep one bank per local
    // character in the unused gap above the EE kernel. Refuse collisions.
    const unsigned bank=0x80000+slot*0x20000, magic=0x53424d31;
    if(ld32(bank)!=magic){
        for(unsigned i=0;i<0x20000;i+=4)if(ld32(bank+i))return 0;
        st32(bank,magic);
    }
    unsigned id=1+model*8+job;
    if(ld32(bank+4)!=id){
        for(unsigned i=16;i<0x20000;i+=4)st32(bank+i,0);
        st32(bank+4,id);
    }
    return bank;
}

// Stable page indices let the original animation decoder resume a snapshot.
// Only the event header needs writable EE memory, separate for each player.
inline const bool tracksInstalled=[](){
    static_assert(sizeof(equipment)/sizeof(Clip)<=sizeof(pages)/sizeof(Page));
    unsigned i=0;
    for(auto &motion:equipment)pages[i++]={motion.data,motion.size+16};
    return true;
}();

inline unsigned weapon(unsigned bank,const Clip &clip){
    unsigned dest=bank+clip.offset;
    unsigned page=trackBase+unsigned(&clip-equipment)*pageSize;
    if(ld32(dest+16)!=page+112){
        for(unsigned i=0;i<112;++i)st8(dest+i,(unsigned char)clip.data[i]);
        for(unsigned i:{8u,12u,16u})st32(dest+i,page+ld32(dest+i));
    }
    return dest;
}

// Player equipment draw passes the body VIF and an optional attachment
// override. Supply a private one-entry attachment table only for a missing
// bow socket. Native grips and the shared character mesh stay untouched.
inline unsigned bowGrip(unsigned item,unsigned body,unsigned player){
    if(!item || !body || ld8(item+0x13)!=5 || player<rta_layout::playerRecords)return 0;
    unsigned index=player-rta_layout::playerRecords;
    if(index%0x4c30 || index/0x4c30>=4 || room::phase()!=room::idle || ld8(rta_layout::online))return 0;
    unsigned model=ld32(player+0x54),job=ld32(player+0x50);
    if(model>=12 || job>=7)return 0;
    unsigned sockets=body+16*ld8(body+0x22),hand=sockets+52;
    if(sockets==body || !ld32(hand) || ld32(hand)>=64)return 0;
    for(unsigned i=0;i<52;i+=4)if(ld32(sockets+5*52+i))return 0;
    unsigned bank=prepare(index/0x4c30,model,job);
    if(!bank)return 0;
    // 0x1df90..0x1dfff is between the stance table and clip headers.
    unsigned view=bank+0x1df90,grip=view+48;
    st8(view+0x22,3);
    st32(grip,ld32(hand));
    const auto &rotation=bowRotation[model==1 || model==3 || model==5 || model==7 || model==9];
    for(unsigned i=0;i<9;++i)st32(grip+4+4*i,rotation[i]);
    for(unsigned i=40;i<52;i+=4)st32(grip+i,ld32(hand+i));
    return view;
}

inline void equip(unsigned slot){
    if(slot>=4 || room::phase()!=room::idle || ld8(rta_layout::online))return;
    unsigned p=rta_layout::playerRecords+slot*0x4c30;
    unsigned actor=ld32(p+0x43d8),model=ld32(p+0x54),job=ld32(p+0x50);
    if(!actor || model>=12 || job>=7 || ld32(actor+0x3c8)!=slot)return;
    unsigned stance=ld8(p+0x4a86);
    if(stance>=8)return;
    unsigned base=ld32(rta_layout::baseStats-0xd0+4*model);
    unsigned table=0x80000+slot*0x20000+0x1dc00;
    if(ld32(actor+0x24)!=base && ld32(actor+0x24)!=table)return;
    const Clip *idle=nullptr;
    for(auto &clip:equipment)
        if(clip.model==model && clip.job==stance && std::strstr(clip.name,"_idlea."))idle=&clip;
    if(!idle){
        if(ld32(actor+0x24)==table)st32(actor+0x24,base);
        return;
    }
    unsigned bank=prepare(slot,model,job);
    if(!bank)return;
    // Clone the loaded table per actor. Another player on the same rig may
    // be using a different weapon or have the same class as the stock model.
    for(unsigned i=0;i<0x388;i+=4)st32(table+i,ld32(base+i));
    unsigned row=table+104*stance;
    constexpr const char *fields[]={"idlea","walk","jog","jog",nullptr,nullptr,
        "atakseq1","hitreaction","block","blockhit","blockop","blockgo","evade"};
    for(unsigned i=0;i<13;++i){
        if(!fields[i])continue;
        const char *field=stance==4 && i==6?"attacka":fields[i];
        const Clip *chosen=idle;
        for(auto &clip:equipment){
            if(clip.model!=model || clip.job!=stance)continue;
            const char *action=std::strchr(clip.name,'_')+1;
            if(std::strncmp(action,field,std::strlen(field))==0 && action[std::strlen(field)]=='.'){
                chosen=&clip;
                break;
            }
        }
        st32(row+0x44+8*i,weapon(bank,*chosen));
    }
    st32(actor+0x24,table);
    if(std::getenv("RTA_MENU_LOG"))
        std::fprintf(stderr,"[sandbox] stance P%u model %u %s attack %x\n",slot+1,model,idle->name,ld32(row+0x74));
}

inline unsigned resolve(unsigned slot,unsigned model,unsigned job,const std::string &key){
    for(const auto &clip:clips){
        if(clip.model!=model || (clip.job!=7 && clip.job!=job) || key!=clip.name)continue;
        unsigned bank=prepare(slot,model,job);
        if(!bank)return 0;
        unsigned dest=bank+clip.offset;
        if(ld32(dest+16)!=dest+112){
            for(unsigned i=0;i<clip.size;++i)st8(dest+i,(unsigned char)clip.data[i]);
            for(unsigned i:{8u,12u,16u})st32(dest+i,dest+ld32(dest+i));
            if(std::getenv("RTA_MENU_LOG"))
                std::fprintf(stderr,"[sandbox] retarget P%u model %u %s at %x\n",slot+1,model,clip.name,dest);
        }
        return dest;
    }
    return 0;
}

inline unsigned named(unsigned archive,unsigned request){
    if(room::phase()!=room::idle || ld8(rta_layout::online))return 0;
    auto key=name(request);
    if(key.size()<5 || key.compare(key.size()-4,4,".anm"))return 0;
    auto file=name(archive);
    for(unsigned slot=0;slot<4;++slot){
        unsigned p=rta_layout::playerRecords+slot*0x4c30;
        unsigned model=ld32(p+0x54),job=ld32(p+0x50);
        if(model>=12 || job>=7)continue;
        unsigned table=ld32(rta_layout::baseStats-0xd0+4*model);
        auto expected=name(ld32(table));
        if(expected.size()<5 || (file!=expected && file!=expected.substr(0,expected.size()-4)+"l.lmp"))continue;
        for(auto &clip:equipment){
            if(clip.model!=model || clip.job!=ld8(p+0x4a86) || key!=clip.name)continue;
            if(unsigned bank=prepare(slot,model,job))return weapon(bank,clip);
        }
        if(!RtaOptions::Sandbox::mixed(model,job))continue;
        if(unsigned addr=resolve(slot,model,job,key))return addr;
        if(key=="quake.anm" || key=="whirlwind.anm"){
            if(unsigned addr=resolve(slot,model,job,"dha_"+key))return addr;
        }else{
            auto split=key.find('_');
            auto action=split==std::string::npos?key:key.substr(split+1);
            if(action=="taunt.anm" || action=="warcry.anm" || action=="roar.anm" ||
               action=="bloodlust.anm" || action=="battlecry.anm" || action=="shldbash.anm" ||
               action=="cast.anm" || action=="slam.anm")
                if(unsigned addr=resolve(slot,model,job,"ohw_"+action))return addr;
        }
    }
    return 0;
}

enum Kind { Slam, Cast, Attack };
inline unsigned select(unsigned actor,unsigned original,Kind kind){
    unsigned slot=ld32(actor+0x3c8);
    if(slot>=4)return original;
    unsigned p=rta_layout::playerRecords+slot*0x4c30;
    unsigned model=ld32(p+0x54),job=ld32(p+0x50);
    bool replaced=ld32(actor+0x24)==0x80000+slot*0x20000+0x1dc00;
    if(!replaced && !RtaOptions::Sandbox::mixed(model,job))return original;
    unsigned stance=ld8(p+0x4a86);
    if(stance>=8 || model>=12 || job>=7)return original;
    unsigned base=ld32(actor+0x24),row=base+104*stance;
    if(kind==Attack)
        return original && original!=ld32(row+0x44) ? original : ld32(base+0x74);
    if(kind==Slam && job!=0)return original;
    const char *suffix=kind==Slam?"_slam.anm":"_cast.anm";
    auto key=name(ld32(row+(kind==Slam?0x60:0x68)));
    // These two disc cast clips contain only the initial pose.
    bool still=(model==3 && key=="ohw_cast.anm") || (model==6 && key=="nw_cast.anm");
    if(original && !replaced && !still && key.size()>=9 && key.compare(key.size()-9,9,suffix)==0)return original;
    constexpr const char *stances[]={"ohw","dhs","dha","l","b","nw","throw","dw"};
    if(unsigned addr=resolve(slot,model,job,std::string(stances[stance])+suffix))return addr;
    if(unsigned addr=resolve(slot,model,job,std::string("ohw")+suffix))return addr;
    unsigned fallback=ld32(base+(kind==Cast && model>=2 ? 0x6c:0x74));
    return fallback?fallback:original;
}
} // namespace ps2::sandbox_motion
