"""Validate actor lifetime messages and regional native dispatch in isolated RAM."""
from pathlib import Path
import subprocess
import tempfile
import runpy

ENGINE = Path(__file__).resolve().parents[1]
STUBS = runpy.run_path(str(ENGINE / "tests/rta_authority_world.py"))["STUBS"]


def main():
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text()
    harness = (ENGINE / "tests/rta_five_combat.cpp").read_text()

    def section(start, end):
        pos = source.index(start)
        return source[pos:source.index(end, pos)]

    cpp = '#include "ps2/generated.hpp"\n' + harness[:harness.index("namespace discAddr")]
    cpp += STUBS
    cpp += section("static void writeItemFields(", "// Use the same initialized fields")
    cpp += section("static bool dropPosition(", "static unsigned namedIndex(")
    cpp += section("static unsigned hashItem(", "// Placed items can sleep")
    cpp += section("static bool encodeItem(", "static void syncInline(")
    cpp += "namespace battle {\n" + section("static bool validPosition(", "static void clear(){")
    cpp += section("static float distance2(", "static bool same(") + "}\n"
    cpp += section("namespace projection {\nstruct Enemy {", "struct Extension {")
    cpp += section("static bool sample(unsigned obj,Enemy& out)", "static void observe(unsigned obj)") + "}\n"
    cpp += "namespace nativeProbe {\n" + section("template<unsigned N> struct Preserve", "bool live=false, gameplay") + "}\n"
    cpp += '#include "rta_authority_world.inc"\n' + TEST
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as folder:
        unit = Path(folder) / "life.cpp"
        exe = unit.with_suffix(".exe")
        unit.write_text(cpp)
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", "-Iruntime/src", unit, "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True)


TEST = r"""
bool loadingArea=false;
unsigned spawned=0,removed=0;
namespace lifecycle {void destroyed(unsigned);}
static void make(unsigned obj){
    using ps2::fifth::melee::put;
    st32(obj+12,32);
    auto table=regional(0x500100,0x502340);
    st32(obj+72,table);st32(table+12,0x117120);
    st8(obj+560,8);st8(obj+784,15);
    put(obj+16,85);put(obj+552,12);put(obj+556,50);put(obj+948,650);
}
static void call(Cpu& c,unsigned pc,int){
    c.pc=0x100000;
    if(pc==regional(0x14f6c8,0x14f6b8)){
        assert(c.r[4].w[0]==0x600000 && !c.r[7].w[0]);
        assert(ld8(regional(0x4f85c4,0x4f9ec4))==8);
        make(0x700000);
        set32(c.r[2],0x700000);
        ++spawned;
    }else{
        assert(pc==0x117120 && c.r[5].w[0]==3);
        lifecycle::destroyed(c.r[4].w[0]);
        ++removed;
    }
}
#include "rta_authority_lifecycle.inc"
}
int main(){
    using namespace ps2;
    using namespace ps2::room;
    namespace life=lifecycle;
    for(unsigned players=2;players<=8;++players)for(bool eu:{false,true})for(bool con:{false,true}){
        seats=players>4?4:players;
        five::capacity=players;nativeProbe::extra.enabled=players>4;
        loop.tick=22;areaKey=con?0x123:0x107;
        unsigned char born[16384],gone[16384];
        pal=eu;worldAuthority::reset();life::reset();
        make(0x660000);life::created(0x660000);worldAuthority::observeEnemy(0x660000);
        unsigned n=life::capture(born,sizeof born);
        assert(n==sizeof(life::Header)+sizeof(life::Lifetime));
        life::destroyed(0x660000);
        assert(life::capture(gone,sizeof gone)==n);
        pal=!eu;worldAuthority::reset();life::reset();
        st32(regional(0x5f76f4,0x5fa114),regional(0x159c94,0x159c88));
        unsigned counter=regional(0x4f85c4,0x4f9ec4);
        st8(counter,37);st32(discAddr::seed(),55);
        Cpu c{};
        std::memcpy(g_ram+0x600000,"Orc",4);
        set32(c.r[4],0x600000);set32(c.r[5],0x600080);set32(c.r[29],0x620000);
        loadingArea=true;
        life::beginFactory(c);make(0x670000);life::created(0x670000);
        set32(c.r[29],0x620000-96);set32(c.r[2],0x670000);
        life::endFactory(c);loadingArea=false;life::reset();
        unsigned changes=0;
        assert(!life::reconcile(born,n-1,true,changes));
        assert(life::reconcile(born,n,false,changes) && !changes);
        assert(life::reconcile(born,n,true,changes) && changes==1);
        assert(worldAuthority::actors[8].object==0x670000);
        assert(life::reconcile(born,n,true,changes) && changes==1);
        unsigned char newer[16384];
        std::memcpy(newer,born,n);
        life::Lifetime record;
        std::memcpy(&record,newer+sizeof(life::Header),sizeof record);
        ++record.generation;
        std::memcpy(newer+sizeof(life::Header),&record,sizeof record);
        assert(life::reconcile(newer,n,true,changes) && life::unresolved);
        assert(changes==1 && !life::bindings[8].gone);
        // A simultaneous world delta with the same marker must not
        // overwrite the old allocation while the generation is pending.
        assert(worldAuthority::blocked[8]);
        worldAuthority::Header h{areaKey,loop.tick,worldAuthority::livingSet(),0,1,0};
        unsigned char delta[sizeof h+sizeof record.state];
        auto shifted=record.state;
        shifted.hp=1;
        std::memcpy(delta,&h,sizeof h);
        std::memcpy(delta+sizeof h,&shifted,sizeof shifted);
        assert(worldAuthority::reconcile(delta,sizeof delta,true,changes));
        assert(changes==1 && std::bit_cast<float>(ld32(0x670000+552))==12);
        life::destroyed(0x670000);
        st8(0x600000,'X');
        assert(life::reconcile(born,n,true,changes) && life::unresolved);
        assert(!worldAuthority::actors[8].object && changes==1);
        st8(0x600000,'O');
        assert(life::reconcile(born,n,true,changes) && !life::unresolved);
        assert(worldAuthority::actors[8].object==0x700000);
        assert(!worldAuthority::blocked[8]);
        assert(ld8(counter)==37 && ld32(discAddr::seed())==55);
        assert(life::reconcile(gone,n,true,changes) && !life::unresolved);
        assert(life::reconcile(gone,n,true,changes) && !worldAuthority::actors[8].object);
        assert(!life::reconcile(born,n,true,changes));
        make(0x700000);life::created(0x700000);worldAuthority::observeEnemy(0x700000);
        assert(life::reconcile(gone,n,true,changes) && worldAuthority::actors[8].object==0x700000);
        assert(life::reconcile(newer,n,true,changes) && !life::unresolved);
        assert(!life::reconcile(gone,n,true,changes));
        life::pool[8].recipe.name=0x600000;
        st32(0x700000+12,40);
        life::destroyed(0x700000);
        assert(!life::pool[8].recipe.name);
        assert(life::reconcile(newer,n,true,changes) && life::unresolved);
        ++areaKey;
        assert(!life::reconcile(gone,n,true,changes));
    }
    assert(spawned==28 && removed==28);
    std::puts("28 actor lifetime round trips passed, including regional factory and destructor dispatch, reuse and stale packets");
}
"""

if __name__ == "__main__":
    main()
