// Compile with the generated layout of either supported edition.
#include "ps2/rta_skill_effects.hpp"
#include "ps2/rta_skill_trails.hpp"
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
    for(unsigned count=2;count<=8;count++)for(unsigned i=0;i<count;i++){
        auto v=skill_geometry::lane(0,1,i,count,150);
        assert(std::abs(v.x*v.x+v.y*v.y-1)<.0001f);
        assert(skill_geometry::cone(v.x,v.y,0,1,150));
        if(i==0 || i+1==count)assert(!skill_geometry::cone(v.x,v.y,0,1,149));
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
    if(std::getenv("RTA_SPEC_TEST")){
        assert(r.specializations.size()==2 && r.specializationLevel==30);
        assert(r.specialization(1)->name=="Ember" && r.specialization(255)->name=="Frost");
        assert(r.base(511)==4 && r.choice(4,0)==0 && r.choice(0,specializationWord(4,1))==0);
        st32(marker,magic);
        for(unsigned seat=0;seat<2;seat++){
            unsigned hero=party+seat*0x4c30;
            st32(hero+80,4);st8(hero+88,29);st16(hero+0x4b08,65535);
            assert(!canChoose(hero,1) && !learn(seat,103) && !learn(seat,104));
            st8(hero+88,30);
            assert(canChoose(hero,1) && canChoose(hero,255) && !canChoose(hero,2));
            assert(learn(seat,102) && !learn(seat,103));
            unsigned choice=seat?255:1;
            st32(hero+classOffset,specializationWord(4,choice));
            assert(!canChoose(hero,1) && !canChoose(hero,255));
            assert(purchasePoints(hero,1,103+seat)==2 && purchasePoints(hero,1,102)==0);
            st32(hero+0x4b08,(2u<<16)|(103+seat));
            st16(hero+0x4b0c,65535);
            assert(purchasePoints(hero,1,103+seat)==0);
            st8(hero+88,34);assert(specializationPoints(hero)==2);
            st8(hero+88,35);assert(specializationPoints(hero)==5);
            st16(hero+0x4b08,65535);
            st8(hero+88,30);
            assert(activeTree(hero)==4 && learn(seat,103+seat) && !learn(seat,104-seat));
            showSpecialization(hero,true);
            auto addr=branch(wizard,hero);
            assert(pageJob(addr)==classEnd+choice && ld32(addr+8)==103+seat);
            assert(learn(seat,102) && learn(seat,103+seat) && !learn(seat,104-seat));
        }
        showSpecialization(party,false);
        assert(activeTree(party)==4 && activeTree(party+0x4c30)==511 && choiceOf(party)==1);
        std::puts("Verified permanent specialization, independent seats, level gate and shared base tree");
        return 0;
    }
    if(std::getenv("RTA_RULE_TEST")){
        assert(r.advanced && r.entries[0].combatRules.size()==8 && r.entries[0].travel.count==3);
        constexpr unsigned owner=0x900000,p=0x910000,q=0x920000,far=0x930000,pet=0x940000;
        st32(marker,magic);st32(party+80,4);st8(party+88,2);
        st32(party+0x43d8,owner);put(party+172,20);put(party+176,60);put(party+196,100);
        st32(party+0x4b08,2*65536+102);st32(party+0x4b0c,~0u);
        unsigned i=0;
        for(auto e:{p,q,far,pet}){
            st32(e+12,e==pet?0x4020:32);put(e+552,100);put(e+556,100);
            st8(e+560,i++);put(e+16,e==far?0:e==q?1040:1000);control(e);
        }
        // A respawn can reuse the same actor pointer. Invalidate every
        // status before the new occupant can take damage or be frozen.
        for(unsigned k=0;k<5;k++)st32(timer(far,k),1);
        st32(far+948,1);
        assert(!control(far));
        assert(ld32(effects+2*160+4)==1 && ld32(effects+2*160+156)==rules::tick(0)+1);
        for(unsigned k=0;k<5;k++)assert(!ld32(effects+2*160+16+k*28));
        assert(real(far+200)==0 && real(far+552)==100);
        st32(p+740,owner);
        unsigned bits=std::bit_cast<unsigned>(10.f);
        outgoingHit(p,bits,owner);
        assert(std::bit_cast<float>(bits)==35 && real(q+552)==75 && ld32(q+740)==owner);
        assert(real(far+552)==100 && real(pet+552)==100 && real(party+192)==3);
        assert(real(petSeat(0)+572)==1000);
        step(owner);step(owner);
        assert(real(q+552)==50 && real(party+192)==3);
        step(owner);step(owner);assert(real(party+172)==20);
        st32(party+0x43f0,party+0x130);st32(party+0x130,(rta_layout::pal?0x3f8f50:0x3f7650)+64*15);
        assert(rules::stat(0,rules::Damage)==50 && !rules::stat(0,rules::ManaDrain));
        st32(party+0x43f4,party+0x178);assert(rules::stat(0,rules::ManaDrain)==10);
        st32(party+0x43fc,party+0x200);assert(rules::stat(0,rules::Shield)==100);
        rules::dispatch(0,rules::Cast,0,nullptr,102);
        bits=std::bit_cast<unsigned>(10.f);outgoingHit(p,bits,owner);
        assert(std::bit_cast<float>(bits)==55 && ld32(timer(p,1))==2);
        step(owner);step(owner);step(owner);
        assert(!rules::stat(0,rules::Critical));
        assert(property(r.entries[0],"rule1",2,1)=="25");
        // The same equipment filter can require one of two independent thresholds.
        CombatRule grouped{};grouped.match=2;grouped.weapon=11;grouped.health=10;grouped.mana=80;
        assert(rules::matches(0,grouped,p));grouped.weapon=12;assert(!rules::matches(0,grouped,p));
        grouped.match=3;assert(!rules::matches(0,grouped,p));
        grouped.health=90;assert(rules::matches(0,grouped,p));
        CombatRule ring{};ring.primary=1;ring.radius=4;ring.limit=1;
        put(q+552,100);put(p+552,100);
        assert(rules::pulse(0,900,ring,12,p,1000,0,nullptr));
        assert(real(p+552)==100 && real(q+552)==88);
        st32(q+72,1); // Old actor slot is no longer valid.
        assert(!rules::pulse(0,900,ring,12,p,1000,0,nullptr));
        control(q);ring.action=rules::Burn;ring.duration=1;
        assert(rules::pulse(0,900,ring,12,p,1000,0,nullptr));
        control(q);assert(real(q+552)==76);
        CombatRule bonus{};bonus.action=rules::AttackSpeed;bonus.stacking=2;bonus.stacks=2;
        for(int j=0;j<3;j++)rules::reserve(0,820,bonus,0,10,60);
        unsigned factor=std::bit_cast<unsigned>(100.f);
        rules::haste(party,factor);assert(std::abs(std::bit_cast<float>(factor)-120)<.01f);
        bonus.action=rules::Gold;rules::reserve(0,821,bonus,0,10,60);
        unsigned amount=40;rules::reward(0,amount,rules::Gold);assert(amount==44);
        bonus.action=rules::ManaDiscount;rules::reserve(0,822,bonus,0,50,60);
        factor=std::bit_cast<unsigned>(100.f);rules::discount(party,factor);
        assert(std::bit_cast<float>(factor)==50);
        CombatRule channel=r.entries[0].combatRules[0];channel.sustain=1;channel.repeats=4;channel.delay=1;channel.upkeep=3;
        put(party+192,10);put(p+552,100);
        assert(rules::fire(0,816,channel,1,p,nullptr));
        put(owner+16,15);
        auto rec=rules::live(0);while(rec<rules::live(0)+3072 && ld32(rec)!=816)rec+=64;
        assert(rec<rules::live(0)+3072 && ld32(rec+28)==1);
        step(owner);assert(!ld32(rec));
        assert(real(party+192)==10 && real(p+552)==99);
        constexpr unsigned pad=rta_layout::yes+36;
        st32(pad,32);rules::dispatch(0,rules::Contact,p,nullptr,102);
        step(owner);assert(real(party+192)==8);
        st32(pad,0);step(owner);assert(real(party+192)==8);
        unsigned w=0x960000;
        st32(w+8,objects);st32(w+12,owner);put(w+28,16);
        beginWave(w);unsigned radius=0,maximum=0;
        assert(skipEmitter(w) && (ld32(track(w)+56)&15)==2);
        for(int i=0;i<18;i++)advance(w,radius,maximum);
        // Exercise the scene's actual emitter. Every lane head must coincide
        // with a legal contact, and an exhausted lane must disappear.
        auto heads=[&](){
            unsigned n=0;
            skill_geometry::trails([&](unsigned color,float x,float y,float,float fade){
                assert(color==2);
                if(fade==1){
                    put(p+16,x);put(p+20,y);
                    assert(accepts(w,p));n++;
                }
            });
            return n;
        };
        assert(heads()==3);
        st8(track(w)+48,1);assert(heads()==2);st8(track(w)+48,0);
        auto info=ld32(track(w)+56);
        st32(track(w)+56,2|(1<<4)|(1<<8)|(60<<12));
        unsigned samples=0;
        skill_geometry::trails([&](unsigned,float x,float y,float,float){
            assert(skill_geometry::cone(x-real(w+28),y-real(w+32),1,0,60));samples++;
        });
        assert(samples>=9);
        st32(track(w)+56,info);
        put(p+16,16+72*.70710678f);put(p+20,72*.70710678f);
        assert(accepts(w,p));put(p+20,130);assert(!accepts(w,p));
        for(int i=0;i<3;i++)advance(w,radius,maximum);
        assert(!track(w));
        assert(r.entries[0].travel.lingerTicks==112 && r.entries[0].travel.hitFx==4);
        assert(ld32(petSeat(0)+560+((ld32(petSeat(0)+548)-1)%12)*24+8)==(112*256+3));
        put(owner+16,0);put(p+16,30);put(p+20,0);
        CombatRule grant{};grant.action=rules::Damage;grant.origin=1;grant.recipient=1;grant.duration=2;
        constexpr unsigned ally=0x970000;
        st32(rules::hero(1)+0x43d8,ally);put(rules::hero(1)+172,100);put(ally+16,12);
        assert(rules::fire(0,816,grant,20,0,nullptr));
        assert(rules::stat(1,rules::Damage)==20 && !rules::received(owner,rules::Damage));
        CombatRule aid=grant;aid.action=rules::Heal;aid.recipient=3;
        put(rules::hero(1)+176,120);
        assert(rules::fire(0,817,aid,50,0,nullptr));
        assert(real(rules::hero(1)+172)==120 && real(party+172)==20);
        step(owner);assert(rules::stat(1,rules::Damage)==20);
        step(owner);assert(!rules::stat(1,rules::Damage));
        grant.recipient=5;grant.change=1;grant.footprint=1;grant.arc=60;
        assert(rules::fire(0,816,grant,25,0,nullptr));
        assert(creatureDamage(p,owner,100)==75);
        put(p+20,40);assert(!rules::inside(grant,owner,p,0,0));
        grant.footprint=2;grant.width=2;assert(!rules::inside(grant,owner,p,0,0));
        st32(p+72,99);assert(creatureDamage(p,owner,100)==100);
        auto petRow=petRecord(0,0);st32(petRow,pet);st32(petRow+8,owner);
        st32(pet+168,0x400000);put(pet+16,24);grant.recipient=4;grant.change=0;
        assert(rules::fire(0,817,grant,50,0,nullptr));
        assert(creatureDamage(pet,p,100)==150);
        st32(pet+72,1);assert(creatureDamage(pet,p,100)==100);
        CombatRule shot=r.entries[0].combatRules[0];shot.delivery=1;shot.trail=3;
        put(p+20,0);put(p+552,100);control(p);
        assert(rules::fire(0,816,shot,10,p,nullptr));
        unsigned trail=0;
        skill_geometry::trails([&](unsigned color,float,float,float,float){assert(color==3);trail++;});
        assert(trail==8);
        for(int tick=0;tick<7;tick++)step(owner);
        assert(real(p+552)==100);
        step(owner);assert(real(p+552)==90);
        assert(rules::fire(0,816,shot,10,p,nullptr));
        put(p+16,200);
        for(int tick=0;tick<10;tick++)step(owner);
        assert(real(p+552)==90);
        return 0;
    }
    if(std::getenv("RTA_CLASS_TEST")){
        auto high=r.profile(217);
        assert(high && high->weapon==15 && r.find(102)->allows(217));
        for(unsigned slot=0;slot<7;++slot){
            assert(!high->startingItems[slot]);
            assert(r.profile(0) && r.profile(8) && r.profile(0)->startingItems[slot]);
            assert(r.profile(8)->startingItems[slot]==r.profile(0)->startingItems[slot]);
        }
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
        if(r.advanced){
            assert(r.count==1 && r.entries[0].combatRules.size()==8);
            assert(ld32(bank+4*102)==object(0));
            std::puts("Verified advanced skill installation on disc memory.");
            return 0;
        }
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
        float shift=pack->travel.origin==3?12.f*pack->travel.aimRange:0.f;
        assert(std::abs(real(pos)-real(actor+16)-(shift+(n==0?22:n==1?-22:0)))<.001f);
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
