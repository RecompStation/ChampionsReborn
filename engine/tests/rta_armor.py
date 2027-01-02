"""Compare the Windows runner's compiled armor lookup to the editor and local ISO.

Run with the portable Python and a built ISO path as the argument. Uses isolated
guest RAM, without loading a player save or launching the campaign.
"""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
ENGINE = ROOT/'engine'
sys.path.insert(0, str(ROOT/'ContentEditor'))
import preview
import rta_profile

# Invoke the game's own filename function with a synthetic item instance.
PROBE = r"""#include "ps2/generated.hpp"
#include "ps2/system.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_drop.hpp"
#include "ps2/rta_new_gear.hpp"
#include "ps2/rta_armor.hpp"
#include "ps2/rta_ui.hpp"
#include "champions/frame.hpp"
#include "ps2/disc.hpp"
#include "rta_layout.hpp"
#include "ps2/rta_options.hpp"
#include <cstdio>

#include "table.cpp"
#include <cassert>
#include <string>
#include <vector>

// Record font commands in isolation while the disc calculates equipment stats.
using namespace ps2;
static std::string suffix;
static unsigned requested=0;
static void captureEquip(Cpu &c,unsigned,unsigned){
    assert(c.pc==room::regional(0x1c5800,0x1c64f8));
    assert(!c.r[4].w[0] && !c.r[6].w[0]);
    requested=c.r[5].w[0];
    c.pc=c.r[31].w[0];
}
static unsigned ink,lastInk,panels,center,bottom,titleInk;
static bool firstLine;
static unsigned icons,scaledLines,cardHeight,slices;
static bool withTiles;
static drop::Slice bounds[13];
static void groundName(Cpu &c,unsigned index,unsigned depth){
    if(c.pc!=room::regional(0x101e48,0x101e7c)){
        gen::kUnits[0].function(c,index,depth);
        return;
    }
    unsigned name=room::regional(0x564420,0x566e20);
    set32(c.r[2],name);
    for(char ch:"Test Shield"){st16(name,ch);name+=2;}
    c.pc=c.r[31].w[0];
}
static void capture(Cpu &c,unsigned,unsigned){
    using room::regional;
    if(c.pc==regional(0x1800b8,0x1805f0))firstLine=true;
    else if(c.pc==regional(0x1802e0,0x180818))ink=c.r[4].w[0];
    else if(c.pc==regional(0x181ca0,0x182450)){
        if(drop::text.active){
            ++scaledLines;
            assert(drop::text(0x80208020)-drop::text(0x80008000)==0x00100010);
        }
        lastInk=ink;
        if(firstLine){titleInk=ink;firstLine=false;}
        for(unsigned p=c.r[6].w[0];ld16(p);p+=2)suffix+=char(ld16(p));
    }else if(c.pc==rta_layout::frameArchive){
        assert(c.r[4].w[0]==rta_layout::frameName);
        set32(c.r[2],withTiles?0x1200000:0);
    }else if(c.pc==rta_layout::frameLookup){
        assert(withTiles && c.r[4].w[0]==0x1200000);
        unsigned tex=0x1200100;
        st32(0x1200004,tex);
        st16(tex,32);st16(tex+2,32);
        set32(c.r[2],0x1200000);
    }else if(c.pc==rta_layout::lobbyIcon && c.r[5].w[0]==6){
        assert(slices<13 && c.r[4].w[0]==0x1200100);
        auto q=bounds[slices]=drop::slice;
        assert(q.x<q.X && q.y<q.Y);
        if(slices==1 || slices==2 || slices==6 || slices==7)assert(bounds[slices-1].X==q.x);
        if(slices>=9)assert(bounds[slices-1].Y==q.y);
        ++slices;
    }else if(c.pc==rta_layout::lobbyIcon){
        unsigned tex=c.r[4].w[0];
        assert(drop::icon(tex) && ld32(tex+16)==tex+128 && !drop::text.active);
        icons|=1u<<((tex-drop::start)/drop::stride);
    }else if(c.pc==regional(0x17bd30,0x17c118)){
        unsigned l=c.r[4].w[0],t=c.r[5].w[0],r=c.r[6].w[0],b=c.r[7].w[0];
        assert(!drop::text.active && l>=8 && r<=632 && t>=8 && b<=374 && r>l && b>t);
        assert(c.r[8].w[0]==7);
    }else if(c.pc==regional(0x17c118,0x17c568)){
        unsigned l=c.r[4].w[0],t=c.r[5].w[0],width=c.r[6].w[0];
        cardHeight=c.r[7].w[0];
        center=l+width/2;bottom=t+cardHeight;
        assert(!drop::text.active && l>=8 && l+width<=632 && t>=8 && bottom<=374 && width>=76);
        assert(c.r[8].w[0]==6 && c.r[9].w[0]==0x80000000 && !c.r[10].w[0] &&
               !c.r[11].w[0] && !ld32(c.r[29].w[0]));
        ++panels;
    }else if(c.pc!=regional(0x180500,0x180aa8)){
        assert(c.pc==regional(0x181bf8,0x182368) || c.pc==regional(0x181a60,0x182190));
        set32(c.r[2],40);
    }
    c.pc=c.r[31].w[0];
}
static void campaignMenus(){
    constexpr unsigned pad=0x1fd0000,yes=0x4000,back=0x2000;
    auto oldYes=ld32(rta_layout::yes),oldBack=ld32(rta_layout::back);
    st32(rta_layout::yes,yes);st32(rta_layout::back,back);
    auto &ui=rta_options;
    auto press=[&](unsigned menu,unsigned row,unsigned button){
        st32(pad+12,button);st32(pad+16,0);
        ui.begin(menu,pad);
        return ui.finish(row);
    };
    // The statistics row must consume Accept and leave Quit and neighboring data intact.
    constexpr unsigned tail=RtaOptions::PauseStats::tail;
    unsigned original[16];
    std::memcpy(original,g_ram+tail,sizeof original);
    assert(press(RtaParty::pause,8,4)==0 && !ui.pauseStats.open);
    assert(press(RtaParty::pause,8,yes)==0 && ui.pauseStats.open && !ld32(pad+12));
    assert(press(RtaParty::pause,8,back)==0 && !ui.pauseStats.open && !ld32(pad+12));
    auto &profile=achievements::profile;
    profile.refresh(true);
    auto writeAward=[&](const char* stamp){
        std::ofstream out(profile.root/"achievements.tsv");
        out<<"test\tHero\tFinish\tCombat\tstar\t5\tThe Hero\t1\t1\t"<<stamp<<"\t0\t\t\t-1\tprofile\tbelow\n";
    };
    writeAward("");profile.refresh(true);
    assert(profile.entries.size()==1 && profile.toast().empty());
    writeAward("2026-01-01");profile.refresh(true);
    assert(profile.toast()=="Achievement unlocked - Hero");
    profile.refresh(true);assert(profile.pending.size()==1);
    assert(press(RtaParty::pause,9,yes)==0 && ui.pauseStats.browser.open && !ld32(pad+12));
    assert(press(RtaParty::pause,9,yes)==0 && profile.below && profile.equipped=="The Hero");
    assert(press(RtaParty::pause,9,back)==0 && !ui.pauseStats.browser.open && !ld32(pad+12));
    assert(press(RtaParty::pause,10,yes)==8 && ld32(pad+12)==yes);
    assert(!std::memcmp(original,g_ram+tail,sizeof original));
    // Completed and unavailable worlds must never intercept a normal load.
    using Browser=RtaOptions::WorldBrowser;
    const std::vector<std::string> saves={{0,1},{1,0},{0,0}};
    assert(Browser::newest(saves,true)==1 && Browser::newest(saves,false)==2);
    assert(Browser::newest({{0,1},{1,2}},true)==2);
    auto nextKey=ld32(RtaOptions::gameType);
    assert(press(ui.title,2,yes)==1 && !ui.worlds.resume);
    ui.worlds.resumeVersion="0000000000000000001";
    assert(press(ui.title,3,yes)==1 && ui.worlds.resume);
    assert(press(ui.title,4,yes)==2 && !ui.worlds.resume);
    assert(press(ui.title,5,yes)==3 && ld32(RtaOptions::gameType)==nextKey);
    ui.worlds.resumeVersion.clear();
    assert(press(ui.title,3,yes)==2);
    for(auto menu:{RtaOptions::soloModes,RtaOptions::partyModes}){
        assert(press(menu,1,yes)==1 && !ui.localPicker);
        press(menu,0,yes);
        assert(ui.localPicker==menu && !ld32(pad+12));
        press(menu,0,yes);
        assert(ui.campaignNotice && !ld32(pad+12));
        press(menu,0,back);
        assert(!ui.localPicker && !ld32(pad+12));
        press(menu,0,yes);
        assert(press(menu,1,yes)==0 && ld32(pad+12)==yes && !ui.localPicker);
        auto& entry=campaign::kelethin;
        entry.offset=10;
        entry.archive={2,3,4};
        unsigned char data[5]={};
        entry.overlay(9,data,5);
        assert(!data[1]);
        press(menu,0,yes);
        assert(press(menu,0,yes)==0 && ld32(pad+12)==yes && !ui.localPicker && entry.selected);
        entry.overlay(9,data,2);
        entry.overlay(11,data+2,3);
        assert(!data[0] && data[1]==2 && data[2]==3 && data[3]==4 && !data[4]);
        press(menu,0,yes);
        assert(!entry.selected);
        press(menu,1,yes);
        assert(!entry.selected && ld32(pad+12)==yes);
        entry.archive.clear();
    }
    auto &s=room::lobbyState;
    s.active=true;s.mode=2;
    ui.screen=RtaOptions::modePicker;
    for(auto mode:{1u,0u}){
        press(RtaOptions::gameType,mode,yes);
        assert(ui.screen==RtaOptions::campaignPicker && ui.selection==1);
        press(RtaOptions::gameType,0,yes);
        assert(ui.campaignNotice && s.mode==2 && room::campaign.empty());
        press(RtaOptions::gameType,0,back);
        assert(ui.screen==RtaOptions::modePicker && ui.selection==mode);
    }
    press(RtaOptions::gameType,0,yes);
    press(RtaOptions::gameType,1,yes);
    assert(s.mode==0 && ui.screen==RtaOptions::waitingRoom);
    s.active=false;ui.screen=RtaOptions::normal;
    st32(rta_layout::yes,oldYes);st32(rta_layout::back,oldBack);
}
static void groundMenu(unsigned menu){
    constexpr unsigned pad=0x1fd0000,yes=0x4000;
    auto oldYes=ld32(rta_layout::yes),oldBack=ld32(rta_layout::back);
    st32(rta_layout::yes,yes);st32(rta_layout::back,0x2000);
    auto &options=rta_options;
    room::setGroundDetails(false);
    room::setLootBeams(false);
    options.owner=0;
    auto select=[&](unsigned row,unsigned press,unsigned repeat){
        st32(pad+12,press);st32(pad+16,repeat);
        options.begin(menu,pad);
        assert(row<options.count);
        if(options.page==12 && row==1){
            assert(options.ids[row]==RtaOptions::beamRow);
            assert(options.labels[row]==(room::lootBeams()?"Loot Beams: On":"Loot Beams: Off"));
        }else if(options.page==12 && row==0){
            assert(options.ids[row]==RtaOptions::groundRow);
            assert(options.labels[row]==(room::groundDetails()?"Ground Item Tooltips: On":"Ground Item Tooltips: Off"));
        }
        options.finish(row);
        assert(!ld32(pad+12) && !ld32(pad+16));
    };
    select(3,yes,0);
    assert(options.page==4);
    select(6,yes,0);
    assert(comfort::holdAttack);
    select(6,yes,0);
    assert(!comfort::holdAttack);
    comfort::AttackRepeat repeat;
    for(int i=1;i<=24;++i){
        std::uint16_t buttons=0xc010;
        repeat.process(buttons,true);
        assert(buttons==((i>=15 && i<=17)?0x8010:0xc010));
    }
    for(int i=0;i<30;++i){
        std::uint16_t buttons=0x4000;
        repeat.process(buttons,i>0);
        assert(buttons==0x4000);
    }
    select(5,yes,0);
    assert(options.page==11);
    select(0,0,0x2000);
    assert(comfort::sensitivity==125 && options.ids[2]==4);
    select(0,0,0x8000);
    assert(comfort::sensitivity==100);
    select(1,yes,0);
    assert(comfort::toggleBlock);
    select(1,yes,0);
    assert(!comfort::toggleBlock);
    select(1,0x2000,0);
    assert(options.page==4 && options.cursor==5);
    select(5,0x2000,0);
    select(5,yes,0);
    select(4,yes,0);
    assert(options.page==12 && options.count>=4);
    select(1,yes,0);
    assert(room::lootBeams() && !room::groundDetails());
    select(1,0,0x2000);
    assert(!room::lootBeams());
    select(0,yes,0);
    assert(room::groundDetails() && !room::editingProfile);
    select(0,0,0x2000);
    assert(!room::groundDetails());
    select(0,0,0x8000);
    assert(room::groundDetails());
    select(0,yes,0);
    assert(!room::groundDetails() && !room::editingProfile);
    select(0,0x2000,0);
    assert(options.page==7 && options.cursor==4);
    select(4,0x2000,0);
    select(4,yes,0);
    assert(options.page==5);
    select(4,yes,0);
    assert(comfort::timestamps);
    select(4,yes,0);
    assert(!comfort::timestamps);
    select(4,0x2000,0);
    select(0,yes,0);
    select(3,yes,0);
    assert(comfort::mute);
    select(3,yes,0);
    select(3,0x2000,0);
    select(2,yes,0);
    options.begin(menu,pad);
    unsigned vibration=options.count-2; // Pause can also offer Assign controllers.
    assert(options.ids[vibration]==RtaOptions::vibrationRow);
    options.restore();
    select(vibration,0,0x8000);
    assert(comfort::vibration==90);
    select(vibration,0,0x2000);
    assert(comfort::vibration==100);
    select(vibration,0x2000,0);
    select(5,yes,0);
    assert(options.page==7);
    const unsigned groups=visual::nativeStartup?6:5;
    const unsigned rows[]={4,5,visual::nativeStartup?2u:1u,visual::nativeStartup?5u:1u,visual::nativeStartup?5u:4u,3};
    for(unsigned group=0;group<groups;++group){
        select(group,yes,0);
        assert(options.page==RtaOptions::visualGroups[group]);
        auto state=[](){
            // Original shadows keep the last enhanced level for later use.
            auto bits=visual::requested();
            return std::array<unsigned,9>{bits,comfort::models3D.load(),visual::tone(),visual::geometry.load(),
                room::groundDetails(),room::lootBeams(),comfort::highlightGear.load(),comfort::weightWarning.load(),
                bits&(visual::castShadows|visual::gpuShadows)?visual::shadowQuality.load():0u};
        };
        for(unsigned i=0;i<rows[group];++i){
            select(i,0,0);
            options.begin(menu,0);
            assert(options.count==rows[group] && !options.labels[i].empty());
            assert(visual::menuHint.load() && *visual::menuHint.load());
            options.restore();
            auto before=state();
            select(i,0,0x2000);
            assert(state()!=before);
            select(i,0,0x8000);
            assert(state()==before);
        }
        select(0,0x2000,0);
        assert(options.page==7 && options.cursor==group);
    }
    auto original=visual::requested();
    select(groups,yes,0);
    assert(visual::requested()==(original^visual::economy));
    select(groups,yes,0);
    select(4,yes,0);
    for(unsigned i=0;i<4;++i)select(i,yes,0);
    assert(room::groundDetails() && room::lootBeams() && !comfort::highlightGear && !comfort::weightWarning);
    select(3,0x2000,0);
    select(groups+2,yes,0);
    assert(!room::groundDetails() && !room::lootBeams() && comfort::highlightGear && comfort::weightWarning);
    select(groups,0x2000,0);
    options.begin(menu,0);
    assert(!visual::menuHint.load() && !options.page && options.cursor==5);
    options.restore();
    st32(rta_layout::yes,oldYes);st32(rta_layout::back,oldBack);
}
static void tooltips(unsigned hero){
    using room::regional;
    std::vector<UnitInfo> units(std::begin(gen::kUnits),std::end(gen::kUnits));
    units[0].function=groundName;
    units[0x20].function=units[0x1f].function=units[0x1e].function=units[0x1c].function=capture;
    register_units(units.data(),units.size());
    constexpr unsigned obj=0x1000000,desc=obj+328,other=desc+72,sp=0x1fe0000;
    unsigned base=regional(0x3f7650,0x3f8f50)+449*64;
    assert(ld8(base+28)==3);
    assert(ld8(base-64+28)==3);
    auto armor=ld16(base+24),previous=ld16(base-64+24);
    st16(base+24,120);st16(base-64+24,100);
    st32(desc,base);st32(other,base-64);
    st16(desc+36,65535);
    st16(desc+44,10);st16(desc+46,5);
    st16(other+36,10);st16(other+38,10);
    unsigned slot=hero+0x43f0+12,old=ld32(slot);
    st32(slot,other);
    st32(sp+2000,0);st32(sp+2012,desc);st32(sp+2004,320);
    Cpu c{};
    c.budget=1000000;
    set32(c.r[29],sp);
    auto sockets=[&](int top){
        for(int left:{-109,-129,-150}){
            st32(sp+2040,left);
            for(int i=0;i<4;i++){
                set32(c.r[19],i);
                room::rebornSockets(c);
                int x=int(c.r[16].w[0])+75+12*(i%2);
                int y=int(c.r[17].w[0])+2+12*(i/2);
                assert(x==(i%2 ? -59 : -71) && x>left && x+12 < -33);
                assert(y==top+(i<2 ? 0 : 12));
            }
        }
    };
    st32(sp+2032,0);
    sockets(-1);
    room::rebornArmorDelta(c);
    assert(suffix=="(+20)" && lastInk==0x803a8036);
    suffix.clear();
    set32(c.r[31],regional(0x1caec4,0x1cbbdc));set32(c.r[17],10);
    set32(c.r[4],320);
    room::rebornModifierDelta(c);
    assert(suffix=="(-5)" && lastInk==0x80252580 && c.r[4].w[0]==298);
    suffix.clear();
    st16(other+38,5);
    room::rebornModifierDelta(c);
    st32(slot,desc);
    room::rebornArmorDelta(c);
    st32(slot,0);
    room::rebornArmorDelta(c);
    assert(suffix.empty());
    st32(slot,old);st16(base+24,armor);st16(base-64+24,previous);
    unsigned sword=regional(0x3f7650,0x3f8f50)+15*64;
    unsigned hand=hero+0x43f0,prev=ld32(hand);
    st32(other,sword);st32(desc,sword);
    sockets(-3);
    st32(sp+2032,21);
    sockets(18);
    st32(hand,other);
    sockets(18);
    auto damage=[&](int lo,int hi,const char *expected,unsigned color){
        st32(sp+160,ld16(sword+14)+lo);st32(sp+164,ld16(sword+16)+hi);
        room::rebornDamageDelta(c);
        assert(suffix==expected && lastInk==color);
        suffix.clear();
    };
    damage(1,4,"(+1-4)",0x803a8036);
    damage(11,17,"(+11-17)",0x803a8036);
    damage(-1,-4,"(-1-4)",0x80252580);
    damage(2,-1,"(+2/-1)",0x80252580);
    damage(0,3,"(0/+3)",0x803a8036);
    damage(3,3,"(+3)",0x803a8036);
    unsigned left=other+72,priorLeft=ld32(hand+4);
    st32(left,sword);st32(hand+4,left);
    damage(3,3,"Hand 1 (+3)",0x803a8036);
    comfort::rawButtons[0]=2;
    damage(3,3,"Hand 2 (+3)",0x803a8036);
    comfort::rawButtons[0]=0;
    st32(hand+4,priorLeft);
    st32(hand,prev);st32(desc,base);st32(other,base-64);
    st16(base+24,120);st16(base-64+24,100);
    st16(other+38,10);st32(slot,other);
    set32(c.r[31],regional(0x1b2c8c,0x1b39d4));set32(c.r[18],obj);
    set32(c.r[6],0);set32(c.r[5],128);
    st32(obj+72,regional(0x511ba8,0x513de8));
    unsigned camera=regional(0x44fdc8,0x4516c8)-0xc88;
    float matrix[16]={};
    matrix[0]=float(regional(640,512));
    matrix[5]=float(regional(224,256));
    matrix[15]=1;
    std::memcpy(g_ram+camera,matrix,sizeof matrix);
    st8(desc+33,255);
    room::setGroundDetails(false);
    room::rebornGroundDetails(c);
    assert(!panels);
    room::setGroundDetails(true);
    // A busy sprite bank must leave readable fallback labels.
    st8(drop::start,1);st8(drop::start+drop::stride,1);
    room::rebornGroundDetails(c);
    assert(!icons && scaledLines>=4 && cardHeight>=58 && cardHeight<=94 && suffix.find("Hold pickup to equip")!=std::string::npos && !drop::text.active);
    st8(drop::start,0);st8(drop::start+drop::stride,0);
    assert(titleInk==0x806e6e6e && room::groundItemColor(obj)==titleInk);
    assert(center==320 && bottom==208 && suffix.find("Test Shield")!=std::string::npos);
    assert(panels==1 && suffix.find("Armor 120")!=std::string::npos &&
           suffix.find("Stamina 5")!=std::string::npos && suffix.find("(+20)")!=std::string::npos &&
           suffix.find("(-5)")!=std::string::npos && suffix.find("Weight ")!=std::string::npos);
    st32(slot,old);st16(base+24,armor);st16(base-64+24,previous);
    st64(desc+8,1ull<<37);
    st32(obj+16,std::bit_cast<unsigned>(.5f));
    room::rebornGroundDetails(c);
    assert(room::groundItemColor(obj)==titleInk);
    assert(icons==3);
    assert(center==480 && panels==2 && titleInk==0x80004444);
    st8(desc+33,1);
    st32(camera+52,std::bit_cast<unsigned>(matrix[5]/2));
    room::rebornGroundDetails(c);
    assert(room::groundItemColor(obj)==titleInk);
    assert(bottom==320 && panels==3 && titleInk==0x805c2913);
    st64(desc+8,0);
    st32(obj+16,std::bit_cast<unsigned>(1.f));
    room::rebornGroundDetails(c);
    assert(center<640 && panels==4 && titleInk==0x805c2913);
    st32(camera+60,std::bit_cast<unsigned>(-1.f));
    room::rebornGroundDetails(c);
    assert(panels==4);
    st32(camera+60,std::bit_cast<unsigned>(1.f));
    std::memcpy(g_ram+desc,g_ram+regional(0x866e78,0x869878)+4616,72);
    room::rebornGroundDetails(c);
    assert(panels==5 && titleInk==0x80000080);
    assert(room::groundItemColor(obj)==titleInk);
    {
        champions::display::Interface layer{};
        float view[16]={};
        view[0]=640;view[9]=-224;view[15]=320;
        // Reuse the live actor list layout, including a vacant slot whose
        // stale descriptor is still valid after the player picked it up.
        unsigned pool=regional(0x403a20,0x405320);
        unsigned saved[4];
        std::memcpy(saved,g_ram+pool,sizeof saved);
        st32(pool,1280);st32(pool+4,512);st32(pool+8,obj);st32(pool+12,0);
        st32(obj+8,obj+80);st32(obj+84,obj+8);
        unsigned world=regional(0x44fdc8,0x4516c8);
        room::setLootBeams(false);
        scene::lootEffects(world,view,layer);
        assert(layer.effects.empty());
        room::setLootBeams(true);
        room::setGroundDetails(false);
        scene::lootEffects(world,view,layer);
        assert(layer.effects.size()==7);
        layer.effects.clear();
        st32(obj,0);st32(pool+12,obj);
        scene::lootEffects(world,view,layer);
        assert(layer.effects.empty());
        std::memcpy(g_ram+pool,saved,sizeof saved);
        room::setGroundDetails(true);
        room::setLootBeams(false);
        scene::lootBeam(obj,titleInk,view,0,layer);
        assert(layer.effects.size()==7 && layer.effects[0].additive);
        auto &beam=layer.effects[0];
        assert((beam.p[0].color&0xffffff)==128 && beam.p[0].y<beam.p[2].y);
        float x=beam.p[0].x,y=layer.effects[2].p[0].y;
        layer.effects.clear();
        st32(obj+16,std::bit_cast<unsigned>(2.f));
        scene::lootBeam(obj,titleInk,view,10,layer);
        assert(layer.effects[0].p[0].x>x && layer.effects[2].p[0].y!=y);
        st32(obj+16,std::bit_cast<unsigned>(1.f));
        view[15]=-1;
        layer.effects.clear();
        scene::lootBeam(obj,titleInk,view,10,layer);
        assert(layer.effects.empty());
    }
    st32(desc,sword);
    room::rebornGroundDetails(c);
    assert(panels==6 && icons==7);
    withTiles=true;
    room::rebornGroundDetails(c);
    assert(slices==13 && !drop::slice.X && panels==6);
    assert(bounds[0].Y==bounds[3].y && bounds[3].Y==bounds[5].y);
    assert(bounds[2].Y==bounds[4].y && bounds[4].Y==bounds[7].y);
    assert(bounds[10].x<bounds[3].X && bounds[10].X>bounds[4].x);
    assert(bounds[8].y<bounds[1].Y && bounds[12].Y>bounds[6].y);
    st32(obj+72,0);
    room::rebornGroundDetails(c);
    assert(panels==6);
    // Only a matching successful pickup may equip the second identical copy.
    for(auto &unit:units)if(regional(0x1c5800,0x1c64f8)-unit.base<unit.size)unit.function=captureEquip;
    register_units(units.data(),units.size());
    unsigned bag=hero+0x130;
    auto actor=ld32(hero+0x43d8);
    st32(hero+0x43d8,obj);
    st32(bag,sword);st32(bag+72,sword);st16(bag+72+34,1);st32(bag+4608,2);
    auto tint=[](int ms){
        return newGear::pulse(0x60808080u,std::chrono::steady_clock::time_point{}+std::chrono::milliseconds(ms));
    };
    assert(tint(0)==0x60808080u && tint(600)==0x6040b0ffu && tint(1200)==tint(0));
    assert(tint(300)==0x606098c0u && tint(900)==tint(300));
    auto previewIcon=[&](unsigned definition,bool selected){
        st32(bag+72,definition);
        newGear::beginIcon();
        auto& icons=ps2::ui::source.pending.sprites;
        icons.emplace_back();
        icons.back().X=60;
        icons.back().Y=100;
        icons.back().color=0x8040b0ff;
        const auto count=icons.size();
        if(selected && definition){
            auto stencil=icons.back();
            for(int i=0;i<100;i++){
                stencil.x=float(i%10)-5;
                stencil.y=float(i/10)-5;
                icons.push_back(stencil);
            }
        }
        newGear::finishIcon(bag,bag+72,selected);
        assert(icons.size()==count && icons.back().x==0 && icons.back().y==0);
        assert(icons.back().color==0x8040b0ff);
        auto image=icons.back().image;
        icons.pop_back();
        return image;
    };
    assert(!previewIcon(sword,false));
    comfort::models3D=true;
    assert(!previewIcon(0,true));
    // The same sword alternates between the two packed fields. Its model
    // must occupy one fixed rectangle, including during hover.
    auto packed=std::make_shared<ps2::ui::Texture>();
    packed->width=27;packed->height=102;
    for(bool selected:{false,true})for(bool odd:{false,true}){
        auto& icons=ps2::ui::source.pending.sprites;
        st32(bag+72,sword);
        newGear::beginIcon();
        auto& q=icons.emplace_back();
        q.image=packed;q.X=54;q.y=odd?-120:-122;q.Y=q.y+102;
        q.U=27;q.v=odd?51.25f:0.f;q.V=q.v+51;
        newGear::finishIcon(bag,bag+72,selected);
        assert(q.linearPanel && q.image!=packed && q.y==-122 && q.Y==-20);
        icons.pop_back();
    }
    unsigned previews=0;
    for(unsigned id=0;id<607;++id){
        auto def=sword-15*64+id*64;
        auto still=previewIcon(def,false);
        // Quest entries without a model must retain the original icon.
        if(!still){assert(id>=563);continue;}
        ++previews;
        assert(still->width==128 && still==previewIcon(def,false));
        if(id==0 || id==15 || id==175 || id==310 || id==434)
            assert(previewIcon(def,true));
    }
    std::fprintf(stderr,"Inventory models rendered for %u of 607 definitions\n",previews);
    // Change only the owner body while keeping the definition and aspect
    // fixed. Both the grid and the newly selected model start at .28 rad.
    auto originalRace=ld32(hero+84);
    unsigned fits=0;
    for(unsigned id=175;id<607;++id){
        unsigned def=sword+(id-15)*64;
        if(ld8(def+29)!=1 || ld8(def+28)==3)continue;
        std::shared_ptr<const ps2::ui::Texture> previousStill,previousHover;
        for(unsigned race=0;race<12;++race){
            st32(hero+84,race);
            auto still=previewIcon(def,false),hover=previewIcon(def,true);
            if(!still || !hover)std::fprintf(stderr,"Missing inventory fit %u body %u\n",id,race);
            assert(still && hover && still!=previousStill && hover!=previousHover);
            assert(still->rgba==hover->rgba && still==previewIcon(def,false));
            previousStill=still;
            previousHover=hover;
            ++fits;
        }
    }
    st32(hero+84,12);
    assert(!previewIcon(sword+(175-15)*64,false));
    st32(hero+84,originalRace);
    std::fprintf(stderr,"Rendered %u inventory armour fits in both modes\n",fits);
    comfort::models3D=false;
    st32(bag+72,sword);
    newGear::acquired(bag,1,desc);
    comfort::highlightGear=false;
    assert(!newGear::highlighted(bag,bag+72,false));
    comfort::highlightGear=true;
    assert(newGear::highlighted(bag,bag+72,false));
    assert(!newGear::highlighted(bag,bag+72,true));
    assert(!newGear::highlighted(bag,bag+72,false));
    set32(c.r[16],0);set32(c.r[17],desc);
    newGear::acquired(bag,1,desc);
    room::pickupGranted(c);
    assert(!requested);
    auto& hold=comfort::pickup[0];
    set32(c.r[21],obj);
    st32(obj+968,0);
    hold.sample(true,true);
    newGear::acquired(bag,1,desc);
    room::pickupGranted(c);
    hold.sample(false,true);
    room::updateQuickEquip(c);
    assert(!requested);
    hold.sample(true,true);
    newGear::acquired(bag,1,other);
    room::pickupGranted(c);
    assert(!requested);
    newGear::acquired(bag,1,desc);
    room::pickupGranted(c);
    for(unsigned tick=1;tick<regional(21,18);++tick){
        room::updateQuickEquip(c);
        assert(!requested);
        hold.sample(true,true);
    }
    room::updateQuickEquip(c);
    assert(requested==bag+72);
    requested=0;
    room::updateQuickEquip(c);
    assert(!requested);
    hold.sample(false,true);
    comfort::rawButtons[0]=0;
    st32(hero+0x43d8,actor);
    register_generated_code();
}
int main(int argc,char** argv){
    using namespace ps2;
    unsigned entry;
    if(argc!=4 || !disc::open(argv[3]) || !load_elf(argv[1],entry))return 1;
    register_generated_code();
    bool pal=argv[2][0]=='1';
    room::destinationAddress=pal?0x41cfd0:0;
    auto hero=pal?0x4da3f0:0x4d8af0;
    std::memcpy(g_ram+(pal?0x41d021:0x41b721),"hub",4);
    auto atlas=std::make_shared<champions::display::Texture>();
    // A custom linear atlas must not be interleaved like a disc texture.
    atlas->width=atlas->height=32;
    champions::display::Interface ui;
    champions::display::Interface::Panel style;
    style.borders={4,4,4,4};
    assert(style.atlas(atlas,{0,0,32,32},style.borders));
    assert(ui.panel(style,{0,0,32,64},6));
    assert(ui.sprites.size()==9 && !ui.sprites.back().progressive());
    assert(ui.sprites.back().image==atlas && ui.sprites.back().layer==6);
    style.pieces[4].source.right=33;
    assert(!ui.panel(style,{0,0,32,64},6) && ui.sprites.size()==9);
    atlas->height=132;
    champions::display::Widget glyph{atlas,0,0,10,0,76,10,19,10,85};
    glyph.label=true;
    assert(!glyph.progressive());
    glyph.compactDrop=true;
    assert(glyph.progressive() && glyph.v==20 && glyph.V==38 && glyph.y==9.5f);
    atlas->height=pal?22:20;
    champions::display::Widget icon{atlas,0,0,0,0,.5f,18,12,16,float(atlas->height)};
    icon.compactDrop=true;
    assert(icon.progressive() && icon.v==0 && icon.V==atlas->height);
    campaignMenus();
    groundMenu(rta_layout::options);
    groundMenu(rta_layout::pauseOptions);
    Cpu merchant{};
    room::rebornMerchant(merchant);
    auto shop=pal?0x869878:0x866e78;
    if(ld32(shop+4608)!=2 || ld32(shop+4616+4608)!=4)return 4;
    tooltips(hero);
    {
        constexpr unsigned actor=0x1000000;
        auto oldCount=ld32(hero-16),oldActor=ld32(hero+0x43d8),oldHp=ld32(hero+172);
        st32(hero-16,1);
        st32(hero+0x43d8,actor);
        st32(hero+172,0x41200000);
        std::memset(g_ram+actor,0,256);
        room::sampleStatistics(true);
        st32(actor+16,0x40400000); // 3 units
        room::sampleStatistics(true);
        st32(actor+16,0x42c80000); // teleport
        room::sampleStatistics(true);
        st32(hero+172,0);
        room::sampleStatistics(true);
        room::sampleStatistics(true);
        Cpu victim{};
        set32(victim.r[18],actor);
        st32(actor+36,actor+64);
        st32(actor+72,actor+100);
        std::memcpy(g_ram+actor+100,"ANTQUEEN.VIF",13);
        room::extraKillerSkill(victim);
        auto& stats=comfort::playClock.heroes[0];
        assert(stats.deaths==1 && stats.distance==3 && stats.kills==1 && stats.bosses==1);
        stats={};
        st32(hero-16,oldCount);
        st32(hero+0x43d8,oldActor);
        st32(hero+172,oldHp);
    }
    unsigned masks[]={127,17,4,64,127,17};
    for(unsigned n=0;n<6;n++){
      unsigned desc=shop+(n<2?72*n:4616+72*(n-2));
      Cpu name{};
      unsigned dest=pal?0x566e20:0x564420;
      set32(name.r[19],desc);
      set32(name.r[2],dest);
      st16(dest,0);
      room::rebornItemName(name);
      for(char ch:"Warden's Guard, Mk II"){
          if(ld16(dest)!=ch)return 6;
          dest+=2;
      }
      for(unsigned job=0;job<7;job++)for(unsigned level:{1u,10u}){
        st32(hero+0x50,job);
        st8(hero+0x58,level);
        Cpu c{};
        c.pc=pal?0x1c5640:0x1c4948;
        c.budget=1000000;
        set32(c.r[4],0);
        set32(c.r[5],desc);
        set32(c.r[29],0x1fe0000);
        set32(c.r[31],kHandlerReturn);
        dispatch(c,0,0);
        unsigned expected=level<10?2:((masks[n]>>job)&1)?0:1;
        if(c.pc!=kHandlerReturn || c.r[2].w[0]!=expected){
            std::fprintf(stderr,"armor %u job %u level %u expected %u got %u at %x\n",
                         n,job,level,expected,c.r[2].w[0],c.pc);
            return 5;
        }
      }
    }
    constexpr unsigned item=0x90000,out=0x90100;
    for(unsigned i=175;i<607;i++){
        auto row=(pal?0x3f8f50:0x3f7650)+64*i;
        if(ld8(row+29)!=1 || ld8(row+28)==3)continue;
        st32(item,row);
        st64(item+8,ld64(row+40)&~(31ull<<11));
        st8(item+32,255);
        auto original=ld64(item+8);
        for(unsigned race=0;race<12;race++){
            Cpu c{};
            c.pc=pal?0x107f04:0x107edc;
            c.budget=1000000;
            set32(c.r[4],out);
            set32(c.r[5],race);
            set32(c.r[6],item);
            set32(c.r[29],0x1fe0000);
            set32(c.r[31],kHandlerReturn);
            st8(out,0);
            dispatch(c,0,0);
            if(c.pc!=kHandlerReturn){std::fprintf(stderr,"stopped at %x\n",c.pc);return 2;}
            if(ld32(item)!=row || ld64(item+8)!=original)return 3;
            auto key=armor::inventoryKey(race,reinterpret_cast<const char*>(g_ram+ld32(row+48)));
            std::printf("%u %u %s %s\n",i,race,g_ram+out,key.c_str());
        }
    }
}
"""


