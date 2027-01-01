"""Exercise the SIO2 write path with synthetic data."""
import pathlib, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
src=(root/"runtime/src/iop/sio2.cpp").read_text()
def extract(start,end):
    a=src.index(start)
    return src[a:src.index(end,a)]
room_src=(root/"runtime/src/rta_room.cpp").read_text()
codec=room_src[room_src.index("void encode(unsigned char* sample)"):room_src.index("\n}\n\nvoid setupLocal")]
system=(root/"runtime/src/system.cpp").read_text()
refresh=system[system.index("static void refreshFolderSaveCache()"):system.index("bool load_state(const std::uint8_t *data")]
test="""
#include "ps2/rta_room.hpp"
#include "ps2/rta_campaign.hpp"
#include <algorithm>
#include <future>
#include <thread>
#include <cassert>
#include <vector>
#include <cstdio>
#include <cstdlib>
namespace ps2 { unsigned long long frames_run(){return 0;} }
unsigned publications=0;
bool diskOk=true;
bool ps2::commit_active_world(){++publications;return diskOk;}
namespace room=ps2::room;
namespace campaign=ps2::campaign;
ps2::room::Phase ps2::room::phase(){return playing;}
unsigned g_index;
std::deque<uint8_t> g_in,g_out;
void no_device(){assert(false);}
constexpr unsigned kPages=16384,kPageBytes=528,kBlockPages=16,kCardBytes=kPages*kPageBytes;
struct Card{
    campaign::Entry::DefeatImage defeats;
    std::vector<uint8_t> data;
    std::mutex lock;
    bool present=true,dirty=false,con=false;
    unsigned guest=0,nativeOwner=0,nativeEpoch=0;
    std::string guestIdentity;
    unsigned writes=0,reads=0,erases=0,quiet=0;
    size_t address=0;
    uint8_t term=0x55;
    uint8_t completion[1+0x2f8]{};
    std::string file="test";
} g_card;
""" + extract('std::uint8_t xor_of(', '\n}\n') + '\n}\n' + extract('struct SessionImage {','Dma g_dma') + extract('void memory_card(std::size_t','\n}\n') + """
}
void send(unsigned cmd,unsigned value=0){
    g_card.address=0;
    g_in={0x81,uint8_t(cmd),1,uint8_t(value)};
    g_out.assign(12,0);
    memory_card(0,12);
}
// Exercise the runtime framing with a deterministic stand-in for the EE
// producer. The game pair test runs the actual producer on each seat.
namespace framing {
using room::PrivateSave;
PrivateSave privateSave;
bool live=true;
unsigned localSeat;
struct { unsigned online; } usa;
const auto& layout(){return usa;}
unsigned ld8(unsigned){return 0;}
bool run(unsigned char* bytes,bool,unsigned player,bool){
    unsigned char command[]={3,4,2,(unsigned char)player,0,0};
    std::memcpy(bytes,command,6);
    return true;
}
""" + codec + """
}
namespace iop {
constexpr unsigned kRamSize=2<<20;
unsigned ram[kRamSize/4];
unsigned ram32(unsigned a){return ram[a/4];}
void set_ram32(unsigned a,unsigned v){ram[a/4]=v;}
namespace kernel {
struct Module {std::string name; unsigned base,size;};
const auto& modules(){
    static const std::vector<std::pair<int,Module>> mods={{3,{"MCMAN",0x23100,0x27364}}};
    return mods;
}
}
}
namespace cache_test {
namespace os { std::string env(const char*){return "isolated";} }
""" + refresh + """
void verify(){
    using namespace iop;
    set_ram32(0x23108,0x207);
    for(unsigned i=0;i<36;++i){
        set_ram32(0x40020+i*16,40+i);
        set_ram32(0x40024+i*16,0x37020+i*1024);
    }
    set_ram32(0x40038,1);
    set_ram32(0x40254,0);
    refreshFolderSaveCache();
    assert(ram32(0x40020)==40);
    set_ram32(0x40254,0x3fc20);
    refreshFolderSaveCache();
    assert(ram32(0x40020)==~0u && ram32(0x40030)==41 && ram32(0x40250)==~0u);
}
}
namespace os {
bool readonly=false;
std::string env(std::string key){return key=="RTA_SAVES"?"isolated":readonly?"1":"0";}
}
namespace iop::sio2 {
using Card=::Card;
""" + extract('bool record_completion(', '// every frame: the file is written') + """
}
namespace map_test {
using room::playing;
unsigned localSeat=0;
auto phase(){return playing;}
struct {bool running=true;unsigned menuButtons[3]{1,2,3};} loop;
namespace five {bool active=true;unsigned local=0;}
namespace nativeProbe {struct Actor{bool enabled=true;};Actor localExtra(){return {};}}
""" + room_src[room_src.index("bool mapOwner("):room_src.index("// The camera can poll outside the clone")] + """
void verify(){
    for(unsigned seat=0;seat<8;++seat){
        five::local=seat;localSeat=std::min(seat,3u);
        for(unsigned i=0;i<4;++i)assert(mapOwner(i)==(i==localSeat));
        assert(mapInput(32,1)==(seat<4?32:2));
        assert(mapInput(16,0)==(seat<4?16:1));
    }
}
}
namespace completion_test {
namespace comfort { struct {unsigned completed=0;} playClock; }
using namespace room;
Phase state=playing;
namespace nativeProbe { bool discMode=true; }
struct {bool campaignStarted=true;} loop;
unsigned localSeat=0,seats=4,difficulty=1,arena=0;
unsigned char g_ram[0x500000]{};
bool pal=false;
unsigned regional(unsigned us,unsigned eu){return pal?eu:us;}
namespace discAddr {
""" + '\n'.join(line for line in room_src.splitlines() if line.startswith(
    ("inline unsigned difficulty()", "inline unsigned versus()", "inline unsigned arena()", "inline unsigned arenaState()"))) + """
}
unsigned ld32(unsigned p){
    if(p==regional(0x4f719c,0x4f8a9c))return difficulty;
    if(p==regional(0x4f8f38,0x4fa838))return g_ram[p];
    return arena;
}
""" + room_src[room_src.index("void campaignComplete()"):room_src.index("static bool startDiscCampaign()")] + """
void verify(){
    map_test::verify();
    auto &c=g_card;
    for(localSeat=0;localSeat<4;++localSeat){
        saveAccess.enter(localSeat,seats);
        c.completion[0]=0;
        difficulty=1;g_ram[regional(0x4f8f38,0x4fa838)]=8;
        os::readonly=true;campaignComplete();os::readonly=false;
        arena=1;campaignComplete();arena=0;
        loop.campaignStarted=false;campaignComplete();loop.campaignStarted=true;
        state=idle;campaignComplete();state=playing;
        difficulty=2;campaignComplete();
        assert(!c.dirty && !c.completion[0]);
        difficulty=1;campaignComplete();
        assert(c.dirty && c.completion[0]==8 && saveAccess.temporary());
        c.dirty=false;campaignComplete();assert(!c.dirty);
        difficulty=2;g_ram[regional(0x4f8f38,0x4fa838)]=24;campaignComplete();
        assert(c.dirty && c.completion[0]==24 && saveAccess.temporary());
        c.dirty=false;saveAccess.leave();
    }
}
}
namespace publication_test {
namespace os {
struct FileLock {};
std::string env(std::string key){return key=="RTA_READONLY"?"0":"1";}
}
namespace comfort {struct {std::string snapshot(){return "captured";}} playClock;}
struct {void (*on_memcard_saved)()=nullptr;} g_options;
""" + extract("struct Card {","std::uint32_t g_send3") + """
Card g_card;
std::promise<bool> disk;
bool write_card_file(Card&,bool){assert(false);return false;}
bool rta_transfer(Card& card,bool save,const char* request=nullptr){
    if(!save){
        card.activeRun=request;
        card.data={12};
        return true;
    }
    bool ok=disk.get_future().get();
    assert(card.worldMount=="bound" && card.data[0]==12 && card.played=="captured");
    assert(card.nativeOwner==8 && card.guestIdentity=="owner");
    return ok;
}
""" + extract("struct NextMount {","\n#endif\n\nvoid load_card()") + extract("bool write_card(bool hurry", "\n}\n\n}") + """
}
void verify(){
    auto& c=g_card;
    c.file="test";
    c.present=true;
    nextMount.prepare(c);
    assert(!nextMount.take("active-prefix 1 -",c));
    nextMount.invalidate();
    assert(!nextMount.take("active-prefix 0 -",c));
    nextMount.work.wait();
    nextMount.prepare(c);
    assert(nextMount.take("active-prefix 0 -",c));
    assert(!nextMount.take("active-prefix 0 -",c));
    for(bool ok:{false,true}){
        c.dirty=true;
        c.data[0]=12;
        c.worldMount="bound";
        c.nativeOwner=8;
        c.guestIdentity="owner";
        room::saveAccess.network=true;
        room::roomNotice.store("Saving...");
        disk=std::promise<bool>{};
        if(ok)assert(write_card(false,true)); // quiet-period writer already running
        assert(write_card(false,true,true));
        c.data[0]=7;
        c.worldMount.clear();
        c.guestIdentity.clear();
        room::saveAccess.network=false;
        write_card(false,true);
        assert(c.publishing && std::string(room::roomNotice.load())=="Saving...");
        disk.set_value(ok);
        c.publication.wait();
        if(ok)write_card(false); // explicit shutdown drain
        else write_card(false,true);
        assert(!c.publishing && c.dirty==!ok);
        assert(std::string(room::roomNotice.exchange(nullptr))==
               (ok?"Checkpoint saved":"Checkpoint save failed - try again"));
    }
}
}
int main(){
    publication_test::verify();
    for(bool pal:{false,true}){completion_test::pal=pal;completion_test::verify();}
    cache_test::verify();
    auto &s=ps2::room::saveAccess;
    auto &c=g_card;
    c.data.assign(kCardBytes,17);
    ps2::campaign::kelethin.select(true);
    send(0x82);send(0x42,99);
    assert(sessionImage.select(c,false)[0]==99 && c.data[0]==17 && !c.dirty);
    ps2::campaign::kelethin.select(false);
    ps2::campaign::kelethin.select(true);
    assert(sessionImage.select(c,false)[0]==17);
    c.con=true;
    s.enter(1,2);
    s.open(0);
    s.confirm(0);
    send(0x42,94);
    assert(sessionImage.select(c,false)[0]==94 && c.data[0]==17 && !c.dirty);
    assert(!c.guest);
    room::lobbyState.character.assign(32,'G');
    s.open(1);
    s.confirm(1);
    sessionImage.select(c,true);
    assert(c.guest==1 && c.guestIdentity==std::string(32,'G'));
    s.leave();
    assert(sessionImage.select(c,false)[0]==17);
    c.con=false;
    ps2::campaign::kelethin.select(false);
    send(0x42,18);assert(c.dirty && c.data[0]==18);
    c.dirty=false;
    // All logical owners use one of four physical browser slots. Reuse the
    // same card and alternate campaigns to expose stale staged writes.
    for(bool con : {false,true})for(unsigned owner=1;owner<=8;++owner){
        ps2::campaign::kelethin.select(con);
        c.con=con;
        const unsigned slot=std::min(owner-1,3u);
        const auto marker=uint8_t((con?60:30)+owner);
        c.data[0]=18;
        room::lobbyState.character.assign(0x4c30,char('A'+owner));
        s.enter(slot,4,owner);
        s.open(slot);
        s.confirm(slot);
        send(0x42,44); // no owner binding
        assert(!c.dirty && c.data[0]==18);
        s.open(slot);
        s.confirm(slot);
        s.nativeBound=true;
        room::nativeEvents.store(512);
        send(0x42,44); // mismatch
        assert(!c.dirty && c.data[0]==18);
        room::nativeEvents.store(0);
        for(auto outcome:{0,2}){
            s.open(slot);
            s.nativeBound=true;
            s.confirm(slot);
            send(0x42,44);
            assert(!c.dirty && c.data[0]==18);
            if(outcome)room::privateSave.defer(outcome);
            s.resetBrowser(); // disconnect or cancel
            room::privateSave.defer(1);
            assert(!c.dirty && c.data[0]==18);
        }
        // A mismatch or campaign switch after staging and before the
        // browser's success callback must also leave the original intact.
        for(bool mismatch:{true,false}){
            s.open(slot);
            s.nativeBound=true;
            s.confirm(slot);
            send(0x42,marker);
            if(mismatch)room::nativeEvents.store(512);
            else ps2::campaign::kelethin.select(!con);
            room::privateSave.defer(1);
            assert(!c.dirty && c.data[0]==18);
            s.resetBrowser();
            room::nativeEvents.store(0);
            ps2::campaign::kelethin.select(con);
        }
        s.open(slot);
        s.nativeBound=true;
        s.confirm(slot);
        send(0x42,marker);
        assert(!c.dirty);
        room::privateSave.defer(1);
        assert(c.dirty && c.nativeOwner==owner && c.nativeEpoch==s.nativeEpoch &&
               c.guest==slot && c.data[0]==marker && c.guestIdentity==std::string(40,char('A'+owner)));
        c.dirty=false;
        s.leave();
    }
    ps2::campaign::kelethin.select(false);
    c.con=false;
    // AUTH3 covers standard two-to-four-player rooms and extended rooms.
    // Freeze a prior committed image across an erase, interrupted write,
    // recovery before the next command, and the eventual browser result.
    for(bool con:{false,true})for(unsigned players=2;players<=8;++players)
    for(unsigned peer=0;peer<players;++peer){
        const unsigned slot=std::min(peer,3u),owner=players>4?peer+1:0;
        c.con=con;
        ps2::campaign::kelethin.select(con);
        room::lobbyState.character.assign(0x4c30,char('A'+peer));
        s.enter(slot,std::min(players,4u),owner);
        s.authoritative=true;
        auto begin=[&](){
            s.open(slot,0x88d3a0);
            s.nativeBound=owner!=0;
            s.confirm(slot);
        };
        auto fast=[&](){return room::fastCheckpoint(room::playing,3,slot);};
        room::discBrowserActive=true;
        assert(!fast());
        begin();
        assert(fast() && !room::fastCheckpoint(room::playing,2,slot));
        assert(!room::fastCheckpoint(room::playing,3,slot^1));
        assert(!room::fastCheckpoint(room::failed,3,slot));
        room::nativeEvents.store(512);
        assert(!fast());
        room::nativeEvents.store(0);
        if(owner){
            s.nativeBound=false;
            assert(!fast());
            s.nativeBound=true;
        }
        s.setRecovering(true);
        assert(!fast());
        s.setRecovering(false);
        assert(!fast());
        begin();
        room::discBrowserActive=false;
        assert(fast());
        room::privateSave.stage=room::PrivateSave::active;
        room::privateSave.owner=slot;
        assert(fast()==(owner==0));
        room::waitingForSave=true;
        assert(!fast());
        room::waitingForSave=false;
        room::privateSave.queued=true;
        assert(!fast());
        room::privateSave.clear();
        s.resetBrowser();
        c.dirty=true;
        c.data[0]=17;c.data[1]=23;
        auto prior=c.data;
        auto priorIdentity=c.guestIdentity;
        // Losing any other guest invalidates an overwrite, including
        // after the final card command. A cached pre-loss report, a
        // second loss or browser restart must never unlock that write.
        if(players>2 || !peer){
            begin();
            send(0x82);
            send(0x42,88);
            s.guestLost();
            room::discBrowserActive=true;
            assert(!fast());
            room::discBrowserActive=false;
            assert(s.temporary() && s.interrupted && !s.nativeBound);
            assert(!s.survivorCheck(true));
            s.guestLost();
            assert(!s.survivorCheck(true));
            assert(!s.survivorCheck(false));
            assert(s.survivorCheck(true));
            assert(!room::privateSave.defer(1));
            assert(c.data==prior && c.guestIdentity==priorIdentity);
            s.guestLost();
            begin();
            assert(s.temporary() && s.interrupted);
            assert(!s.survivorCheck(false));
            assert(!s.survivorCheck(false));
            s.setRecovering(true);
            assert(s.survivorCheck(true));
            begin();
            assert(s.temporary());
            s.setRecovering(false);
            assert(s.temporary());
            assert(!room::privateSave.defer(1));
            assert(c.data==prior && c.guestIdentity==priorIdentity);
        }
        for(unsigned kind=0;kind<3;++kind){
            begin();
            assert(!s.temporary());
            send(0x82);
            assert(c.data==prior && c.dirty);
            s.setRecovering(true);
            if(kind==1)send(0x42,83);
            s.setRecovering(false);
            assert(s.temporary());
            if(kind!=2)send(0x42,84);
            assert(!room::privateSave.defer(1));
            assert(c.data==prior && c.dirty && c.guestIdentity==priorIdentity);
            assert(room::roomNotice.exchange(nullptr));
        }
        c.dirty=false;
        begin();send(0x42,80);
        assert(!room::privateSave.defer(2) && c.data==prior && !c.dirty);
        room::roomNotice.store("Saving...");
        begin();send(0x42,81);
        assert(c.data==prior && !c.dirty);
        assert(!room::privateSave.defer(1));
        assert(c.data[0]==81 && c.data[1]==23 && c.dirty);
        const auto bound=owner?owner:(slot?slot+1:0);
        assert(c.nativeOwner==bound && c.nativeEpoch==(bound?s.nativeEpoch:0));
        assert(c.guest==slot);
        assert(c.guestIdentity==std::string(bound?40:0,char('A'+peer)));
        assert(std::string(room::roomNotice.exchange(nullptr))=="Saving...");
        // A failed publication is local. Never queue a room transition
        // or report success on the strength of the disc's card write.
        unsigned before=publications;
        diskOk=false;
        begin();send(0x42,82);
        assert(!room::privateSave.defer(1));
        assert(publications==before+1 && !room::privateSave.queued);
        assert(std::string(room::roomNotice.exchange(nullptr)).find("failed")!=std::string::npos);
        diskOk=true;
        c.dirty=false;
        s.leave();
        assert(!s.authoritative && !s.temporary());
    }
    ps2::campaign::kelethin.select(false);
    c.con=false;
    // Slot 2 is free for the writer but occupied for the observer.
    // The observer must never evaluate its own overwrite decision.
    for(bool native : {false,true})for(unsigned owner=0;owner<4;owner++)for(unsigned result : {1u,2u}){
        room::PrivateSave sessions[4];
        unsigned char marker[8]{};
        for(unsigned i=0;i<4;i++){
            s.enter(i,4);
            auto& menu=sessions[i];
            assert(menu.step(owner,true)==(i==owner?room::PrivateSave::browse:room::PrivateSave::cancelled));
            assert(menu.stage==room::PrivateSave::idleSave && !menu.needsService() && !menu.defer(result));
            assert(menu.step(owner)==room::PrivateSave::wait);
            assert(menu.stage==room::PrivateSave::capture && !menu.defer(result));
            menu.stage=room::PrivateSave::active;
            auto step=menu.step(owner);
            if(i==owner){
                assert(step==room::PrivateSave::browse);
                assert(menu.defer(result));
                menu.send(marker,i);
                if(native){
                    framing::localSeat=i;
                    framing::encode(marker);
                    assert(marker[6]==0xd4 && marker[7]==result && marker[3]==i);
                }
            }else{
                assert(step==room::PrivateSave::wait && room::waitingForSave);
                assert(!menu.defer(result));
            }
        }
        for(unsigned i=0;i<4;i++){
            s.enter(i,4);
            auto& menu=sessions[i];
            unsigned char copy[8];
            std::memcpy(copy,marker,8);
            if(native){
                framing::privateSave=menu;
                framing::decode(copy,(owner+1)%4);
                assert(!framing::privateSave.command[0]);
            }
            menu.receive(copy,(owner+1)%4);
            assert(menu.step(owner)==room::PrivateSave::wait);
            std::memcpy(copy,marker,8);
            if(native){
                framing::decode(copy,owner);
                assert(framing::privateSave.command[0]==3 && framing::privateSave.command[3]==owner);
                menu=framing::privateSave;
            }
            menu.receive(copy,owner);
            assert(menu.stage==room::PrivateSave::restore);
            assert(menu.step(owner)==room::PrivateSave::wait);
            menu.stage=room::PrivateSave::exiting;
            assert(menu.step(owner)==(result==1?room::PrivateSave::saved:room::PrivateSave::cancelled));
            assert(!menu.defer(result) && !copy[0] && !copy[1]);
            menu.clear();
            assert(!room::waitingForSave);
        }
    }
    for(unsigned local=0;local<4;++local){
        s.enter(local,4);
        c.data.assign(kCardBytes,10+local);
        c.dirty=false;
        for(unsigned peer=0;peer<5;++peer){
            if(peer==local)continue;
            s.open(peer);s.confirm(peer);
            assert(s.watching());
            send(0x82);send(0x42,93);send(0x43);
            assert(g_out[4]==93 && !c.dirty && c.data[0]==10+local && c.data[1]==10+local);
        }
        s.open(local);send(0x43);
        assert(!s.watching() && g_out[4]==10+local);
        s.confirm((local+1)%4);send(0x42,99);
        assert(!c.dirty && c.data[0]==10+local);
        s.open(local);s.confirm(local);send(0x42,42);
        assert(c.dirty && c.data[0]==42 && c.data[1]==10+local);
        auto pending=c.data;
        s.open((local+1)%4);send(0x82);send(0x42,12);
        assert(c.dirty && pending==c.data);
        s.resetBrowser();send(0x42,90);assert(pending==c.data);
        s.leave();send(0x42,11);assert(c.data[0]==11);
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    p=pathlib.Path(tmp)/"privacy.cpp"
    p.write_text(test)
    exe=p.with_suffix(".exe")
    compiler=root/"tools/portable/llvm-mingw/bin/clang++.exe"
    subprocess.run([compiler if compiler.exists() else "c++",*(["-static"] if compiler.exists() else []),"-std=c++20","-I",root/"runtime/include",p,"-o",exe],check=True)
    subprocess.run([exe],check=True)
    print("RTA and CON P1-P8 native ownership, cancellation, mismatch, campaign switch, mirrored erase/write and offline writes passed")
