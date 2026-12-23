#pragma once
#include "ps2/memory.hpp"
#include "ps2/rta_skills.hpp"
#include "rta_layout.hpp"
#include <bit>
#include <algorithm>
#include <cstdio>
namespace ps2::skills {
// Reserved below the motion banks. Never extend the in-place spell list
// into the VU program immediately following its null terminator.
constexpr unsigned table=rta_layout::pal?0x41ca70:0x41b170;
constexpr unsigned wizard=rta_layout::pal?0x4f6cd8:0x4f53d8;
constexpr unsigned party=rta_layout::pal?0x4da3f0:0x4d8af0;
// The index, cooldowns, objects, presentation and class pages must never
// overlap each other or the enemy and wave state stored above this bank.
constexpr unsigned bank=0x40000, marker=bank+1024, cooldowns=bank+1280, objects=bank+4096;
constexpr unsigned presentationBase=objects+skillCapacity*160;
constexpr unsigned pages=presentationBase+skillCapacity*512;
constexpr unsigned waves=0x72000;
static_assert(bank+4*(skillEnd+1)<=marker && cooldowns+16*skillCapacity<=bank+3600);
constexpr unsigned original(unsigned job){
    constexpr unsigned offsets[]={18584,20024,19304,20744,21464,22304,23064};
    return wizard-21464+offsets[job];
}
constexpr unsigned nativeNode(unsigned job,unsigned source){
    if(source<donorStart)return original(job)+40*source;
    unsigned donor=source-donorStart;
    return original(donor/20)+40*(donor%20);
}
constexpr unsigned page(unsigned job){return pages+job*(pageCapacity+1)*40;}
constexpr unsigned tree=page(4);
static_assert(page(7)<=0x60000);
constexpr unsigned magic=0x314b4252;
inline unsigned object(unsigned i){return objects+i*160;}
inline void configure(unsigned dst,const Skill& s){
    if(s.native){
        for(auto col:s.columns){
            st16(dst+24+2*col.index,col.base);
            st32(dst+36+4*col.index,std::bit_cast<unsigned>(col.growth100/100.f));
        }
        return;
    }
    st16(dst+12,s.ranks);
    auto stat=[&](unsigned field,unsigned value,unsigned growth){
        st16(dst+14+2*field,1);
        st16(dst+24+2*field,value);
        st32(dst+36+4*field,std::bit_cast<unsigned>(float(growth)));
    };
    if(s.type==0)stat(0,s.radius,0);
    stat(s.type==0?1:0,s.power,s.growth);
    if(!s.passive())stat(4,s.mana,0);
}
// Each extension has a private virtual table and UTF-16 description.
inline unsigned extra(unsigned i){return presentationBase+512*i;}
inline void presentation(unsigned i,unsigned dst,const Skill& s){
    unsigned at=extra(i);
    if(s.icon || s.attribute() || s.type==10 || s.native){
        unsigned source=ld32(table+4*(s.icon?s.icon:51));
        for(unsigned j=0;j<192;j+=4)st32(at+j,ld32(ld32(dst+96)+j));
        if(!s.native || s.icon)for(unsigned j:{56u,60u})st32(at+j,ld32(ld32(source+96)+j));
        // The bolt cost method already redirects custom objects to their configured cost.
        if(s.native)for(unsigned j:{40u,44u})st32(at+j,ld32(ld32(ld32(table+16)+96)+j));
        st32(dst+96,at);
    }
    for(unsigned j=0;j<s.description.size();j++)st16(at+192+2*j,s.description[j]);
}
// Native ability ranks are indexed by class-table position. Reserve one
// fixed position per missing ability so changing tree order cannot swap ranks.
inline bool importAbility(unsigned job,unsigned source,bool write){
    unsigned node=nativeNode(job,source);
    if(ld8(node)==1)return true;
    if(ld8(node)!=0)return false;
    unsigned mask=ld32(node+8);
    constexpr unsigned masks[]={16,64,512,131072,262144};
    unsigned index=0;
    while(index<5 && masks[index]!=mask)++index;
    if(index==5)return false;
    auto find=[&](unsigned j){
        unsigned start=original(0)-18584-2760+j*2696;
        for(unsigned i=0;i<48;i++)
            if(ld32(start+i*56)==mask && !ld32(start+i*56+4))return start+i*56;
        return 0u;
    };
    if(find(job))return true;
    unsigned src=find((source-donorStart)/20);
    unsigned dst=original(0)-18584-2760+job*2696+(40+index)*56;
    if(!src || ld8(dst-8)!=255 || ld32(dst) || ld32(dst+4))return false;
    if(write)for(unsigned k=0;k<48;k+=4)st32(dst-40+k,ld32(src-40+k));
    return true;
}
// Foreign class pages do not load the donor's attribute icon atlas.
inline unsigned nodeIcon(unsigned base,unsigned index,unsigned kind,unsigned id){
    if(kind)return registry().find(id)?id:0;
    for(unsigned j=0;j<7;j++)if(base==page(j)){
        const auto &b=registry().branches[j];
        if(index>=b.size || b.nodes[index].source<donorStart)return 0;
        switch(id){
            case 16:return 55;
            case 64:return 65;
            case 512:return 50;
            case 131072:return 17;
            case 262144:return 12;
        }
    }
    return 0;
}
inline bool install(){
    auto &r=registry();
    if(!r.count && !r.edited && r.overrides.empty())return false;
    if(ld32(marker)==magic)return true;
    if(!ld32(table+404) || ld32(table+408) || ld32(wizard+800)!=65535)return false;
    // 75000 and 7F000 are occupied on both discs. Keep status records below 70000.
    for(unsigned j=0;j<7;j++)for(unsigned i=0;i<r.branches[j].size;i++){
        unsigned id=r.branches[j].nodes[i].source;
        if(id>=donorStart && !importAbility(j,id,false))return false;
    }
    for(unsigned i=bank;i<page(7);i+=4)if(ld32(i))return false;
    for(unsigned i=0x5b000;i<0x5c000;i+=4)if(ld32(i))return false;
    for(unsigned i=0;i<128*64;i+=4)if(ld32(waves+i))return false;
    for(unsigned i=0;i<40960;i+=4)if(ld32(0x60000+i))return false;
    for(unsigned i=1;i<=101;i++){
        unsigned src=ld32(table+i*4);
        if(src<0x600000 || src>=0x800000 || !ld32(src+96))return false;
    }
    for(unsigned j=0;j<7;j++)if(r.branches[j].size && ld32(original(j)+nativeCount[j]*40)!=65535)return false;
    for(unsigned j=0;j<408;j+=4)st32(bank+j,ld32(table+j));
    for(unsigned j=0;j<800;j+=4)st32(tree+j,ld32(wizard+j));
    for(unsigned i=0;i<r.count;i++){
        auto &s=r.entries[i];
        unsigned dst=object(i),src=ld32(table+4*s.donor());
        for(unsigned j=0;j<104;j+=4)st32(dst+j,ld32(src+j));
        st32(bank+4*s.slot,dst);
        configure(dst,s);
        presentation(i,dst,s);
        for(unsigned j=0;j<s.title.size();j++)st16(dst+104+2*j,s.title[j]);
        if(r.edited)continue;
        unsigned node=tree+800+i*40;
        st32(node,1+s.level*256);
        st32(node+8,s.slot);
        st32(node+16,1);
        st32(node+24,~0u);st32(node+28,~0u);
        constexpr unsigned x[]={17,235,17,235,17,235,17,235};
        constexpr unsigned y[]={25,25,306,306,503,503,776,776};
        st32(node+32,x[i]);st32(node+36,y[i]);
    }
    if(!r.edited)for(unsigned j=0;j<40;j+=4)st32(tree+800+r.count*40+j,ld32(wizard+800+j));
    for(unsigned job=0;job<7;job++){
        auto &b=r.branches[job];
        if(!b.size)continue;
        for(unsigned i=0;i<b.size;i++){
            auto n=b.nodes[i];
            unsigned dst=page(job)+i*40;
            if(n.source>=donorStart)importAbility(job,n.source,true);
            if(n.source<firstCustom || n.source>=donorStart){
                for(unsigned k=0;k<40;k+=4)st32(dst+k,ld32(nativeNode(job,n.source)+k));
            }else{
                for(unsigned k=0;k<40;k+=4)st32(dst+k,0);
                st32(dst,1+r.find(n.source)->level*256);
                st32(dst+8,n.source);
            }
            st32(dst+32,n.x);st32(dst+36,n.y);
            unsigned kind=1,parent=n.parent?0:~0u;
            if(n.parent>=firstCustom+2 && n.parent<donorStart+2)parent=n.parent-2;
            else if(n.parent>=2){
                unsigned src=nativeNode(job,n.parent-2);
                kind=ld8(src);parent=ld32(src+8);
            }
            st32(dst+16,kind);st32(dst+24,parent);st32(dst+28,n.parent?0:~0u);
        }
        for(unsigned k=0;k<40;k+=4)st32(page(job)+40*b.size+k,ld32(original(job)+40*nativeCount[job]+k));
    }
    // Clone first so independent definitions retain the disc defaults.
    for(auto &o:r.overrides){
        if(o.bonus.columns.empty())continue;
        unsigned dst=ld32(table+4*o.id);
        for(auto col:o.bonus.columns){
            st16(dst+24+2*col.index,col.base);
            st32(dst+36+4*col.index,std::bit_cast<unsigned>(col.growth100/100.f));
        }
    }
    st32(marker,magic);
    std::fprintf(stderr,"[RTA_COMPANIONS_V1] [RTA_RECIPES_V1] [RTA_PASSIVES_V1] [RTA_SKILLS_V2] [RTA_TREES_V1] [RTA_SKILL_CAP128_V2] registered %u skills\n",r.count);
    return true;
}
inline unsigned address(unsigned addr){
    if(addr<table || addr>table+4*skillEnd || !install())return addr;
    if(auto skill=registry().find((addr-table)/4))
        configure(object(skill->slot-102),*skill);
    return bank+addr-table;
}
inline unsigned branch(unsigned addr){
    auto &r=registry();
    if(!r.edited)return addr==wizard && install()?tree:addr;
    for(unsigned j=0;j<7;j++)if(addr==original(j) && r.branches[j].size && install())return page(j);
    return addr;
}
inline const Skill *lookup(unsigned ptr){
    if(ptr<objects || ptr>=object(skillCapacity) || (ptr-objects)%160)return nullptr;
    return registry().find(102+(ptr-objects)/160);
}
inline unsigned details(unsigned ptr,unsigned fallback){
    auto s=lookup(ptr);
    return s && !s->description.empty()?extra(s->slot-102)+192:fallback;
}
inline unsigned title(unsigned ptr,unsigned fallback){
    return lookup(ptr)?ptr+104:fallback;
}
// The local prediction clone simulates future inputs. It may consult
// the confirmed cooldown but must never advance or consume it.
constexpr unsigned prediction=rta_layout::pal?0x4040bc:0x4027bc;
inline void step(unsigned actor){
    if(actor==ld32(prediction))return;
    if((!registry().count && !registry().composite) || ld32(marker)!=magic)return;
    unsigned seat=ld32(actor+968);
    if(seat>=4)return;
    unsigned a=bank+3600+seat*4;
    st32(a,ld32(a)+1);
}
inline unsigned rank(unsigned seat,unsigned id){
    for(unsigned i=0;i<48;i++){
        unsigned a=party+seat*0x4c30+0x4b08+4*i;
        if(ld16(a)==65535)break;
        if(ld16(a)==id)return ld16(a+2);
    }
    return 0;
}
inline bool eligible(unsigned seat,const Skill &s){
    unsigned hero=party+seat*0x4c30;
    return seat<4 && s.allows(ld32(hero+80)) && ld8(hero+88)>=s.level;
}
inline bool learn(unsigned seat,unsigned id){
    if(id<102)return true;
    auto s=registry().find(id);
    if(!s || !install() || !eligible(seat,*s))return false;
    unsigned current=rank(seat,id);
    return current<s->ranks && ld8(party+seat*0x4c30+88)>=s->level+current;
}
// Every trigger uses confirmed game state and the existing simulation clock.
// No host wall time, local player index or presentation RNG enters the roll.
inline bool passes(const Effect& e,unsigned seat,unsigned slot,unsigned salt){
    unsigned hp=party+seat*0x4c30+172;
    float health=std::bit_cast<float>(ld32(hp));
    if(!(health>0) || (e.below<100 && health*100>=std::bit_cast<float>(ld32(hp+4))*e.below))return false;
    unsigned x=ld32(bank+3600+seat*4)*2654435761u+slot*7919u+salt*73u;
    x=(x^(x>>16))*2246822519u;
    return (x^(x>>13))%100<e.chance;
}
inline bool nearby(unsigned source,unsigned other,unsigned radius){
    if(source==other)return true;
    auto actor=[](unsigned seat){return ld32(party+seat*0x4c30+0x43d8);};
    unsigned a=actor(source),b=actor(other);
    if(a<0x100000||a>0x1fff800||b<0x100000||b>0x1fff800||ld32(a+968)!=source||ld32(b+968)!=other)return false;
    auto diff=[&](unsigned off){return std::bit_cast<float>(ld32(a+off))-std::bit_cast<float>(ld32(b+off));};
    float x=diff(16),y=diff(20);
    return x*x+y*y<=144.f*radius*radius;
}
inline void restore(unsigned seat,const Effect& e,unsigned value){
    for(unsigned j=0;j<4;j++){
        if(j!=seat && (e.kind!=Effect::PartyHeal || !nearby(seat,j,e.radius)))continue;
        unsigned hp=party+j*0x4c30+172;
        float current=std::bit_cast<float>(ld32(hp)),limit=std::bit_cast<float>(ld32(hp+4));
        if(current>0 && current<limit)st32(hp,std::bit_cast<unsigned>(std::min(limit,current+value)));
    }
}
inline bool roll(unsigned seat,unsigned slot,unsigned salt,unsigned chance){
    return (ld32(bank+3600+seat*4)*37u+slot*13u+salt*71u)%100<chance;
}
// Companion state is guest memory so rollback restores ownership, limits and timing.
constexpr unsigned petBase=0x5b000,petEnd=petBase+4*1024;
static_assert(page(7)<=petBase && petEnd<=0x60000);
inline unsigned petSeat(unsigned seat){return petBase+1024*seat;}
inline unsigned petRecord(unsigned seat,unsigned i){return petSeat(seat)+256+i*48;}
inline bool alivePet(unsigned r,unsigned seat){
    unsigned p=ld32(r);
    return p>=0x100000 && p<0x1fff800 && !(p&3) && ld32(p+72)==ld32(r+4) &&
        ld8(p+90)==seat && (ld32(p+12)&0x4009)==0x4000 && (ld32(p+168)&0x400000) &&
        ld32(party+seat*0x4c30+0x43d8)==ld32(r+8) &&
        std::bit_cast<float>(ld32(p+552))>0;
}
inline unsigned freePet(unsigned seat,const Skill& s,unsigned index){
    unsigned available=0,count=0;
    for(unsigned i=0;i<6;i++){
        unsigned r=petRecord(seat,i);
        if(!alivePet(r,seat))available=r;
        else if(ld32(r+12)==s.slot && ld32(r+16)==index)++count;
    }
    return count<s.pets[index].limit?available:0;
}
inline bool petCapacity(unsigned seat,const Skill& s){
    for(unsigned j=0;j<s.pets.size();j++)if(freePet(seat,s,j))return true;
    return false;
}
inline unsigned findPet(unsigned p){
    if(p<0x100000 || p>=0x1fff800 || !(ld32(p+12)&0x4000))return 0;
    unsigned seat=ld8(p+90);
    if(seat<4)for(unsigned i=0;i<6;i++){
        auto r=petRecord(seat,i);
        if(ld32(r)==p && alivePet(r,seat))return r;
    }
    return 0;
}
inline const Companion* petSpec(unsigned r){
    if(r)if(auto s=registry().find(ld32(r+12));s && ld32(r+16)<s->pets.size())return &s->pets[ld32(r+16)];
    return nullptr;
}
// Keep a private action record per owner and species. The original action
// builds its own actor, animation, AI and friendly links, including death cleanup.
inline unsigned nextPet(unsigned ptr,unsigned owner,unsigned rank,unsigned heading,unsigned pos,bool first){
    auto s=lookup(ptr);
    if(!s || s->pets.empty() || owner==ld32(prediction) || ld32(owner+968)>=4)return ptr;
    unsigned seat=ld32(owner+968),b=petSeat(seat);
    if(first){
        st32(b,0);st32(b+4,rank);st32(b+8,heading);st32(b+12,ptr);
        for(unsigned j=0;j<3;j++)st32(b+16+j*4,ld32(pos+4*j));
    }
    unsigned n=ld32(b),last=0;
    for(unsigned j=0;j<s->pets.size();j++){
        auto &e=s->pets[j];
        last+=e.count;
        if(n>=last)continue;
        unsigned r=freePet(seat,*s,j);
        if(!r){n=last;continue;}
        unsigned obj=b+32+j*104,src=ld32(table+4*e.creature);
        for(unsigned k=0;k<104;k+=4)st32(obj+k,ld32(src+k));
        if(e.scaling){
            st16(obj+24,e.scaling==1?ld8(party+seat*0x4c30+88):e.level);
            st32(obj+36,0);
        }
        st32(b,n+1);st32(b+28,r);st32(b+240,j);
        constexpr int x[]={1,-1,0,0,1,-1},y[]={0,0,1,-1,1,-1};
        for(unsigned k=0;k<3;k++)st32(pos+k*4,ld32(b+16+k*4));
        if(e.formation){
            for(unsigned k=0;k<2;k++){
                float v=std::bit_cast<float>(ld32(owner+16+k*4));
                v+=(k?y[n]:x[n])*(e.formation==1?22.f:45.f);
                st32(pos+k*4,std::bit_cast<unsigned>(v));
            }
        }
        return obj;
    }
    st32(b+12,0);
    return 0;
}
inline void petBurst(unsigned seat,unsigned p,unsigned kind){
    if(!kind)return;
    unsigned counter=petSeat(seat)+548,n=ld32(counter);
    unsigned a=petSeat(seat)+560+(n%12)*24;
    st32(counter,n+1);st32(a,0x50455431);st32(a+4,ld32(bank+3600+4*seat));st32(a+8,kind);
    for(unsigned j=0;j<3;j++)st32(a+12+4*j,ld32(p+16+4*j));
}
inline void spawnedPet(unsigned obj,unsigned p,unsigned owner){
    if(obj<petBase || obj>=petEnd || !p || ld32(owner+968)>=4)return;
    unsigned seat=ld32(owner+968),b=petSeat(seat),j=ld32(b+240),r=ld32(b+28);
    auto s=lookup(ld32(b+12));
    if(!s || j>=s->pets.size() || obj!=b+32+j*104 || r<petRecord(seat,0) || r>petRecord(seat,5))return;
    auto &e=s->pets[j];
    st32(r,p);st32(r+4,ld32(p+72));st32(r+8,owner);st32(r+12,s->slot);st32(r+16,j);
    st32(r+20,ld32(bank+3600+seat*4));
    for(unsigned k=0;k<3;k++)st32(r+24+4*k,ld32(p+16+4*k));
    for(unsigned off:{552u,556u})st32(p+off,std::bit_cast<unsigned>(std::bit_cast<float>(ld32(p+off))*e.health/100.f));
    st32(r+36,e.size);
    petBurst(seat,p,e.arrival);
    if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[pets] spawned %u seat %u id %u actor %x health %.1f active %u\n",s->slot,seat,e.creature,p,std::bit_cast<float>(ld32(p+552)),alivePet(r,seat));
}
inline bool ready(unsigned ptr,unsigned actor,bool consume=true){
    auto s=lookup(ptr);
    if(!s)return true;
    auto seat=ld32(actor+968);
    if(!eligible(seat,*s) || s->passive())return false;
    unsigned level=rank(seat,s->slot);
    if(!level || level>s->ranks)return false;
    unsigned tick=ld32(bank+3600+seat*4);
    unsigned last=cooldowns+(s->slot-102)*16+seat*4;
    if(ld32(last) && tick-(ld32(last)-1)<s->cooldown)return false;
    if(!consume || actor==ld32(prediction))return true;
    if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[skills] cast %u seat %u tick %u rank %u\n",s->slot,seat,tick,rank(seat,s->slot));
    st32(last,tick+1);
    unsigned index=0;
    for(auto &e:s->effects){
        if(e.event==Effect::Cast && passes(e,seat,s->slot,index))restore(seat,e,e.value(level));
        ++index;
    }
    return true;
}
}
