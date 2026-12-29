// Build against either generated layout and run with the fixture below.
#include "ps2/rta_specialization_menu.hpp"
#include <cassert>
#include <cstdlib>
namespace ps2 {
std::uint8_t g_ram[kRamSize]{},g_spr[kScratchpadSize]{};
bool g_watch_on=false;
std::uint32_t g_watch_base=0,g_watch_end=0;
void watch_hit(std::uint32_t,std::uint32_t,const char*){std::abort();}
void st8_other(unsigned,std::uint8_t){std::abort();}
void st16_other(unsigned,std::uint16_t){std::abort();}
void st32_other(unsigned,std::uint32_t){std::abort();}
std::uint8_t slow_ld8(unsigned){std::abort();}
std::uint16_t slow_ld16(unsigned){std::abort();}
unsigned slow_ld32(unsigned){std::abort();}
std::uint64_t testClock=1;
std::uint64_t frames_run(){return testClock;}
unsigned labels=0;
void call(Cpu& c,unsigned target,unsigned){
    if(target==rta_layout::lobbyMeasure)set32(c.r[2],110);
    if(target==rta_layout::centerText)++labels;
}
namespace room {
Phase mode=idle;
unsigned owner=1,queued=0;
Phase phase(){return mode;}
unsigned seat(){return owner;}
bool chooseSpecialization(unsigned hero,unsigned slot){
    assert(skills::canChoose(hero,slot));
    if(mode==playing)queued=slot;
    else st32(hero+skills::classOffset,skills::specializationWord(skills::classOf(hero),slot));
    return true;
}
}
}
int main(){
    using namespace ps2;
    using namespace ps2::skills;
    using namespace ps2::skills::tabs;
    // Two specializations with different native donors and one for another class.
    const char* data="~z,1,0,30,41,,test.a;z,2,0,30,42,,test.b;z,3,1,30,43,,test.c;"
                     "t,257,250,17,24,0;t,258,251,17,24,0;t,259,252,17,24,0";
#ifdef _WIN32
    _putenv_s("RTA_CONTENT_V1",data);
    _putenv_s("RTA_ITEM_NAMES","");
#else
    setenv("RTA_CONTENT_V1",data,1);
    unsetenv("RTA_ITEM_NAMES");
#endif
    assert(Choices(0).size==2 && Choices(1).size==1 && !Choices(2).size);
    st32(marker,magic);
    for(unsigned i=0;i<3;i++){
        st32(original(1)+40*i,1);
        st32(original(1)+40*i+8,11+i);
    }
    constexpr unsigned pad=0x400000,panel=0x4f4040,yes=64,back=32,toggle=1024,right=0x2000;
    st32(rta_layout::yes,yes);st32(rta_layout::back,back);
    st32(panel+80,5);
    Cpu cpu{};
    set32(cpu.r[29],0x1ffe000);
    auto press=[&](unsigned mask,unsigned seat=0){
        ++testClock;
        st32(pad+12,mask);st32(pad+16,mask);
        input(party+seat*0x4c30,pad,panel,0);
    };
    auto point=[&](float x,float y){
        st32(panel+68,std::bit_cast<unsigned>(x));
        st32(panel+72,std::bit_cast<unsigned>(y));
    };
    auto click=[&](float x,float y){
        point(x,y);
        pointer::inventoryClick(panel,testClock);
        press(yes);
    };
    st8(party+88,29);
    press(toggle);
    assert(states[0].mode==State::normal && !choiceOf(party));
    st8(party+88,30);
    click(180,143);
    assert(ld32(pad+12)==yes && states[0].mode==State::normal);
    press(toggle);
    assert(!ld32(pad+12) && !ld32(pad+16));
    assert(draw(cpu,party,panel) && labels);
    constexpr unsigned help=0x410000;
    writeLine(help,"Done",128);
    press(back);
    footer(panel,help);
    assert(ld16(help+16)==135);
    press(toggle);press(yes);
    assert(states[0].mode==State::preview && activeTree(party)==257);
    assert(badge(party)==1 && captionY(party,help)==94 && ld16(help)=='T');
    footer(panel,help);
    assert(ld16(help)==135);
    assert(!choiceOf(party) && !learn(0,11) && !draw(cpu,party,panel));
    press(toggle);
    assert(activeTree(party)==258 && !choiceOf(party) && !learn(0,12));
    press(right);
    assert(ld32(pad+12)==right);
    click(100,190);
    assert(states[0].mode==State::preview && !ld32(pad+12) && !choiceOf(party));
    press(yes);
    assert(states[0].mode==State::confirm && !states[0].commit);
    point(233,318); // parked mouse on Choose cannot override a pad
    press(yes);
    assert(!choiceOf(party) && states[0].mode==State::preview);
    press(back);
    assert(states[0].mode==State::browse && activeTree(party)==0);
    press(back);
    assert(!draw(cpu,party,panel));
    click(190,131);
    click(89,315);
    assert(states[0].mode==State::browse);
    click(231,315);
    assert(states[0].mode==State::browse);
    click(160,165); // review by clicking the specialization name
    assert(states[0].mode==State::preview);
    click(190,131);
    assert(!choiceOf(party) && states[0].mode==State::confirm && !states[0].commit);
    click(230,316);
    assert(choiceOf(party)==2 && !canChoose(party,1) && activeTree(party)==258);
    auto spec=branch(original(0),party);
    assert(pageJob(spec)==258 && ld32(spec+8)==12);
    st32(party+232,0);
    assert(panelPoints(party)==1 && purchasePoints(party,1,12)==1);
    assert(purchasePoints(party,1,11)==0);
    purchasePoints(party,1,12,true);
    st32(party+0x4b08,12+(1u<<16));
    st16(party+0x4b0c,65535);
    assert(panelPoints(party)==0 && ld32(party+232)==0);
    st8(party+88,32);
    assert(panelPoints(party)==2);
    st32(party+232,5);
    purchasePoints(party,1,11,true);
    assert(panelPoints(party)==2 && ld32(party+232)==4);
    st32(panel+40,81);
    click(96,131);
    assert(activeTree(party)==0 && !ld32(panel+40));
    assert(branch(original(0),party)==original(0));
    press(toggle);
    assert(activeTree(party)==258 && ld32(panel+40)==81);
    assert(!draw(cpu,party,panel));
    // A guest may only commit its own choice. The chosen page appears
    // once the synchronized command is applied, never on mere submission.
    constexpr unsigned guest=party+0x4c30;
    st8(guest+88,30);
    room::mode=room::playing;
    press(toggle,1);
    assert(states[1].mode==State::normal && ld32(pad+12)==toggle);
    room::owner=2;
    press(toggle,1);press(yes,1);press(yes,1);press(right,1);press(yes,1);
    assert(room::queued==1 && !choiceOf(guest) && states[1].mode==State::pending);
    st32(guest+classOffset,specializationWord(classOf(guest),room::queued));
    press(0,1);
    assert(activeTree(guest)==257 && activeTree(party)==258);
    auto second=branch(original(0),guest);
    assert(pageJob(second)==257 && ld32(second+8)==11 && pageJob(spec)==258 && ld32(spec+8)==12);
    st32(panel+80,4);
    press(toggle,1);
    assert(activeTree(guest)==0 && choiceOf(guest)==1 && ld32(pad+12)==toggle);
}
