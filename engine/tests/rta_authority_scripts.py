"""Test scene authorization, differing guest clocks, speaker retirement and malformed decisions."""
from pathlib import Path
import subprocess
import tempfile

ENGINE = Path(__file__).resolve().parents[1]


def main():
    source = (ENGINE / "runtime/src/rta_room.cpp").read_text(encoding="utf-8")
    harness = (ENGINE / "tests/rta_room_fixture.inc").read_text(encoding="utf-8")

    def section(start, end):
        pos = source.index(start)
        return source[pos:source.index(end, pos)]

    cpp = '#include "ps2/generated.hpp"\n#include <deque>\n' + harness
    cpp += 'namespace nativeProbe { constexpr unsigned commandBytes=128,tailBytes=130; }\n'
    cpp += FIXTURE.replace("DIALOG_CHANNEL", "\n".join(
        section("inline unsigned " + channel + "Channel()", "\n")
        for channel in ("dialog", "inventory", "merchant"))).replace(
            "ACTION_STATE", section("    struct Action {", "    } actions;") + "    } actions;")
    cpp += section("static void retiredSpeaker(", "static bool validDiscCommand(")
    cpp += """unsigned hostCategory(const unsigned char* packet){
        unsigned channel=packet[0],length=packet[1],type=packet[2];
        unsigned handler=regional(0x22ee2c,0x230104u);
    """
    cpp += section("if(channel==ld32(discAddr::dialogChannel()) && handler==regional(0x22ee2c",
                   "if(channel==ld32(nativeProbe::layout().selector)") + "return 0;}\n"
    cpp += """bool validDiscCommand(unsigned sender,const unsigned char* tail,unsigned speaker,
                                    const char*,unsigned owner){auto record=tail+2;
    """
    cpp += section("if(record[0]!=ld32(discAddr::dialogChannel()))return false;","return speaker==owner;")
    cpp += "return speaker==owner;}\n"
    cpp += section("static bool dialogueIntent(", "static bool discExchange(")
    cpp += """bool parking(unsigned char* wire){bool native=true;"""
    cpp += section("if(native)for(unsigned i=0;i<five::capacity;++i){\n            const auto p=wire+i*projection::stride;",
                   "// Projecting pads onto four inputs") + "return true;}\n"
    cpp += section("static bool dialogueOpen(", "bool startDiscFrame(")
    cpp += '#include "rta_authority_scripts.inc"\n}\n' + TEST
    with tempfile.TemporaryDirectory(dir=ENGINE / "build") as folder:
        unit, exe = Path(folder) / "scripts.cpp", Path(folder) / "scripts.exe"
        unit.write_text(cpp, encoding="utf-8")
        subprocess.run([ENGINE / "tools/portable/llvm-mingw/bin/clang++.exe", "-std=c++20",
                        "-static", "-O1", "-Iruntime/include", "-Iruntime/src", unit, "-o", exe],
                       cwd=ENGINE, check=True)
        result = subprocess.run([exe], stderr=subprocess.PIPE)
        if result.returncode:
            print(result.stderr.decode(errors="replace")[-4096:])
            result.check_returncode()


