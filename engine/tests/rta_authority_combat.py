"""Exercise host combat decisions with contradictory guest outcomes in disposable RAM."""
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def check():
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
    harness = (ENGINE / "tests/rta_room_fixture.inc").read_text(encoding="utf-8")

    def section(start, end):
        i = source.index(start)
        return source[i:source.index(end, i)]

    cpp = '#include "ps2/generated.hpp"\n' + harness
    cpp += FIXTURE + section("namespace discAddr {", "namespace nativeProbe {")
    cpp += "namespace nativeProbe {\n" + section("constexpr unsigned commandBytes=", "struct GateReplay") + "}\n"
    cpp += section("namespace nativeBattle {", "static unsigned tracedPlayer(") + "}\n"
    cpp += '#include "rta_authority_combat.inc"\n' + CASES
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as temp:
        root = Path(temp)
        src, exe = root / "combat.cpp", root / "combat.exe"
        src.write_text(cpp, encoding="utf-8")
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", "-Iruntime/src", src, "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True)


FIXTURE = r"""
bool hostAuthority=true,pal=false;
bool authorityFaultTest(){return true;}
unsigned seats=4, count=4;
struct { unsigned tick=22; bool running=true,presenting=false; } loop;
unsigned regional(unsigned us,unsigned eu){return pal?eu:us;}
namespace authorityHeroes {
unsigned roster(){return count;}
unsigned char rows[8][256];
unsigned actor(unsigned i){return i+1;}
unsigned char* hero(unsigned i){return rows[i];}
unsigned identity(const unsigned char* p){return p[0];}
unsigned read(const unsigned char* p){unsigned value;std::memcpy(&value,p,4);return value;}
}
"""

