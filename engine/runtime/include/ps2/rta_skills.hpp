#pragma once
#include <array>
#include <bitset>
#include <algorithm>
#include <vector>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include <string>

namespace ps2::skills {
constexpr unsigned bank=0x40000, marker=bank+1024, magic=0x314b4252, effects=0x60000;
constexpr unsigned classEnd=256; // One byte in character and lobby records.
constexpr unsigned firstCustom=102, skillCapacity=128, skillEnd=firstCustom+skillCapacity;
constexpr unsigned pageCapacity=47; // 48 saved ranks including the end marker
// The field ordinals follow RANK_KEYS in rta_content.py.
struct RankRule {
    unsigned key{},offset=59,cap=60;
    std::vector<unsigned> values;
    unsigned at(unsigned rank,unsigned caster=1)const{
        if(values.empty())return unsigned(std::clamp(int(caster)+int(offset)-59,1,int(cap)));
        return values[std::clamp(rank,1u,unsigned(values.size()))-1];
    }
};
struct Effect {
    enum Kind {Damage,Critical,Dodge,Guard,Leech,Heal,PartyHeal,Freeze,Slow,Burn,Poison,Extra,Vulnerable,Strength,Intelligence,Dexterity,Stamina};
    enum Event {Learned,AfterCast,Cast,Dealt,Hurt,Contact,Aura};
    unsigned kind,event,amount,growth,chance,below,duration,radius;
    std::vector<unsigned> rankValues;
    unsigned value(unsigned rank)const{
        if(!rank)return 0;
        return rank<=rankValues.size()?rankValues[rank-1]:amount+(rank-1)*growth;
    }
};
struct Column {unsigned index,base,growth100;};
struct Companion {
    unsigned creature,count,limit,seconds,health,damage,guard,scaling,level,formation,behavior,arrival,departure,size;
};
struct CombatRule {
    unsigned event=0;
    unsigned action=0;
    unsigned origin=0;
    unsigned weapon=0;
    unsigned match=0;
    unsigned health=0;
    unsigned mana=0;
    unsigned enemyHealth=0;
    unsigned status=0;
    unsigned distance=0;
    unsigned chance=100;
    unsigned every=1;
    unsigned interval=0;
    unsigned amount=20;
    unsigned growth=0;
    unsigned radius=8;
    unsigned limit=8;
    unsigned primary=0;
    unsigned duration=180;
    unsigned stacking=0;
    unsigned stacks=1;
    unsigned visual=0;
    unsigned repeats=1;
    unsigned delay=30;
    unsigned sustain=0;
    unsigned upkeep=0;
    unsigned dependency=0;
    unsigned speed=20;
    unsigned recipient=0,footprint=0,width=3,arc=90,change=0;
    unsigned delivery=0,trail=0,afterFx=0,afterTicks=90,reach=40;
};
struct Travel {
    unsigned aim=0;
    unsigned lifetime=600;
    unsigned pierce=0;
    unsigned bounce=0;
    unsigned count=1;
    unsigned spread=45;
    unsigned origin=0;
    unsigned impactSound=0;
    unsigned castFx=0,flightFx=0,hitFx=0,lingerFx=0,lingerTicks=90,facing=0,aimRange=20,arc=90;
};
struct Skill {
    std::vector<CombatRule> combatRules;
    Travel travel;
    std::vector<Companion> pets;
    std::string id,title;
    unsigned type,slot,level,ranks,mana,cooldown,power,growth,radius;
    unsigned icon=0;
    std::bitset<classEnd> classes{},specializations{};
    bool allows(unsigned job)const{return job!=7 && job<classEnd && classes[job];}
    std::string description;
    unsigned shape=0,element=0,particle=0,impact=0,status=0,stacking=0,trigger=0,animation=0,sound=0;
    unsigned range=12,speed=20,duration=90,stacks=1,strength=10,targets=3,drain=0,bonus=0,chance=100;
    unsigned native=0;
    std::vector<Effect> effects;
    std::vector<Column> columns;
    bool attribute()const{return type>=5 && type<=8;}
    bool passive() const {return type==3 || attribute() || type==10;}
    std::vector<RankRule> rules;
    std::string rankDescription;
    const RankRule* rule(unsigned key)const{
        for(auto& r:rules)if(r.key==key)return &r;
        return nullptr;
    }
    unsigned value(unsigned key,unsigned rank,unsigned fallback,unsigned caster=1)const{
        auto r=rule(key);
        return r?r->at(rank,caster):fallback;
    }
    Companion companion(unsigned group,unsigned rank,unsigned caster)const{
        auto p=pets[group];
        unsigned k=13+group*9;
        p.level=value(k,rank,p.scaling==1?caster:p.scaling==2?p.level:(p.creature==90?0:12)+rank,caster);
        if(rule(k))p.scaling=2;
        p.count=value(k+1,rank,p.count);
        p.limit=value(k+2,rank,p.limit);
        p.seconds=value(k+3,rank,p.seconds);
        p.health=value(k+4,rank,p.health);
        p.damage=value(k+5,rank,p.damage);
        p.guard=value(k+6,rank,p.guard);
        p.size=value(k+8,rank,p.size);
        return p;
    }
    unsigned bonusAt(unsigned rank)const{
        return attribute() && rank && rank<=ranks?value(2,rank,power+(rank-1)*growth):0;
    }
    unsigned donor() const {
        if(native)return native;
        if(type>=5)return 2; // Dodge provides the passive spell interface.
        constexpr unsigned ids[]={95,55,13,9,4};
        return ids[type];
    }
};
constexpr unsigned anyParent=372,allParents=373,groupedParents=374,groupStride=512;
struct Node {
    unsigned source,x,y,parent;
    std::vector<unsigned> prerequisites;
    std::vector<unsigned char> groups; // zero is mandatory, positive groups each need one learned skill
    bool connects(unsigned key,unsigned id)const{
        if(!prerequisites.empty())
            return std::binary_search(prerequisites.begin(),prerequisites.end(),key);
        return parent==1 ? id==60 || id==61 : parent==key+2;
    }
};
constexpr unsigned donorStart=230, donorEnd=donorStart+7*20;
static_assert(donorStart>=skillEnd);
struct Branch { std::array<Node,pageCapacity> nodes{}; unsigned size=0; };
constexpr unsigned nativeCount[]={17,17,17,17,20,18,16};
constexpr unsigned classTag=0x434c5300,classOffset=19500;
// Keep legacy class tags for heroes without a choice. The native game
// writes +0x4c29 during initialization, so use only the existing Reborn
// class word: SP in the high half, then the specialization and class slots.
constexpr unsigned specializationTag=0x53500000;
constexpr bool isSpecialized(unsigned tag){return (tag&0xffff0000)==specializationTag;}
constexpr unsigned specializationWord(unsigned job,unsigned slot){
    return specializationTag|(slot<<8)|job;
}
struct Specialization {
    unsigned slot,job;
    std::string name,description,id;
};
struct ClassProfile {
    bool defined=false;
    unsigned base=0,enabled=0,races=0,stats[4]{},points=0,gold=0,skillPoints=0,
        health=0,mana=0,healthGrowth=0,manaGrowth=0,extraSkills=0,damage=0,critical=0,
        healing=0,regen=0,equipment=0,icon=0,starter=0,potions=0,manaPotions=0,weapon=0;
    std::array<unsigned,6> armor{}; // Shield, chest, boots, gloves, head, legs
    std::bitset<64> explicitGear{};
    std::array<unsigned,7> startingItems{}; // One-based variant index, weapon then armor order.
    std::string name,description,assetId;
};
struct Registry {
    std::vector<Branch> branches=std::vector<Branch>(classEnd);
    std::vector<ClassProfile> profiles=std::vector<ClassProfile>(classEnd);
    unsigned specializationLevel=30;
    std::array<unsigned,61> specializationAwards{};
    std::vector<Specialization> specializations;
    const Specialization* specialization(unsigned slot)const{
        if(!slot || slot>=classEnd)return nullptr;
        for(auto &spec:specializations)if(spec.slot==slot)return &spec;
        return nullptr;
    }
    unsigned choice(unsigned job,unsigned tagged)const{
        if(!isSpecialized(tagged) || (tagged&255)!=job)return 0;
        auto spec=specialization((tagged>>8)&255);
        return spec && spec->job==job?spec->slot:0;
    }
    bool allows(const Skill& s,unsigned job,unsigned slot)const{
        return s.allows(job) || (slot && slot<classEnd && s.specializations[slot] &&
               choice(job,specializationWord(job,slot))==slot);
    }
    unsigned base(unsigned job)const{
        if(job>=classEnd){
            auto spec=specialization(job-classEnd);
            if(!spec)return 7;
            job=spec->job;
        }
        return job<7?job:profiles[job].base;
    }
    unsigned identity(unsigned job,unsigned tag)const{
        unsigned i=tag&255;
        if(isSpecialized(tag)){
            if(!choice(i,tag))return 7;
            if(i<7)return i==job?i:7;
        }else if((tag&0xffffff00)!=classTag)return job<7?job:7;
        return i>=8 && i<classEnd && profiles[i].defined && profiles[i].base==job?i:7;
    }
    const ClassProfile* profile(unsigned i)const{
        return i<classEnd && profiles[i].defined?&profiles[i]:nullptr;
    }
    struct Override {unsigned id;Skill bonus{};};
    std::vector<Override> overrides;
    bool edited=false,composite=false,advanced=false;
    std::array<Skill,skillCapacity> entries{};
    unsigned count=0;
    const Skill* find(unsigned id) const {
        return id>=102 && id-102<count ? &entries[id-102] : nullptr;
    }
    const Skill* learned(unsigned id)const{
        if(id>=firstCustom)return find(id);
        for(auto &o:overrides)if(o.id==id)return &o.bonus;
        return nullptr;
    }
    template<class Word,class Byte,class Visit>
    void eachLearned(unsigned hero,unsigned table,Word word,Byte byte,Visit visit)const{
        if(!count && overrides.empty())return;
        unsigned job=word(hero+80);
        if(job>=7)return;
        auto actual=identity(job,word(hero+classOffset));
        auto slot=specializations.empty()?0:choice(actual,word(hero+classOffset));
        for(unsigned i=0;i<47;i++){
            unsigned record=word(hero+0x4b08+4*i),id=record&65535;
            if(id==65535)break;
            unsigned rank=record>>16;
            if(auto s=learned(id);s && rank && rank<=s->ranks && allows(*s,actual,slot) && byte(hero+88)>=s->level)
                visit(*s,rank);
        }
        constexpr unsigned masks[]={16,64,512,131072,262144};
        for(auto &o:overrides)if(o.id>=1000){
            for(unsigned i=0;i<48;i++){
                unsigned addr=table+2696*job+56*i;
                if(word(addr)!=masks[o.id-1000] || word(addr+4))continue;
                unsigned rank=byte(hero+239+i);
                if(rank && rank<=20)visit(o.bonus,rank);
                break;
            }
        }
    }
    bool load(std::string_view data,std::string_view labels={}){
        Registry next;
        if(data.empty())return false;
        while(true){
            auto pos=data.find(';');
            auto row=data.substr(0,pos);

            if(row.starts_with("z,") && row.find_first_of("!^@:")!=row.npos)return false;
            std::string_view advanced;
            if(auto end=row.find(':');end!=row.npos){
                if(row.starts_with("c,") || row.starts_with("t,") || row.starts_with("o,") || end+1==row.size() || row.back()==',')return false;
                advanced=row.substr(end+1);
                row=row.substr(0,end);
            }
            auto suffix=row.find('@');
            std::string_view progression;
            if(suffix!=row.npos){
                progression=row.substr(suffix+1);
                if(progression.empty() || progression.back()==',' || row.starts_with("o,") || row.starts_with("t,"))return false;
                row=row.substr(0,suffix);
            }
            auto extension=row.find('!');
            auto extra=extension==row.npos?std::string_view{}:row.substr(extension+1);
            row=row.substr(0,extension);
            if(extension!=row.npos && (extra.empty() || extra.back()==',' || row.starts_with("t,")))return false;
            auto take=[&](){
                auto end=row.find(',');
                auto field=row.substr(0,end);
                row=end==row.npos?std::string_view{}:row.substr(end+1);
                return field;
            };
            if(row.empty() || row.back()==',')return false;
            auto read=[&](unsigned &out,unsigned lo,unsigned hi){
                if(row.empty())return false;
                auto token=take();
                auto end=token.data()+token.size();
                auto parsed=std::from_chars(token.data(),end,out);
                return parsed.ec==std::errc{} && parsed.ptr==end && out>=lo && out<=hi;
            };
            auto readEffects=[&](Skill &skill){
                unsigned count;
                if(!read(count,0,8))return false;
                for(unsigned i=0;i<count;i++){
                    Effect e{};
                    constexpr unsigned limits[]={300,100,95,90,100,2000,2000,1,95,500,500,2000,200,200,200,200,200};
                    constexpr unsigned events[]={67,67,67,67,67,60,60,40,40,40,40,40,67,1,1,1,1};
                    if(!read(e.kind,0,16)||!read(e.event,0,6)||!read(e.amount,1,2000)||!read(e.growth,0,2000)||
                       !read(e.chance,1,100)||!read(e.below,1,100)||!read(e.duration,1,3600)||!read(e.radius,1,60)||
                       e.value(skill.ranks)>limits[e.kind] || !(events[e.kind]&(1u<<e.event)) ||
                       (e.event==Effect::Contact && skill.type) ||
                       ((e.event==Effect::Cast || e.event==Effect::AfterCast) && skill.passive()) ||
                       (e.kind>=Effect::Strength && (e.chance!=100 || e.below!=100)))return false;
                    skill.effects.push_back(e);
                }
                if(!row.empty() || (!count && !skill.native && skill.columns.empty()))return false;
                return true;
            };
            if(row.starts_with("o,")){
                row.remove_prefix(2);
                Override o{};
                unsigned count,mask=0;
                if(!read(o.id,1,1004) || (o.id>99 && o.id<1000)||!row.empty()||extra.empty()||
                   (!next.overrides.empty() && o.id<=next.overrides.back().id))return false;
                row=extra;
                if(!read(count,0,5) || (o.id>=1000 && count))return false;
                for(unsigned i=0;i<count;i++){
                    Column col{};
                    if(!read(col.index,0,4)||!read(col.base,1,2000)||!read(col.growth100,0,30000)||
                       (mask&(1u<<col.index)))return false;
                    mask|=1u<<col.index;
                    o.bonus.columns.push_back(col);
                }
                o.bonus.slot=o.id;o.bonus.type=10;o.bonus.ranks=20;o.bonus.classes.set();
                if(!readEffects(o.bonus))return false;
                if(!o.bonus.effects.empty())next.composite=true;
                next.overrides.push_back(std::move(o));
                if(pos==data.npos)break;
                data.remove_prefix(pos+1);
                continue;
            }
            if(!next.overrides.empty())return false;
            if(row.starts_with("z,")){
                row.remove_prefix(2);
                Specialization spec{};
                unsigned level;
                if(next.edited || !read(spec.slot,1,255) || next.specialization(spec.slot) ||
                   !read(spec.job,0,255) || spec.job==7 || (spec.job>=8 && !next.profile(spec.job)) ||
                   !read(level,1,60) || (!next.specializations.empty() && next.specializationLevel!=level))return false;
                auto name=take(),desc=take();
                spec.id=take();
                if(spec.id.empty())return false;
                const bool curve=!row.empty();
                unsigned total=0;
                for(unsigned n=level;n<=60;++n){
                    unsigned grant=1;
                    if(curve && !read(grant,0,20))return false;
                    total+=grant;
                    if(!next.specializations.empty() && next.specializationAwards[n]!=total)return false;
                    next.specializationAwards[n]=total;
                }
                if(!row.empty())return false;
                for(auto& existing:next.specializations)if(existing.id==spec.id)return false;
                if(!labels.empty()){
                    auto comma=labels.find(',');
                    auto label=labels.substr(0,comma);
                    labels=comma==labels.npos?std::string_view{}:labels.substr(comma+1);
                    auto dot=label.find('.');
                    if(dot==label.npos)return false;
                    name=label.substr(0,dot);desc=label.substr(dot+1);
                }
                auto decode=[](std::string_view hex,std::string& out,unsigned limit){
                    if(hex.size()%2 || hex.size()>limit*2)return false;
                    for(unsigned i=0;i<hex.size();i+=2){
                        unsigned ch;
                        auto p=hex.data()+i;
                        auto result=std::from_chars(p,p+2,ch,16);
                        if(result.ec!=std::errc{} || result.ptr!=p+2 || ch<32 || ch>126 || ch=='%')return false;
                        out+=char(ch);
                    }
                    return true;
                };
                if(!decode(name,spec.name,22) || !decode(desc,spec.description,150))return false;
                if(spec.name.empty())spec.name="Specialization "+std::to_string(spec.slot);
                next.specializationLevel=level;
                if(next.branches.size()<=classEnd+spec.slot)next.branches.resize(classEnd+spec.slot+1);
                next.specializations.push_back(std::move(spec));
                if(pos==data.npos)break;
                data.remove_prefix(pos+1);
                continue;
            }
            if(row.starts_with("c,")){
                row.remove_prefix(2);
                unsigned id;
                if(next.edited || !read(id,0,classEnd-1) || id==7)return false;
                auto &p=next.profiles[id];
                if(p.defined || !read(p.base,0,6) || (id<7 && p.base!=id) || (p.assetId=take()).empty())return false;
                auto text=[&](std::string& dst,unsigned max){
                    auto hex=take();
                    if(hex.size()%2 || hex.size()>max*2)return false;
                    for(unsigned i=0;i<hex.size();i+=2){
                        unsigned v;auto first=hex.data()+i;
                        auto parse=std::from_chars(first,first+2,v,16);
                        if(parse.ec!=std::errc{} || parse.ptr!=first+2 || v<32 || v>126 || v=='%')return false;
                        dst+=char(v);
                    }
                    return true;
                };
                if(!text(p.name,22)||p.name.empty()||!text(p.description,150)||!read(p.enabled,0,1)||!read(p.races,1,4095))return false;
                for(auto& stat:p.stats)if(!read(stat,1,99))return false;
                if(!read(p.points,0,40)||!read(p.gold,0,99999)||!read(p.skillPoints,0,20)||
                   !read(p.health,0,500)||!read(p.mana,0,500)||!read(p.healthGrowth,0,50)||!read(p.manaGrowth,0,50)||
                   !read(p.extraSkills,0,4)||!read(p.damage,0,100)||!read(p.critical,0,50)||!read(p.healing,0,100)||
                   !read(p.regen,0,100)||!read(p.equipment,0,6)||!read(p.icon,0,101)||!read(p.starter,0,229)||
                   !read(p.potions,0,99)||!read(p.manaPotions,0,99)||!read(p.weapon,0,607))return false;
                if(p.weapon && !((p.weapon<=121 && p.weapon!=10) || (p.weapon>=414 && p.weapon<=433) ||
                   (p.weapon>=549 && p.weapon<=562) || p.weapon==607))return false;
                if(!row.empty()){
                    for(auto &v:p.armor)if(!read(v,0,608))return false;
                    while(!row.empty()){
                        unsigned i;
                        // 0..63 retain the legacy equipment permission list.
                        if(!read(i,0,64+7*96-1))return false;
                        if(i>=64){
                            unsigned slot=(i-64)/96;
                            unsigned base=slot?p.armor[slot-1]:p.weapon;
                            if(!base || base==608 || p.startingItems[slot])return false;
                            p.startingItems[slot]=(i-64)%96+1;
                            continue;
                        }
                        if(p.explicitGear[i])return false;
                        p.explicitGear.set(i);
                    }
                }
                if(!labels.empty()){
                    auto comma=labels.find(',');
                    auto label=labels.substr(0,comma);
                    labels=comma==labels.npos?std::string_view{}:labels.substr(comma+1);
                    auto dot=label.find('.'),last=label.rfind('.');
                    if(dot==label.npos || last==dot)return false;
                    p.name.clear();p.description.clear();
                    row=label.substr(0,dot);
                    if(!text(p.name,22) || p.name.empty())return false;
                    row=label.substr(dot+1,last-dot-1);
                    if(!read(p.icon,0,101))return false;
                    row=label.substr(last+1);
                    if(!text(p.description,150))return false;
                }
                p.defined=true;
                if(pos==data.npos)break;
                data.remove_prefix(pos+1);
                continue;
            }
            if(row.starts_with("t,")){
                row.remove_prefix(2);
                unsigned job;
                if(!read(job,0,2*classEnd-1) ||
                   (job>=classEnd?!next.specialization(job-classEnd):job>=8 && !next.profile(job)))return false;
                if(job==7){
                    // Reserved slot for a custom definition with no active class.
                    unsigned slot;
                    if(!read(slot,firstCustom,donorStart-1) || row!="0,0,0" || !next.find(slot))return false;
                    auto &skill=next.entries[slot-firstCustom];
                    if(skill.classes.any())return false;
                    skill.classes=128; // Outside all seven playable class bits.
                    next.edited=true;
                    if(pos==data.npos)break;
                    data.remove_prefix(pos+1);
                    continue;
                }
                auto &branch=next.branches[job];
                if(branch.size==pageCapacity)return false;
                auto &n=branch.nodes[branch.size++];
                if(!read(n.source,0,donorEnd-1)||!read(n.x,17,237)||!read(n.y,24,1480)||
                   !read(n.parent,0,groupedParents))return false;
                if(n.parent>=anyParent){
                    do{
                        unsigned key;
                        if(!read(key,0,n.parent==groupedParents?pageCapacity*groupStride-1:donorEnd-1))return false;
                        if(n.parent==groupedParents){
                            n.groups.push_back(key/groupStride);
                            key%=groupStride;
                        }
                        if(key>=donorEnd || n.prerequisites.size()>=pageCapacity-1 ||
                           (!n.prerequisites.empty() && key<=n.prerequisites.back()))return false;
                        n.prerequisites.push_back(key);
                    }while(!row.empty());
                }else if(!row.empty())return false;
                if(n.source>=donorStart){
                    unsigned donor=n.source-donorStart;
                    if(donor%20>=nativeCount[donor/20])return false;
                }else if(job>=classEnd || n.source>=nativeCount[next.base(job)]){
                    if(!next.find(n.source))return false;
                    auto& skill=next.entries[n.source-firstCustom];
                    if(job>=classEnd)skill.specializations.set(job-classEnd);
                    else skill.classes.set(job);
                }
                next.edited=true;
                if(pos==data.npos)break;
                data.remove_prefix(pos+1);
                continue;
            }
            if(next.edited || next.count>=entries.size())return false;
            auto &skill=next.entries[next.count];
            auto id=take(),title=take();
            if(title.empty()){
                auto comma=labels.find(',');
                title=labels.substr(0,comma);
                labels=comma==labels.npos?std::string_view{}:labels.substr(comma+1);
                if(title.empty())title="536b696c6c";
            }
            auto dot=title.find('.');
            if(dot!=title.npos){
                auto rest=title.substr(dot+1);
                title=title.substr(0,dot);
                auto end=rest.find('.');
                if(end==rest.npos)return false;
                auto parsed=std::from_chars(rest.data(),rest.data()+end,skill.icon);
                if(parsed.ec!=std::errc{} || parsed.ptr!=rest.data()+end || skill.icon>101)return false;
                rest.remove_prefix(end+1);
                auto split=rest.find('.');
                auto detail=rest.substr(0,split);
                auto line=split==rest.npos?std::string_view{}:rest.substr(split+1);
                for(auto pair:{std::pair{detail,&skill.description},std::pair{line,&skill.rankDescription}}){
                rest=pair.first;
                if(rest.size()%2 || rest.size()>288)return false;
                while(!rest.empty()){
                    unsigned ch=0;
                    auto first=rest.data();
                    auto c=std::from_chars(first,first+2,ch,16);
                    if(c.ec!=std::errc{} || c.ptr!=first+2 || ch<32 || ch>126)return false;
                    *pair.second+=char(ch);
                    rest.remove_prefix(2);
                }
                }
            }
            if(id.empty() || id.size()>63 || id.find('.')==id.npos || title.empty() ||
               title.size()%2 || title.size()>54)return false;
            skill.id=id;
            for(unsigned i=0;i<next.count;i++)if(next.entries[i].id==id)return false;
            for(unsigned i=0;i<title.size();i+=2){
                unsigned ch=0;
                auto start=title.data()+i;
                auto parsed=std::from_chars(start,start+2,ch,16);
                if(parsed.ec!=std::errc{} || parsed.ptr!=start+2 ||
                    !(ch==' ' || (ch>='0' && ch<='9') || (ch>='A' && ch<='Z') || (ch>='a' && ch<='z')))return false;
                skill.title+=char(ch);
            }
            if(!read(skill.type,0,10) || !read(skill.slot,102+next.count,102+next.count) ||
               !read(skill.level,1,60) || !read(skill.ranks,1,20) || !read(skill.mana,0,999) ||
               !read(skill.cooldown,0,3600) || !read(skill.power,1,2000) ||
               !read(skill.growth,0,300) || !read(skill.radius,1,30))return false;
            if(!row.empty() && (
                !read(skill.shape,0,4) || !read(skill.element,0,4) || !read(skill.particle,0,7) ||
                !read(skill.impact,0,7) || !read(skill.status,0,4) || !read(skill.stacking,0,2) ||
                !read(skill.trigger,0,3) || !read(skill.animation,0,5) || !read(skill.sound,0,9) ||
                !read(skill.range,1,40) || !read(skill.speed,1,60) || !read(skill.duration,1,600) ||
                !read(skill.stacks,1,5) || !read(skill.strength,1,100) || !read(skill.targets,1,12) ||
                !read(skill.drain,0,100) || !read(skill.bonus,0,500) || !read(skill.chance,0,100) ||
                !row.empty()))return false;
            if(skill.type==10 && skill.description.empty())skill.description="Passive bonuses while learned.";
            if(skill.bonusAt(skill.ranks)>200)return false;
            if(!extra.empty()){
                auto sep=extra.find('^');
                if(sep!=extra.npos){
                    row=extra.substr(sep+1);
                    extra=extra.substr(0,sep);
                    unsigned size,total=0;
                    if(row.empty() || row.back()==',' || !read(size,1,2))return false;
                    for(unsigned i=0;i<size;i++){
                        Companion p{};
                        if(!read(p.creature,11,136)||(p.creature!=11 && p.creature!=90 && p.creature<101)||
                           (i && skill.pets[0].creature==p.creature)||
                           !read(p.count,1,6)||!read(p.limit,p.count,6)||!read(p.seconds,0,600)||
                           !read(p.health,10,500)||!read(p.damage,10,500)||!read(p.guard,0,90)||
                           !read(p.scaling,0,2)||!read(p.level,1,60)||!read(p.formation,0,2)||
                           !read(p.behavior,0,2)||!read(p.arrival,0,4)||!read(p.departure,0,4)||!read(p.size,50,175))return false;
                        total+=p.limit;
                        skill.pets.push_back(p);
                    }
                    if(!row.empty() || total>6 || extra.empty() || extra.back()==',')return false;
                }
                row=extra;
                unsigned count,mask=0;
                if(!read(skill.native,0,99) || !read(count,0,5) || (count && !skill.native))return false;
                for(unsigned i=0;i<count;i++){
                    Column col{};
                    if(!read(col.index,0,4)||!read(col.base,1,2000)||!read(col.growth100,0,30000)||
                       (mask&(1u<<col.index)))return false;
                    mask|=1u<<col.index;
                    skill.columns.push_back(col);
                }
                if(!skill.pets.empty() && (count || skill.native!=(skill.pets[0].creature==90?90u:11u)))return false;
                if(!readEffects(skill))return false;
                next.composite=true;
            }
            if(!advanced.empty()){
                row=advanced;
                unsigned version,count;
                if(!read(version,1,2)||!read(count,0,8))return false;
                next.advanced=next.composite=true;
                for(unsigned i=0;i<count;i++){
                    CombatRule v{};
                    if(!read(v.event,0,11))return false;
                    if(!read(v.action,0,40))return false;
                    if(!read(v.origin,0,4))return false;
                    if(!read(v.weapon,0,13))return false;
                    if(!read(v.match,0,3))return false;
                    if(!read(v.health,0,100))return false;
                    if(!read(v.mana,0,100))return false;
                    if(!read(v.enemyHealth,0,100))return false;
                    if(!read(v.status,0,6))return false;
                    if(!read(v.distance,0,60))return false;
                    if(!read(v.chance,1,100))return false;
                    if(!read(v.every,1,100))return false;
                    if(!read(v.interval,0,3600))return false;
                    if(!read(v.amount,1,2000))return false;
                    if(!read(v.growth,0,300))return false;
                    if(!read(v.radius,0,40))return false;
                    if(!read(v.limit,1,32))return false;
                    if(!read(v.primary,0,1))return false;
                    if(!read(v.duration,1,3600))return false;
                    if(!read(v.stacking,0,3))return false;
                    if(!read(v.stacks,1,10))return false;
                    if(!read(v.visual,0,4))return false;
                    if(!read(v.repeats,1,30))return false;
                    if(!read(v.delay,1,600))return false;
                    if(!read(v.sustain,0,3))return false;
                    if(!read(v.upkeep,0,999))return false;
                    if(!read(v.dependency,0,2))return false;
                    if(!read(v.speed,1,60))return false;
                    if(version==2 && (!read(v.recipient,0,5)||!read(v.footprint,0,2)||!read(v.width,1,30)||!read(v.arc,1,360)||!read(v.change,0,1)||
                        !read(v.delivery,0,1)||!read(v.trail,0,5)||!read(v.afterFx,0,5)||!read(v.afterTicks,1,600)||!read(v.reach,1,60)))return false;
                    if(v.change && (v.event==10 || (v.action!=10 && v.action!=15 && v.action!=40)))return false;
                    if(v.recipient && (v.event==10 || (v.action<10 && v.action!=1 && v.action!=2) || (v.action>24 && v.action<28)))return false;
                    if(v.recipient>=4 && v.action==2)return false;
                    if(v.recipient>=4 && v.action>16 && v.action!=28 && v.action!=40)return false;
                    if((v.event==8 && !v.interval) || (v.event==10 && (v.action<10 || (v.action>24 && v.action<28))))return false;
                    skill.combatRules.push_back(v);
                }
                if(!row.empty()){
                    if(skill.type && (version==1 || skill.passive()))return false;
                    auto &v=skill.travel;
                    if(!read(v.aim,0,3))return false;
                    if(!read(v.lifetime,1,600))return false;
                    if(!read(v.pierce,0,11))return false;
                    if(!read(v.bounce,0,11))return false;
                    if(!read(v.count,1,8))return false;
                    if(!read(v.spread,0,180))return false;
                    if(!read(v.origin,0,3))return false;
                    if(!read(v.impactSound,0,9))return false;
                    if(version==2 && (!read(v.castFx,0,5)||!read(v.flightFx,0,6)||!read(v.hitFx,0,5)||
                       !read(v.lingerFx,0,5)||!read(v.lingerTicks,1,600)||!read(v.facing,0,2)||
                       !read(v.aimRange,1,60)||!read(v.arc,1,360)))return false;
                    if(v.count>1 && (v.aim!=1 || v.bounce))return false;
                    if(!row.empty())return false;
                }
            }
            if((skill.type==9)!=bool(skill.native) || (skill.type==10 && skill.effects.empty() && skill.combatRules.empty()))return false;
            if(skill.native){
                constexpr unsigned excluded[]={2,3,9,19,24,25,27,28,29,30,48,60,61,63,64,71,73,74,79,82,83,92,93};
                for(auto id:excluded)if(id==skill.native)return false;
            }
            if(!progression.empty()){
                row=progression;
                unsigned previous=0;
                while(!row.empty()){
                    RankRule rule;
                    unsigned mode;
                    if(!read(rule.key,previous,42)||!read(mode,0,3))return false;
                    unsigned key=rule.key;
                    previous=key+1;
                    constexpr unsigned low[]={0,0,1,1,1,1,1,1,1,1,0,0,0,1,1,1,0,10,10,0,0,50};
                    constexpr unsigned high[]={999,3600,7700,30,40,60,600,5,100,12,100,500,100,60,6,6,600,500,500,90,100,175};
                    unsigned field=key>=22 && key<31?key-9:key;
                    unsigned lo=field<22?low[field]:0,hi=field<22?high[field]:7700;
                    if(key<2 && skill.passive())return false;
                    if(key==2 && skill.attribute())hi=200;
                    if(key==2 && skill.type>=9)return false;
                    if(key>=3 && key<13 && skill.type)return false;
                    if(key>=13 && key<31){
                        unsigned group=(key-13)/9;
                        if(group>=skill.pets.size() || (field==20 && skill.pets[group].creature==90))return false;
                    }
                    if(key>=31 && key<35){
                        bool found=false;
                        for(auto col:skill.columns)if(col.index==key-31)found=true;
                        if(!found)return false;
                    }
                    if(key>=35){
                        if(key-35>=skill.effects.size())return false;
                        constexpr unsigned caps[]={300,100,95,90,100,2000,2000,1,95,500,500,2000,200,200,200,200,200};
                        lo=1;hi=caps[skill.effects[key-35].kind];
                    }
                    if(mode==3){
                        if(field!=13 || !read(rule.offset,0,118) || !read(rule.cap,1,60))return false;
                    }else{
                        unsigned base,growth=10000,cap=hi;
                        if(mode!=2 && !read(base,lo,hi))return false;
                        if(mode==1 && (!read(growth,10000-hi,10000+hi)||!read(cap,base,hi)))return false;
                        for(unsigned i=0;i<skill.ranks;i++){
                            if(mode==2 && !read(base,lo,hi))return false;
                            int val=std::min(int(cap),int(base)+int(i)*(int(growth)-10000));
                            if(val<int(lo))return false;
                            rule.values.push_back(unsigned(val));
                        }
                    }
                    if(key>=35)skill.effects[key-35].rankValues=rule.values;
                    skill.rules.push_back(std::move(rule));
                }
                for(unsigned n=1;n<=skill.ranks;n++){
                    unsigned total=0;
                    for(unsigned j=0;j<skill.pets.size();j++){
                        auto p=skill.companion(j,n,1);
                        if(p.count>p.limit || (total+=p.limit)>6)return false;
                    }
                }
            }
            ++next.count;
            if(pos==data.npos)break;
            data.remove_prefix(pos+1);
        }
        for(unsigned i=0;i<next.count;i++){
            if(!next.edited){if(next.count>8)return false;next.entries[i].classes=16;}
            auto& s=next.entries[i];
            if((s.classes.none() && s.specializations.none()) ||
               (s.classes[7] && (s.classes.count()!=1 || s.specializations.any())))return false;
            for(auto& spec:next.specializations)if(s.specializations[spec.slot] && s.allows(spec.job))return false;
        }
        for(unsigned j=8;j<classEnd;j++)if(next.profile(j) && !next.branches[j].size)return false;
        for(auto &spec:next.specializations)if(!next.branches[classEnd+spec.slot].size)return false;
        for(auto &b:next.branches)for(unsigned i=0;i<b.size;i++){
            auto &n=b.nodes[i];
            unsigned found=0;
            for(unsigned j=0;j<b.size;j++){
                if(i!=j && b.nodes[j].source==n.source)return false;
                if(n.parent>=2 && n.connects(b.nodes[j].source,0) && b.nodes[j].y+78<=n.y)++found;
            }
            if(n.parent>=2 && found!=(n.prerequisites.empty()?1:n.prerequisites.size()))return false;
        }
        *this=std::move(next);
        return true;
    }
};
inline unsigned (*attributeRule)(unsigned seat,unsigned index)=nullptr;
inline const Registry &registry(){
    static const Registry result=[]{
        Registry r;
        if(auto raw=std::getenv("RTA_CONTENT_V1")){
            std::string_view data(raw);
            auto pos=data.find('~');
            auto names=std::getenv("RTA_ITEM_NAMES");
            std::string_view labels=names?names:"";
            auto suffix=labels.find('~');
            if(pos!=data.npos)r.load(data.substr(pos+1),suffix==labels.npos?std::string_view{}:labels.substr(suffix+1));
        }
        return r;
    }();
    return result;
}
}
