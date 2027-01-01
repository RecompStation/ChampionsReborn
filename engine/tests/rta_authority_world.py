"""Exercise the room world codec in isolated EE RAM with different regional layouts."""
from pathlib import Path
import runpy
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def main():
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
    harness = (ENGINE / "tests/rta_room_fixture.inc").read_text(encoding="utf-8")

    def section(start, end):
        pos = source.index(start)
        return source[pos:source.index(end, pos)]

    cpp = '#include "ps2/generated.hpp"\n' + harness
    cpp += STUBS
    cpp += section("static void writeItemFields(", "// Use the same initialized fields")
    cpp += section("static bool dropPosition(", "static unsigned namedIndex(")
    cpp += section("static unsigned hashItem(", "// Placed items can sleep")
    cpp += section("static bool encodeItem(", "static void syncInline(")
    cpp += "namespace battle {\n" + section("static bool validPosition(", "static void clear(){")
    cpp += section("static float distance2(", "static bool same(") + "}\n"
    cpp += "namespace projection {\n" + section("namespace projection {\nstruct Enemy {", "struct Extension {").split("{", 1)[1]
    cpp += section("static bool sample(unsigned obj,Enemy& out)", "\n}") + "\n}\n}\n"
    cpp += '#include "rta_authority_world.inc"\n#include "rta_authority_decisions_world.inc"\n'
    cpp += "namespace nativeProbe {\n" + section("template<unsigned N> struct Preserve", "bool live=false, gameplay") + "}\n"
    cpp += DROP_STUB + '#include "rta_authority_drops.inc"\n}\n' + TEST
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as folder:
        base = Path(folder)
        unit, exe = base / "world.cpp", base / "world.exe"
        unit.write_text(cpp, encoding="utf-8")
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", "-Iruntime/src", unit, "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True)
        install = runpy.run_path(str(ENGINE / "scripts/rta_simulation.py"))["authority_pickups"]
        for suffix, labels in (("0015", ("1544F4", "155FAC")), ("00B1", ("3C47C8", "3C48B8"))):
            (base / f"unit_{suffix}.cpp").write_text("".join(f"L_00{x}:\n" for x in labels))
        install(base)
        install(base)
        assert (base / "unit_0015.cpp").read_text().count("room::trackItem(") == 2
        assert (base / "unit_00B1.cpp").read_text().count("room::forgetItem(") == 2


DROP_STUB = r"""
constexpr unsigned authorityLimit=65536;
unsigned authoritySerial=0;
static bool callLauncher(unsigned,unsigned size,unsigned,unsigned char* out){
    std::memcpy(out+authorityLimit,&size,4);return true;
}
unsigned allocations=0,removed=0;
static void call(Cpu& c,unsigned pc,int){
    c.pc=0x100000;
    if(pc==regional(0x14fdb8,0x14fda8)){
        assert(c.r[4].w[0]==400);
        set32(c.r[2],0x800000+512*allocations++);
    }else if(pc==regional(0x1590ec,0x1590e0)){
        auto obj=c.r[4].w[0];
        st32(obj+72,regional(0x511c38,0x513e78));
        std::memcpy(g_ram+obj+16,g_ram+c.r[5].w[0],12);
        std::memcpy(g_ram+obj+328,g_ram+c.r[6].w[0],72);
    }else{
        assert(pc==0x155108 && c.r[5].w[0]==3);
        ++removed;
    }
}
"""
STUBS = r"""
bool pal=false,hostAuthority=true;
unsigned seats=4,areaKey=0x44444444;
unsigned regional(unsigned us,unsigned eu){return pal?eu:us;}
namespace discAddr {
unsigned party(){return regional(0x4d8af0,0x4da3f0);}
unsigned seed(){return regional(0x404464,0x405d64);}
}
struct {unsigned tick=1;bool reset=false,presenting=false,running=true;} loop;
namespace nativeProbe {
struct ExtraActor {
    bool enabled;
    unsigned actor;
    bool stepping,localView,gateBorrowed;
    unsigned char hero[0x4c30];
};
ExtraActor extras[4]{};
auto& extra=extras[0];
}
namespace nativeBattle {
unsigned target(unsigned,unsigned proposed){return proposed;}
bool owner(unsigned actor){
    for(auto& x:nativeProbe::extras)if(x.enabled && x.actor==actor)return true;
    return false;
}
}
namespace items {
constexpr unsigned extendedSignature=0;
struct Collection {
    static bool marked(const unsigned char*){return false;}
    bool empty(){return true;}
    bool identify(unsigned,const unsigned char*){return false;}
};
}
items::Collection collection;
auto& itemCollection(){return collection;}
unsigned catalogWord(unsigned word,bool restore){
    unsigned base=regional(0x3f7650,0x3f8f50);
    return restore?base+word*64:(word-base)/64;
}
"""