CASES = r"""
using namespace combatDecision;
static unsigned f(float value){return std::bit_cast<unsigned>(value);}
static void exercise(bool host,unsigned target){
    pal=!host;
    auto p=authorityHeroes::hero(target);
    p[0]=target+1;
    p[88]=p[89]=host?5:4;
    p[92]=host?77:0;
    unsigned resources[]={f(host?20:5),f(25),0,0,0,f(host?10:2),f(15)};
    std::memcpy(p+172,resources,sizeof resources);
    unsigned resident=std::min(3u,target);
    unsigned row=discAddr::party()+resident*0x4c30;
    unsigned hero=(pal?0x620000:0x680000)+target*0x1000, obj=hero+0x10000;
    nativeProbe::extras={};
    if(target>=4){
        auto& x=nativeProbe::extras[target-4];
        x.actor=hero;x.enabled=true;x.index=target;
    }
    st32(row+0x43d8,hero);st32(hero+968,resident);
    st8(obj+560,2);st8(obj+784,9);st32(obj+948,f(42));
    Cpu c{};
    set32(c.r[16],obj);
    c.f[1]=f(host?10:300);
    c.f[0]=f(host?0:10);
    c.f[20]=f(host?12:1);
    strike(c);
    assert(c.f[1]==f(10) && !c.f[0] && c.f[20]==f(12));
    st32(obj+552,f(host?-2:299));
    st32(obj+200,f(host?12:1));
    st32(obj+732,host?42:1);st16(obj+736,host?55:0);
    enemy(obj);
    assert(ld32(obj+552)==f(-2) && ld32(obj+200)==f(12) &&
           ld32(obj+732)==42 && ld16(obj+736)==55);
    set32(c.r[18],obj);
    c.f[1]=f(host?-2:90);
    enemyVerdict(c);
    assert(c.f[1]==f(-2));
    assert(killer(obj,host?target:~0u)==target);
    set32(c.r[4],resident);set32(c.r[5],host?77:0);
    experience(c);assert(c.r[5].w[0]==77);
    st32(row+172,f(host?50:4));st32(hero+200,f(host?52:3));
    player(hero);
    assert(ld32(row+172)==f(50) && ld32(hero+200)==f(52));
    set32(c.r[16],hero);
    st32(row+172,f(host?0:1));
    playerVerdict(c);assert(!ld32(row+172));
    set32(c.r[16],row);
    st32(row+172,f(host?15:1));
    playerHealing(c,false);assert(ld32(row+172)==f(15));
    st32(row+172,f(host?30:2));st32(row+180,f(host?12:0));
    c.f[2]=f(host?12:9);c.f[4]=f(host?5:2);
    playerHealing(c,true);
    assert(ld32(row+172)==f(30) && ld32(row+180)==f(12) &&
           c.f[2]==f(12) && c.f[4]==f(5));
}
}

int main(){
    using namespace ps2;
    using namespace ps2::room;
    using namespace ps2::room::combatDecision;
    static unsigned char packet[896*1024]{};
    for(count=2;count<=8;++count){
        seats=std::min(4u,count);
        for(unsigned target=0;target<count;++target){
            assert(begin(true));exercise(true,target);
            auto n=capture(packet,sizeof packet);
            assert(n>prefix && begin(false) && receive(packet,n));
            exercise(false,target);
            assert(finish() && !needsRefresh());
            auto p=authorityHeroes::hero(target);
            assert(p[88]==5 && p[89]==5 && p[92]==77 &&
                   authorityHeroes::read(p+172)==f(20) && authorityHeroes::read(p+192)==f(10));
            assert(begin(false) && !receive(packet,n-1));
            // Skip every callback from this kill. Only host totals may be
            // committed and replaying XP on a guest cannot grant it twice.
            p[92]=1;
            assert(begin(false) && receive(packet,n) && finish() && needsRefresh());
            assert(p[92]==77);
            assert(begin(false) && receive(packet,n));
            Cpu xp{};
            set32(xp.r[4],std::min(3u,target));
            experience(xp);assert(xp.r[5].w[0]==77);
            experience(xp);assert(!xp.r[5].w[0]);
            assert(finish() && needsRefresh() && p[92]==77);
            assert(begin(false) && receive(packet,n));
            ++p[0];assert(!finish());--p[0];
        }
    }
    count=8;
    // P5 missed a strike before a different enemy's update. A guest-only
    // collision must not steal the host hit or change the reward.
    constexpr unsigned a=0x660000,b=0x670000;
    st8(a+560,1);st8(b+560,2);
    Cpu c{};
    set32(c.r[16],a);c.f[20]=f(12);
    assert(begin(true));
    strike(c);enemy(b);
    st32(a+552,f(-2));st32(a+200,f(12));enemy(a);
    assert(killer(a,4)==4);
    strike(c);
    auto bytes=capture(packet,sizeof packet);
    assert(begin(false) && receive(packet,bytes));
    set32(c.r[16],b);strike(c);assert(!c.f[20] && !cursor);
    st32(a+552,f(10));st32(a+200,0);
    enemy(b);enemy(a);
    assert(ld32(a+552)==f(-2) && ld32(a+200)==f(12));
    assert(killer(a,0)==4 && finish() && missedStrikes==2 && extraStrikes==1);
    assert(begin(false) && receive(packet,bytes));
    enemy(a);assert(!finish()); // orphan credit without a death verdict
    assert(begin(false) && receive(packet,bytes));
    enemy(b);enemy(a);assert(!finish()); // missing credit is still fatal
    assert(begin(true));
    st32(a+552,f(8));enemy(a);
    st32(b+552,f(3));enemy(b);
    st32(a+552,f(7));enemy(a);
    bytes=capture(packet,sizeof packet);
    assert(begin(false) && receive(packet,bytes));
    st32(b+552,f(30));enemy(b);assert(ld32(b+552)==f(3));
    enemy(a);assert(ld32(a+552)==f(8));
    enemy(a);assert(ld32(a+552)==f(7));
    set32(c.r[18],a);c.f[1]=f(-1);enemyVerdict(c);
    assert(c.f[1]==f(1) && ld32(a+552)==f(7));
    assert(killer(a,1)==~0u && finish() && needsRefresh());
    assert(begin(true));bytes=capture(packet,sizeof packet);
    assert(begin(false) && receive(packet,bytes) && !receive(packet,bytes));
    loop.tick=490;
    os::set_env("RTA_TEST_EVENT_REPAIR","1");
    assert(finish() && needsRefresh() && extraStrikes==1);
    loop.tick=491;
    // A busy post-travel step can span multiple relay messages.
    assert(begin(true));
    for(unsigned i=0;i<32768;++i)assert(killer(0,i%4)==i%4);
    auto large=capture(packet,sizeof packet);
    assert(large>769000 && begin(false) && receive(packet,large));
    for(unsigned i=0;i<32768;++i)assert(killer(0,~0u)==i%4);
    assert(finish());
    // Repeated AI updates drained during one CUT skip exceed 38,000.
    assert(begin(true));
    for(unsigned i=0;i<100000;++i){
        Decision d{EnemyInput, i%64, f(30), f(0), i/1024, i%65536};
        assert(decide(d));
    }
    large=capture(packet,sizeof packet);
    assert(large>prefix && begin(false) && !receive(packet,large-1));
    assert(begin(false) && receive(packet,large));
    for(unsigned i=0;i<100000;++i){
        Decision d{EnemyInput,i%64};
        assert(decide(d) && d.value==f(30) && d.effects==i/1024 && d.direction==i%65536);
    }
    assert(finish() && !needsRefresh());
    assert(begin(true));
    loop.presenting=true;
    assert(killer(0,3)==3);
    loop.presenting=false;
    hostAuthority=false;
    assert(killer(0,3)==3 && capture(packet,sizeof packet)==prefix);
    std::puts("US/EU combat decisions verified for every seat in parties of 2-8");
}
"""

if __name__ == "__main__":
    check()