FIXTURE = r"""
const char* problem=nullptr;
unsigned retiredGuests=0,crashedGuests=0;
constexpr unsigned specializationChannel=0xfe;
bool hostAuthority=true,pal=false,useUsSimulation=true;
unsigned seats=4,parkedGuests=0;
unsigned areaKey=1;
struct { unsigned tick=22, speaker=8, closingSeats=0,checkReplies=0;
         unsigned queuedSpecialization=0,departing=0; bool specializationSent=false;
         ACTION_STATE
         struct { unsigned calls=0; void departed(unsigned){++calls;} } recovery;
         unsigned char tails[4][130]{},input[4][8]{}; bool running=true,presenting=false; } loop;
struct { bool permitted,nativeBound; void guestLost(){nativeBound=permitted=false;} } saveAccess;
struct { unsigned calls=0; void store(const char*){++calls;} } roomNotice;
namespace projection { constexpr unsigned stride=64; }
unsigned regional(unsigned us,unsigned eu){return pal?eu:us;}
namespace discAddr { DIALOG_CHANNEL }
namespace nativeProbe {
struct Extra {bool enabled;unsigned index; unsigned char pad[8],tail[130];
              bool stepping,gateBorrowed,localView;unsigned actor;} extras[4];
auto& extra=extras[0];
}
unsigned dialogueSeats(){return ((1u<<seats)-1)&~(retiredGuests|parkedGuests);}
namespace authorityHeroes {
unsigned roster(){return seats;}
unsigned char* hero(unsigned i){return g_ram+0x400000+i*0x4c30;}
unsigned read(const unsigned char* p){unsigned v;std::memcpy(&v,p,4);return v;}
unsigned mix(unsigned h,const unsigned char* p,unsigned n){
    for(unsigned i=0;i<n;++i)h=(h^p[i])*16777619u;
    return h;
}
}
namespace os { std::string env(const char*){return "";} }
enum class DiscStage { validate };
unsigned localSeat=0,authoritySerial=0,staleMask=0,validated=0;
unsigned participant(){return localSeat+1;}
bool dispatchExtraInventory(nativeProbe::Extra& x,bool check){
    assert(check);validated|=1u<<x.index;return true;
}
constexpr unsigned authorityLimit=2048;
unsigned char published[authorityLimit+4];
bool callLauncher(unsigned op,unsigned n,unsigned area,unsigned char* reply){
    assert(op==22 && area==areaKey);
    if(!localSeat){
        assert(n<=authorityLimit);
        std::memcpy(reply+authorityLimit,&n,4);
        std::memcpy(published,reply,sizeof published);
    }else std::memcpy(reply,published,sizeof published);
    return true;
}
bool liveBatch(unsigned slot,unsigned char*,DiscStage,unsigned*,unsigned){
    validated|=1u<<slot;return true;
}
bool extraInventory(bool check,unsigned stale){assert(check);staleMask=stale;return true;}
"""

