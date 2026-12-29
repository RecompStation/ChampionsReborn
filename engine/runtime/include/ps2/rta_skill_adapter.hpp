#pragma once
#include "ps2/memory.hpp"
#include "ps2/rta_skills.hpp"
#include "ps2/rta_campaign.hpp"
#include "ps2/rta_pack_art.hpp"
#include "ps2/rta_skill_geometry.hpp"
#include "rta_layout.hpp"
#include <bit>
#include <optional>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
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
constexpr unsigned waves=skill_geometry::waveBase;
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
// Only four characters can have live pages. A seat owns its page until
// the character changes, including when several players share one class.
constexpr unsigned page(unsigned job,unsigned seat=0){return job>=8?0x5c000+seat*1920:pages+job*1920;}
constexpr unsigned residents=page(8,4);
static_assert(residents+16<=0x60000);
inline unsigned pageJob(unsigned addr){
    for(unsigned j=0;j<7;++j)if(addr==page(j))return j;
    for(unsigned seat=0;seat<4;++seat)if(addr==page(8,seat))return ld16(residents+2*seat);
    return 7;
}
inline unsigned classOf(unsigned hero){return registry().identity(ld32(hero+80),ld32(hero+classOffset));}
inline unsigned choiceOf(unsigned hero){
    return registry().choice(classOf(hero),ld32(hero+classOffset));
}
inline bool canChoose(unsigned hero,unsigned slot){
    const auto& r=registry();
    const auto* spec=r.specialization(slot);
    return spec && spec->job==classOf(hero) && ld8(hero+88)>=r.specializationLevel &&
           !isSpecialized(ld32(hero+classOffset));
}
// The selected tab is local presentation state. Only the permanent choice
// travels with the hero. Live pages are shared by the two tabs of one seat.
inline unsigned activeTree(unsigned hero){
    unsigned job=classOf(hero);
    if(hero>=party && hero<party+4*0x4c30 && !registry().specializations.empty()){
        unsigned visible=ld8(residents+8+(hero-party)/0x4c30);
        // An uncommitted page can be inspected, but learn(), purchasePoints()
        // and room commands authorize against choiceOf(), never the visible page.
        if(visible && (visible==choiceOf(hero) || canChoose(hero,visible)))return classEnd+visible;
    }
    return job;
}
inline void previewSpecialization(unsigned hero,unsigned slot){
    if(hero>=party && hero<party+4*0x4c30 && canChoose(hero,slot))
        st8(residents+8+(hero-party)/0x4c30,slot);
}
inline void showSpecialization(unsigned hero,bool show){
    if(hero>=party && hero<party+4*0x4c30 && !registry().specializations.empty())
        st8(residents+8+(hero-party)/0x4c30,show?choiceOf(hero):0);
}
inline unsigned equipmentClass(unsigned hero){
    if(auto p=registry().profile(classOf(hero)))return p->equipment;
    return ld32(hero+80);
}
// Keep the disc's free spells only when they still occur on this tree.
// This also prevents a replaced starter from surviving on the hotbar.
inline void initialBook(unsigned hero,unsigned id){
    unsigned empty=0;
    for(unsigned k=0;k<8;k++){
        unsigned a=hero+0x4460+k*104;
        if(ld16(a)==id)return;
        if(!empty && ld16(a)==65535)empty=a;
    }
    if(!empty)return;
    // The ID is 32 bytes into a shortcut. A missing type tag selects the item renderer.
    for(unsigned i=0;i<104;i+=4)st32(empty-32+i,0);
    std::memcpy(g_ram+empty-32,"newstyle",9);
    st32(empty,id);st32(empty+4,1);
}
inline void pruneStartingSpells(unsigned hero,unsigned job){
    const auto &r=registry();
    const auto &b=r.branches[job];
    if(!b.size)return;
    unsigned out=hero+0x4b08;
    for(unsigned i=0;i<47;i++){
        unsigned entry=hero+0x4b08+i*4,id=ld16(entry);
        if(id==65535)break;
        bool keep=false;
        for(unsigned j=0;j<b.size;j++){
            unsigned source=b.nodes[j].source;
            if(source>=firstCustom && source<donorStart)keep=source==id;
            else{
                auto addr=nativeNode(r.base(job),source);
                keep=ld8(addr)==1 && ld32(addr+8)==id;
            }
            if(keep)break;
        }
        if(keep){st32(out,ld32(entry));out+=4;}
        else for(unsigned k=0;k<8;k++){
            unsigned bar=hero+0x4460+104*k;
            if(ld16(bar)==id){
                for(unsigned off=0;off<104;off+=4)st32(bar-32+off,0);
                st16(bar,65535);
            }
        }
    }
    st32(out,~0u);
}
constexpr unsigned tree=page(4);
static_assert(page(7)<=0x60000);
constexpr unsigned magic=0x314b4252;
inline unsigned object(unsigned i){return objects+i*160;}
inline void configure(unsigned dst,const Skill& s){
    // Keep the regional native action data intact. learn() enforces the rank cap.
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
inline void writePage(unsigned index,unsigned seat){
    auto &r=registry();
    unsigned job=r.base(index);
    auto &b=r.branches[index];
    if(!b.size)return;
    for(unsigned i=0;i<b.size;i++){
        const auto& n=b.nodes[i];
        unsigned dst=page(index,seat)+i*40;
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
        if(!n.prerequisites.empty())parent=~0u;
        else if(n.parent>=firstCustom+2 && n.parent<donorStart+2)parent=n.parent-2;
        else if(n.parent>=2){
            unsigned src=nativeNode(job,n.parent-2);
            kind=ld8(src);parent=ld32(src+8);
        }
        st32(dst+16,kind);st32(dst+24,parent);st32(dst+28,parent==~0u?~0u:0);
    }
    for(unsigned k=0;k<40;k+=4)st32(page(index,seat)+40*b.size+k,ld32(original(job)+40*nativeCount[job]+k));
}
namespace rules { inline unsigned attributeBonus(unsigned,unsigned); }
inline bool install(){
    attributeRule=rules::attributeBonus;
    auto &r=registry();
    if(!r.count && !r.edited && r.overrides.empty())return false;
    if(ld32(marker)==magic)return true;
    if(!ld32(table+404) || ld32(table+408) || ld32(wizard+800)!=65535)return false;
    // 75000 and 7F000 are occupied on both discs. Keep status records below 70000.
    for(unsigned j=0;j<r.branches.size();j++)for(unsigned i=0;i<r.branches[j].size;i++){
        unsigned id=r.branches[j].nodes[i].source;
        if(id>=donorStart && !importAbility(r.base(j),id,false))return false;
    }
    for(unsigned a=page(8);a<residents+8;a+=4)if(ld32(a))return false;
    for(unsigned i=bank;i<page(7);i+=4)if(ld32(i))return false;
    for(unsigned i=0x5b000;i<0x5c000;i+=4)if(ld32(i))return false;
    for(unsigned i=0;i<128*64;i+=4)if(ld32(waves+i))return false;
    if(r.advanced)for(unsigned i=0x6a000;i<0x70000;i+=4)if(ld32(i))return false;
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
    // Register borrowed passive attributes before any seat opens its Skills menu.
    // Opening a tab must not change which attributes exist for the simulation.
    for(auto& spec:r.specializations){
        const auto& b=r.branches[classEnd+spec.slot];
        for(unsigned i=0;i<b.size;i++)if(b.nodes[i].source>=donorStart)
            importAbility(r.base(spec.job),b.nodes[i].source,true);
    }
    for(unsigned j=0;j<7;j++)writePage(j,0);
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
    std::fprintf(stderr,"[RTA_RULES_V2] [RTA_RULES_V1] [RTA_CLASSES_V2] [RTA_UNASSIGNED_V1] [RTA_GROUPS_V1] [RTA_LINKS_V1] [RTA_RANKS_V1] [RTA_COMPANIONS_V2] [RTA_COMPANIONS_V1] [RTA_RECIPES_V1] [RTA_PASSIVES_V1] [RTA_SKILLS_V2] [RTA_SPECIALIZATIONS_V1] [RTA_SPEC_POINTS_V1] [RTA_TREES_V1] [RTA_SKILL_CAP128_V2] registered %u skills\n",r.count);
    return true;
}
inline unsigned address(unsigned addr){
    if(addr<table || addr>table+4*skillEnd || !install())return addr;
    if(auto skill=registry().find((addr-table)/4))
        configure(object(skill->slot-102),*skill);
    return bank+addr-table;
}
inline unsigned branch(unsigned addr,unsigned hero=0){
    auto &r=registry();
    if(hero>=party && hero<party+4*0x4c30){
        auto job=activeTree(hero);
        if(job>=8 && r.branches[job].size && install()){
            unsigned seat=(hero-party)/0x4c30;
            if(ld16(residents+2*seat)!=job){
                writePage(job,seat);
                st16(residents+2*seat,job);
            }
            return page(job,seat);
        }
    }
    if(!r.edited)return addr==wizard && install()?tree:addr;
    for(unsigned j=0;j<7;j++)if(addr==original(j) && r.branches[j].size && install())return page(j);
    return addr;
}
inline const Skill *lookup(unsigned ptr){
    if(ptr<objects || ptr>=object(skillCapacity) || (ptr-objects)%160)return nullptr;
    return registry().find(102+(ptr-objects)/160);
}
// Inventory and casts resolve the same indexed properties. Display-only
// templates are kept outside the gameplay hash, alongside skill names.
inline unsigned casterLevel(unsigned seat){
    return seat<4?std::clamp(unsigned(ld8(party+seat*0x4c30+88)),1u,60u):1;
}
inline const RankRule* statRule(unsigned ptr,unsigned column){
    auto s=lookup(ptr);
    if(!s || column>4)return nullptr;
    if(column==4)return s->rule(0);
    if(s->native)return s->rule(31+column);
    if(!s->type && column==0)return s->rule(3);
    return column==(!s->type?1u:0u)?s->rule(2):nullptr;
}
inline unsigned originalStat(unsigned obj,unsigned column,unsigned n){
    if(!n || column>4)return 0;
    unsigned first=ld16(obj+14+2*column);
    if(n<first)return 0;
    float base=std::int16_t(ld16(obj+24+2*column));
    return unsigned(std::max(0.f,std::round(base+(n-first)*std::bit_cast<float>(ld32(obj+36+4*column)))));
}
inline Companion petValues(const Skill& s,unsigned group,unsigned n,unsigned caster){
    auto p=s.companion(group,n,caster);
    if(!p.scaling)p.level=originalStat(ld32(table+4*(p.creature==90?90:11)),0,n);
    return p;
}
inline unsigned enchant(const Skill& s,unsigned group,unsigned n){
    return s.value(20+group*9,n,originalStat(ld32(table+44),1,n));
}
inline std::string creatureName(unsigned id){
    static constexpr const char* names[]={"Amphian","Ant","Ant Queen","Archer","Beetle","Bubonian","Cthulu","Cyclops","Cyclops II","Dozekar","Drachnid","Droid","Froglock","Ghoul","Goblin","G Spawn","Hag","Innoruuk","Kobold","Lesser Demon","Minotaur","Ogre","Orc","Raloszek","Rat","Rondo","Samurai","Sant","Scorpion","Sick Cyclops","Snow Beast","Spider","Undead Knight","Ulthork","War Boar","Wraith"};
    if(id==11)return "Skeleton Warrior";
    if(id==90)return "Badger";
    return id>=101 && id<=136?names[id-101]:"Companion";
}
inline std::string property(const Skill& s,std::string_view key,unsigned n,unsigned caster){
    if(key.starts_with("rule") && key.size()==5 && key[4]>='1' && unsigned(key[4]-'1')<s.combatRules.size()){
        const auto& rule=s.combatRules[key[4]-'1'];
        return std::to_string(rule.amount+(std::max(1u,n)-1)*rule.growth);
    }
    if(key=="name")return s.title;
    if(key=="rank")return std::to_string(n);
    if(key=="maxRank")return std::to_string(s.ranks);
    if(key=="caster")return std::to_string(caster);
    if(key=="element"){
        constexpr const char* types[]={"fire","cold","poison","shock","physical"};
        return types[s.element];
    }
    if(key=="shape"){
        constexpr const char* shapes[]={"ring","cone","bolt","chain","cloud"};
        return shapes[s.shape];
    }
    constexpr std::string_view keys[]={"mana","cooldown","power","radius","range","speed","duration","stacks","strength","targets","drain","bonus","chance"};
    unsigned defaults[]={s.mana,s.cooldown,s.power+(n-1)*s.growth,s.radius,s.range,s.speed,s.duration,s.stacks,s.strength,s.targets,s.drain,s.bonus,s.chance};
    for(unsigned i=0;i<13;i++)if(keys[i]==key)return std::to_string(s.value(i,n,defaults[i]));
    if(key.size()==5 && key.starts_with("stat") && key[4]>='0' && key[4]<='3'){
        unsigned i=key[4]-'0';
        return std::to_string(s.value(31+i,n,originalStat(object(s.slot-102),i,n)));
    }
    if(key.size()==7 && key.starts_with("effect") && key[6]>='1' && unsigned(key[6]-'1')<s.effects.size())
        return std::to_string(s.effects[key[6]-'1'].value(n));
    unsigned group=key.ends_with("2");
    if(group>=s.pets.size())return "?";
    if(group)key.remove_suffix(1);
    auto p=petValues(s,group,n,caster);
    if(key=="creature")return creatureName(p.creature);
    constexpr std::string_view petKeys[]={"level","count","limit","seconds","health","damage","guard","enchant","size"};
    unsigned numbers[]={p.level,p.count,p.limit,p.seconds,p.health,p.damage,p.guard,enchant(s,group,n),p.size};
    for(unsigned i=0;i<9;i++)if(key==petKeys[i])return std::to_string(numbers[i]);
    return "?";
}
inline std::string format(const Skill& s,std::string_view pattern,unsigned n,unsigned seat){
    std::string out;
    while(!pattern.empty() && out.size()<500){
        auto l=pattern.find('{'),r=pattern.find('}');
        if(l==pattern.npos || r==pattern.npos || r<l){out+=pattern;break;}
        out+=pattern.substr(0,l);
        out+=property(s,pattern.substr(l+1,r-l-1),std::clamp(n,1u,s.ranks),casterLevel(seat));
        pattern.remove_prefix(r+1);
    }
    return out;
}
inline std::string defaultDetails(const Skill& s){
    if(!s.pets.empty()){
        if(s.pets.size()==2)return "Summons {creature} and {creature2} companions to fight alongside you.";
        return "Summons {creature} companions to fight alongside you.";
    }
    if(!s.type){
        constexpr const char* shapes[]={"Release an expanding ring","Strike in a cone","Launch a bolt","Chain attacks between enemies","Create a lingering cloud"};
        constexpr const char* status[]={""," Can freeze enemies."," Can slow enemies."," Can burn enemies."," Can poison enemies."};
        return std::string(shapes[s.shape])+" dealing {element} damage."+status[s.status];
    }
    if(s.attribute())return "Permanently increases an attribute while this skill is learned.";
    if(s.type==10){
        constexpr const char* events[]={"while learned","after casting","on cast","when dealing damage","when taking damage","on spell contact","in a party aura"};
        if(s.effects.empty() && !s.combatRules.empty())return "Passive combat rules while learned.";
        std::string text="Passive effects";
        unsigned seen=0;
        for(auto& e:s.effects)if(!(seen&(1u<<e.event))){
            text+=seen?", ":" ";
            text+=events[e.event];seen|=1u<<e.event;
        }
        return text+".";
    }
    // The original action supplies its localized details for unmodified mechanics.
    return {};
}
inline std::string defaultRank(const Skill& s){
    if(s.type==10 && s.effects.empty() && !s.combatRules.empty() && !s.combatRules.front().action)
        return "Explosion deals {rule1} damage.";
    if(!s.pets.empty()){
        if(s.pets.size()==2)return "{count} x {creature} Lv {level}, {count2} x {creature2} Lv {level2}.";
        std::string text="{count} x {creature} Lv {level}.";
        if(s.pets[0].creature!=90)text+=" Enchant {enchant}%.";
        return text;
    }
    if(!s.type && (!s.rules.empty() || s.shape || s.status || s.element)){
        std::string line="{power} {element} power, ";
        line+=s.shape==2 || s.shape==3?"{range} ft {shape}.":"{radius} ft {shape}.";
        if(s.shape==3)line+=" Targets {targets}.";
        if(s.shape==4 || s.status)line+=" Duration {duration} ticks.";
        return line+" Mana {mana}.";
    }
    if(!s.rules.empty()){
        if(s.type==9){
            std::string line;
            for(auto& c:s.columns)if(c.index<4)line+="Stat "+std::to_string(c.index+1)+" {stat"+std::to_string(c.index)+"}. ";
            if(!line.empty())return line+"Mana {mana}.";
        }
        if(s.type==1)return "Healing power {power}. Mana {mana}.";
        if(s.type==2)return "Fire weapon power {power}. Mana {mana}.";
        if(s.type==3)return "Counterattack power {power}.";
        if(s.type==4)return "Disease power {power}. Mana {mana}.";
    }
    return {};
}
inline void writeLine(unsigned addr,const std::string& text,unsigned capacity){
    unsigned size=std::min(unsigned(text.size()),capacity-1);
    for(unsigned i=0;i<size;i++)st16(addr+2*i,(unsigned char)text[i]);
    st16(addr+2*size,0);
}
inline unsigned details(unsigned ptr,unsigned fallback,unsigned current=1,unsigned seat=0){
    auto s=lookup(ptr);
    if(!s)return fallback;
    std::string text=s->description;
    if(text.empty())text=defaultDetails(*s);
    if(text.empty())return fallback;
    unsigned addr=extra(s->slot-102)+192;
    writeLine(addr,format(*s,text,current,seat),160);
    return addr;
}
inline unsigned title(unsigned ptr,unsigned fallback){
    return lookup(ptr)?ptr+104:fallback;
}
// The local prediction clone simulates future inputs. It may consult
// the confirmed cooldown but must never advance or consume it.
constexpr unsigned prediction=rta_layout::pal?0x4040bc:0x4027bc;
namespace rules {inline void update(unsigned,unsigned);}
inline void step(unsigned actor){
    if(actor==ld32(prediction))return;
    // The player step runs even with no custom skills installed. Recover
    // only a live party member on Kelethin's missing-floor sentinel.
    if(campaign::kelethin.selected.load() && actor>=0x100000 && actor<0x1fff800 &&
       std::bit_cast<float>(ld32(actor+24))<=-99999.f){
        constexpr unsigned desc=rta_layout::pal?0x4516c8:0x44fdc8;
        unsigned seat=ld32(actor+968),world=ld32(desc);
        if(seat<4 && ld32(party+seat*0x4c30+0x43d8)==actor &&
           std::bit_cast<float>(ld32(party+seat*0x4c30+172))>0 &&
           (ld32(desc+0x50)|0x202020u)==0x627568 && world>=0x100000 &&
           world<0x1ffffc0 && ld32(world)==342 && ld32(world+36)==world+0x69e00){
            // Donor default arrival on the platform next to Leithkorias.
            st32(actor+16,std::bit_cast<unsigned>(-1352.1882f));
            st32(actor+20,std::bit_cast<unsigned>(-2899.8127f));
            st32(actor+24,std::bit_cast<unsigned>(119.5f));
            std::fprintf(stderr,"[campaign] Kelethin fall recovery slot=%u\n",seat);
        }
    }
    if((!registry().count && !registry().composite) || ld32(marker)!=magic)return;
    unsigned seat=ld32(actor+968);
    if(seat>=4)return;
    unsigned a=bank+3600+seat*4;
    st32(a,ld32(a)+1);
    rules::update(seat,actor);
}
inline unsigned rank(unsigned seat,unsigned id){
    for(unsigned i=0;i<48;i++){
        unsigned a=party+seat*0x4c30+0x4b08+4*i;
        if(ld16(a)==65535)break;
        if(ld16(a)==id)return ld16(a+2);
    }
    return 0;
}
// Both editions store spell ranks by ID and attribute ranks by class table
// index. Consult the active player's saved ranks, never another player's page.
inline bool hasParent(unsigned seat,unsigned job,unsigned source){
    if(source>=firstCustom && source<donorStart)return rank(seat,source)>0;
    const unsigned node=nativeNode(job,source),id=ld32(node+8);
    if(ld8(node)==1)return rank(seat,id)>0;
    const unsigned base=original(0)-18584-2760+job*2696;
    for(unsigned i=0;i<48;i++)if(id && ld32(base+i*56)==id && !ld32(base+i*56+4)){
        unsigned value=ld8(party+seat*0x4c30+239+i);
        return value>0 && value<=20;
    }
    return false;
}
inline bool meets(unsigned seat,unsigned job,const Node& n){
    if(n.parent==groupedParents){
        unsigned long long required=0,learned=0;
        for(unsigned i=0;i<n.prerequisites.size();++i){
            unsigned group=n.groups[i];
            bool known=hasParent(seat,job,n.prerequisites[i]);
            if(!group){
                if(!known)return false;
            }else{
                required|=1ull<<group;
                if(known)learned|=1ull<<group;
            }
        }
        return required==learned;
    }
    const bool all=n.parent==allParents;
    for(unsigned key:n.prerequisites)
        if(hasParent(seat,job,key)!=all)return !all;
    return all;
}
inline std::optional<bool> requirements(unsigned seat,unsigned address){
    if(seat>=4 || !registry().edited)return {};
    unsigned job=activeTree(party+seat*0x4c30);
    if(job==7)return {};
    unsigned offset=address-page(job,seat);
    auto& branch=registry().branches[job];
    if(offset%40 || offset/40>=branch.size)return {};
    const auto& node=branch.nodes[offset/40];
    if(node.prerequisites.empty())return {};
    return meets(seat,registry().base(job),node);
}
inline bool eligible(unsigned seat,const Skill &s){
    unsigned hero=party+seat*0x4c30;
    return seat<4 && registry().allows(s,classOf(hero),choiceOf(hero)) && ld8(hero+88)>=s.level;
}
// A borrowed native ability may appear on several alternatives. A matching
// base placement or a matching chosen placement always takes precedence.
// The specialization ledger is derived from permanent ranks, so it also
// survives imports and rollback without allocating another save field.
inline unsigned specializationPoints(unsigned hero,unsigned kind=2,unsigned id=0,bool* matches=nullptr){
    const auto& r=registry();
    unsigned slot=choiceOf(hero);
    if(!slot)return 0;
    unsigned base=r.base(classOf(hero)),spent=0,seat=(hero-party)/0x4c30;
    const auto& branch=r.branches[classEnd+slot];
    for(unsigned i=0;i<branch.size;i++){
        unsigned source=branch.nodes[i].source,type=1,key=source;
        if(source<firstCustom || source>=donorStart){
            unsigned node=nativeNode(base,source);
            type=ld8(node);key=ld32(node+8);
        }
        if(matches && kind==type && id==key)*matches=true;
        if(type==1)spent+=rank(seat,key);
        else{
            unsigned table=original(0)-18584-2760+base*2696;
            for(unsigned j=0;j<48;j++)if(ld32(table+56*j)==key && !ld32(table+56*j+4)){
                unsigned value=ld8(hero+239+j);
                if(value<=20)spent+=value;
                break;
            }
        }
    }
    unsigned earned=r.specializationAwards[std::min(60u,unsigned(ld8(hero+88)))];
    return earned>spent?earned-spent:0;
}
inline unsigned panelPoints(unsigned hero){
    return activeTree(hero)>=classEnd?specializationPoints(hero):ld32(hero+232);
}
// Purchases can arrive from another seat without its local tab selection.
inline unsigned purchasePoints(unsigned hero,unsigned kind,unsigned id,bool debit=false){
    bool spec=false;
    if(!registry().specializations.empty() && hero>=party && hero<party+4*0x4c30){
        auto points=specializationPoints(hero,kind,id,&spec);
        if(spec)return points;
    }
    unsigned points=ld32(hero+232);
    if(debit && points)st32(hero+232,points-1);
    return points;
}
inline bool allowedNative(unsigned seat,unsigned kind,unsigned id){
    const auto& r=registry();
    if(r.specializations.empty() || kind>1)return true;
    if(seat>=4)return false;
    const unsigned hero=party+seat*0x4c30,job=classOf(hero),slot=choiceOf(hero);
    if(job==7)return false;
    const unsigned base=r.base(job);
    auto contains=[&](unsigned key){
        auto& b=r.branches[key];
        unsigned count=b.size?b.size:nativeCount[base];
        for(unsigned i=0;i<count;i++){
            unsigned source=b.size?b.nodes[i].source:i;
            if(source>=firstCustom && source<donorStart)continue;
            unsigned node=nativeNode(base,source);
            if(ld8(node)==kind && ld32(node+8)==id)return true;
        }
        return false;
    };
    for(auto& spec:r.specializations)
        if(spec.job==job && spec.slot!=slot && contains(classEnd+spec.slot))
            return contains(job) || (slot && contains(classEnd+slot));
    return true;
}
inline bool learn(unsigned seat,unsigned id){
    // A peer need not be looking at the same tab. Check authorized trees
    // directly, without swapping any live UI page during a purchase.
    if(seat>=4)return false;
    const auto& r=registry();
    unsigned hero=party+seat*0x4c30,job=classOf(hero);
    if(job==7)return false;
    if(r.edited){
        unsigned slot=choiceOf(hero);
        for(unsigned index:{job,slot?classEnd+slot:7u}){
            if(index==7)continue;
            const auto& b=r.branches[index];
            for(unsigned i=0;i<b.size;i++){
                const auto& n=b.nodes[i];
                if(n.prerequisites.empty())continue;
                unsigned base=r.base(job);
                if(n.source>=firstCustom && n.source<donorStart){
                    if(n.source!=id)continue;
                }else{
                    unsigned row=nativeNode(base,n.source);
                    if(ld8(row)!=1 || ld32(row+8)!=id)continue;
                }
                if(!meets(seat,base,n))return false;
            }
        }
    }
    if(id<102)return allowedNative(seat,1,id);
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
    return count<s.value(15+9*index,rank(seat,s.slot),s.pets[index].limit)?available:0;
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
inline std::optional<Companion> petSpec(unsigned r){
    if(r)if(auto s=registry().find(ld32(r+12));s && ld32(r+16)<s->pets.size())
        return s->companion(ld32(r+16),std::clamp(ld32(r+44),1u,s->ranks),1);
    return {};
}
// Keep a private action record per owner and species. The original action
// builds its own actor, animation, AI and friendly links, including death cleanup.
namespace rules {inline unsigned choose(unsigned,unsigned,bool);}
inline unsigned nextPet(unsigned ptr,unsigned owner,unsigned rank,unsigned heading,unsigned pos,bool first){
    auto s=lookup(ptr);
    if(!s || s->pets.empty() || owner==ld32(prediction) || ld32(owner+968)>=4)return ptr;
    unsigned seat=ld32(owner+968),b=petSeat(seat);
    if(first){
        st32(b,0);st32(b+4,rank);st32(b+8,heading);st32(b+12,ptr);
        for(unsigned j=0;j<3;j++)st32(b+16+j*4,ld32(pos+4*j));
        // Sample once for the whole group, including non-default formations.
        if(s->travel.origin==3){
            float angle=ld16(owner+56)*.00009587379924f;
            for(unsigned j=0;j<2;j++){
                float v=std::bit_cast<float>(ld32(owner+16+j*4));
                st32(b+16+4*j,std::bit_cast<unsigned>(v+12.f*s->travel.aimRange*(j?std::sin(angle):std::cos(angle))));
            }
        }else if(s->travel.origin){
            if(auto target=rules::choose(owner,s->travel.aimRange,s->travel.origin==2))
                for(unsigned j=0;j<3;j++)st32(b+16+4*j,ld32(target+16+4*j));
        }
    }
    unsigned n=ld32(b),last=0;
    for(unsigned j=0;j<s->pets.size();j++){
        auto e=petValues(*s,j,std::clamp(ld32(b+4),1u,s->ranks),casterLevel(seat));
        last+=e.count;
        if(n>=last)continue;
        unsigned r=freePet(seat,*s,j);
        if(!r){n=last;continue;}
        unsigned obj=b+32+j*104,src=ld32(table+4*(e.creature==90?90:11));
        for(unsigned k=0;k<104;k+=4)st32(obj+k,ld32(src+k));
        if(e.scaling){
            st16(obj+24,e.scaling==1?ld8(party+seat*0x4c30+88):e.level);
            st32(obj+36,0);
        }
        if(e.creature!=90 && s->rule(20+j*9)){
            st16(obj+26,enchant(*s,j,ld32(b+4)));
            st32(obj+40,0);
        }
        st32(b,n+1);st32(b+28,r);st32(b+240,j);
        constexpr int x[]={1,-1,0,0,1,-1},y[]={0,0,1,-1,1,-1};
        for(unsigned k=0;k<3;k++)st32(pos+k*4,ld32(b+16+k*4));
        if(!e.formation && (e.count>1 || s->pets.size()>1)){
            // The original single-target cast passes the same point for every member.
            float theta=ld16(owner+56)*(6.28318530718f/65536.f);
            float side=(n%2?1.f:-1.f)*19.f,forward=30.f*(n/2);
            st32(pos,std::bit_cast<unsigned>(std::bit_cast<float>(ld32(b+16))-std::sin(theta)*side+std::cos(theta)*forward));
            st32(pos+4,std::bit_cast<unsigned>(std::bit_cast<float>(ld32(b+20))+std::cos(theta)*side+std::sin(theta)*forward));
        }
        if(e.formation){
            for(unsigned k=0;k<2;k++){
                float v=std::bit_cast<float>(ld32((s->travel.origin?b:owner)+16+k*4));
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
    auto e=petValues(*s,j,std::clamp(ld32(b+4),1u,s->ranks),casterLevel(seat));
    st32(r,p);st32(r+4,ld32(p+72));st32(r+8,owner);st32(r+12,s->slot);st32(r+16,j);
    st32(r+20,ld32(bank+3600+seat*4));
    for(unsigned k=0;k<3;k++)st32(r+24+4*k,ld32(p+16+4*k));
    for(unsigned off:{552u,556u})st32(p+off,std::bit_cast<unsigned>(std::bit_cast<float>(ld32(p+off))*e.health/100.f));
    st32(r+44,ld32(b+4));
    st32(r+36,e.size);st32(r+40,e.creature);
    art::trigger(s->id,seat,"arrival",std::bit_cast<float>(ld32(p+16)),std::bit_cast<float>(ld32(p+20)),std::bit_cast<float>(ld32(p+24)));
    petBurst(seat,p,e.arrival?e.arrival:(e.count>1 || s->pets.size()>1?5:0));
    if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[pets] spawned %u seat %u id %u actor %x health %.1f active %u\n",s->slot,seat,e.creature,p,std::bit_cast<float>(ld32(p+552)),alivePet(r,seat));
}
#include "ps2/rta_skill_rules.hpp"
namespace rules { inline unsigned attributeBonus(unsigned seat,unsigned i){return stat(seat,Strength+i);} }
inline bool ready(unsigned ptr,unsigned actor,bool consume=true){
    auto s=lookup(ptr);
    if(!s)return true;
    auto seat=ld32(actor+968);
    if(!eligible(seat,*s) || s->passive())return false;
    unsigned level=rank(seat,s->slot);
    if(!level || level>s->ranks)return false;
    unsigned tick=ld32(bank+3600+seat*4);
    unsigned last=cooldowns+(s->slot-102)*16+seat*4;
    if(ld32(last) && tick-(ld32(last)-1)<s->value(1,level,s->cooldown)*(100-std::min(95u,rules::stat(seat,rules::Cooldown)))/100)return false;
    if(!consume || actor==ld32(prediction))return true;
    if(std::getenv("RTA_SKILL_TRACE"))std::fprintf(stderr,"[skills] cast %u seat %u tick %u rank %u\n",s->slot,seat,tick,rank(seat,s->slot));
    st32(last,tick+1);
    art::trigger(s->id,seat,"cast",real(actor+16),real(actor+20),real(actor+24));
    rules::aim(actor,s->travel);
    petBurst(seat,actor,s->travel.castFx);
    if(s->type)rules::linger(seat,actor,s->travel,real(actor+16),real(actor+20));
    rules::dispatch(seat,rules::Cast,0,nullptr,s->slot);
    unsigned index=0;
    for(auto &e:s->effects){
        if(e.event==Effect::Cast && passes(e,seat,s->slot,index))restore(seat,e,e.value(level));
        ++index;
    }
    return true;
}
}
