"""Exercise native P5-P8 target scans, killer identity and record isolation."""
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def check():
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
    harness = (ENGINE / "tests/rta_five_combat.cpp").read_text(encoding="utf-8")
    preamble = '#include "ps2/generated.hpp"\n#include "champions/room_simulation.hpp"\n' + harness[:harness.index('#include "projection.inc"')]
    preamble = preamble[:preamble.index('namespace discAddr {')] + '''
bool pal=false;
unsigned regional(unsigned us,unsigned eu){return pal?eu:us;}
'''
    preamble += source[source.index('namespace discAddr {'):source.index('const Layout* profile()')]
    preamble += 'const Layout* profile(){return pal?&eu:&usa;}\n'
    preamble += source[source.index('const Layout& layout()'):source.index('bool enabled(){',source.index('const Layout& layout()'))]
    preamble += source[source.index('template<unsigned N> struct Preserve'):source.index('bool live=false, gameplay=false')]
    preamble += source[source.index('constexpr unsigned commandBytes='):source.index('struct Session {')]+'}\n'
    battle = source[source.index('    struct Recovery {'):source.index('    } recovery;')] + '};\n'
    battle += source[source.index('namespace nativeBattle {'):source.index('// 10E23C compares')]
    scene = (ENGINE / "runtime/include/ps2/rta_scene.hpp").read_text(encoding="utf-8")
    preamble = '#include "champions/frame.hpp"\n' + preamble
    battle += "namespace markerTest {struct {bool pal;} g_options; unsigned frame_count(){return 7;}\n"
    battle += "bool valid(unsigned actor,unsigned){return actor>=0x100000 && actor<0x1fff000;}\n"
    battle += scene[scene.index("inline unsigned partyTint("):scene.index("inline bool omittedActor(")] + "}\n"
    battle += source[source.index('static unsigned checkpointKey('):source.index('void discCheckpoint(')]
    battle += source[source.index('bool extraCheckpointRevive('):source.index('static unsigned resolveCheckpoint(')]
    battle += source[source.index('void extraSharedPickup('):source.index('bool itemPickup(')]
    battle += source[source.index('bool nextEquipmentRace('):source.index('unsigned extraRaceAssets(')]
    battle += source[source.index('static void nativeWipeReplay()'):source.index('// Check the circular guest heap')]
    start_clock = source.index('static void startSimulationClock()')
    battle += source[start_clock:source.index('\n}', start_clock)+2]+'\n'
    equipment = source[source.index('static unsigned merchantItem('):source.index('// Record layout at 22FA50')]
    equipment += source[source.index('static unsigned discItem('):source.index('static bool discInventoryCell(')]
    start = source.index('static bool dispatchExtraInventory(')
    inventory = source[start:source.index('#include "rta_authority_heroes.inc"', start)]
    inventory += source[source.index('void localPrompt('):source.index('static unsigned groundId(', source.index('void localPrompt('))]
    header = (ENGINE / "runtime/include/ps2/rta_room.hpp").read_text(encoding="utf-8")
    mailbox = header[header.index("struct OnlineChat {"):header.index("inline OnlineChat onlineChat;")]
    preamble = '#include <deque>\n#include <mutex>\n#include <atomic>\n' + preamble
    validation = source[source.index('    if(isDiscChat(record[0])){', source.index('static bool validDiscCommand(')):source.index('    if(tail[1]>52)return false;')]
    inventory = mailbox + INVENTORY.replace('    // Native chat validation', validation) + inventory
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as temp:
        root = Path(temp)
        cpp = root / "battle.cpp"
        cpp.write_text(preamble + FIXTURE + battle + equipment + inventory + CASES,
                       encoding="utf-8")
        exe = root / "battle.exe"
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", cpp, "-o", exe],
                       cwd=ENGINE, check=True)
        subprocess.run([exe], check=True)


FIXTURE = r"""
namespace nativeProbe {bool intent=false; struct {unsigned localMask=8;} session;}
bool itemSync(){return false;}
constexpr unsigned seats=4,localSeat=0,areaKey=1,specializationChannel=0xfe;
bool loadingArea=false,hostAuthority=false;
namespace combatDecision {unsigned killer(unsigned,unsigned index){return index;}}
struct Loop {
    unsigned cameraStick[2]{};
    bool cameraStickValid=false;
    unsigned rescueSeat=0,rescueKey=0;
    bool presenting=false,running=false;
    unsigned menuButtons[3]{},savedMenuButtons[3]{},menuPad{};
    unsigned tick=20,queuedSpecialization=0,closingSeats=0;
    bool specializationSent=false,reset=false,ending=false;
    struct Checkpoint { unsigned object,key,tick; };
    std::vector<Checkpoint> checkpoints;
} loop;
struct { bool nativeOwner=false; } saveAccess;
namespace items { constexpr unsigned count=607; }
bool inDiscLoop(){return true;}
bool useUsSimulation=false;
bool failed=false;
constexpr int inputProblem=1;
void fail(int){failed=true;}
"""

INVENTORY = r"""
enum class DiscStage { validate, dispatch };
bool isDiscChat(unsigned channel){return channel==15;}
void trackDialogue(unsigned,unsigned){assert(false);}
OnlineChat onlineChat;
bool liveBatch(unsigned seat,unsigned char* commands,DiscStage stage,unsigned*,unsigned owner){
    assert(seat==3 && owner>=4 && owner<five::limit);
    const unsigned sender=seat;
    auto record=commands+2;
    // Native chat validation
    if(commands[2]==3)return commands[1]==4 && commands[4]==3 && commands[5]==3;
    if(commands[2]==specializationChannel)return commands[1]==4 && commands[4]==3;
    if(commands[2]==6){
        auto item=resolveMerchant(commands+2);
        if(!item || commands[5]!=seat)return false;
        if(stage==DiscStage::dispatch)std::memcpy(commands+8,&item,4);
        return true;
    }
    auto item=discEquipment(seat,commands+2,false);
    if(!item)return false;
    if(stage==DiscStage::dispatch)std::memcpy(commands+8,&item,4);
    return true;
}
void commitSpecialization(unsigned row,unsigned slot){st32(row+80,slot);}
"""