def check(iso):
    profile=next(p for p in rta_profile.catalog() if p['size']==iso.stat().st_size)
    game=profile['game']
    boot=ENGINE/'games'/game/'disc'/profile['boot']
    rta_profile.verify_boot(profile,boot)
    cache=ROOT/'.rta-build/win32'
    tree=json.loads((cache/(game+'.json')).read_bytes())['dir']
    if not re.fullmatch(r'b-[a-z0-9_]{8}',tree):
        raise ValueError('Invalid build cache pointer')
    build=cache/tree/'build'/('native-'+game)
    # Link the same objects as ps2run, substituting only the test entry point.
    ninja=(build/'build.ninja').read_text()
    libs=re.findall(r'^  LINK_LIBRARIES = (.*)$',ninja,re.M)[-1].split()
    host=[p for p in (build/'CMakeFiles/ps2run.dir/host').glob('*.cpp.obj')
          if p.name!='main.cpp.obj']
    compiler=ENGINE/'tools/portable/llvm-mingw/bin/clang++.exe'
    with tempfile.TemporaryDirectory() as tmp:
        exe=Path(tmp)/'armor.exe'
        src=Path(tmp)/'armor.cpp'
        src.write_text(PROBE)
        subprocess.run([compiler,'-std=c++20','-mavx2','-O2','-static','-I',ENGINE/'runtime/include','-I',cache/tree/'generated'/game,
                        src,*host,build/'libps2game.a',*libs,'-lwinmm','-o',exe],check=True)
        c=preview.content
        items={}
        for i,(base,mask) in enumerate([(15,127),(549,17),(175,4),(240,64),(127,127),(434,17)]):
            uid=f'test.armor{i}'
            extra=dict(element='fire',min=2,max=5) if i==1 else {}
            items[uid]=c.advanced(dict(id=uid,type=c.family(base),base=c.BASES[base],rarity='rare',
                requirements={'level':10},lootBP=0,shopBP=0,classMask=mask,**extra),{})
        names=dict.fromkeys(items,"Warden's Guard, Mk II")
        content=b'1|'+c.weapon_rows(items,names,colors={"test.armor2":"#FF0000"})+c.merchant_rows([(0,i,100,1) for i in range(len(items))],items)
        gameplay,titles=c.split_names(content)
        output=subprocess.check_output([exe,boot,'1' if profile['video']=='PAL' else '0',iso],
                  env=dict(os.environ,PATH=str(build)+os.pathsep+os.environ['PATH'],
                           RTA_SAVES=tmp,RTA_READONLY="0",RTA_CONTENT_V1=gameplay.decode(),RTA_ITEM_NAMES=titles),text=True,timeout=30)

    lib=preview.Library(iso)
    try:
        expected={}
        for i,base in enumerate(preview.content.BASES):
            if preview.content.family(i)=='armor':
                choices=lib.choices(base)
                for race,prefix in enumerate(preview.PREFIXES):
                    expected[i,race]=choices[prefix]
        count=len(expected)
        for line in output.splitlines():
            i,race,name,inventory=line.split()
            key,variants=expected.pop((int(i),int(race)))
            if inventory!=f'{key}{variants[0]//10}':
                raise AssertionError((line,key,variants))
            if name not in {f'{key}{v}.tex' for v in variants}:
                raise AssertionError((line,key,variants))
        if expected:
            raise AssertionError(f'Missing {len(expected)} lookups')
        print(game,count,'armor lookups passed')
    finally:
        lib.disc.file.close()


if __name__=='__main__':
    check(Path(sys.argv[1]).resolve())
