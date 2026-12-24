// Compile with the generated layout of either supported edition.
#include "ps2/rta_skill_effects.hpp"
#include "ps2/rta_tree_art.hpp"
#include <cassert>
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
}
int main(){
    using namespace ps2;
    using namespace ps2::skills;
    // Spellblade's two roots share a junction above the rank sockets.
    // The long middle link must reach the bottom before scrolling.
    {
        Branch b{};
        b.size=5;
        b.nodes[0]={102,17,24,0};
        b.nodes[1]={103,237,24,0};
        b.nodes[2]={104,127,121,anyParent,{102,103}};
        b.nodes[3]={105,127,386,106};
        b.nodes[4]={106,127,209,104};
        auto capture=[&](int scroll){
            std::vector<unsigned> pixels(320*448);
            paintTreeLinks(b,0x5c000,0,0,25,185-scroll,{2,4,6,4,2},
                [&](int x,int y,int end,int stop,unsigned color){
                    assert(x>=0 && y>=143 && stop<=448 && end<=320);
                    for(int v=y;v<stop;v++)for(int u=x;u<end;u++){
                        assert(!pixels[320*v+u]);
                        pixels[320*v+u]=color;
                    }
                });
            return pixels;
        };
        auto first=capture(0),next=capture(31);
        for(int x=42;x<=262;x++)assert(first[253*320+x]);
        for(int y=253;y<448;y++)assert(first[y*320+152]);
        for(int y=174;y<448;y++)for(int x=0;x<320;x++)
            assert(first[y*320+x]==next[(y-31)*320+x]);
    }
    Registry bad;
    assert(!bad.load("test.a,41,9,102,1,1,12,90,35,7,8"));
    assert(!bad.load("test.a,41,0,110,1,1,12,90,35,7,8"));
    assert(!bad.load("test.a,41,0,102,1,21,12,90,35,7,8"));
    assert(!bad.load("t,0,0,17,24,0;t,0,1,127,121,372,0,0"));
    assert(!bad.load("t,0,0,17,24,0;t,0,1,127,121,373,0,1"));
    assert(!bad.load("t,0,0,17,24,0;t,0,1,127,121,373,0,2"));
    assert(bad.load("t,0,0,17,24,0;t,0,1,237,24,0;t,0,3,127,121,372,0,1"));
    auto link=bad.branches[0].nodes[2];
    assert(link.connects(0,60) && link.connects(1,61) && !link.connects(2,60));
    st8(original(0),1);st32(original(0)+8,60);
    st8(original(0)+40,0);st32(original(0)+48,16);
    constexpr unsigned attributes=original(0)-18584-2760;
    st32(attributes+4*56,16);
    st16(party+0x4b08,65535);
    assert(!meets(0,0,link));
    st8(party+239+4,1);
    assert(meets(0,0,link));
    link.parent=allParents;
    assert(!meets(0,0,link));
    st16(party+0x4b08,60);st16(party+0x4b0a,1);st16(party+0x4b0c,65535);
    assert(meets(0,0,link) && !meets(1,0,link));
    st8(party+239+4,255);
    assert(!meets(0,0,link));
    assert(!bad.load("t,0,0,17,24,0;t,0,3,127,121,374,24064"));
    assert(!bad.load("t,0,0,17,24,0;t,0,3,127,121,374,0,512"));
    assert(bad.load("t,0,0,17,24,0;t,0,1,237,24,0;t,0,2,127,24,0;t,0,3,127,121,374,512,513,2"));
    auto grouped=bad.branches[0].nodes[3];
    assert(grouped.connects(0,60) && grouped.connects(1,16) && grouped.connects(2,102));
    grouped.prerequisites.back()=102; // Use a custom saved spell rank for the mandatory node.
    for(unsigned mask=0;mask<8;++mask){
        st16(party+0x4b0a,mask&1);
        st8(party+239+4,(mask&2)?1:255);
        st16(party+0x4b0c,102);st16(party+0x4b0e,(mask>>2)&1);st16(party+0x4b10,65535);
        assert(meets(0,0,grouped)==bool((mask&4) && (mask&3)));
        assert(!meets(1,0,grouped));
    }
    std::fill_n(g_ram,kRamSize,0);
    const auto &r=registry();
    if(std::getenv("RTA_CLASS_TEST")){
        auto high=r.profile(217);
        assert(high && high->weapon==15 && r.find(102)->allows(217));
        unsigned second=party+0x4c30;
        st32(second+80,1);
        st32(second+classOffset,classTag|217);
        assert(classOf(second)==217);
        st32(second+80,0);st32(second+classOffset,0);
        auto p=r.profile(8);
        assert(p && p->name=="Spellblade" && p->weapon==15 && p->starter==102);
        assert(r.identity(0,0)==0 && r.identity(0,classTag|8)==8);
        assert(r.identity(1,classTag|8)==7 && r.identity(0,classTag|9)==7);
        assert(r.branches[8].size==18 && !r.branches[0].size);
        assert(r.find(102)->allows(8) && !r.find(102)->allows(0) && r.find(102)->allows(4));
        st32(party+classOffset,classTag|8);
        assert(classOf(party)==8 && classOf(party+0x4c30)==0);
        assert(equipmentClass(party)==0 && p->potions==3 && p->manaPotions==4);
        st32(party+0x4b08,65536+102);
        st32(party+0x4b0c,65536+22);
        st32(party+0x4b10,~0u);
        st16(party+0x4460,22);
        st32(party+0x4460+104,~0u);
        st32(party+0x4460+208,~0u);
        st32(party+0x4440+208,0x12345678);
        initialBook(party,102);
        initialBook(party,102);
        assert(ld16(party+0x4460)==22 && ld16(party+0x4460+104)==102 && ld16(party+0x4460+208)==65535);
        pruneStartingSpells(party,8);
        assert(!std::memcmp(g_ram+party+0x4440+104,"newstyle",9));
        assert(ld32(party+0x4440+208)==0x12345678);
        assert(rank(0,102)==1 && !rank(0,22) && ld16(party+0x4460)==65535);
        return 0;
    }
    if(std::getenv("RTA_REMOVAL_TEST")){
        assert(r.count==1 && r.edited && r.branches[0].size==16);
        for(unsigned job=0;job<7;++job)assert(!r.entries[0].allows(job));
        for(unsigned i=0;i<16;++i)assert(r.branches[0].nodes[i].source!=9);
        return 0;
    }
    if(auto file=std::getenv("RTA_ACTION_AUDIT")){
        auto f=std::fopen(file,"rb");
        assert(f && std::fread(g_ram,1,kRamSize,f)==kRamSize);
        std::fclose(f);
        assert(install());
        for(unsigned i=0;i<r.count;i++){
            auto src=ld32(table+4*r.entries[i].native),dst=object(i);
            assert(src && dst==ld32(bank+4*(102+i)));
            for(unsigned j=0;j<104;j+=2)if(j!=96 && j!=98)assert(ld16(dst+j)==ld16(src+j));
            for(unsigned j=0;j<192;j+=4)if(j!=40 && j!=44)
                assert(ld32(ld32(dst+96)+j)==ld32(ld32(src+96)+j));
        }
        std::printf("Verified %u native action copies.\n",r.count);
        return 0;
    }
    assert(r.count==12 && r.entries[0].title=="Flame Nova");
    for(unsigned id=107;id<=110;id++){
        auto p=r.find(id);
        assert(p && p->passive() && p->bonusAt(0)==0 && p->bonusAt(1)==35 && p->bonusAt(2)==42);
    }
    assert(!install());
    for(unsigned i=1;i<=101;i++){
        unsigned obj=0x600000+i*104;
        st32(table+i*4,obj);
        st32(obj+96,0x440000+i*4);
    }
    st32(0x440000+58*4+60,0x123456);
    for(unsigned job=0;job<7;job++)st32(original(job)+nativeCount[job]*40,65535);
    st32(wizard+800,65535);
    st32(wizard+832,~0u);
    st32(bank,99);
    assert(!install());
    st32(bank,0);
    assert(install());
    for(unsigned job=0;job<7;job++){
        assert(branch(original(job))==page(job));
        assert(r.find(103)->allows(job) && r.find(102)->allows(job)==(job==4));
        st32(party+80,job);st8(party+88,1);st16(party+0x4b08,65535);
        assert(learn(0,103) && learn(0,102)==(job==4));
        assert(learn(0,104)==(job==3 || job==4));
        assert(ld32(page(job)+r.branches[job].size*40)==65535);
    }
    st32(party+80,0);
    assert(ld32(table+408)==0 && ld32(wizard+800)==65535);
    assert(branch(wizard)==tree && ld32(tree+832)==17 && ld32(tree+832+40*r.count)==~0u);
    for(unsigned i=0;i<5;i++){
        unsigned ptr=ld32(address(table+408+4*i));
        assert(lookup(ptr)==r.find(102+i));
        if(i)assert(ld32(ptr+96)==0x440000+4*r.entries[i].donor());
        else {
            assert(ld32(ld32(ptr+96)+60)==0x123456);
            assert(ld16(details(ptr,0))=='A');
        }
        assert(ld32(tree+808+40*i)==102+i);
    }
    assert(ld16(objects+24)==8 && ld16(objects+26)==35 && ld16(objects+32)==12);
    assert(std::bit_cast<float>(ld32(objects+40))==7);
    constexpr unsigned uiStack=0x990000;
    writeLine(uiStack+1584,"28-42 fire damage",512);
    rankText(objects,uiStack,1,0);
    std::string rendered;
    for(unsigned at=uiStack+1584;ld16(at);at+=2)rendered+=char(ld16(at));
    assert(rendered=="28-42 cold damage, 8 ft ring. Duration 12 ticks. Mana 12.");
    auto spell=*r.find(102);
    spell.shape=3;spell.range=16;
    assert(format(spell,defaultRank(spell),1,0)=="35 cold power, 16 ft chain. Targets 3. Duration 12 ticks. Mana 12.");
    assert(format(spell,defaultDetails(spell),1,0)=="Chain attacks between enemies dealing cold damage. Can freeze enemies.");
    assert(defaultDetails(*r.find(112)).find("party aura")!=std::string::npos);
    constexpr unsigned actor=0x900000;
    for(unsigned seat=0;seat<2;seat++){
        unsigned p=party+seat*0x4c30;
        st8(p+88,1);st16(p+0x4b08,65535);st32(actor+968,seat);
        assert(!learn(seat,102));
        st32(p+80,4);
        assert(learn(seat,102) && learn(seat,107) && learn(seat,113) && !learn(seat,114) && !ready(object(5),actor) && !ready(objects,actor));
        st16(p+0x4b08,102);st16(p+0x4b0a,1);st16(p+0x4b0c,65535);
        assert(!learn(seat,102));
        st32(prediction,actor);
        assert(ready(objects,actor));
        step(actor);
        assert(!ld32(bank+3600+seat*4));
        st32(prediction,0);
        assert(ready(objects,actor));
        for(int j=0;j<90;j++){assert(!ready(objects,actor));step(actor);}
        assert(ready(objects,actor));
        st8(p+88,20);assert(learn(seat,102));
        st16(p+0x4b0a,10);assert(!learn(seat,102));
    }
    constexpr unsigned w=0x910000,enemy=0x920000,packet=0x930000,damage=0x940000;
    st32(w+8,objects);st32(w+12,actor);st32(actor+968,0);
    st32(party+0x43d8,actor);put(party+172,40);put(party+176,60);
    st32(enemy+12,32);put(enemy+552,100);put(enemy+556,120);
    st32(damage,25);st32(damage+4,35);
    beginWave(w);
    hit(w,enemy,packet,damage);
    assert(ld16(packet+36)==22 && ld32(damage)==30 && ld32(damage+4)==40);
    assert(real(party+172)==46);
    hit(w,enemy,packet,damage);
    for(int i=0;i<24;i++)assert(control(enemy));
    assert(!control(enemy));
    Skill effect=r.entries[0];
    effect.stacking=2;
    for(int i=0;i<4;i++)apply(enemy,3,effect,6,actor);
    for(int i=0;i<12;i++)control(enemy);
    assert(real(enemy+200)==12 && ld32(enemy+740)==actor);
    apply(enemy,1,effect,1,actor);
    put(enemy+948,1);
    assert(!control(enemy));
    assert(ld16(ld32(table+8)+24)==33 && ld16(object(9)+24)==17 && real(object(9)+36)==2.5f);
    st16(party+0x4b08,111);st16(party+0x4b0a,1);
    st16(party+0x4b0c,112);st16(party+0x4b0e,1);st16(party+0x4b10,65535);
    put(party+172,25);
    assert(!ready(object(10),actor));
    assert(ready(object(9),actor,false) && real(party+172)==25);
    assert(ready(object(9),actor) && real(party+172)==30);
    assert(!ready(object(9),actor,false) && real(party+172)==30);
    unsigned bits=std::bit_cast<unsigned>(20.f);
    outgoingHit(enemy,bits);
    assert(std::bit_cast<float>(bits)==25 && ld32(timer(enemy,3))==90);
    put(enemy+200,0);
    for(unsigned i=0;i<30;i++)control(enemy);
    auto tick=ld32(enemy+200);
    outgoingHit(enemy,tick);
    assert(tick==std::bit_cast<unsigned>(4.f) && ld32(timer(enemy,3))==60);
    combat(actor,0,bits,true);
    assert(std::bit_cast<float>(bits)==20);
    put(party+172,50);outgoingHit(enemy,bits);
    assert(std::bit_cast<float>(bits)==20);
    st16(party+0x4b08,60);st16(party+0x4b0c,65535);
    st32(original(0)-18584-2760+4*2696,16);st8(party+239,1);
    outgoingHit(enemy,bits);
    assert(std::bit_cast<float>(bits)==24);
    auto pack=r.find(113);
    assert(pack && pack->pets.size()==2 && petCapacity(0,*pack));
    constexpr unsigned pos=0x980000,pet=0x990000;
    for(unsigned n=0;n<3;n++){
        unsigned a=pet+n*2048,source=nextPet(object(11),actor,1,0,pos,n==0);
        assert(source && ld16(source+24)==(n==2?20:4));
        st32(a+12,0x4020);st32(a+168,0x400000);
        put(a+552,100);put(a+556,100);
        spawnedPet(source,a,actor);
        assert(findPet(a) && real(a+552)==(n==2?125:150));
    }
    assert(statRule(object(11),4) && statRule(object(11),4)->at(2)==14 && statRule(object(11),4)->at(10)==18);
    assert(format(*pack,pack->rankDescription,2,0)=="2 Skeleton Warrior Lv 4, 126% damage. Mana 14.");
    assert(pack->companion(0,2,1).level==1 && pack->companion(0,2,60).level==40);
    assert(ld16(petSeat(0)+32+26)==80 && !ld32(petSeat(0)+32+40));
    assert(!petCapacity(0,*pack) && !nextPet(object(11),actor,1,0,pos,false));
    assert(petCapacity(1,*pack)); // Limits are per owner.
    constexpr unsigned badger=pet+4096;
    assert(ld32(findPet(badger)+36)==130 && ld32(findPet(pet)+36)==95);
    assert(ld32(petSeat(0)+548)==3); // Each spawn emitted its own effect.
    put(badger+16,real(actor+16)+145.f);
    control(badger);
    assert(real(badger+16)==real(actor+16));
    st32(pet+72,ld32(pet+72)+1);
    assert(!findPet(pet) && petCapacity(0,*pack)); // A reused actor cannot inherit a buff.
    st32(pet+72,ld32(pet+72)-1);
    assert(findPet(pet));
    bits=std::bit_cast<unsigned>(20.f);
    // A native credit link isn't the actor. Scale and display the actual
    // attacker's hit, including when remaining HP caps the damage.
    st32(enemy+740,actor);put(enemy+552,22);
    outgoingHit(enemy,bits,pet);
    assert(ld32(petSeat(0)+848)==1 && ld32(petSeat(0)+860)==22);
    assert(ld32(enemy+740)==actor);
    assert(std::bit_cast<float>(bits)==25);
    bits=std::bit_cast<unsigned>(20.f);outgoingHit(pet,bits);
    assert(std::bit_cast<float>(bits)==17);
    bits=std::bit_cast<unsigned>(20.f);outgoingHit(pet,bits,pet);
    assert(std::bit_cast<float>(bits)==17 && ld32(petSeat(0)+848)==1);
    for(int t=0;t<300;t++)step(actor);
    control(pet);assert(!findPet(pet) && petCapacity(0,*pack));
    assert(findPet(badger) && ld32(petSeat(0)+548)==4);
    for(int t=0;t<120;t++)step(actor);
    control(badger);
    assert(!findPet(badger) && ld32(petSeat(0)+548)==5);
}
