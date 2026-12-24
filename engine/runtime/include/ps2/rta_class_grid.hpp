#pragma once
#include "rta_layout.hpp"
#include "ps2/rta_options.hpp"
#include "ps2/rta_tree_art.hpp"

namespace ps2 {
// Draw into the active creation font batch. The native wrapped description,
// button legend, model preview and allocation screen remain disc-owned.
inline bool drawClassGrid(Cpu& caller){
    using Sandbox=RtaOptions::Sandbox;
    using Layout=pointer::ClassGrid;
    unsigned slot=ld8(rta_layout::naming);
    if(slot>=4)return false;
    const auto& pick=rta_options.sandbox.slots[slot];
    if(!pick.choosing || !pick.model)return false;
    Sandbox::Grid grid(pick);
    if(!grid.count)return false;
    Cpu c=caller;
    unsigned sp=caller.r[29].w[0]-512,buf=sp+64;
    auto invoke=[&](unsigned pc,std::initializer_list<unsigned> args){
        unsigned i=4;
        for(auto v:args)set32(c.r[i++],v);
        set32(c.r[29],sp);set32(c.r[31],0x100000);
        c.budget=1000000;call(c,pc,0);
        return c.r[2].w[0];
    };
    constexpr unsigned gold=0x8055cfff,ivory=0x80cde1ee,green=0x8077d794;
    auto text=[&](unsigned x,unsigned y,unsigned color,const std::string& s){
        Sandbox::writeText(buf,s.c_str());
        invoke(rta_layout::lobbyColor,{color,~0u,0});
        invoke(rta_layout::centerText,{x,y,buf,1000000});
    };
    unsigned rec=Sandbox::record(slot),first=grid.first();
    pointer::begin(rec,first);
    auto& menu=pointer::drawing;
    menu.screen=pointer::Screen::classes;
    menu.selected=int(grid.index);
    std::string title="Choose Class";
    if(grid.count>8)title+="  "+std::to_string(first/8+1)+"/"+std::to_string((grid.count+7)/8);
    // Sprite uploads cannot run inside a live text batch. Close the native
    // heading first, then reopen its font for the labels and description.
    invoke(rta_layout::lobbyFlush,{});
    unsigned missing=0;
    for(unsigned i=first;i<std::min(grid.count,first+Layout::capacity);++i){
        unsigned job=grid.jobs[i],x=Layout::x(i),y=Layout::y(i);
        menu.rows[menu.count++]={int(i),int(x),int(y),29};
        bool selected=i==grid.index;
        auto p=skills::registry().profile(job);
        auto image=p?art::get(p->assetId,"portrait",2):nullptr;
        unsigned icon=p && p->icon?p->icon:300+20*skills::registry().base(job);
        auto tex=skills::treeTexture(icon,true,image,0,true);
        if(tex && ld16(tex) && ld16(tex+2)){
            float side=selected?57.f:51.f;
            c.f[12]=std::bit_cast<unsigned>(x-side*.4f);
            c.f[13]=std::bit_cast<unsigned>(y-side*.52f);
            c.f[14]=std::bit_cast<unsigned>(side*(rta_layout::pal?.8f:1.f)/ld16(tex));
            c.f[15]=std::bit_cast<unsigned>(side*(rta_layout::pal?8.f/7.f:1.f)/ld16(tex+2));
            invoke(rta_layout::lobbyIcon,{tex,7,selected?0x80909090u:0x80727272u});
        }else missing|=1u<<(i-first);
    }
    invoke(rta_layout::lobbyFont,{ld32(rta_layout::fonts+4),6,ivory,~0u});
    text(160,24,gold,title);
    for(unsigned i=first;i<std::min(grid.count,first+Layout::capacity);++i){
        unsigned x=Layout::x(i),y=Layout::y(i);
        if(missing&(1u<<(i-first)))
            text(x,y-8,ivory,std::string(Sandbox::titleOf(grid.jobs[i])).substr(0,3));
        if(i==grid.index){
            text(x-25,y-12,gold,">");
            text(x+25,y-12,gold,"<");
        }
    }
    pointer::publish(frames_run(),room::phase()==room::playing);
    text(160,155,gold,Sandbox::titleOf(pick.job));
    constexpr const char* labels[]={"STR","INT","DEX","STA"};
    for(unsigned i=0;i<4;++i)
        text(100+120*(i%2),176+18*(i/2),ivory,std::string(labels[i])+"  "+std::to_string(ld8(rec+5+i)));
    text(160,214,green,"Points remaining  "+std::to_string(ld32(rta_layout::naming-0x51)));
    auto profile=skills::registry().profile(pick.job);
    if(!profile || profile->description.empty()){
        const auto& traits=Sandbox::traits[skills::registry().base(pick.job)];
        unsigned y=239;
        auto section=[&](const char* heading,unsigned color,std::string_view body){
            text(160,y,color,heading);
            y+=17;
            // Measure whole words with the current edition's creation font.
            while(!body.empty()){
                size_t end=body.find(' ');
                while(end!=std::string_view::npos){
                    size_t next=body.find(' ',end+1);
                    Sandbox::writeText(buf,std::string(body.substr(0,next)).c_str());
                    if(invoke(rta_layout::lobbyMeasure,{ld32(rta_layout::fonts+4),buf,1000000})>232)break;
                    end=next;
                }
                text(160,y,ivory,std::string(body.substr(0,end)));
                y+=17;
                if(end==std::string_view::npos)break;
                body.remove_prefix(end+1);
            }
        };
        section("Strengths",0x806cec68,traits.strengths);
        y+=5;
        section("Weaknesses",0x805c5cff,traits.weaknesses);
    }
    invoke(rta_layout::lobbyColor,{ivory,~0u,0});
    return true;
}
}
