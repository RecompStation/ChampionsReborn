"""Round-trip mixed region snapshots using the actual game codec and disposable RAM."""
from pathlib import Path
import runpy
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def check():
    repair = runpy.run_path(str(ENGINE / "scripts/rta_simulation.py"))["pickup_returns"]
    for hook in ("itemPickup", "goldPickup"):
        offline = "else ps2::room::contentPickup(c);" if hook == "goldPickup" else ""
        fixed = repair(f"if(ps2::room::inDiscLoop())ps2::room::{hook}(c);" + offline)
        assert f"if(ps2::room::{hook}(c))" in fixed and "c.pc=c.r[31].w[0];return;" in fixed
        assert fixed.endswith("}}" + offline) and repair(fixed) == fixed
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
    harness = (ENGINE / "tests/rta_five_combat.cpp").read_text(encoding="utf-8")

    def section(start, end):
        i = source.index(start)
        return source[i:source.index(end, i)]

    cpp = '#include "ps2/rta_items.hpp"\n' + harness[:harness.index("namespace discAddr {")]
    cpp += FIXTURE + section("namespace discAddr {", "namespace nativeProbe {")
    cpp += "namespace nativeProbe {\n" + section("constexpr unsigned commandBytes=", "struct GateReplay") + "}\n"
    cpp += section("namespace nativeBattle {", "static unsigned target(unsigned enemy") + "}\n"
    cpp += section("static unsigned catalogLevel(", "// Shared full level image")
    cpp += section("static unsigned catalogName(", "static unsigned namedIndex(")
    cpp += section("static bool decodeItem(", "static void syncInline(")
    cpp += '#include "rta_authority_heroes.inc"\n#include "rta_authority_recovery.inc"\n'
    cpp += '#include "rta_authority_quests.inc"\n'
    cpp += "unsigned localSeat=0;\n" + section_from_transactions() + "}\n" + CASES
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as temp:
        directory = Path(temp)
        src, exe = directory / "heroes.cpp", directory / "heroes.exe"
        src.write_text(cpp, encoding="utf-8")
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", "-Iruntime/src", src, "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True)


def section_from_transactions():
    text = (ENGINE / "runtime/src/rta_authority_transactions.inc").read_text()
    return text[:text.index("// Large simultaneous")] + text[text.index("static bool confirmRoute()"):text.index("static bool commit()")]


FIXTURE = r"""
bool pal=false;
bool loadingArea=false;
unsigned destinationAddress=0;
unsigned seats=4;
struct {
    unsigned tick=1;
    unsigned speaker=8,closingSeats=0;
    bool running=true,presenting=false,reset=false;
    struct {unsigned unconfirmed=0,pending=0;} recovery;
} loop;
bool probeRoute=false;
bool authorityFaultTest(){return probeRoute;}
struct { bool recovering=false; void setRecovering(bool value){recovering=value;} } saveAccess;
unsigned areaKey=1,authoritySerial=1;
namespace worldAuthority {
    bool unresolved=false;
    unsigned refreshes=0;
    void refresh(){++refreshes;}
}
unsigned regional(unsigned us,unsigned eu){return pal?eu:us;}
unsigned activeSeats(){return (1u<<seats)-1;}
bool inDiscLoop(){return loop.running;}
unsigned catalogWord(unsigned id,bool restore){
    assert(restore && id<607);
    return regional(0x3f7650,0x3f8f50)+64*id;
}
items::Collection& itemCollection(){static items::Collection items;return items;}
"""

