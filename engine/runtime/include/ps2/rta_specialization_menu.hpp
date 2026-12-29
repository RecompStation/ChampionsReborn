#pragma once
#include "rta_layout.hpp"
#include "ps2/generated.hpp"
#include "ps2/system.hpp"
#include "ps2/rta_pointer.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_skill_adapter.hpp"

namespace ps2::skills::tabs {
// UI state is per hero seat. Only the committed slot travels with the hero.
struct PagePosition {
    unsigned scroll=0,x=0,y=0;
    void save(unsigned panel){
        scroll=ld32(panel+40);
        x=ld32(panel+68);
        y=ld32(panel+72);
    }
    void restore(unsigned panel)const{
        st32(panel+40,scroll);
        if(x && y){
            st32(panel+68,x);
            st32(panel+72,y);
        }
    }
};
struct State {
    enum Mode { normal, browse, preview, confirm, pending } mode=normal;
    unsigned job=7,panel=0,index=0,requested=0;
    bool commit=false,error=false;
    std::uint64_t last=0;
    PagePosition positions[2];
    void previewTree(unsigned hero,unsigned slot){
        if(mode!=preview)positions[0].save(panel);
        mode=preview;
        previewSpecialization(hero,slot);
        st32(panel+40,0);
    }
    void leavePreview(unsigned hero,Mode next){
        showSpecialization(hero,false);
        positions[0].restore(panel);
        mode=next;
    }
    void toggle(unsigned hero){
        bool spec=activeTree(hero)>=classEnd;
        positions[spec].save(panel);
        showSpecialization(hero,!spec);
        positions[!spec].restore(panel);
    }
};
inline State states[4];

struct Choices {
    const Specialization* entries[classEnd]{};
    unsigned size=0;
    explicit Choices(unsigned job){
        for(auto& spec:registry().specializations)
            if(spec.job==job)entries[size++]=&spec;
    }
};

// Update the disc's formatted inventory help before it measures, centers
// and draws the backing strip. Preserve the native localized actions.
inline void footer(unsigned panel,unsigned buf){
    if(registry().specializations.empty() || !panel || ld32(panel+80)!=5)return;
    for(unsigned seat=0;seat<4;++seat){
        auto& s=states[seat];
        if(s.panel!=panel || frames_run()-s.last>2)continue;
        unsigned hero=party+seat*0x4c30;
        if(!Choices(s.job).size || ld8(hero+88)<registry().specializationLevel)return;
        std::string change=std::string(1,char(135))+" Switch Tree";
        if(s.mode==State::preview){
            writeLine(buf,change+"    ~ Choose    { Back",128);
        }else if(s.mode==State::normal){
            unsigned n=0;
            while(n<104 && ld16(buf+n*2))++n;
            if(!n || n>=104)return;
            for(unsigned char ch:std::string("    ")+change)st16(buf+2*n++,ch);
            st16(buf+2*n,0);
        }else{
            writeLine(buf,s.mode==State::browse?"~ Review    { Back":
                          s.mode==State::confirm?"~ Confirm    { Back":"{ Close",128);
        }
        return;
    }
}

// During review the badge numbers the preview, never a spendable balance.
inline unsigned previewNumber(unsigned hero){
    if(hero<party || hero>=party+4*0x4c30)return 0;
    auto& s=states[(hero-party)/0x4c30];
    return s.mode==State::preview?s.index+1:0;
}
inline unsigned badge(unsigned hero){
    if(auto n=previewNumber(hero))return n;
    return panelPoints(hero);
}
inline unsigned captionY(unsigned hero,unsigned buffer){
    if(previewNumber(hero)){
        writeLine(buffer,"Tree Preview",16);
        return 94;
    }
    for(const auto& spec:registry().specializations)
        if(spec.job==classOf(hero))return 94;
    return 106;
}

// A panel uses the same real or synchronized pad as its ordinary skills.
// +12 is the press edge and +16 its repeat. Leave analog motion live so
// the inventory cursor and the host mouse continue to share coordinates.
inline void input(unsigned hero,unsigned pad,unsigned panel,unsigned pane){
    if(registry().specializations.empty() || hero<party || hero>=party+4*0x4c30 || pane>1)return;
    unsigned seat=(hero-party)/0x4c30;
    auto &s=states[seat];
    const auto job=classOf(hero);
    const auto frame=frames_run();
    if(ld32(panel+80)!=5 || s.job!=job || s.panel!=panel || frame<s.last || frame>s.last+5){
        if(s.panel)showSpecialization(hero,false);
        s={};
        if(ld32(panel+80)!=5)return;
        s.job=job;s.panel=panel;
    }
    s.last=frame;
    // The disc keeps modal flags per visible pane, independent of hero seat.
    constexpr unsigned flags=rta_layout::pal?0x4f6178:0x4f4878;
    constexpr unsigned busy=rta_layout::pal?0x86ce90:0x86a490;
    if(ld32(flags+4*pane) || ld32(flags+8+4*pane) || ld32(busy+4*pane))return;
    const bool network=room::phase()==room::playing;
    if(network && room::seat()!=seat+1)return;
    Choices list(job);
    if(!list.size)return;
    unsigned selected=choiceOf(hero);
    if(!selected && s.mode==State::preview && !canChoose(hero,list.entries[s.index]->slot)){
        s.leavePreview(hero,State::normal);
        return;
    }
    if(selected && s.mode!=State::normal){
        if(s.mode==State::pending && selected==s.requested && activeTree(hero)<classEnd)s.toggle(hero);
        s.mode=State::normal;
    }
    const unsigned press=ld32(pad+12);
    const bool accept=press&ld32(rta_layout::yes),back=press&ld32(rta_layout::back);
    const bool click=accept && pointer::takeInventoryClick(panel,frame,network);
    const float x=std::bit_cast<float>(ld32(panel+68))-int(ld32(panel));
    const float y=std::bit_cast<float>(ld32(panel+72));
    auto consume=[&](){st32(pad+12,0);st32(pad+16,0);};
    if(s.mode==State::preview){
        // Keep ordinary cursor motion, scrolling and skill descriptions live.
        // Never forward a purchase or spell-book action from a preview.
        const bool tab=click && y>=117 && y<143 && x>=65 && x<305;
        if(back)s.leavePreview(hero,State::browse);
        else if(press&0x400){
            if(s.index+1<list.size)s.previewTree(hero,list.entries[++s.index]->slot);
            else{s.index=0;s.leavePreview(hero,State::normal);}
        }else if(tab && x<129)s.leavePreview(hero,State::normal);
        else if(accept && (!click || tab)){
            s.leavePreview(hero,State::confirm);
            s.commit=false;
        }else{
            const unsigned mask=ld32(rta_layout::yes)|0x80u;
            st32(pad+12,press&~mask);
            st32(pad+16,ld32(pad+16)&~mask);
            return;
        }
        consume();
        return;
    }
    if(s.mode==State::normal){
        // The native tree (including scrolled nodes) begins at y=143.
        bool tab=click && y>=117 && y<143 && x>=65 && x<305;
        if(!(press&0x400) && !tab)return; // R3, also mapped to C by default.
        consume();
        if(selected){
            if(!tab || (x>=129)!=(activeTree(hero)>=classEnd))s.toggle(hero);
        }else if((!tab || x>=129) && canChoose(hero,list.entries[0]->slot)){
            s.mode=State::browse;
            s.error=false;
        }
        return;
    }
    consume();
    if(s.mode==State::pending){
        if(back)s.mode=State::normal;
        return;
    }
    if(back || press&0x400){
        if(s.mode==State::confirm)s.previewTree(hero,list.entries[s.index]->slot);
        else s.mode=State::normal;
        s.error=false;
        return;
    }
    const bool previous=press&0x9000,next=press&0x6000;
    if(s.mode==State::browse){
        bool arrow=click && y>=152 && y<190;
        if(previous || (arrow && x<55))s.index=(s.index+list.size-1)%list.size;
        else if(next || (arrow && x>265))s.index=(s.index+1)%list.size;
        else if(accept && (!click || (arrow && x>=55 && x<=265))){
            s.previewTree(hero,list.entries[s.index]->slot);
        }
    }else{
        if(previous || next)s.commit=!s.commit;
        if(!accept)return;
        if(click){
            if(y<306 || y>=336 || x<22 || x>=298 || (x>=156 && x<164))return;
            s.commit=x>=164;
        }
        if(!s.commit){s.previewTree(hero,list.entries[s.index]->slot);return;}
        s.requested=list.entries[s.index]->slot;
        if(!canChoose(hero,s.requested) || !room::chooseSpecialization(hero,s.requested)){
            s.error=true;s.mode=State::browse;return;
        }
        s.mode=State::pending;
        if(choiceOf(hero)==s.requested){
            s.mode=State::normal;
            s.toggle(hero);
        }
    }
}

// Draw in the inventory's 320-unit half of the menu. Only replace the
// original skill sheet while choosing, leaving the other pane untouched.
inline bool draw(Cpu& caller,unsigned hero,unsigned panel){
    if(registry().specializations.empty() || hero<party || hero>=party+4*0x4c30)return false;
    auto& s=states[(hero-party)/0x4c30];
    if(s.panel!=panel || s.job!=classOf(hero))return false;
    Choices list(s.job);
    if(!list.size || s.index>=list.size)return false;
    unsigned left=ld32(panel),sp=caller.r[29].w[0]-512,buf=sp+64;
    Cpu c=caller;
    auto invoke=[&](unsigned pc,std::initializer_list<unsigned> args){
        unsigned i=4;
        for(auto arg:args)set32(c.r[i++],arg);
        set32(c.r[29],sp);set32(c.r[31],0x100000);
        c.budget=1000000;call(c,pc,0);
        return c.r[2].w[0];
    };
    constexpr unsigned gold=0x8060b6db,ivory=0x80b7d9e1,muted=0x809ba99d,red=0x805c5cff;
    const unsigned font=ld32(rta_layout::fonts+4);
    auto width=[&](const std::string& label){
        unsigned dest=buf;
        for(unsigned char ch:label){st16(dest,ch);dest+=2;}
        st16(dest,0);
        return invoke(rta_layout::lobbyMeasure,{font,buf,1000000});
    };
    auto text=[&](unsigned x,unsigned y,unsigned color,std::string label,unsigned limit=278){
        while(!label.empty() && width(label)>limit)label.pop_back();
        if(label.empty())return;
        invoke(rta_layout::lobbyColor,{color,~0u,0});
        invoke(rta_layout::centerText,{left+x,y,buf,1000000});
    };
    auto box=[&](unsigned x,unsigned y,unsigned w,unsigned h,unsigned color){
        invoke(rta_layout::pal?0x17c118u:0x17bd30u,{left+x,y,left+x+w,y+h,6,color});
    };
    // The native menu draws back-to-front in reverse submission order.
    constexpr unsigned bronze=0x803b657b,shade=0x80101512,stone=0x80333223;
    auto frame=[&](unsigned x,unsigned y,unsigned w,unsigned h,bool lit){
        unsigned edge=lit?gold:bronze;
        // Solid nested faces overlap at every corner, even after HD scaling.
        box(x+3,y+3,w-6,h-6,lit?0x80334a55:stone);
        box(x+2,y+2,w-4,h-4,shade);
        box(x+1,y+1,w-2,h-2,edge);
        box(x,y,w,h,shade);
    };
    invoke(rta_layout::lobbyFont,{font,7,ivory,~0u});
    if(s.mode==State::normal || s.mode==State::preview){
        auto chosen=registry().specialization(choiceOf(hero));
        bool spec=activeTree(hero)>=classEnd;
        const auto level=registry().specializationLevel;
        bool locked=ld8(hero+88)<level;
        text(96,117,spec?ivory:gold,"Class",60);
        std::string label=chosen?chosen->name:locked?"Unlocks at level "+std::to_string(level):"Specialize";
        if(s.mode==State::preview)label=list.entries[s.index]->name;
        text(218,117,locked?muted:spec?gold:ivory,label,170);
        invoke(rta_layout::lobbyFlush,{});
        frame(65,117,63,26,!spec);
        frame(130,117,175,26,spec);
        return false;
    }
    auto& option=*list.entries[s.index];
    bool confirm=s.mode==State::confirm;
    text(160,109,gold,confirm?"Confirm specialization":"Choose specialization");
    text(160,157,ivory,option.name,218);
    if(s.mode==State::browse){
        if(list.size>1){
            text(35,158,gold,"<");text(285,158,gold,">");
            text(160,133,muted,std::to_string(s.index+1)+" / "+std::to_string(list.size));
        }
        auto rest=option.description;
        const unsigned descriptionBottom=s.error?343u:376u;
        for(unsigned y=191;y+18<=descriptionBottom && !rest.empty();y+=18){
            auto n=rest.size();
            while(n>1 && width(rest.substr(0,n))>270)--n;
            if(n<rest.size()){
                auto space=rest.rfind(' ',n);
                if(space!=std::string::npos && space)n=space;
            }
            text(160,y,ivory,rest.substr(0,n));
            rest.erase(0,n);
            while(!rest.empty() && rest[0]==' ')rest.erase(0,1);
        }
        if(s.error)text(160,343,red,"Choice failed. Try again.");
    }else if(confirm){
        text(160,202,gold,"This choice is permanent.");
        text(160,232,ivory,"All other specializations");
        text(160,252,ivory,"will be locked for this hero.");
        text(89,306,s.commit?ivory:gold,"Cancel");
        text(231,306,s.commit?gold:ivory,"Choose");
    }else{
        text(160,223,ivory,"Waiting for the room...");

    }
    invoke(rta_layout::lobbyFlush,{});
    if(confirm){
        frame(22,306,134,30,!s.commit);
        frame(164,306,134,30,s.commit);
    }
    auto divider=[&](unsigned y){
        box(50,y,99,1,bronze);box(171,y,99,1,bronze);
        for(int d=-3;d<=3;d++)box(157+std::abs(d),y+d,7-2*std::abs(d),1,gold);
    };
    divider(183);
    if(s.mode!=State::browse)divider(293);
    st32(sp,0);
    invoke(rta_layout::lobbyPanel,{left+11,100,298,288,6,0x80808080,0,0});
    return true;
}
}
