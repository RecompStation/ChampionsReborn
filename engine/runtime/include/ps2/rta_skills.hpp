#pragma once
#include <array>
#include <vector>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include <string>

namespace ps2::skills {
constexpr unsigned firstCustom=102, skillCapacity=128, skillEnd=firstCustom+skillCapacity;
constexpr unsigned pageCapacity=47; // 48 saved ranks including the end marker
struct Effect {
    enum Kind {Damage,Critical,Dodge,Guard,Leech,Heal,PartyHeal,Freeze,Slow,Burn,Poison,Extra,Vulnerable,Strength,Intelligence,Dexterity,Stamina};
    enum Event {Learned,AfterCast,Cast,Dealt,Hurt,Contact,Aura};
    unsigned kind,event,amount,growth,chance,below,duration,radius;
    unsigned value(unsigned rank)const{return amount+(rank-1)*growth;}
};
struct Column {unsigned index,base,growth100;};
struct Companion {
    unsigned creature,count,limit,seconds,health,damage,guard,scaling,level,formation,behavior,arrival,departure,size;
};
struct Skill {
    std::vector<Companion> pets;
    std::string id,title;
    unsigned type,slot,level,ranks,mana,cooldown,power,growth,radius;
    unsigned icon=0,classes=0;
    bool allows(unsigned job)const{return job<7 && (classes & (1u<<job));}
    std::string description;
    unsigned shape=0,element=0,particle=0,impact=0,status=0,stacking=0,trigger=0,animation=0,sound=0;
    unsigned range=12,speed=20,duration=90,stacks=1,strength=10,targets=3,drain=0,bonus=0,chance=100;
    unsigned native=0;
    std::vector<Effect> effects;
    std::vector<Column> columns;
    bool attribute()const{return type>=5 && type<=8;}
    bool passive() const {return type==3 || attribute() || type==10;}
    unsigned bonusAt(unsigned rank)const{
        return attribute() && rank && rank<=ranks?power+(rank-1)*growth:0;
    }
    unsigned donor() const {
        if(native)return native;
        if(type>=5)return 2; // Dodge provides the passive spell interface.
        constexpr unsigned ids[]={95,55,13,9,4};
        return ids[type];
    }
};
struct Node { unsigned source,x,y,parent; };
constexpr unsigned donorStart=230, donorEnd=donorStart+7*20;
static_assert(donorStart>=skillEnd);
struct Branch { std::array<Node,pageCapacity> nodes{}; unsigned size=0; };
constexpr unsigned nativeCount[]={17,17,17,17,20,18,16};
struct Registry {
    std::array<Branch,7> branches{};
    struct Override {unsigned id;Skill bonus{};};
    std::vector<Override> overrides;
    bool edited=false,composite=false;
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
        for(unsigned i=0;i<47;i++){
            unsigned record=word(hero+0x4b08+4*i),id=record&65535;
            if(id==65535)break;
            unsigned rank=record>>16;
            if(auto s=learned(id);s && rank && rank<=s->ranks && s->allows(job) && byte(hero+88)>=s->level)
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
                o.bonus.slot=o.id;o.bonus.type=10;o.bonus.ranks=20;o.bonus.classes=127;
                if(!readEffects(o.bonus))return false;
                if(!o.bonus.effects.empty())next.composite=true;
                next.overrides.push_back(std::move(o));
                if(pos==data.npos)break;
                data.remove_prefix(pos+1);
                continue;
            }
            if(!next.overrides.empty())return false;
            if(row.starts_with("t,")){
                row.remove_prefix(2);
                unsigned job;
                if(!read(job,0,6))return false;
                auto &branch=next.branches[job];
                if(branch.size==pageCapacity)return false;
                auto &n=branch.nodes[branch.size++];
                if(!read(n.source,0,donorEnd-1)||!read(n.x,17,237)||!read(n.y,24,1480)||
                   !read(n.parent,0,donorEnd+1)||!row.empty())return false;
                if(n.source>=donorStart){
                    unsigned donor=n.source-donorStart;
                    if(donor%20>=nativeCount[donor/20])return false;
                }else if(n.source>=nativeCount[job]){
                    if(!next.find(n.source))return false;
                    next.entries[n.source-102].classes|=1u<<job;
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
                if(rest.size()%2 || rest.size()>192)return false;
                while(!rest.empty()){
                    unsigned ch=0;
                    auto first=rest.data();
                    auto c=std::from_chars(first,first+2,ch,16);
                    if(c.ec!=std::errc{} || c.ptr!=first+2 || ch<32 || ch>126 || ch=='%')return false;
                    skill.description+=char(ch);
                    rest.remove_prefix(2);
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
                        if(!read(p.creature,11,90)||(p.creature!=11 && p.creature!=90)||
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
                if(!skill.pets.empty() && (count || skill.native!=skill.pets[0].creature))return false;
                if(!readEffects(skill))return false;
                next.composite=true;
            }
            if((skill.type==9)!=bool(skill.native) || (skill.type==10 && skill.effects.empty()))return false;
            if(skill.native){
                constexpr unsigned excluded[]={2,3,9,19,24,25,27,28,29,30,48,60,61,63,64,71,73,74,79,82,83,92,93};
                for(auto id:excluded)if(id==skill.native)return false;
            }
            ++next.count;
            if(pos==data.npos)break;
            data.remove_prefix(pos+1);
        }
        for(unsigned i=0;i<next.count;i++){
            if(!next.edited){if(next.count>8)return false;next.entries[i].classes=16;}
            if(!next.entries[i].classes)return false;
        }
        for(auto &b:next.branches)for(unsigned i=0;i<b.size;i++){
            auto &n=b.nodes[i];
            bool linked=n.parent<2;
            for(unsigned j=0;j<b.size;j++){
                if(i!=j && b.nodes[j].source==n.source)return false;
                if(b.nodes[j].source+2==n.parent && b.nodes[j].y+78<=n.y)linked=true;
            }
            if(!linked)return false;
        }
        *this=std::move(next);
        return true;
    }
};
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