TEST = r"""
int main(){
    using namespace ps2;
    using namespace ps2::room;
    using namespace ps2::room::worldAuthority;
    using ps2::fifth::melee::put;
    using ps2::fifth::melee::value;
    unsigned char buffer[32768];
    for(unsigned players=2;players<=8;++players)for(bool eu:{false,true})for(bool con:{false,true}){
        areaKey=con?0x123:0x107;
        seats=players>4?4:players;
        five::capacity=players;
        loop.tick=20;
        auto stage=[&](bool european,unsigned obj,unsigned drop,unsigned link,unsigned hero){
            pal=european;
            reset();
            for(unsigned i=0;i<4;++i){
                st32(discAddr::party()+i*0x4c30+0x43d8,i==players-1?hero:0);
                nativeProbe::extras[i]={i+4<players,i+4==players-1?hero:0};
            }
            st32(hero+12,32);
            st32(obj+12,32);
            st32(obj+72,regional(0x500100,0x502340));
            st8(obj+560,8);
            st8(obj+784,15);
            st16(obj+56,120);
            st32(obj+564,link);
            st32(link+12,hero);
            put(obj+16,85);put(obj+552,12);put(obj+556,50);put(obj+200,4);put(obj+948,650);
            observeEnemy(obj);
            unsigned base=regional(0x3f7650,0x3f8f50);
            st32(base,0x561000);
            st8(0x561000,'x');
            st32(regional(0x3e9ce0,0x3eb5e0),1);
            st32(drop+72,regional(0x511ba8,0x513de8));
            st32(drop+328,base);
            st16(drop+332,3);
            put(drop+16,40);
            observeLoot(drop);
        };
        constexpr unsigned obj=0x700000,drop=0x702000,link=0x703000,hero=0x704000;
        stage(eu,0x600000,0x602000,0x603000,0x604000);
        assert(!capture(buffer,1));
        unsigned n=capture(buffer,sizeof buffer);
        assert(n==sizeof(Header)+sizeof(Enemy)+sizeof(Drop));
        unsigned char periodic[2048]{};
        ++loop.tick;
        assert(capture(periodic,sizeof periodic)==sizeof(Header));
        refresh();
        assert(capture(periodic,sizeof periodic)==n);
        actors[8].sent=drops[0].sent=20;
        loop.tick=50;
        observeEnemy(0x600000);
        assert(capture(periodic,sizeof periodic)==sizeof(Header)+sizeof(Enemy));
        loop.tick=80;
        observeEnemy(0x600000);
        assert(capture(periodic,sizeof periodic)==n);
        loop.tick=20;
        stage(!eu,obj,drop,link,hero);
        if(players>4){
            // Both target encoding and rebinding must survive a borrowed fourth row.
            constexpr unsigned fourth=0x705000;
            unsigned slot=discAddr::party()+3*0x4c30+0x43d8;
            auto& borrower=nativeProbe::extras[players-5];
            std::memcpy(borrower.hero+0x43d8,&fourth,4);
            st32(slot,hero);
            for(auto flag:{&borrower.stepping,&borrower.localView,&borrower.gateBorrowed}){
                *flag=true;
                assert(targetSeat(link)==players-1 && player(players-1)==hero);
                st32(link+12,fourth);
                assert(targetSeat(link)==3 && player(3)==fourth);
                st32(link+12,hero);
                *flag=false;
            }
            if(players>5){
                auto& stepping=nativeProbe::extras[0];
                stepping.actor=0x706000;
                stepping.stepping=borrower.gateBorrowed=true;
                std::memcpy(stepping.hero+0x43d8,&hero,4);
                st32(slot,stepping.actor);
                assert(player(3)==fourth && targetSeat(link)==players-1);
                stepping.stepping=borrower.gateBorrowed=false;
                stepping.actor=0;
            }
            st32(slot,0);
            assert(!player(3));
        }
        unsigned corrections=0;
        assert(reconcile(buffer,n,true,corrections) && !corrections);
        const auto previousGround=groundSet();
        ++drops[0].serial;
        assert(groundSet()==previousGround);
        put(drop+16,70);
        assert(reconcile(buffer,n,true,corrections) && unresolved && !corrections);
        assert(value(drop+16)==70);
        --drops[0].serial;
        put(obj+16,900);put(drop+16,1100);
        assert(reconcile(buffer,n,true,corrections) && unresolved && !corrections);
        assert(value(obj+16)==900 && value(drop+16)==1100);
        put(obj+16,85);put(drop+16,40);
        assert(reconcile(buffer,n,true,corrections) && !unresolved && !corrections);
        assert(!injectDrift(buffer,n-1) && value(obj+16)==85);
        assert(injectDrift(buffer,n) && value(obj+16)==84);
        assert(reconcile(buffer,n,true,corrections) && corrections==1 && value(obj+16)==85);
        corrections=0;
        put(obj+16,70);put(obj+552,30);put(obj+200,8);st16(obj+56,240);
        st32(obj+564,0);st16(drop+332,1);put(drop+16,67);
        assert(reconcile(buffer,n,false,corrections) && !corrections && value(obj+552)==30);
        assert(!reconcile(buffer,n-1,true,corrections));
        Header duplicate{};
        std::memcpy(&duplicate,buffer,sizeof duplicate);
        duplicate.items=0;
        duplicate.enemies=2;
        unsigned char invalid[sizeof(Header)+2*sizeof(Enemy)];
        std::memcpy(invalid,&duplicate,sizeof duplicate);
        for(unsigned i=0;i<2;++i)
            std::memcpy(invalid+sizeof(Header)+i*sizeof(Enemy),buffer+sizeof(Header),sizeof(Enemy));
        assert(!reconcile(invalid,sizeof invalid,true,corrections));
        auto nan=0x7fc00000u;
        auto first=buffer+sizeof(Header)+offsetof(Enemy,position);
        unsigned validPosition;
        std::memcpy(&validPosition,first,4);
        std::memcpy(first,&nan,4);
        assert(!reconcile(buffer,n,true,corrections) && !corrections);
        std::memcpy(first,&validPosition,4);
        auto previous=buffer[n-72];
        buffer[n-72]=250;
        assert(!reconcile(buffer,n,true,corrections) && !corrections && value(obj+552)==30);
        buffer[n-72]=previous;
        ++loop.tick;assert(!reconcile(buffer,n,true,corrections));--loop.tick;
        ++areaKey;assert(!reconcile(buffer,n,true,corrections));--areaKey;
        assert(reconcile(buffer,n,true,corrections) && corrections==2);
        assert(value(obj+16)==85 && value(obj+552)==12 && value(obj+200)==4 && ld16(obj+56)==120);
        assert(ld32(obj+564)==0 && ld16(drop+332)==3 && value(drop+16)==40);
        assert(ld32(drop+328)==regional(0x3f7650,0x3f8f50));
        Cpu cpu{};
        set32(cpu.r[18],obj);
        assert(target(cpu) && cpu.r[19].w[0]==hero && !target(cpu));
        st32(obj+564,link);
        unsigned repaired=0;
        // Same pre-hit total (16), different lethal predictions. Both
        // directions are repairable until the native reaction executes.
        put(obj+552,-4);put(obj+200,20);
        assert(reconcile(buffer,n,true,repaired) && !unresolved && repaired==1);
        assert(value(obj+552)==12 && value(obj+200)==4);
        unsigned char lethal[sizeof buffer];
        std::memcpy(lethal,buffer,n);
        Header h{};
        std::memcpy(&h,lethal,sizeof h);
        h.living=2166136261u;
        std::memcpy(lethal,&h,sizeof h);
        Enemy hit{};
        std::memcpy(&hit,lethal+sizeof h,sizeof hit);
        hit.hp=-4;hit.damage=20;
        std::memcpy(lethal+sizeof h,&hit,sizeof hit);
        assert(reconcile(lethal,n,true,repaired) && !unresolved && repaired==2);
        assert(value(obj+552)==-4 && value(obj+200)==20);
        assert(reconcile(lethal,n,true,repaired) && repaired==2);
        st32(obj+12,40);
        assert(reconcile(buffer,n,true,repaired) && unresolved && repaired==2);
        assert(value(obj+552)==-4 && value(obj+200)==20);
        st32(obj+12,32);put(obj+200,0);
        assert(reconcile(buffer,n,true,repaired) && unresolved && repaired==2);
        put(obj+552,12);put(obj+200,4);
        // Corruption on a guest while host drops are idle gates saving
        // until a full refresh arrives. Never swap a live model variant.
        std::memcpy(&h,buffer,sizeof h);
        h.enemies=h.items=0;
        st16(drop+332,1);
        assert(reconcile(reinterpret_cast<unsigned char*>(&h),sizeof h,true,repaired) && unresolved);
        assert(reconcile(buffer,n,true,repaired) && !unresolved && repaired==3);
        st8(drop+340,16);st8(drop+337,8);
        st32(regional(0x3e9ce0,0x3eb5e0)+16,1);
        assert(reconcile(buffer,n,true,repaired) && unresolved && repaired==3);
        assert(ld8(drop+340)==16 && ld8(drop+337)==8);
        st8(drop+340,0);st8(drop+337,0);
        put(obj+552,0);
        assert(reconcile(buffer,n,true,corrections) && unresolved && value(obj+552)==0);
        put(obj+552,12);
        assert(reconcile(buffer,n,true,corrections) && !unresolved);
        put(obj+552,0);
        put(obj+948,3);
        forgetLoot(drop);
        st16(drop+332,1);
        assert(reconcile(buffer,n,true,corrections) && corrections==2);
        assert(unresolved && value(obj+552)==0 && ld16(drop+332)==1);
        reset();
        assert(!unresolved && capture(buffer,sizeof buffer)==sizeof(Header));

        // A complete repair covers more than one delta, preserves identical
        // piles and never runs the inventory award on removal.
        namespace dr=dropRecovery;
        stage(eu,obj,drop,link,hero);
        forgetLoot(drop);
        for(unsigned i=0;i<40;++i){
            auto p=0x910000+i*512;
            std::memcpy(g_ram+p,g_ram+drop,400);
            st32(p+72,dr::placedTable());observeLoot(p);
        }
        assert(dr::exchange(true) && dr::page.count==40);
        assert(dr::validPage(16+40*sizeof(dr::Entry)));
        dr::page.rows[0].drop.serial=dr::page.rows[1].drop.serial;
        assert(!dr::validPage(16+40*sizeof(dr::Entry)));
        assert(dr::exchange(true));
        stage(!eu,obj,drop,link,hero);
        st32(ld32(drop+72)+12,0x155108);
        allocations=removed=corrections=0;
        assert(dr::restore(corrections) && allocations==40 && removed==1);
        assert(dr::restore(corrections) && corrections==41 && allocations==40 && removed==1);
        assert(ld32(drops[39].object+328)==regional(0x3f7650,0x3f8f50));
        reset();

        // Host actions must take effect before native constructors, the
        // AI transition validator and the intrusive reference binder run.
        namespace wd=worldDecision;
        auto play=[&](bool host){
            unsigned who=host?0x600000:obj,source=host?0x602000:drop;
            unsigned sp=host?0x660000:0x760000,arg=sp+120;
            Cpu c{};
            st32(discAddr::seed(),host?42:43);
            set32(c.r[29],sp);
            set32(c.r[16],host?321:12);
            put(sp,host?71:39);
            c.f[20]=std::bit_cast<unsigned>(host?120.f:80.f);
            wd::spawn(c);
            assert(c.r[16].w[0]==321 && value(sp)==71 && std::bit_cast<float>(c.f[20])==120.f);
            set32(c.r[4],who);set32(c.r[5],arg);
            st32(arg,host?18:5);
            wd::action(c);
            assert(ld32(arg)==18);
            set32(c.r[18],who);set32(c.r[19],host?0x604000:0);
            assert(wd::target(c) && c.r[19].w[0]==(host?0x604000:hero));
            if(!host)st32(discAddr::seed(),112);
            wd::roll(c);
            assert(ld32(discAddr::seed())==42);
            set32(c.r[10],1089);set32(c.r[11],source+328);
            set32(c.r[6],source+328);set32(c.r[17],source+328);set32(c.r[21],source);
            for(unsigned site=1;site<=4;++site){
                st16(source+332,host?site:77);
                wd::item(c,site);
                assert(ld16(source+332)==site && ld32(source+328)==regional(0x3f7650,0x3f8f50));
            }
        };
        stage(eu,0x600000,0x602000,0x603000,0x604000);
        assert(wd::begin(true));play(true);
        n=wd::capture(buffer,sizeof buffer);
        assert(n>4);
        stage(!eu,obj,drop,link,hero);
        assert(wd::begin(false) && !wd::receive(buffer,n-1));
        assert(wd::receive(buffer,n) && !wd::receive(buffer,n));
        play(false);
        assert(wd::finish() && !wd::needsRefresh());
        assert(wd::begin(false) && wd::receive(buffer,n));
        wd::roll(cpu);
        assert(!wd::finish());
        // Reordered constructors and actions preserve object identity,
        // same-key FIFO order and the most recent host roll seed.
        constexpr unsigned other=0x731000,arg=0x732000,sp=0x733000;
        st8(other+560,24);
        auto action=[&](unsigned actor,unsigned proposed,unsigned expected){
            set32(cpu.r[4],actor);set32(cpu.r[5],arg);st32(arg,proposed);
            wd::action(cpu);assert(ld32(arg)==expected);
        };
        auto spawn=[&](float x,unsigned proposed,unsigned expected){
            set32(cpu.r[29],sp);put(sp,x);cpu.f[20]=std::bit_cast<unsigned>(20.f);
            set32(cpu.r[16],proposed);wd::spawn(cpu);
            assert(cpu.r[16].w[0]==expected && value(sp)==x);
        };
        assert(wd::begin(true));
        st32(discAddr::seed(),19);
        spawn(3,10,10);spawn(4,20,20);
        action(obj,6,6);action(other,7,7);action(obj,8,8);
        set32(cpu.r[18],obj);set32(cpu.r[19],other);
        assert(wd::target(cpu));
        st32(discAddr::seed(),23);
        wd::roll(cpu);
        set32(cpu.r[6],drop+328);wd::item(cpu,2);
        n=wd::capture(buffer,sizeof buffer);
        assert(n && wd::begin(false) && wd::receive(buffer,n));
        wd::roll(cpu);
        spawn(4,15,20);spawn(3,0,10);
        action(other,11,7);action(obj,12,6);action(obj,20,8);
        assert(ld32(discAddr::seed())==23);
        set32(cpu.r[19],hero);assert(wd::target(cpu) && !cpu.r[19].w[0]);
        // Missing placed item and unmatched NPC should request a refresh.
        assert(wd::finish() && wd::needsRefresh());
        assert(wd::begin(false) && wd::receive(buffer,n));
        set32(cpu.r[19],other);assert(wd::target(cpu) && cpu.r[19].w[0]==other);
        assert(wd::target(cpu) && !cpu.r[19].w[0]);
        assert(wd::finish() && wd::needsRefresh());
        assert(wd::begin(true));set32(cpu.r[19],other);assert(wd::target(cpu));
        n=wd::capture(buffer,sizeof buffer);
        assert(n==4+2*sizeof(wd::Entry));
        buffer[n-1]^=1;
        assert(wd::begin(false) && !wd::receive(buffer,n));
        assert(wd::begin(true));
        loop.presenting=true;
        wd::roll(cpu);
        loop.presenting=false;
        assert(wd::capture(buffer,sizeof buffer)==4);
        if(players==8){
            static unsigned char burst[896*1024];
            assert(wd::begin(true));
            for(unsigned i=0;i<80000;++i){
                wd::Entry e{wd::Action,i%32,i%16,i};
                assert(wd::decide(e));
            }
            n=wd::capture(burst,sizeof burst);
            assert(n>4 && wd::begin(false) && !wd::receive(burst,n-1));
            assert(wd::begin(false) && wd::receive(burst,n));
            for(unsigned i=0;i<80000;++i){
                wd::Entry e{wd::Action,i%32};
                assert(wd::decide(e) && e.seed==i && e.value==i%16);
            }
            assert(wd::finish() && !wd::needsRefresh());
        }
    }
    std::puts("US/EU 2-8 world corrections, loot, AI targeting, fault rejection and stale lifetimes passed");
}
"""

if __name__ == "__main__":
    main()