CASES = r"""
using namespace authorityHeroes;
static void set(Byte* p,unsigned v){std::memcpy(p,&v,4);}
static void setup(unsigned n,bool eu){
    pal=eu;
    seats=std::min(4u,n);
    five::active=n>4;
    five::capacity=n;
    nativeProbe::extras={};
    st32(regional(0x3e9ce0,0x3eb5e0),0x100000);
    for(unsigned i=0;i<n;++i){
        unsigned a=(eu?0x940000:0x740000)+0x1000*i;
        if(i>=4){
            auto& x=nativeProbe::extras[i-4];
            x.actor=a;x.enabled=true;x.index=i;x.reviveDelay=99;
        }else st16(timer(i),99);
        auto p=hero(i);
        std::memset(p,0,0x4c30);
        p[0]='A'+i;
        set(p+0x43d8,a);
        st32(a+968,std::min(i,3u));
        st32(a+12,0x400000|(i==n-1?8:0));
        st16(a+56,250+i);
        st32(a+200,std::bit_cast<unsigned>(4.f));
        st32(a+732,0x40);st16(a+736,312);
        st32(a+16,std::bit_cast<unsigned>(1.f+i));
        st32(a+20,std::bit_cast<unsigned>(30.f+i));
        st32(a+24,std::bit_cast<unsigned>(60.f+i));
        set(p+0xac,std::bit_cast<unsigned>(i==n-1?0.f:30.f));
        set(p+0xb0,std::bit_cast<unsigned>(70.f));
        set(p+0xc0,std::bit_cast<unsigned>(10.f));
        set(p+0xc4,std::bit_cast<unsigned>(20.f));
        set(p+92,800+i);p[88]=p[89]=3;set(p+228,700+i);
        for(unsigned b=0;b<3;++b){
            auto bag=p+0x130+bagSize*b;
            set(bag+0x1200,2);
            for(unsigned j=0;j<2;++j){
                unsigned def=j?regional(0x3f7650,0x3f8f50)-(836-b)*64:catalogWord(1+2*b,true);
                st32(def,0x600000);st8(0x600000,'x');st8(0x600001,0);
                st8(def+29,b);st16(def+52,0);
                Byte* entry=bag+j*itemSize;
                set(entry,def);entry[4]=1;entry[34]=j;
                entry[6]=eu?5:3; // unrelated allocator residue
                for(unsigned k=36;k<68;k+=8){entry[k]=entry[k+1]=255;entry[k+2]=eu?1:0;}
            }
            set(p+0x43f0+4*b,row(i)+0x130+bagSize*b);
        }
    }
}
static void displayAndSpawn(unsigned n,bool eu){
    setup(n,eu);
    five::party={};five::presentation={};
    five::Snapshot pos{};
    if(n<5){
        presentParty();
        assert(!five::presentation[0].valid());
        return;
    }
    auto fourth=actor(3);
    assert(spawnAnchor(fourth,pos) && pos.x==4 && pos.y==33 && pos.z==63 && pos.heading==253);
    assert(!spawnAnchor(actor(2),pos));
    st32(fourth+16,0x7fc00000);
    assert(!spawnAnchor(fourth,pos));
    st32(fourth+16,std::bit_cast<unsigned>(4.f));
    five::party[3].maxHp=100;five::party[3].x=135;
    assert(spawnAnchor(fourth,pos) && pos.x==135);
    presentParty();
    for(unsigned i=0;i<n;++i){
        const auto& s=five::displaySnapshot(i);
        assert(s.valid() && s.action==3 && s.mana==10 && s.maxMana==20 && s.maxHp==70);
        assert(s.hp==(i==n-1?0.f:30.f) && s.x==1.f+i);
    }
    assert(five::party[3].x==135 && !five::party[n-1].valid());
    // Preserve each owner's previous health if their row is borrowed.
    nativeProbe::extra.localView=true;
    set(hero(3)+0xac,std::bit_cast<unsigned>(1.f));
    presentParty();
    assert(five::displaySnapshot(3).hp==30);
    nativeProbe::extra.localView=false;
    set(hero(n-1)+0xac,std::bit_cast<unsigned>(-2.f));
    set(hero(n-1)+0xc0,std::bit_cast<unsigned>(24.f));
    presentParty();
    assert(five::displaySnapshot(3).hp==1 && five::displaySnapshot(n-1).hp==0 &&
           five::displaySnapshot(n-1).mana==20);
    five::reset();
    assert(!five::displaySnapshot(3).valid());
}
static void quests(unsigned n,bool eu,unsigned d){
    namespace q=questDecision;
    setup(n,eu);
    st32(discAddr::difficulty(),d);
    const Byte vars[]={'a',0,0,'b','2',0,255,0};
    std::memcpy(q::story(),vars,sizeof vars);
    const unsigned first=0x4bbf+13*d;
    for(unsigned i=0;i<n;++i){
        auto* p=hero(i);
        for(unsigned j=0;j<13;++j)p[first+j]=(i+j)&3;
        p[0x4c1a]=1u<<d;
    }
    Byte packet[16384];
    const unsigned size=q::capture(packet,sizeof packet);
    assert(size==sizeof(q::Snapshot)+sizeof vars && !q::capture(packet,size-1));
    setup(n,!eu);
    st32(discAddr::difficulty(),0);
    std::memset(q::story(),'x',100);
    assert(q::apply(packet,size,false) && !q::apply(packet,size,true));
    st32(discAddr::difficulty(),d);
    assert(!q::apply(packet,size-1,false));
    packet[size-1]=1;
    assert(!q::apply(packet,size,true));
    packet[size-1]=0;
    packet[sizeof(q::Snapshot)-1]^=128;
    assert(!q::apply(packet,size,false));
    packet[sizeof(q::Snapshot)-1]^=128;
    hero(n-1)[0]++;
    assert(q::apply(packet,size,false) && !q::apply(packet,size,true));
    assert(q::story()[0]=='x' && !hero(0)[first+1]);
    hero(n-1)[0]--;
    for(unsigned i=0;i<n;++i)std::memset(hero(i)+0x4bcc,0xf0,0x4c1c-0x4bcc);
    assert(q::apply(packet,size,true));
    assert(q::needsRefresh() && q::apply(packet,size,true) && !q::needsRefresh());
    auto* h=hero(n-1);
    auto owner=read(h+0x43d8);
    set(h+0x43d8,0);
    h[first]^=3;
    const unsigned old=h[first];
    assert(q::apply(packet,size,true) && q::pending() && h[first]==old);
    set(h+0x43d8,owner);
    assert(q::apply(packet,size,true) && !q::pending() && h[first]!=old);
    assert(!std::memcmp(q::story(),vars,sizeof vars) && !q::story()[sizeof vars]);
    for(unsigned i=0;i<n;++i){
        auto* p=hero(i);
        assert(p[0x4c1a]==(0xf0|(1u<<d)) && p[0x4c1b]==0xf0);
        for(unsigned j=0;j<13;++j)assert(p[first+j]==(0xf0|((i+j)&3)));
        assert(p[0x4bbf+13*(1+d%3)]==0xf0);
    }
}
static void routes(unsigned n,bool eu,bool guestEU,const char* level){
    namespace q=questDecision;
    q::reset();
    auto prepare=[&](bool region){
        setup(n,region);
        destinationAddress=regional(0x41b6d0,0x41cfd0);
        std::strcpy((char*)g_ram+discAddr::levels(),level);
        std::strcpy((char*)g_ram+discAddr::levels()+16,"hub");
        std::strcpy((char*)g_ram+discAddr::levels()+24,"intro");
        return (char*)g_ram+destinationAddress;
    };
    auto host=prepare(eu);
    std::strcpy(host,level);
    loop.speaker=n-1;
    loop.closingSeats=(1u<<n)-1;
    unsigned speaker,closing;
    Byte name[9],clear;
    q::captureRoute(speaker,closing,name,clear);assert(!clear);
    auto guest=prepare(guestEU);
    std::strcpy(guest,"hub");
    loop.speaker=8;loop.closingSeats=0;
    assert(!q::applyRoute(n==8?9:n,closing,name,clear) && !q::applyRoute(speaker,1u<<n,name,clear));
    Byte bad[9]={'a','/','b'};
    assert(!q::applyRoute(speaker,closing,bad,clear) && loop.speaker==8 && !std::strcmp(guest,"hub"));
    assert(!q::applyRoute(speaker,closing,name,1));
    assert(q::applyRoute(speaker,closing,name,clear) && q::needsRefresh());
    assert(loop.speaker==n-1 && loop.closingSeats==(1u<<n)-1 && !std::strcmp(guest,level));
    q::reset();
    assert(q::applyRoute(speaker,closing,name,clear) && !q::needsRefresh());
    // A local presentation callback selected a different destination and
    // cleared the speaker after P1's confirmed transaction. Repair both.
    namespace tx=transaction;
    tx::result={};
    tx::result.tick=loop.tick;tx::result.area=areaKey;
    tx::result.speaker=speaker;tx::result.closing=closing;
    std::memcpy(tx::result.destination,name,sizeof name);
    loop.presenting=true;localSeat=1;
    loop.speaker=8;loop.closingSeats=0;
    std::strcpy(guest,"hub");
    ++areaKey;
    assert(tx::confirmRoute() && loop.speaker==8 && !std::strcmp(guest,"hub"));
    --areaKey;
    saveAccess.recovering=false;
    assert(tx::confirmRoute() && saveAccess.recovering && loop.speaker==speaker &&
           loop.closingSeats==closing && !std::strcmp(guest,level));
    probeRoute=true;
    auto previous=loop.tick;loop.tick=tx::result.tick=620;
    assert(tx::confirmRoute() && !std::strcmp(guest,level));
    std::memset(tx::result.destination,0,sizeof name);
    tx::result.routeClear=1;
    assert(tx::confirmRoute() && !*guest);
    probeRoute=false;loop.tick=previous;loop.presenting=false;localSeat=0;
    std::strcpy(guest,level);
    Byte empty[9]{};
    assert(q::applyRoute(8,0,empty,0) && *guest);
    loadingArea=true;assert(q::applyRoute(8,0,empty,1) && *guest);
    loadingArea=false;assert(q::applyRoute(8,0,empty,1) && !*guest && !loop.closingSeats);
    q::captureRoute(speaker,closing,empty,clear);assert(clear);
    std::strcpy(guest,"intro");
    assert(q::applyRoute(speaker,closing,name,0) && !std::strcmp(guest,"intro"));
    q::captureRoute(speaker,closing,name,clear);assert(!*name && !clear);
    *guest=0;
    destinationAddress=0;
}
static void purchase(unsigned n,bool eu){
    namespace tx=transaction;
    setup(n,eu);
    localSeat=0;
    tx::beforeActions();
    assert(!tx::collectBags(tx::data));
    for(unsigned i=0;i<n;i++){
        Byte* p=hero(i);
        set(p+228,100+i);
        for(unsigned b=0;b<groups;b++){
            auto bag=p+0x130+bagSize*b;
            set(bag+0x1200,1);
            bag[4]=3+b;
            set(p+0x43f0+4*b,0);
        }
    }
    tx::result.inventory=tx::collectBags(tx::data);
    assert(tx::result.inventory==n*(sizeof(tx::BagResult)+3*itemSize));
    setup(n,!eu);
    unsigned len=tx::result.inventory;
    tx::result.inventory--;
    assert(!tx::bags(false) && read(hero(0)+228)==700);
    tx::result.inventory=len;
    assert(tx::bags(false) && tx::bags(true) && tx::bags(true));
    for(unsigned i=0;i<n;++i){
        Byte* p=hero(i);
        assert(read(p+228)==100+i);
        for(unsigned b=0;b<groups;b++){
            auto bag=p+0x130+bagSize*b;
            assert(!read(p+0x43f0+4*b) && bag[4]==3+b && read(bag+0x1200)==1);
            assert(read(bag)==catalogWord(1+2*b,true));
        }
    }
}
static void pickupRecovery(unsigned n,bool eu,bool guestEU){
    namespace tx=transaction;
    const unsigned seat=n-1;
    setup(n,eu);
    localSeat=0;
    tx::result={};
    tx::beforeActions();
    tx::resetPickups();
    tx::live=true;
    if(seat>=4)nativeProbe::extras[seat-4].stepping=true;
    assert(tx::pickup(1,std::min(3u,seat),44));
    if(seat>=4)nativeProbe::extras[seat-4].stepping=false;
    assert(tx::pickup(2,seat,7) && tx::pickup(2,seat,7));
    assert(tx::validPickups() && tx::attempts[0].seat==seat);
    set(hero(seat)+228,714+seat);
    set(hero(seat)+0x43f0,row(seat)+0x130+itemSize);
    tx::result.inventory=tx::collectBags(tx::data);
    assert(tx::result.inventory==sizeof(tx::BagResult)+2*itemSize);
    Byte snapshot[fullBytes];
    assert(capture(snapshot,true,seat*groups+1));
    setup(n,guestEU);
    localSeat=seat;
    tx::attempts[0].seat=n;
    assert(!tx::validPickups());
    tx::attempts[0]={3,seat,44};
    assert(!tx::validPickups());
    tx::attempts[0]={1,seat,44};
    assert(tx::pickup(2,seat,7) && !tx::pickup(1,0,44) && tx::pickup(1,seat,44));
    assert(!tx::pickup(1,seat,44) && tx::pickup(2,seat,7) && !tx::pickup(2,seat,7));
    assert(tx::cursor==3 && tx::needsRefresh());
    tx::resetPickups();
    assert(!tx::needsRefresh());
    tx::finishPickups(); // missed every overlap
    assert(tx::needsRefresh());
    auto p=hero(seat);
    ++p[0];
    assert(!tx::bags(false,true) && read(p+228)==700+seat);
    --p[0];
    const auto address=read(p+0x43d8);
    if(seat>=4)nativeProbe::extras[seat-4].gateBorrowed=true;
    else set(p+0x43d8,0);
    assert(tx::bags(false,true) && tx::bags(true) && tx::needsRefresh());
    assert(pendingMask==(1u<<seat) && pendingBags==(1u<<(seat*groups)) && read(p+228)==700+seat);
    if(seat>=4)nativeProbe::extras[seat-4].gateBorrowed=false;
    else set(p+0x43d8,address);
    pendingMask=pendingBags=0;
    tx::resetPickups();
    p[0x130+4]=8; // new worn reference needs the host's full bag
    p[0x130+bagSize+4]=8; // same count, wrong item in unchanged bag
    assert(tx::bags(false,true) && tx::bags(true) && tx::bags(true));
    assert(read(p+228)==714+seat && read(p+0x43f0)==row(seat)+0x130+itemSize && p[0x130+4]==1);
    assert(!read(p+0x43f4) && tx::needsRefresh() && pendingBags==(1u<<(seat*groups+1)));
    unsigned corrected=0;
    set(p+0x43f4,123);
    set(p+0x130+bagSize+0x1200,slots+1);
    assert(reconcile(snapshot,true,corrected,true,seat*groups+1) && corrected==1);
    assert(read(p+0x43f4)==row(seat)+0x130+bagSize && !pendingMask && !pendingBags);
    assert(reconcile(snapshot,true,corrected,true,seat*groups+1) && corrected==1);
    tx::live=false;
    localSeat=0;
}
static void exercise(unsigned n,unsigned victim,unsigned group,bool eu){
    loop.tick=(3*n+n*group+victim)*60;
    setup(n,eu);
    Byte wire[fullBytes],mirror[fullBytes];
    assert(capture(wire,true));
    State snapshot;
    std::memcpy(&snapshot,wire,bytes);
    assert(snapshot.detail==victim*3+group);
    assert(snapshot.heroes[victim].flags&gear);
    setup(n,!eu);
    assert(capture(mirror,true) && !std::memcmp(wire,mirror,fullBytes));
    auto a=actor(victim);
    auto p=hero(victim);
    unsigned count=0;
    st32(a+16,0);st16(a+56,0);st32(a+12,ld32(a+12)^8);
    st32(a+200,0);st32(a+732,1);st16(a+736,0);
    if(victim>=4)nativeProbe::extras[victim-4].reviveDelay=1;
    else st16(timer(victim),1);
    set(p+228,0);set(p+92,0);p[88]=1;
    set(p+0xac,std::bit_cast<unsigned>(42.f));set(p+0xc0,0);
    auto bag=p+0x130+group*bagSize;
    set(bag+0x1200,1);
    bag[4]=15;
    set(p+0x43f0+4*group,0);
    // Reject invalid movement, identity, gear, tick and descriptor before mutating.
    auto invalid=snapshot;
    invalid.heroes[n-1].xyz[2]=std::bit_cast<float>(0x7fc00000u);
    std::memcpy(mirror,&invalid,bytes);
    assert(!reconcile(mirror,true,count,true) && !read(p+228));
    invalid=snapshot;invalid.heroes[n-1].identity^=1;
    std::memcpy(mirror,&invalid,bytes);
    assert(!reconcile(mirror,true,count,true) && !read(p+228));
    invalid=snapshot;invalid.heroes[n-1].worn[0]=192;
    std::memcpy(mirror,&invalid,bytes);
    assert(!reconcile(mirror,true,count,true) && !read(p+228));
    ++loop.tick;
    assert(!reconcile(wire,true,count,true) && !read(p+228));
    --loop.tick;
    std::memcpy(mirror,wire,fullBytes);
    set(mirror+bytes,0xffffffff);
    invalid=snapshot;
    invalid.heroes[victim].bagHash[group]=mix(2166136261u,mirror+bytes,itemSize*2);
    std::memcpy(mirror,&invalid,bytes);
    assert(!reconcile(mirror,true,count,true) && !read(p+228));
    assert(reconcile(wire,false,count,true) && !count && !read(p+228));
    // Regular frames repair combat independently and defer the unknown item.
    invalid=snapshot;invalid.detail=noBag;
    std::memcpy(mirror,&invalid,bytes);
    assert(reconcile(mirror,true,count) && count==1 && pendingMask==(1u<<victim));
    assert(pendingBags==(1u<<(victim*3+group)));
    assert(read(p+228)==700+victim && read(p+92)==800+victim && bag[4]==15);
    assert(reconcile(wire,true,count,true) && count==2 && !pendingMask);
    assert(ld32(a+12)&0x400000);
    assert(read(bag)==catalogWord(1+2*group,true));
    assert(read(bag+itemSize)==regional(0x3f7650,0x3f8f50)-(836-group)*64);
    assert(read(p+0x43f0+4*group)==row(victim)+0x130+group*bagSize);
    assert(capture(mirror,true) && !std::memcmp(wire,mirror,fullBytes));
    assert(reconcile(wire,true,count,true) && count==2);
    if(n>4){
        auto& x=nativeProbe::extras[n-5];
        x.gateBorrowed=true;
        assert(capture(mirror,true));
        State borrowed;
        std::memcpy(&borrowed,mirror,bytes);
        assert(!borrowed.heroes[3].flags && !borrowed.heroes[n-1].flags);
        assert(reconcile(wire,true,count,true) && count==2);
        assert(pendingMask==(8u|(1u<<(n-1))));
        x.gateBorrowed=false;
        assert(reconcile(mirror,true,count,true) && count==2);
        assert(pendingMask==(8u|(1u<<(n-1))));
    }
    set(p+0x43d8,0);
    assert(reconcile(wire,true,count,true) && count==2 && pendingMask==(1u<<victim));
}
static void requestedRecovery(){
    namespace recovery=authorityRecovery;
    Byte wire[fullBytes],all[fullBytes];
    loop.tick=17;
    setup(8,false);
    assert(capture(wire));
    assert(!capture(all,true,24));
    assert(capture(all,true,23));
    setup(8,true);
    auto bag=hero(7)+0x130+2*bagSize;
    bag[4]=19;
    unsigned changes=0;
    assert(reconcile(wire,true,changes) && pendingBags==(1u<<23));
    loop.recovery.pending=pendingMask;
    worldAuthority::unresolved=true;
    Byte request[12];
    assert(recovery::request(request)==12 && read(request)==0x32515243);
    assert(read(request+4)==6 && read(request+8)==(1u<<23));
    assert(recovery::request(request)==1);
    recovery::receive(6,1u<<23);
    recovery::receive(2,1u<<20);
    unsigned detail=noBag;
    assert(recovery::publish(8,detail)==6 && detail==20 && worldAuthority::refreshes==1);
    assert(recovery::waiting(2));
    assert(recovery::publish(8,detail)==2 && detail==23);
    assert(!reconcile(all,true,changes,true,20));
    assert(reconcile(all,true,changes,true,23) && bag[4]==1 && !pendingMask && !pendingBags);
    assert(!recovery::waiting(4));
    recovery::receive(4,1);
    ++areaKey;
    assert(!recovery::publish(8,detail));
    loop.recovery={};
    worldAuthority::unresolved=false;
    for(unsigned n=2;n<=8;++n){
        recovery::reset();
        loop.tick=0;
        recovery::corrected(recovery::world);
        assert(recovery::request(request)==12 && read(request+4)==4);
        assert(recovery::request(request)==1); // even on tick zero
        recovery::corrected(recovery::heroes);
        assert(recovery::request(request)==12 && read(request+4)==6);
        assert(recovery::waiting(2));
        loop.tick=11;
        assert(recovery::request(request)==1);
        loop.tick=12;
        assert(recovery::request(request)==12 && read(request+4)==4);
        assert(recovery::waiting(4));
        ++loop.tick;assert(recovery::waiting(0,true));
        ++loop.tick;assert(recovery::waiting(0));
        ++loop.tick;assert(recovery::waiting(0));
        ++loop.tick;assert(!recovery::waiting(0));
        recovery::receive(2,0xffffff);
        for(unsigned j=0;j<n*3;++j)
            assert(recovery::publish(n,detail)==2 && detail==j);
        assert(!recovery::publish(n,detail));
        recovery::receive(2,0xffffff);
        for(unsigned j=0;j<n*3;++j){
            recovery::receive(2,1);
            assert(recovery::publish(n,detail)==2 && detail==j);
        }
        assert(recovery::publish(n,detail)==2 && !detail);
        recovery::reset();
        loop.recovery.unconfirmed=1u<<(n-1);
        for(unsigned j=0;j<n*3;++j){
            ++loop.tick;
            assert((recovery::publish(n,detail)&recovery::heroes) && detail==j);
        }
        loop.recovery.unconfirmed=0;
        assert(!recovery::publish(n,detail));
    }
}
}
int main(){
    using namespace ps2::room;
    requestedRecovery();
    for(unsigned n=2;n<=8;n++)for(bool eu:{false,true})displayAndSpawn(n,eu);
    for(unsigned n=2;n<=8;n++)for(bool eu:{false,true})for(bool guest:{false,true})
        for(auto level:{"blood1","kelethin"})routes(n,eu,guest,level);
    for(unsigned n=2;n<=8;n++)for(bool eu:{false,true})
        for(unsigned d=1;d<=3;d++)quests(n,eu,d);
    std::puts("42 US/EU campaign progress round trips and malformed quest checks passed");
    for(unsigned n=2;n<=8;n++)for(bool eu:{false,true})purchase(n,eu);
    for(unsigned n=2;n<=8;n++)for(bool eu:{false,true})for(bool guest:{false,true})pickupRecovery(n,eu,guest);
    std::puts("28 US/EU pickup, gold, equipment and bag recovery checks passed");
    unsigned runs=0;
    for(unsigned n=2;n<=8;n++)for(unsigned i=0;i<n;i++)
        for(unsigned b=0;b<3;b++)for(bool eu:{false,true}){exercise(n,i,b,eu);++runs;}
    std::printf("%u US/EU host hero corrections, 2-8 seats, invalid packet and idempotence checks passed\n",runs);
}
"""


if __name__ == "__main__":
    check()