CASES = r"""
bool interrupt=false;
unsigned calls=0;
unsigned killer=0;
unsigned effects=0;

// RTA and CON share these hooks. Simulate the original four-row scan
// and first-row HP write around the real extension, including P4 parked
// during each possible extended view or scheduler pass.
unsigned wipeCases=0;
void wipeMatrix(unsigned count){
    const auto extras=nativeProbe::extras;
    const unsigned base=discAddr::party();
    nativeProbe::Preserve<4*0x4c30> rows(base);
    const unsigned previousLocal=five::local,previousCount=five::capacity;
    five::capacity=4+count;
    auto hero=[&](unsigned i){
        return i<4?g_ram+base+i*0x4c30:nativeProbe::extras[i-4].hero;
    };
    auto actor=[](unsigned i){return 0x67d000+i*0x1000;};
    for(unsigned i=0;i<five::capacity;++i){
        const unsigned pointer=actor(i);
        const float maximum=100.f+i;
        std::memcpy(hero(i)+0x43d8,&pointer,4);
        std::memcpy(hero(i)+0xb0,&maximum,4);
        st32(pointer+968,i<4?i:3);
    }
    captureExtraCheckpoint();
    for(unsigned parked=0;parked<=count*2;++parked){
        const unsigned owner=parked?4+(parked-1)%count:3;
        five::local=owner;
        auto swapView=[&](bool enter){
            if(!parked)return;
            auto& x=nativeProbe::extras[owner-4];
            std::swap_ranges(std::begin(x.hero),std::end(x.hero),hero(3));
            x.localView=enter && parked<=count;
            x.stepping=enter && parked>count;
        };
        for(unsigned mask=0;mask<(1u<<five::capacity);++mask){
            for(unsigned i=0;i<five::capacity;++i){
                const bool alive=mask&(1u<<i);
                st32(actor(i)+12,alive?0:8);
                const float hp=alive?40.f+i:0.f;
                std::memcpy(hero(i)+0xac,&hp,4);
            }
            swapView(true);
            unsigned survivors=0;
            for(unsigned i=0;i<4;++i)
                survivors+=!(ld32(ld32(base+i*0x4c30+0x43d8)+12)&8);
            Cpu c{};
            set32(c.r[2],survivors);
            extraPartySurvivors(c);
            assert(bool(c.r[2].w[0])==bool(mask));
            for(const auto& x:nativeProbe::extras)if(x.enabled)
                assert(x.partyDefeated==!mask);
            if(!mask){
                for(unsigned i=0;i<4;++i){
                    unsigned addr=base+i*0x4c30+0xac;
                    set32(c.r[2],addr);
                    extraPartyRestore(c);
                    st32(addr,ld32(addr+4));
                }
            }
            swapView(false);
            for(auto& seat:nativeProbe::extras)if(seat.enabled){
                // Simulate the other branch, where the checkpoint only
                // reloaded P1-P4 and the extended actors still have zero HP.
                if(!mask){
                    assert(!std::memcmp(seat.hero+0xac,seat.hero+0xb0,4));
                    std::memset(seat.hero+0xac,0,4);
                }
                restoreDefeatedExtra(seat);
                assert(!seat.partyDefeated);
                if(!mask)assert(!std::memcmp(seat.hero+0xac,seat.hero+0xb0,4));
            }
            for(unsigned i=0;i<five::capacity;++i){
                unsigned pointer;
                float hp;
                std::memcpy(&pointer,hero(i)+0x43d8,4);
                std::memcpy(&hp,hero(i)+0xac,4);
                assert(pointer==actor(i));
                assert(hp==(!mask?100.f+i:(mask&(1u<<i))?40.f+i:0.f));
                // Respawn belongs to the original task. Never clear its flag
                // or overwrite a neighboring hero's checkpoint in the hook.
                assert(ld32(pointer+12)==((mask&(1u<<i))?0:8));
                if(!mask && i>=4){
                    constexpr unsigned dest=0x780000;
                    assert(nativeProbe::extras[i-4].checkpoint.write(dest));
                    assert(!std::memcmp(g_ram+dest-12,g_ram+pointer+16,12));
                    assert(ld16(dest-14)==ld16(pointer+56));
                }
            }
            ++wipeCases;
        }
    }
    // The live stress driver must not manufacture a recovery, accept
    // duplicate actors or count noncontiguous healthy frames.
    auto& replay=nativeProbe::wipeReplay;
    replay={};
    auto previousTick=loop.tick;
    loop.tick=1600;
    nativeWipeReplay();
    assert(replay.phase==nativeProbe::WipeReplay::falling);
    for(unsigned i=0;i<five::capacity;++i){
        assert(ld32(actor(i)+200)==std::bit_cast<unsigned>(1000000.f));
        st32(actor(i)+200,0);
        st32(actor(i)+12,8);
        std::memset(hero(i)+0xac,0,4);
    }
    nativeWipeReplay();
    assert(replay.phase==nativeProbe::WipeReplay::down);
    for(unsigned i=0;i<five::capacity;++i)
        std::memcpy(hero(i)+0xac,hero(i)+0xb0,4);
    nativeWipeReplay();
    assert(!replay.stable);
    for(unsigned i=0;i<five::capacity;++i)st32(actor(i)+12,0);
    for(unsigned i=0;i<299;++i)nativeWipeReplay();
    assert(replay.stable==299 && replay.phase==nativeProbe::WipeReplay::down);
    const unsigned last=five::capacity-1,original=actor(last);
    auto& tail=nativeProbe::extras[count-1];
    tail.actor=actor(3);
    std::memcpy(hero(last)+0x43d8,&tail.actor,4);
    nativeWipeReplay();
    assert(!replay.stable);
    tail.actor=original;
    std::memcpy(hero(last)+0x43d8,&original,4);
    for(unsigned i=0;i<300;++i)nativeWipeReplay();
    assert(replay.phase==nativeProbe::WipeReplay::recovered);
    replay={};
    loop.tick=previousTick;
    nativeProbe::extras=extras;
    five::local=previousLocal;
    five::capacity=previousCount;
}
}
void ps2::call(Cpu& c,unsigned pc,unsigned){
    using namespace ps2::room;
    const unsigned row=nativeBattle::fourth();
    auto* actor=nativeBattle::owner(ld32(row+0x43d8));
    if(pc==regional(0x14fdb8,0x14fda8)){
        assert(c.r[4].w[0]==0x60);
        set32(c.r[2],0x700000);
        c.pc=c.r[31].w[0];
        return;
    }
    if(pc==regional(0x1ee248,0x1eefd8)){
        assert(c.r[4].w[0]==0x700000);
        auto pos=c.r[5].w[0];
        assert(pos>=0x680010 && pos<=0x684010);
        effects|=1u<<((pos-0x680010)/0x1000);
        c.pc=c.r[31].w[0];
        return;
    }
    if(pc==nativeProbe::layout().handler){
        assert(actor && actor->displacedActor==0x680000);
        assert(ld8(c.r[4].w[0])==3 && ld8(c.r[4].w[0]+1)==3);
        extraGateEffects(c);
        c.pc=c.r[31].w[0];
        return;
    }
    if(pc==regional(0x154dbc,0x154d9c)){
        assert(c.r[4].w[0]==3 && c.r[5].w[0]==0x500000+328);
        st32(row+0x4444,ld32(row+0x4444)+1);
        set32(c.r[2],1);
        c.pc=c.r[31].w[0];
        return;
    }
    if(pc==regional(0x1bd040,0x1bdd60) && hostAuthority){
        const auto seat=c.r[4].w[0];
        assert(seat<4 && c.r[5].w[0]==0x690010);
        assert(c.r[7].w[0]==1 && c.r[8].w[0]==12);
        auto target=discAddr::party()+seat*0x4c30;
        st32(target+0x43d8,0x6b0000);
        st32(0x6b0000+968,seat);
        st32(target+0xac,0x42480000);
        c.pc=c.r[31].w[0];
        return;
    }
    if(!actor && ld32(row+0x43d8)==0x680000){
        for(auto& x:nativeProbe::extras)if(x.stepping)actor=&x;
    }
    assert(actor);
    if(pc==regional(0x1c5d28,0x1c6a20)){
        auto payload=c.r[4].w[0];
        assert(ld8(payload)==0 && ld8(payload+1)==3 && ld32(payload+4)==discAddr::stock());
        st32(row+228,77);
        c.pc=c.r[31].w[0];
        return;
    }
    if(pc==regional(0x1bd040,0x1bdd60)){
        assert(c.r[4].w[0]==3 && c.r[5].w[0]==0x690010);
        assert(c.r[7].w[0]==1 && c.r[8].w[0]==12);
        st32(row+0x43d8,0x6a0000);
        st32(0x6a0000+968,3);
        st32(row+0xac,0x42480000);
        st32(regional(0x4f8420,0x4f9d20),2);
        st16(regional(0x4f84ae,0x4f9dae),240);
        c.pc=c.r[31].w[0];
        return;
    }
    if(pc==discAddr::inventoryHandler()){
        auto payload=c.r[4].w[0];
        unsigned item=ld32(payload+4);
        assert(ld8(payload)==1 && ld8(payload+2)==3 && item==row+0x130);
        assert(ld32(item+8)==actor->index);
        st32(row+0x43f0,item);
        st32(row+0x44f0,ld32(item+8));
        st32(discAddr::seed(),99);
        c.pc=c.r[31].w[0];
        return;
    }
    ++calls;
    if(pc==regional(0x1bf330,0x1c0048)){
        assert(c.r[4].w[0]==3 && c.r[5].w[0]==59);
        assert(killer==actor->index);
        set32(c.r[2],7);
        c.pc=c.r[31].w[0];
        return;
    }
    assert(pc==regional(0x112028,0x112040) && c.r[16].w[0]==3*0x4c30 && c.r[17].w[0]==3);
    assert(c.r[19].w[0]==(killer==actor->index?3:killer==3?actor->index:killer));
    st32(row+92,ld32(row+92)+100);
    st32(c.r[29].w[0]-32,99);
    if(interrupt){c.pc=0x112029;return;}
    set32(c.r[17],4);
    assert(extraPartyExperience(c));
}
int main(){
    using namespace ps2;
    using namespace ps2::room;
    using namespace ps2::fifth::melee;
    for(unsigned i=4;i<8;++i){
        nativeProbe::ExtraActor guest{};
        guest.index=i;guest.enabled=true; // no actor or inventory yet
        const std::string message(i==4?1:OnlineChat::limit,'A'+i);
        onlineChat.available=true;
        assert(onlineChat.submit(message));
        guest.tail[1]=4;
        assert(!onlineChat.packExtra(15,guest.tail));
        guest.tail[1]=0;
        assert(onlineChat.packExtra(15,guest.tail));
        assert(guest.tail[1]==message.size()+7);
        guest.tail[6]=0;
        assert(!dispatchExtraInventory(guest,true)); // forged physical seat
        guest.tail[6]=3;
        assert(dispatchExtraInventory(guest,true) && onlineChat.nextLine().empty());
        assert(dispatchExtraInventory(guest,false));
        auto delivered=onlineChat.nextLine();
        assert(delivered.seat==i && delivered.text==message);
        assert(!onlineChat.packExtra(15,guest.tail) && onlineChat.nextLine().empty());
    }
    for(unsigned peer=0;peer<8;peer++){
        Recovery reports{};
        assert(reports.missing(peer,300));
        assert(reports.observe(peer,299,true));
        assert(reports.observe(peer,299,true));
        assert(reports.observe(peer,298,false));
        assert(reports.observe(peer,300,true) && reports.unconfirmed);
        assert(reports.observe(peer,301,true) && !reports.unconfirmed);
        assert(reports.observe(peer,299,false) && !reports.unconfirmed);
        assert(reports.missing(peer,310) && reports.missing(peer,322) && !reports.missing(peer,346));
        reports.departed(peer);
        assert(!reports.unconfirmed && reports.observe(peer,1,false));
        assert(reports.observe(peer,13,false) && reports.observe(peer,25,false));
        assert(reports.observe(peer,26,true) && reports.observe(peer,27,true) && reports.unconfirmed);
        assert(reports.observe(peer,28,true) && !reports.unconfirmed);
        assert(reports.observe(peer,29,false) && !reports.observe(peer,29+Recovery::repairTicks,false));
    }
    // PAL local setup seeds four-second timers at 50 Hz. Only a negotiated
    // clock transition should convert them. Revisiting 200 ticks while a
    // timer counts down must never extend the wait.
    for(bool european:{false,true})for(bool negotiated:{false,true}){
        pal=european;
        useUsSimulation=negotiated;
        champions::room::usTiming=false;
        unsigned party=regional(0x4f7194,0x4f8a94),individual=regional(0x4f84a8,0x4f9da8);
        st16(party,200);
        for(unsigned i=0;i<4;++i)st16(individual+2*i,i==1?199:200);
        st16(individual+8,200);
        startSimulationClock();
        unsigned expected=european && negotiated?240:200;
        assert(champions::room::usTiming==negotiated && ld16(party)==expected);
        for(unsigned i=0;i<4;++i)assert(ld16(individual+2*i)==(i==1?199:expected));
        assert(ld16(individual+8)==200);
        st16(party,200);
        startSimulationClock();
        assert(ld16(party)==200);
    }
    constexpr unsigned enemy=0x670000,resident=0x680000,link=0x690000;
    five::active=true;
    auto run=[&](bool european,unsigned count){
    pal=european;
    nativeProbe::extras={};
    interrupt=failed=false;
    calls=0;
    const unsigned row=nativeBattle::fourth();
    st32(row+0x43d8,resident);
    st32(row+92,999);
    float hp=50;
    for(unsigned i=0;i<count;++i){
        auto& x=nativeProbe::extras[i];
        x.actor=0x681000+0x1000*i;
        st32(x.actor+12,0);
        x.index=4+i;
        x.enabled=true;
        st32(x.actor+968,3);
        std::memcpy(x.hero+0x43d8,&x.actor,4);
        std::memcpy(x.hero+172,&hp,4);
        put(x.actor+16,60+i);
    }
    auto& x=nativeProbe::extras[count-1];
    {
        markerTest::g_options.pal=pal;
        for(auto& stamp:markerTest::nativeMarkerFrame)stamp=0;
        assert(!markerTest::needsPartyMarker(5));
        markerTest::nativeMarkerFrame[0]=8;
        assert(markerTest::needsPartyMarker(5));
        assert(!markerTest::needsPartyMarker(0));
        st32(resident+968,3);
        auto capacity=five::capacity;
        five::capacity=count+4;
        const unsigned expected[]={0xd13d47,0xd9da18,0xbd00df,0x002eff,0xeee8ee};
        for(unsigned local=0;local<five::capacity;++local){
            five::local=local;
            if(local>=4){
                auto& owner=nativeProbe::extras[local-4];
                constexpr unsigned clone=0x691000;
                st32(clone+968,3);
                st32(discAddr::actor(),clone);
                assert(markerSeat(clone)==local && markerSeat(resident)==3);
                const unsigned pad=discAddr::pads()+3*88,angle=regional(0x5d0bc6,0x5d35c6);
                st8(pad+7,44);st16(angle,0x4041);
                owner.controller[7]=local;
                owner.actorView=0x5020;
                loop.cameraStickValid=true;
                loop.cameraStick[0]=0x3f800000;
                loop.cameraStick[1]=0xbf800000;
                assert(localCameraAxis(0,0)==0x3f800000 && localCameraAxis(0,1)==0xbf800000);
                const unsigned fade=discAddr::party()-36,text=regional(0x864f50,0x867950)+3*512;
                st32(fade,91);st32(fade+16,92);st8(text+511,93);
                owner.promptFade=15;owner.promptStyle=16;owner.promptText[511]=local;
                fifthLocalView(true);
                assert(localCameraAxis(0,0)==0x3f800000 && localCameraAxis(0,1)==0xbf800000);
                st32(discAddr::pads()+4*88,1);
                assert(localCameraAxis(42,0)==42);
                st32(discAddr::pads()+4*88,0);
                loop.cameraStickValid=false;
                assert(localCameraAxis(42,1)==42);
                assert(ld32(fade)==15 && ld32(fade+16)==16 && ld8(text+511)==local);
                st32(fade,17);st8(text+511,18);
                assert(owner.localView && ld8(pad+7)==local && ld16(angle)==0x5020);
                st8(pad+7,99);st16(angle,0x6010);
                for(unsigned id:{clone,resident,owner.actor}){
                    Cpu prompt{};
                    set32(prompt.r[2],id==resident);
                    set32(prompt.r[21],id);
                    localPrompt(prompt);
                    assert(prompt.r[2].w[0]==unsigned(id!=resident));
                }
                assert(markerSeat(clone)==local && markerSeat(resident)==3);
                Cpu predicted{};
                set32(predicted.r[16],clone);
                set32(predicted.r[21],71);set32(predicted.r[19],61);set32(predicted.r[20],209);
                markerTest::nativeMarkerFrame[3]=0;
                markerTest::nativePartyMarker(predicted);
                assert((predicted.r[21].w[0]|predicted.r[19].w[0]<<8|predicted.r[20].w[0]<<16)==expected[local-3]);
                assert(!markerTest::nativeMarkerFrame[3] && markerTest::nativeMarkerFrame[local]==8);
                st32(discAddr::actor(),resident);
                assert(markerSeat(resident)==3);
                st32(discAddr::actor(),0);
                assert(markerSeat(clone)==local && markerSeat(resident)==3);
                fifthLocalView(false);
                assert(!owner.localView && ld8(pad+7)==44 && ld16(angle)==0x4041);
                assert(owner.controller[7]==99 && owner.actorView==0x6010);
                assert(ld32(fade)==91 && ld32(fade+16)==92 && ld8(text+511)==93);
                assert(owner.promptFade==17 && owner.promptText[511]==18);
                loop.running=true;
                for(bool inventory:{true,false}){
                    const unsigned bank=inventory?discAddr::padMirror()+3*88:pad;
                    const unsigned key=inventory?0x100:0x800;
                    for(bool pressed:{true,false}){
                        // The local guest and resident P4 press on opposite ticks.
                        st32(bank+12,pressed?0:key);
                        loop.menuButtons[1]=pressed?key:0;
                        beginDiscMenuPoll(inventory);
                        assert(owner.localView && ld32(bank+12)==loop.menuButtons[1]);
                        assert(ld32(discAddr::party()+3*0x4c30+0x43d8)==owner.actor);
                        endDiscMenuPoll();
                        assert(!owner.localView && ld32(bank+12)==(pressed?0:key));
                        assert(ld32(discAddr::party()+3*0x4c30+0x43d8)==resident);
                    }
                    st32(bank+12,0);
                }
                loop.running=false;
            }
            for(unsigned seat=3;seat<five::capacity;++seat){
                auto actor=seat==3?resident:nativeProbe::extras[seat-4].actor;
                Cpu draw{};
                set32(draw.r[16],actor);
                set32(draw.r[21],71);set32(draw.r[19],61);set32(draw.r[20],209);
                set32(draw.r[22],63);
                auto& snapshot=five::presentation[seat];
                snapshot.maxHp=50;snapshot.hp=50;
                st32(regional(0x44fdcc,0x4516cc),2);
                markerTest::nativePartyMarker(draw);
                assert((draw.r[21].w[0]|draw.r[19].w[0]<<8|draw.r[20].w[0]<<16)==expected[seat-3]);
                assert(draw.r[22].w[0]==63 && markerTest::nativeMarkerFrame[seat]==8);
                snapshot.hp=5;
                markerTest::nativePartyMarker(draw);
                assert(!(draw.r[21].w[0]|draw.r[19].w[0]|draw.r[20].w[0]));
                snapshot={};
            }
        }
        five::local=0;five::capacity=capacity;
    }
    st32(discAddr::players(),4);
    {
        Cpu sizing{};
        constexpr unsigned sp=0x760000;
        set32(sizing.r[29],sp);
        const unsigned races[]={1,10,1,4};
        for(unsigned i=0;i<count;i++)nativeProbe::extras[i].hero[84]=races[i];
        const unsigned oldCapacity=five::capacity;
        five::capacity=4+count;
        st32(row+84,10);
        st32(sp+0x5d4,10);
        set32(sizing.r[30],2);
        assert(!nextEquipmentRace(sizing));
        set32(sizing.r[30],3);
        assert(nextEquipmentRace(sizing) && ld32(sp+0x5d4)==1);
        if(count==4)assert(nextEquipmentRace(sizing) && ld32(sp+0x5d4)==4);
        assert(!nextEquipmentRace(sizing) && ld32(sp+0x5d4)==10);
        assert(ld32(row+84)==10);
        five::capacity=oldCapacity;
    }
    constexpr unsigned dest=0x780000;
    for(unsigned i=0;i<count;++i){
        auto actor=nativeProbe::extras[i].actor;
        st16(actor+56,1200+i);
        put(actor+20,90+i);
        put(actor+24,150+i);
    }
    wipeMatrix(count);
    captureExtraCheckpoint();
    for(unsigned i=0;i<count;++i){
        auto& seat=nativeProbe::extras[i];
        put(seat.actor+16,222);
        st16(seat.actor+56,333);
        st8(dest-15,17);st8(dest,19);
        assert(seat.checkpoint.write(dest));
        assert(ld8(dest-15)==17 && ld8(dest)==19 && ld16(dest-14)==1200+i);
        assert(std::bit_cast<float>(ld32(dest-12))==60+i &&
               std::bit_cast<float>(ld32(dest-8))==90+i &&
               std::bit_cast<float>(ld32(dest-4))==150+i);
        put(seat.actor+16,60+i);
        put(seat.actor+20,0);
        put(seat.actor+24,0);
    }
    captureExtraCheckpoint();
    assert(x.checkpoint.write(dest) && ld16(dest-14)==333);
    x.checkpoint.capture(0);
    assert(!x.checkpoint.write(dest));
    st32(enemy+12,32);
    st32(enemy+72,0x500100);
    put(enemy+552,20);
    assert(nativeBattle::target(enemy,x.actor)==x.actor);
    assert(nativeBattle::target(enemy,0)==0);
    assert(nativeBattle::target(enemy,link)==link);
    assert(nativeBattle::target(enemy,resident)==resident);
    st32(x.actor+12,8);
    assert(!nativeBattle::target(enemy,x.actor));
    st32(x.actor+12,0);
    Cpu c{};
    set32(c.r[3],regional(0x4039c8,0x4052c8)+48);set32(c.r[6],4);set32(c.r[7],4);
    set32(c.r[17],1);
    assert(!extraActivation(c)); // already active for a resident hero
    set32(c.r[17],0);
    for(unsigned i=0;i<count;++i){
        auto actor=nativeProbe::extras[i].actor;
        assert(extraActivation(c) && c.r[3].w[0]==actor+16 && c.f[0]==ld32(actor+16));
        set32(c.r[3],actor+28);
        set32(c.r[7],5+i);
    }
    assert(!extraActivation(c));
    set32(c.r[3],row+0x43d8+0x4c30);
    set32(c.r[5],4);set32(c.r[6],4);
    for(unsigned i=0;i<count;++i){
        assert(extraProximity(c) && c.r[2].w[0]==nativeProbe::extras[i].actor && c.r[5].w[0]==3);
        set32(c.r[3],c.r[3].w[0]+0x4c30);
        set32(c.r[5],4);
    }
    assert(!extraProximity(c));
    set32(c.r[18],enemy);
    st32(enemy+740,link);
    st32(link+12,resident);
    assert(!extraKillerSkill(c));
    st32(link+12,x.actor);
    killer=x.index;
    assert(extraKillerSkill(c) && c.r[19].w[0]==x.index && c.r[2].w[0]==7);
    assert(!extraPartyExperience(c) && calls==1);
    set32(c.r[17],4);
    for(unsigned id:{x.index,3u,0u,~0u}){
        killer=id;
        set32(c.r[19],killer);
        assert(!extraPartyExperience(c));
        assert(c.r[19].w[0]==killer && ld32(row+92)==999 && ld32(row+0x43d8)==resident);
        assert(!ld32(0x1fff000-32) && !failed);
    }
    assert(calls==1+count*4);
    for(auto& seat:nativeProbe::extras)seat.stepping=true;
    assert(!extraPartyExperience(c) && calls==1+count*4);
    for(auto& seat:nativeProbe::extras)seat.stepping=false;
    interrupt=true;
    assert(!extraPartyExperience(c) && failed && ld32(row+92)==999);
    for(auto& seat:nativeProbe::extras){
        unsigned xp;
        std::memcpy(&xp,seat.hero+92,4);
        assert(xp==(seat.enabled?400:0) && !ld32(0x1fff000-32));
    }
    // If a kill resolves during this hero's update, the original loop
    // already rewarded that actor. Its parked P4 still needs one award.
    failed=false;interrupt=false;
    st32(resident+968,3);
    x.stepping=true;
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    st32(link+12,resident);
    killer=x.index;
    set32(c.r[18],enemy);
    assert(extraKillerSkill(c) && c.r[19].w[0]==killer);
    set32(c.r[17],4);
    assert(!extraPartyExperience(c) && !failed && ld32(row+92)==400);
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    x.stepping=false;
    assert(ld32(row+0x43d8)==resident && ld32(row+92)==1099);
    st32(row+92,999);
    st32(discAddr::inventoryChannel(),5);
    st32(discAddr::merchantChannel(),6);
    st32(nativeProbe::layout().table+20,discAddr::inventoryHandler());
    st32(discAddr::seed(),73);
    const unsigned def=regional(0x3f7650,0x3f8f50);
    st8(def+0x1d,0);
    auto queueEquip=[&](auto& seat){
        nativeProbe::Preserve<0x4c30> saved(row);
        std::memcpy(g_ram+row,seat.hero,sizeof seat.hero);
        unsigned item=row+0x130;
        unsigned char batch[]={0,10,5,8,1,0,3,0,0,0,0,0};
        std::memcpy(batch+8,&item,4);
        unsigned token=discEquipment(3,batch+2,true);
        assert(token);
        std::memcpy(batch+8,&token,4);
        std::memcpy(seat.tail,batch,sizeof batch);
    };
    for(auto& seat:nativeProbe::extras)if(seat.enabled){
        std::memcpy(seat.hero+0x130,&def,4);
        std::memcpy(seat.hero+0x138,&seat.index,4);
        seat.hero[0x130+0x1200]=1;
        queueEquip(seat);
    }
    assert(extraInventory() && ld32(discAddr::seed())==73);
    for(auto& seat:nativeProbe::extras){
        unsigned equipped;
        std::memcpy(&equipped,seat.hero+0x44f0,4);
        assert(equipped==(seat.enabled?seat.index:0) && !seat.tail[1]);
    }
    assert(ld32(row+0x43d8)==resident && ld32(row+92)==999 && !ld32(row+0x43f0));
    if(count>1){
        // A valid item token for another extended seat must still fail.
        std::memcpy(x.tail,nativeProbe::extra.tail,sizeof x.tail);
        x.tail[1]=10;
        assert(!extraInventory() && ld32(row+0x43d8)==resident);
    }
    five::local=x.index;
    loop.queuedSpecialization=2;loop.specializationSent=true;
    unsigned char spec[]={0,4,specializationChannel,2,3,2};
    std::memcpy(x.tail,spec,sizeof spec);
    assert(extraInventory() && !loop.queuedSpecialization && !loop.specializationSent);
    assert(x.hero[80]==2 && ld32(row+80)==0);
    st32(nativeProbe::layout().table+24,regional(0x1c5d28,0x1c6a20));
    auto stock=discAddr::stock();
    st32(stock,discAddr::testGem());
    st32(stock+4608,1);
    unsigned char buy[]={0,10,6,8,0,3,0,0,0,0,0,0};
    assert(encodeMerchant(buy+2,stock));
    std::memcpy(x.tail,buy,sizeof buy);
    assert(extraInventory() && x.hero[228]==77 && !ld32(row+228));
    // Several owners can submit the same stock token or a different
    // equipment token in one frame, all referencing physical slot 3.
    // Verify every combination leaves the actual P4 row unchanged.
    for(unsigned buyers=0;buyers<(1u<<count);++buyers){
        for(auto& seat:nativeProbe::extras)if(seat.enabled){
            seat.hero[228]=10+seat.index;
            seat.hero[0x44f0]=0;
            if(buyers&(1u<<(seat.index-4)))std::memcpy(seat.tail,buy,sizeof buy);
            else queueEquip(seat);
        }
        assert(extraInventory() && ld32(row+0x43d8)==resident && !ld32(row+228));
        assert(ld32(discAddr::seed())==73 && !ld32(row+0x43f0));
        for(auto& seat:nativeProbe::extras)if(seat.enabled){
            bool buyer=buyers&(1u<<(seat.index-4));
            assert(seat.hero[228]==(buyer?77:10+seat.index));
            assert(seat.hero[0x44f0]==(buyer?0:seat.index) && !seat.tail[1]);
        }
    }
    st32(stock+8,ld32(stock+8)+1);
    std::memcpy(x.tail,buy,sizeof buy);
    assert(!extraInventory() && !ld32(row+228));
    set32(c.r[17],3);set32(c.r[16],0);
    extraGoldDelivery(c);
    assert(c.r[16].w[0]==8);
    st32(row+0x4444,0);
    set32(c.r[16],0x500000);
    set32(c.r[29],0x1fff000);
    set32(c.r[2],0);
    extraSharedPickup(c);
    assert(!c.r[2].w[0]);
    set32(c.r[17],4);
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    extraSharedPickup(c);
    assert(c.r[2].w[0] && !ld32(row+0x4444));
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    assert(ld32(row+0x4444)==1 && ld32(row+0x43d8)==resident);
    for(auto& seat:nativeProbe::extras)
        assert(seat.hero[0x4444]==(seat.enabled && &seat!=&x));
    // The caster received its effect in slot 3. Visit P4 and every
    // other extra, then carry each distinct return position through.
    st32(resident+968,3);
    st32(regional(0x4f8420,0x4f9d20),1);
    st32(regional(0x4f8440,0x4f9d40),3);
    st32(nativeProbe::layout().table+12,nativeProbe::layout().handler);
    effects=0;
    unsigned char gate[]={0,4,3,2,3,3};
    std::memcpy(x.tail,gate,sizeof gate);
    assert(extraInventory() && x.gatePending && !x.displacedActor);
    x.gatePending=false;
    set32(c.r[4],x.index);set32(c.r[31],regional(0x1d8e20,0x1d9b30));
    beginExtraGate(c);
    assert(c.r[4].w[0]==3 && ld32(row+0x43d8)==x.actor);
    extraGateEffects(c);
    endExtraGate();
    assert(effects==(1u<<count)-1 && !x.displacedActor);
    assert(ld32(row+0x43d8)==resident);
    st32(discAddr::party()+0x24,0x616263);
    extraGateTravel(false);
    extraGateTravel(true);
    for(auto& seat:nativeProbe::extras)if(seat.enabled)
        assert(seat.gateReturn && !std::memcmp(seat.hero+0x44,g_ram+seat.actor+16,12));
    st32(discAddr::players(),4);
    set32(c.r[17],4);
    for(unsigned i=0;i<count;++i){
        assert(extraCutsceneActor(c,false) && c.r[17].w[0]==i+5 &&
               c.r[16].w[0]==nativeProbe::extras[i].actor);
    }
    assert(!extraCutsceneActor(c,false));
    set32(c.r[16],4);
    for(unsigned i=0;i<count;++i){
        assert(extraCutsceneActor(c,true) && c.r[16].w[0]==i+5 &&
               c.r[4].w[0]==nativeProbe::extras[i].actor);
    }
    assert(!extraCutsceneActor(c,true));
    // With P5-P8 selected for presentation the fourth resident is parked
    // in the selected hero's buffer. Cleanup must visit P4 exactly once.
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    x.localView=true;
    set32(c.r[17],x.index);
    assert(extraCutsceneActor(c,false) && c.r[16].w[0]==resident);
    assert(!extraCutsceneActor(c,false));
    x.localView=false;
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    five::active=false;
    set32(c.r[17],4);
    assert(!extraCutsceneActor(c,false) && c.r[17].w[0]==4);
    five::active=true;
    // A single survivor outside the disc's four rows prevents a wipe.
    for(auto& seat:nativeProbe::extras)if(seat.enabled){
        st32(seat.actor+12,8);
        float maximum=100.f+seat.index;
        std::memcpy(seat.hero+0xb0,&maximum,4);
    }
    set32(c.r[2],0);
    extraPartySurvivors(c);
    assert(!c.r[2].w[0]);
    st32(x.actor+12,0);
    extraPartySurvivors(c);
    assert(c.r[2].w[0]==1);
    set32(c.r[2],row+0xac);
    extraPartyRestore(c);
    assert(!std::memcmp(x.hero+0xac,&hp,4));
    set32(c.r[2],discAddr::party()+0xac);
    five::active=false;
    extraPartyRestore(c);
    assert(!std::memcmp(x.hero+0xac,&hp,4));
    five::active=true;
    extraPartyRestore(c);
    for(auto& seat:nativeProbe::extras)if(seat.enabled){
        assert(!std::memcmp(seat.hero+0xac,seat.hero+0xb0,4));
        st32(seat.actor+12,0);
    }
    failed=false;
    for(auto& seat:nativeProbe::extras)if(seat.enabled)put(seat.actor+16,500);
    put(x.actor+16,119);
    st8(link+200,0);st8(link+201,0);
    set32(c.r[16],link);set32(c.r[17],link);
    set32(c.r[19],0);set32(c.r[20],0);
    extraCheckpointRange(c);
    assert(ld8(link+200)==1 && ld8(link+201)==1 && c.r[19].w[0]==1 && c.r[20].w[0]==1);
    fifthLocalView(true);
    st8(link+201,0);
    extraCheckpointRange(c);
    assert(ld8(link+200)==1 && ld8(link+201)==1);
    put(x.actor+16,121);
    extraCheckpointRange(c);
    assert(ld8(link+200)==1 && !ld8(link+201));
    put(x.actor+16,119);
    fifthLocalView(false);
    assert(!extraCheckpointRevive(c));
    st32(x.actor+12,8);
    std::memset(x.hero+0xac,0,4);
    set32(c.r[16],x.index);
    assert(!extraCutsceneActor(c,true)); // no animation reset on a corpse
    unsigned timer=regional(0x4f84ae,0x4f9dae),living=regional(0x4f8420,0x4f9d20);
    st16(timer,19);st32(living,4);
    st32(link+72,regional(0x50dc78,0x50feb8));
    const unsigned key=checkpointKey(link);
    assert(key);
    for(unsigned i=0;i<4;++i)put(discAddr::party()+i*0x4c30+0xac,0);
    put(row+0xac,50);
    put(resident+16,150);
    put(resident+20,0);
    put(resident+24,0);
    st32(resident+12,0);
    loop.tick=1;
    x.reviveDelay=240;
    for(;loop.tick<=239;++loop.tick)stepCheckpointRevival();
    assert(x.reviveDelay==1 && !x.respawned);
    stepCheckpointRevival();
    assert(!x.reviveDelay && !x.respawned);
    // A stale local prompt cannot resurrect anyone outside the radius.
    loop.tick=241;
    loop.checkpoints={{link,key,240}};
    st8(link+200,1);st8(link+201,1);
    stepCheckpointRevival();
    assert(!x.respawned);
    put(resident+16,119);
    loop.tick=249;
    stepCheckpointRevival();
    assert(!x.respawned); // stale point
    // A host-approved revival can still identify this checkpoint after
    // missed guest updates. Never infer one from stale or ambiguous RAM.
    assert(rescueCheckpoint(key)==link);
    loop.checkpoints.push_back({link,key,249});
    assert(!rescueCheckpoint(key));
    loop.checkpoints.pop_back();
    st32(link+72,0);
    assert(!rescueCheckpoint(key));
    st32(link+72,regional(0x50dc78,0x50feb8));
    loop.tick=253;
    assert(!rescueCheckpoint(key));
    loop.tick=257;
    loop.checkpoints={{link,key,256}};
    st8(link+200,0);st8(link+201,0);
    stepCheckpointRevival();
    assert(extraCheckpointRevive(c) && x.respawned && x.actor==0x6a0000 && !failed);
    loop.checkpoints.clear();
    stepCheckpointRevival();
    assert(!extraCheckpointRevive(c));
    assert(five::scheduledActors[count-1]==x.actor && !extraDown(x) && x.reviveDelay==240);
    assert(ld32(row+0x43d8)==resident && ld16(timer)==19 && ld32(living)==4);
    hostAuthority=true;
    const auto& p=nativeProbe::layout();
    st32(p.count,4);
    st8(link+200,1);
    st32(living,1);
    set32(c.r[17],link);
    for(unsigned i=0;i<4;++i){
        st8(p.records+0x44e0*i+0x44d5,0);
        put(p.record+i*0x4c30+0xac,0);
    }
    // Highest dead seat still has a timer, so lower seats must wait.
    assert(extraCheckpointRevive(c) && !loop.rescueSeat);
    for(unsigned i=4;i>0;--i){
        unsigned seat=i-1;
        st16(regional(0x4f84a8,0x4f9da8)+seat*2,0);
        loop.presenting=true;
        assert(extraCheckpointRevive(c) && !loop.rescueSeat);
        loop.presenting=false;
        assert(extraCheckpointRevive(c) && loop.rescueSeat==i && loop.rescueKey==key);
        assert(reviveNativeAt(seat,link));
        loop.rescueSeat=loop.rescueKey=0;
    }
    put(p.record+0xac,0);
    st8(p.records+0x44d5,1);
    assert(extraCheckpointRevive(c) && !loop.rescueSeat);
    hostAuthority=false;
    };
    for(bool european:{false,true})for(unsigned count=1;count<=4;++count)run(european,count);
    std::printf("US/EU shared RTA/CON survivor masks, full wipe HP restore and anchor isolation: %u cases\n",wipeCases);
    std::puts("US/EU P5-P8 targets, kill credit, reward, concurrent purchases and equipment isolation, gate, cutscenes, wipe, HP restore and checkpoint revival passed");
}
"""


if __name__ == "__main__":
    check()