TEST = r"""
int main(){
    using namespace ps2;
    using namespace ps2::room;
    namespace sd=ps2::room::scriptDecision;
    st32(discAddr::dialogChannel(),7);
    const unsigned char compound[]={0,6,3,1,2,7,1,0};
    const unsigned char unrelated[]={0,5,3,3,7,1,0};
    const unsigned char malformed[]={0,4,7,5,0,2};
    assert(dialogueOpen(compound) && !dialogueOpen(unrelated) && !dialogueOpen(malformed));
    assert(!dialogueIntent(compound) && !dialogueIntent(unrelated) && !dialogueIntent(malformed));
    for(unsigned count=5;count<=8;++count)for(unsigned i=1;i<count;++i){
        five::capacity=count;
        unsigned char wire[8*projection::stride]{};
        auto p=wire+i*projection::stride;
        p[35]=p[48]=1;
        loop.tick=0;parkedGuests=0;
        assert(!parking(wire));
        loop.tick=1;loop.checkReplies=1u<<i;
        auto calls=loop.recovery.calls;
        saveAccess={true,true};
        assert(parking(wire) && parkedGuests==(1u<<i) && !loop.checkReplies &&
               !saveAccess.permitted && !saveAccess.nativeBound);
        loop.tick=0;++areaKey; // already parked at the next map
        assert(!p[48] && !p[49]);
        for(unsigned local=0;local<count;++local)if(local!=i){
            five::local=local;
            p[48]=1; // each neutral frame carries a new LOST marker
            assert(parking(wire) && p[35]==1 && !p[48] && !p[49]);
        }
        five::local=0;p[48]=1;
        assert(loop.recovery.calls==calls+1 && roomNotice.calls==calls+1);
        p[49]=1;assert(!parking(wire));
        p[49]=0;p[0]=1;assert(!parking(wire));
        p[0]=0;five::local=i;assert(!parking(wire));
        five::local=0;p[35]=p[48]=0;assert(!parking(wire));
        wire[35]=wire[48]=1;assert(!parking(wire));
    }
    loop.tick=22;parkedGuests=0;five::capacity=5;
    for(seats=2;seats<=8;seats++)for(bool eu:{false,true})for(auto level:{"blood1","kelethin"}){
        pal=eu;st32(discAddr::dialogChannel(),7);
        areaKey=2166136261u;
        for(auto p=level;*p;++p)areaKey=(areaKey^*p)*16777619u;
        unsigned owner=seats-1;
        auto tail=owner<4?loop.tails[owner]:nativeProbe::extras[owner-4].tail;
        for(unsigned type:{1u,2u,3u,4u}){
            tail[0]=0;tail[2]=7;tail[3]=type==2?2:1;tail[1]=tail[3]+2;tail[4]=type;tail[5]=1;
            trackDialogue(owner,0);
            assert(dialogueIntent(tail) && !staleDialogue(owner,tail));
            if(type==2){
                tail[5]=0;
                assert(!dialogueIntent(tail));
                tail[5]=1;
            }
            loop.speaker=five::limit;loop.closingSeats=0;
            validated=staleMask=0;
            assert(staleDialogue(owner,tail) && approveDiscActions());
            assert(!tail[1] && !validated && staleMask==(1u<<owner));
            // Guest permits the action locally but must follow P1's denial.
            localSeat=1;trackDialogue(owner,0);
            tail[1]=tail[3]+2;--authoritySerial;
            assert(approveDiscActions() && !tail[1]);
            // Even denied intent bytes must agree, including the choice.
            tail[1]=tail[3]+2;--authoritySerial;tail[4]^=1;
            assert(!approveDiscActions());
            std::memset(tail,0,130);
            localSeat=0;
        }
    }
    for(seats=2;seats<=8;seats++){
        nativeProbe::extra.enabled=seats>4;
        trackDialogue(seats-1,0);
        retiredSpeaker(seats-1);
        assert(loop.speaker==0 && loop.closingSeats==(1u<<(seats-1))-1);
        for(unsigned i=0;i<seats-1;++i)trackDialogue(i,3);
        assert(loop.speaker==five::limit && !loop.closingSeats);
        trackDialogue(0,0);
        retiredSpeaker(seats-1);
        assert(!loop.speaker && loop.closingSeats==(1u<<(seats-1))-1);
        for(unsigned i=0;i<seats-1;++i)trackDialogue(i,3);
        assert(loop.speaker==five::limit && !loop.closingSeats);
    }
    unsigned char data[sizeof sd::events];
    for(bool eu:{false,true})for(seats=2;seats<=8;++seats){
        pal=eu;five::active=seats>4;sd::reset();
        for(unsigned i=4;i<8;++i){
            auto& x=nativeProbe::extras[i-4];
            x={};x.enabled=i<seats;x.index=i;
        }
        auto poll=[&](unsigned mask,bool expected){
            for(unsigned i=0;i<seats;++i)
                (i<4?loop.input[i]:nativeProbe::extras[i-4].pad)[1]=(mask>>i&1)*8;
            sd::begin(true);sd::extraSkip();
            st8(sd::skipAddress(),(mask&15)!=0); // native any-pad result
            sd::skip();
            assert(ld8(sd::skipAddress())==expected && sd::used==1 && sd::events[0].value==expected);
            assert(sd::finish());
            ++loop.tick;
        };
        for(unsigned i=seats;i--;)poll(1u<<i,i==0);
        sd::begin(true);assert(sd::finishScene() && sd::finish());
        poll(1,false); // held across clips
        poll(dialogueSeats(),false);
        poll(0,false);poll(1,true);
        sd::reset();
        poll(dialogueSeats()>>1,false);
        (seats>4?parkedGuests:retiredGuests)=1u<<(seats-1);
        poll(0,true);
        parkedGuests=retiredGuests=0;
        sd::reset();
    }
    five::active=false;
    for(seats=2;seats<=8;++seats)for(bool hostPal:{false,true})for(bool guestPal:{false,true})
    for(auto clip:{"blood1","kelethin"})for(unsigned skip:{0u,1u}){
        Cpu c{};
        auto scene=[&](bool host){
            pal=host?hostPal:guestPal;
            const unsigned name=host?0x100008:0x140008;
            std::strcpy(reinterpret_cast<char*>(g_ram+name),clip);
            set32(c.r[5],name);
            assert(!sd::open(c));
            const unsigned clock=pal?0x4515e0:0x44fce0;
            st32(clock,host?314:66);st8(clock+12,host?0:1);
            set32(c.r[30],host?0:1);
            sd::advance(c);
            assert(ld32(clock)==314 && !ld8(clock+12) && !c.r[30].w[0]);
            st8(clock+12,host?skip:1-skip);
            sd::skip();
            assert(ld8(clock+12)==skip);
            assert(sd::finishScene() && sd::finish());
        };
        sd::begin(true);
        scene(true);
        unsigned bytes=sd::used*sizeof(sd::Event);
        assert(sd::used==4);
        std::memcpy(data,sd::events,bytes);
        // A premature local trigger stays closed until P1 authorizes it.
        sd::begin(false);assert(sd::receive(data,0));
        assert(sd::open(c) && sd::finish() && sd::needsRefresh());
        ++loop.tick;
        // A slow client can still consume every cue in the same order.
        sd::begin(false);assert(sd::receive(data,bytes) && sd::finish());
        for(unsigned gap=0;gap<15;++gap){
            ++loop.tick;
            sd::begin(false);assert(sd::receive(data,0) && sd::finish() && sd::pending());
        }
        ++loop.tick;
        sd::begin(false);assert(sd::receive(data,0));
        scene(false);
        assert(!sd::pending());
        sd::begin(false);assert(sd::receive(data,bytes));
        scene(false);
        sd::begin(false);assert(!sd::receive(data,bytes-1));
        sd::begin(false);assert(sd::receive(data,bytes));
        assert(!sd::receive(data,bytes));
        assert(!sd::finishScene() && sd::finish() && sd::pending() && sd::needsRefresh());
        ++loop.tick;
        sd::begin(false);assert(sd::receive(data,0));
        scene(false);
        assert(!sd::pending() && sd::needsRefresh());
        // A repeated open or input callback cannot run a scene twice.
        sd::begin(false);assert(sd::receive(data,bytes));
        assert(!sd::open(c) && sd::open(c));
        sd::advance(c);
        sd::skip();
        assert(ld8(sd::skipAddress())==skip);
        st8(sd::skipAddress(),1);
        sd::skip();
        assert(!ld8(sd::skipAddress()));
        sd::advance(c);
        assert(c.r[30].w[0] && sd::finishScene() && !sd::finishScene());
        assert(sd::finish() && !sd::pending() && sd::needsRefresh());
        // Omitted clock poll, late native skip and delayed teardown.
        sd::begin(false);assert(sd::receive(data,bytes));
        assert(!sd::open(c) && !sd::finishScene() && sd::finish() && sd::pending());
        ++loop.tick;
        sd::begin(false);assert(sd::receive(data,0));
        if(skip){assert(!sd::finishScene());sd::skip();assert(ld8(sd::skipAddress()));}
        assert(sd::finishScene() && sd::finish() && !sd::pending());
        // A different scene is never authorized.
        sd::begin(false);assert(sd::receive(data,bytes));
        st8(c.r[5].w[0],'!');
        assert(sd::open(c) && !sd::finish());
        sd::reset();
        sd::begin(false);assert(sd::receive(data,bytes) && sd::finish());
        ++areaKey;++loop.tick;
        sd::begin(false);assert(sd::receive(data,0) && !sd::pending() && sd::finish());
    }
    sd::begin(false);assert(sd::receive(data,sizeof(sd::Event)) && sd::finish());
    for(unsigned n=1;n<=sd::cueWindow;n++){
        ++loop.tick;sd::begin(false);assert(sd::receive(data,0));
        assert(sd::finish()==(n<sd::cueWindow));
    }
    sd::reset();assert(!sd::pending());
    sd::begin(false);assert(sd::receive(data,0));
    assert(!sd::finishScene() && sd::finish());
    // Replay each ordered decision twice, once on P1 and once on a guest
    // whose local readiness differs. Restore each peer's independent FIFO.
    unsigned cases=0;
    for(seats=2;seats<=8;++seats)for(bool eu:{false,true})for(auto area:{1u,2u}){
        pal=eu;areaKey=area;localSeat=0;parkedGuests=0;
        st32(discAddr::inventoryChannel(),5);st32(discAddr::merchantChannel(),6);
        st32(discAddr::dialogChannel(),7);
        loop={};loop.actions.supported=true;
        for(unsigned i=0;i<seats;++i){
            unsigned actor=0x600000+i*0x1000;
            st32(actor+968,std::min(i,3u));
            std::memcpy(authorityHeroes::hero(i)+0x43d8,&actor,4);
            if(i>=4){
                auto& x=nativeProbe::extras[i-4];x={};
                x.index=i;x.actor=actor;x.enabled=true;
            }
        }
        auto guest=loop;
        auto tail=[](unsigned i){return i<4?loop.tails[i]:nativeProbe::extras[i-4].tail;};
        auto step=[&](unsigned busy,unsigned channel,unsigned expected){
            for(unsigned client=0;client<2;client++){
                if(client){std::swap(loop,guest);--authoritySerial;}
                localSeat=client;validated=0;
                loop.actions.reported=client?0:busy;
                ++loop.tick;
                for(unsigned i=0;i<seats;++i){
                    auto p=tail(i);
                    std::memset(p,0,130);
                    if(!channel)continue;
                    p[1]=10;p[2]=channel;p[3]=8;p[4]=channel==3?5:0;
                    p[5]=std::min(i,3u);
                }
                assert(approveDiscActions());
                for(unsigned i=0;i<seats;++i){
                    auto p=tail(i);
                    assert(expected?(p[1]==10 && p[2]==expected && p[5]==std::min(i,3u)):!p[1]);
                    if(!client)assert(bool(validated&(1u<<i))==bool(expected));
                }
                if(client)std::swap(loop,guest);
            }
            localSeat=0;
        };
        // Delayed inventory followed by merchant and checkpoint actions.
        step(255,5,0);step(0,6,5);step(0,3,6);step(0,0,3);
        for(unsigned i=0;i<seats;++i)tail(i)[1]=0;
        for(unsigned i=0;i<seats;++i){
            assert(loop.actions.pending[i].empty() && guest.actions.pending[i].empty());
            auto p=tail(i);
            // A sell must never affect a replacement item in the same slot.
            auto bag=authorityHeroes::hero(i)+0x130;
            bag[0x1200]=1;
            std::memset(p,0,130);p[1]=15;p[2]=6;p[3]=13;p[4]=1;
            p[5]=std::min(i,3u);p[16]=1;
            loop.actions.reported=1u<<i;
            assert(approveDiscActions() && !p[1]);
            ++loop.tick;++bag[0];loop.actions.reported=0;validated=0;
            assert(approveDiscActions() && !p[1] && !validated && loop.actions.pending[i].empty());
            // Missing actor: no adoption of the resident P4, bounded expiry.
            unsigned actor=authorityHeroes::read(authorityHeroes::hero(i)+0x43d8);
            std::memset(authorityHeroes::hero(i)+0x43d8,0,4);
            p[1]=4;p[2]=3;p[3]=2;p[4]=3;p[5]=std::min(i,3u);
            assert(approveDiscActions() && !p[1] && !validated);
            loop.tick+=30;
            assert(approveDiscActions() && !p[1] && !validated && loop.actions.pending[i].empty());
            std::memcpy(authorityHeroes::hero(i)+0x43d8,&actor,4);
            // An exit or ordered loss drops the old queue. Later commands
            // already in flight cannot act through a retired or parked hero.
            if(i)for(auto gone:{&loop.departing,&crashedGuests,seats>4?&parkedGuests:&retiredGuests}){
                loop.actions.reported=1u<<i;
                p[1]=4;
                assert(approveDiscActions() && !p[1] && loop.actions.pending[i].size()==1);
                ++loop.tick;
                loop.actions.reported=0;
                *gone=1u<<i;
                p[1]=4;
                assert(approveDiscActions() && !p[1] && !validated && loop.actions.pending[i].empty());
                *gone=0;
                ++loop.tick;
                assert(approveDiscActions() && !p[1] && !validated);
            }
            ++cases;
        }
    }
    assert(cases==140);
    std::puts("140 owner cases passed for host action ordering, replacement slots and bounded retries");
    areaKey=0;sd::begin(true);assert(sd::finishScene() && sd::finish() && !sd::used);
    areaKey=1;sd::begin(true);
    Cpu preview{};loop.presenting=true;sd::advance(preview);
    assert(sd::finish() && !sd::used);
    std::puts("US/EU cinematic recovery, skip, completion, 112 late dialogue denials and 2-8 seat retirement passed");
}
"""

if __name__ == "__main__":
    main()
