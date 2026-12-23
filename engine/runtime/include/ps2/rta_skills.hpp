#pragma once
#include <array>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include <string>

namespace ps2::skills {
constexpr unsigned firstCustom=102, skillCapacity=128, skillEnd=firstCustom+skillCapacity;
constexpr unsigned pageCapacity=47; // 48 saved ranks including the end marker
struct Skill {
    std::string id,title;
    unsigned type,slot,level,ranks,mana,cooldown,power,growth,radius;
    unsigned icon=0,classes=0;
    bool allows(unsigned job)const{return job<7 && (classes & (1u<<job));}
    std::string description;
    unsigned shape=0,element=0,particle=0,impact=0,status=0,stacking=0,trigger=0,animation=0,sound=0;
    unsigned range=12,speed=20,duration=90,stacks=1,strength=10,targets=3,drain=0,bonus=0,chance=100;
    unsigned donor() const {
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
    bool edited=false;
    std::array<Skill,skillCapacity> entries{};
    unsigned count=0;
    const Skill* find(unsigned id) const {
        return id>=102 && id-102<count ? &entries[id-102] : nullptr;
    }
    bool load(std::string_view data,std::string_view labels={}){
        Registry next;
        if(data.empty())return false;
        while(true){
            auto pos=data.find(';');
            auto row=data.substr(0,pos);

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
            if(!read(skill.type,0,4) || !read(skill.slot,102+next.count,102+next.count) ||
               !read(skill.level,1,60) || !read(skill.ranks,1,20) || !read(skill.mana,0,999) ||
               !read(skill.cooldown,0,3600) || !read(skill.power,1,2000) ||
               !read(skill.growth,0,300) || !read(skill.radius,1,30))return false;
            if(!row.empty() && (
                !read(skill.shape,0,4) || !read(skill.element,0,4) || !read(skill.particle,0,4) ||
                !read(skill.impact,0,3) || !read(skill.status,0,4) || !read(skill.stacking,0,2) ||
                !read(skill.trigger,0,3) || !read(skill.animation,0,3) || !read(skill.sound,0,4) ||
                !read(skill.range,1,40) || !read(skill.speed,1,60) || !read(skill.duration,1,600) ||
                !read(skill.stacks,1,5) || !read(skill.strength,1,100) || !read(skill.targets,1,12) ||
                !read(skill.drain,0,100) || !read(skill.bonus,0,500) || !read(skill.chance,0,100) ||
                !row.empty()))return false;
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
