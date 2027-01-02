#include <source_location>
#include <bit>
#include "kernel.hpp"
#include "dmac.hpp"
#include "hw.hpp"
#include "gs/gs.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
using SOCKET=int;
constexpr int INVALID_SOCKET=-1;
static auto GetTickCount64(){
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
#endif
#include "ps2/rta_room.hpp"
#include "ps2/rta_new_gear.hpp"
#include "ps2/rta_inventory_models.hpp"
#include "ps2/rta_keys.hpp"
#include "ps2/rta_fifth.hpp"
#include "ps2/rta_campaign.hpp"
#include "ps2/disc.hpp"
#include "ps2/rta_drop.hpp"
#include "engine/nine_slice.hpp"
#include "ps2/rta_archive.hpp"
#include "ps2/content.hpp"
#include "ps2/rta_skills.hpp"
#include "ps2/rta_items.hpp"
#include "iop/sio2.hpp"
#include "ps2/system.hpp"
#include "ps2/generated.hpp"
namespace ps2 { bool roomDatagram(Cpu&,bool); bool interpretRoomChecksum(Cpu&); bool interpretRoomCharacterChecks(Cpu&); bool interpretRoomSlice(Cpu&, unsigned, unsigned, unsigned, unsigned); }
#include "ps2/os.hpp"
#include <chrono>
#include <thread>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <vector>
#include <deque>
#include "ps2/memory.hpp"
#include <cstdio>
#include <cstring>
#include <cstdint>

#include <cstdlib>
#include "champions/room_simulation.hpp"
#include "ps2/rta_five.hpp"
#include "ps2/rta_fifth_hero.hpp"

// LAN uses TCP. Internet rooms use a same-user pipe to the launcher.
namespace ps2::room {
namespace authorityRecovery { void receive(unsigned reasons,unsigned bags); void reset(); }
namespace scriptDecision { void reset(); bool pending(); }
namespace questDecision { void reset(); bool pending(); }
namespace transaction { bool pickup(unsigned kind,unsigned seat,unsigned key); }
namespace {
bool useUsSimulation=false;
constexpr unsigned port = 20973;
#ifdef _WIN32
constexpr int sendFlags=0;
#else
constexpr int sendFlags=MSG_NOSIGNAL;
#endif
SOCKET listener = INVALID_SOCKET, peer = INVALID_SOCKET;
Phase state = idle;
static unsigned transferPercent = 0;
bool hosting = false;
std::string endpoint;
unsigned long long deadline = 0;
unsigned sequence = 0, areaSamples = 0;
#ifdef _WIN32
HANDLE bridge=INVALID_HANDLE_VALUE;
#else
int bridge=-1;
constexpr int INVALID_HANDLE_VALUE=-1;
#endif
bool managed=false, loadingArea=false;
bool hostAuthority=false;
unsigned authoritySerial=0;
constexpr unsigned authorityLimit=65536;

unsigned areaKey=0;
// Set by the failing operation, consumed once by fail(). Only string literals
// cross from the simulation thread to the window.
const char *problem=nullptr;
constexpr const char *areaProblem="Area sync failed - rejoin from title";
constexpr const char *commandProblem="Action sync failed - rejoin from title";
constexpr const char *itemProblem="Item sync failed - rejoin from title";
constexpr const char *inputProblem="Input sync failed - rejoin from title";
constexpr const char *timeoutProblem="Room timed out - rejoin from title";
constexpr const char *linkProblem="Connection lost - rejoin from title";
unsigned seats=2, occupied=0, localSeat=0, invitation=0;
// Reports identify the room participant, even while the simulation is
// temporarily presenting a different hero in the fourth physical slot.
static unsigned participant(){return (five::active?five::local:localSeat)+1;}
static unsigned partySize(){return five::active?five::capacity:seats;}
// Stable wire indices survive area changes. Only retire a guest after
// both native exit commands have run and the disc has closed its row.
unsigned retiredGuests=0;
unsigned crashedGuests=0;
// Keep logical seats stable after an ordered loss. The original four-row
// exit dispatcher cannot remove a projected actor without changing owners.
unsigned parkedGuests=0;
unsigned activeSeats(){return ((1u<<seats)-1)&~retiredGuests;}
bool returningGuest=false;
// Same-machine peers can start hundreds of emulated frames apart. Match only
// siblings using the same edition's user save directory and per-room link.
// A remote participant supplies neither a path nor serialized machine bytes.
namespace fs = std::filesystem;
struct LocalPeer {
    fs::path base;
    bool active=false;
    fs::path file(const char* suffix) const { auto p=base; p+=suffix; return p; }
    void clear(){
        std::error_code ec;
        if(!base.empty()) for(auto ext:{".join",".host",".state",".skip",".hash"})
            fs::remove(file(ext),ec);
        *this={};
    }
};
LocalPeer siblings[4];
struct Cleanup {
    ~Cleanup(){ for(auto& p:siblings)p.clear(); }
} cleanup;
unsigned localTick=0;
bool checkpointDue=false;
// Shared runtime, separate disc layouts. Only trusted local profile data
// selects these fields. The wire carries seat numbers and item indices.
namespace discAddr {
inline unsigned tick(){return regional(0x4027ac,0x4040ac);}
inline unsigned inventoryChannel(){return regional(0x866d18,0x869718);}
inline unsigned players(){return regional(0x4d8ae0,0x4da3e0);}
inline unsigned inventoryCases(){return regional(0x537cc0,0x539fb0);}
inline unsigned seed(){return regional(0x404464,0x405d64);}
inline unsigned browser(){return regional(0x88d3a0,0x88fda0);}
inline unsigned session(){return regional(0x402790,0x404090);}
inline unsigned difficulty(){return regional(0x4f719c,0x4f8a9c);}
inline unsigned stock(){return regional(0x866e78,0x869878);}
inline unsigned merchantChannel(){return regional(0x86a6a0,0x86d0a0);}
inline unsigned dialogChannel(){return regional(0x8e2e94,0x8e5894);}
inline unsigned testGem(){return regional(0x3fd050,0x3fe950);}
inline unsigned versus(){return regional(0x4f711c,0x4f8a1c);}
inline unsigned arena(){return regional(0x4f7120,0x4f8a20);}
inline unsigned arenaState(){return regional(0x4f7124,0x4f8a24);}
inline unsigned epoch(){return regional(0x4027cc,0x4040cc);}
inline unsigned inventoryHandler(){return regional(0x1bfdb0,0x1c0ac0);}
inline unsigned pads(){return regional(0x41bfd8,0x41d8d8);}
inline unsigned padMirror(){return regional(0x4028d0,0x4041d0);}
inline unsigned actor(){return regional(0x4027bc,0x4040bc);}
inline unsigned config(){return regional(0x402a30,0x404330);}
inline unsigned levels(){return regional(0x53d6b8,0x53fbc8);}
inline unsigned levelsEnd(){return regional(0x53da70,0x53ff80);}
inline unsigned party(){return regional(0x4d8af0,0x4da3f0);}
}

namespace nativeProbe {
struct Layout {
    unsigned producer, online, count, records, table, selector, handler, cases, record;
};
constexpr Layout usa{0x1de06c,0x402791,0x4027c4,0x5bf838,0x5d1498,
                     0x86ac40,0x1d8ca0,0x53c350,0x4d8af0};
constexpr Layout eu{0x1dee14,0x404091,0x4040c4,0x5c2238,0x5d3e98,
                    0x86d640,0x1d99b0,0x53e640,0x4da3f0};
const Layout* profile(){
    if(destinationAddress==0x41b6d0)return &usa;
    if(destinationAddress==0x41cfd0)return &eu;
    return nullptr;
}
const Layout& layout(){return profile()==&eu ? eu : usa;}
bool enabled(){
    static const auto mode=os::env("RTA_NATIVE_PROBE");
    return (mode=="1" || mode=="save") && profile() && !ld8(profile()->online);
}
template<unsigned N> struct Preserve {
    unsigned at;
    unsigned char bytes[N];
    explicit Preserve(unsigned address):at(address){std::memcpy(bytes,g_ram+at,N);}
    ~Preserve(){std::memcpy(g_ram+at,bytes,N);}
};
bool live=false, gameplay=false, extended=false, hostEvents=false;
unsigned drained=0;
bool datagrams=false;
// Reliable relay carries one BD3F sample per seat. Keep independent codec
// history for outgoing input and the delayed, ordered playback of each seat.
// Max 121 text bytes (31DE70), five bytes of chat metadata and
// the two-byte 13DB38 header. The BD3F tail adds two more bytes.
constexpr unsigned commandBytes=128, tailBytes=commandBytes+2, discStride=48+tailBytes;
struct Predictor {
    unsigned char bytes[76]{};
    unsigned axis(unsigned k) const {return bytes[16*((k+2)%4)+4];}
};
// Keep the fifth input outside the four
// disc rows, including its compression history and previous pad state.
struct ExtraActor {
    // The disc checkpoint stores yaw and XYZ separately from the hero
    // payload. Snapshot them when the checkpoint is made, before walking
    // away or opening the private save browser.
    struct CheckpointAnchor {
        unsigned char bytes[14]{};
        bool valid=false;
        void capture(unsigned actor){
            valid=false;
            if(!fifth::melee::valid(actor) || ld32(actor+968)!=3)return;
            for(unsigned offset:{16u,20u,24u})
                if(!(std::abs(std::bit_cast<float>(ld32(actor+offset)))<1e6f))return;
            std::memcpy(bytes,g_ram+actor+56,2);
            std::memcpy(bytes+2,g_ram+actor+16,12);
            valid=true;
        }
        bool write(unsigned dest) const {
            if(!valid || dest<sizeof bytes || dest>kRamSize)return false;
            std::memcpy(g_ram+dest-sizeof bytes,bytes,sizeof bytes);
            return true;
        }
    } checkpoint;
    bool localView=false;
    int thread{};
    unsigned callerStack{};
    unsigned short actorView{};
    unsigned promptFade{},promptStyle{};
    unsigned char promptText[512]{};
    bool enabled=false;
    bool inventoryReady=false;
    bool raceReady=false;
    Predictor predictor{};
    unsigned char wire[36]{},pad[8]{},controller[88]{},hero[0x4c30]{};
    unsigned char tail[tailBytes]{};
    unsigned short view{};
    unsigned actor=0,updates=0,buttons[2]{},automatic=0,pending=0;
    unsigned short reviveDelay=240;
    bool respawned=false;
    bool partyDefeated=false;
    bool gateReturn=false;
    bool gatePending=false,gateBorrowed=false;
    unsigned displacedActor=0;
    unsigned requestedId=0;
    bool pickupPressed=false;
    bool stepping=false;
    unsigned index=4;
};
std::array<ExtraActor,4> extras{};
auto& extra=extras.front();
struct GateReplay {
    enum Phase { ready, outbound, returning, finished } phase=ready;
    unsigned anchors=0;
};
static GateReplay gateReplay;
// Persist through a checkpoint reload, but never across rooms.
struct WipeReplay {
    enum Phase { ready, falling, down, recovered } phase=ready;
    unsigned stable=0;
};
static WipeReplay wipeReplay;
static ExtraActor& localExtra(){
    return extras[five::local>=4?five::local-4:0];
}
struct Session {
    unsigned short camera=0, rawView[4]{};
    bool captureCamera(){
        unsigned object=ld32(regional(0x4f8450,0x4f9d50u));
        camera=0;
        if(object<0x100000 || object>0x1ffff96 || (object&3))return true;
        constexpr unsigned fp=0x1ffb000;
        Preserve<4> saved(fp+0x13e8);
        Cpu c{};
        c.budget=1000;
        set32(c.r[30],fp);set32(c.r[29],fp);
        set32(c.r[4],object);set32(c.r[16],regional(0x4f8450,0x4f9d50u));
        set32(c.r[31],regional(0x13346c,0x13347cu));
        call(c,regional(0x207450,0x208120u),0);
        if(c.pc!=regional(0x13346c,0x13347cu) || !interpretRoomSlice(c,regional(0x13346c,0x13347cu),regional(0x1334a0,0x1334b0u),0x4428ee72,0))return false;
        camera=ld16(fp+0x13e8);
        return true;
    }
    Predictor outgoing, incoming[4];
    unsigned sent=0,played=0;
    unsigned localMask=0;
    unsigned char roster[4][8]{};
    bool begin(){
        *this={};
        if(seats<1 || seats>4 || localSeat>=seats)return false;
        // 13E6B0 initializes both the global codec and the per-peer
        // histories. Only borrow these rows during room negotiation.
        Preserve<320> globalHistory(regional(0x5bf6f8,0x5c20f8u));
        const unsigned config=discAddr::config();
        Preserve<0x13c> cfg(config);
        Preserve<4> count(layout().count);
        Preserve<4*0x44e0> rows(layout().records);
        std::memset(g_ram+layout().records,0,sizeof rows.bytes);
        st8(config+7,seats);st8(config+9,localSeat);
        for(unsigned i=0;i<seats;++i){
            for(unsigned j=0;j<4;++j)st8(config+0x10b+i*4+j,j==3?i+1:0);
            st32(config+0x12c+i*4,0x100+i);
        }
        Cpu cpu{};
        set32(cpu.r[3],0x400000);
        if(!interpretRoomSlice(cpu,regional(0x1375e0,0x1375f0u),regional(0x13767c,0x13768cu),regional(0x6478e913,0xe9d85e13u),0) || ld32(layout().count)!=seats)return false;
        for(unsigned i=0;i<seats;++i){
            unsigned row=layout().records+i*0x44e0;
            if(ld32(row)!=i+1 || ld32(row+4)!=0x100+i || ld8(row+0x44d4)!=(i==localSeat))return false;
            std::memcpy(roster[i],g_ram+row,8);
        }
        if(!initHistory())return false;
        for(unsigned i=0;i<seats;++i){
            unsigned base=layout().records+i*0x44e0+16;
            for(unsigned k=0;k<4;++k)
                if(ld32(base+16*k+8)!=0x43000000)return false;
            std::memcpy(incoming[i].bytes,g_ram+base,76);
        }
        outgoing=incoming[localSeat];
        for(auto& actor:extras)actor.predictor=incoming[3];
        // Query the actual disc roster while its temporary rows are installed.
        // 13E150 returns true for out-of-range seats, so only query active ones.
        for(unsigned i=0;i<seats;++i){
            Cpu query{};query.budget=256;
            set32(query.r[4],i);set32(query.r[31],0x100000);
            call(query,regional(0x13e150,0x13e198u),0);
            if(query.pc!=0x100000 || query.r[2].w[0]>1){localMask=0;break;}
            localMask|=query.r[2].w[0]<<i;
        }
        if(localMask!=(1u<<localSeat))localMask=0;
        return true;
    }
    // Initialize the game's local repack and prediction histories before
    // the first confirmed tick, never in the middle of an input window.
    bool initHistory(){
        constexpr unsigned sp=0x1fff000;
        Preserve<512> stack(sp-512);
        Cpu init{};init.budget=10000;
        set32(init.r[29],sp);set32(init.r[31],0x100000);
        call(init,regional(0x13e6b0,0x13e6c8u),0);
        return init.pc==0x100000;
    }
    // Called only with temporary rows installed. The original update loop
    // scans the 256-frame ring and advances the window only for a full party.
    bool ready(unsigned frame){
        constexpr unsigned sp=0x1ffc000;
        Preserve<9320> stack(sp);
        st32(discAddr::tick(),frame);st32(sp+5072,0);
        Cpu c{};
        set32(c.r[30],sp);set32(c.r[10],0x400000);set32(c.r[12],layout().count);
        set32(c.r[13],seats);set32(c.r[14],1);set32(c.r[18],layout().records);
        return interpretRoomSlice(c,regional(0x1342e0,0x1342f0u),regional(0x134380,0x134390u),regional(0xfad68d4c,0xd908524cu),0) && ld32(sp+5072)==1;
    }
    bool sample(unsigned id,unsigned frame,Predictor& history,unsigned char *wire,unsigned char *pad,bool send,unsigned char *tail=nullptr,const unsigned short *heading=nullptr,unsigned char *encoder=nullptr){
        constexpr unsigned stack=0x1fff000,data=stack+32;
        Preserve<0x2100> scratch(stack-8192);
        std::memset(g_ram+stack-8192,0,0x2100);
        unsigned row=layout().records+id*0x44e0,peer=id?0:1;
        unsigned slot=row+0xac+(frame&255)*24;
        // A lone host has no remote decoder. Keep the normal online frame
        // number, command tail and input delay, with uncompressed pad bytes.
        if(seats==1 && wire){
            const unsigned tag=0xff010110;
            if(send){
                std::memset(wire,0,36);
                const unsigned magic=0xbd3f;
                std::memcpy(wire,&magic,4);
                std::memcpy(wire+4,&frame,4);
                std::memcpy(wire+8,&tag,4);
                std::memcpy(wire+12,pad,8);
                std::memset(wire+24,255,4);
            }else{
                if(std::memcmp(wire+4,&frame,4) || std::memcmp(wire+8,&tag,4))return false;
                std::memcpy(pad,wire+12,8);
                st32(slot,frame);
                std::memcpy(g_ram+slot+4,pad,8);
            }
            return true;
        }
        auto prepare=[&](bool build){
            st32(discAddr::tick(),frame-1);st32(discAddr::epoch(),frame-1);
            for(unsigned i=0;i<seats;++i){
                unsigned base=layout().records+i*0x44e0;
                st8(base+0x44d4,i==(build?id:peer));
                st32(base+92,frame);st32(base+0x44bc,frame-1);
            }
            std::memcpy(g_ram+row+16,build && encoder?encoder:history.bytes,76);
        };
        prepare(true);
        // A two-bit direction per axis lets us rebuild a canonical packet
        // before decoding. Never run the parser on arbitrary network bytes.
        if(send && wire)wire[34]=0;
        if(!wire)std::memcpy(g_ram+slot+6,pad+2,4);
        else for(unsigned k=0;k<4;++k){
            unsigned prior=history.axis(k);
            unsigned index=history.bytes[16*((k+2)%4)];
            if(index>8)return false;
            unsigned step=ld16(regional(0x402860,0x404160u)+index*2);
            if(!step)return false;
            if(send)wire[34]|=(pad[k+2]+step<=prior?1:pad[k+2]>=prior+step?2:0)<<(k*2);
            unsigned dir=(wire[34]>>(k*2))&3;
            if(dir==3)return false;
            st8(slot+6+k,send?pad[k+2]:dir==1?0:dir==2?255:prior);
        }
        unsigned n=tail?tail[1]:0;
        if(n){
            if(n<2 || n>commandBytes || tail[0])return false;
            st32(slot+16,0);st32(slot+20,n);st32(row+0x44ac,n);
            std::memcpy(g_ram+row+0x24ac,tail+2,n);
        }
        if(heading)st32(slot+12,int(short(*heading)));
        std::memcpy(g_ram+slot+4,send?pad:wire+12,2);
        Cpu cpu{};
        set32(cpu.r[29],stack);set32(cpu.r[31],0x100000);
        set32(cpu.r[4],peer);set32(cpu.r[5],frame);set32(cpu.r[6],frame);
        set32(cpu.r[7],0xbd3f);set32(cpu.r[8],id);set32(cpu.r[9],row+16);
        if(!roomDatagram(cpu,true))return false;
        unsigned size=cpu.r[8].w[0], header=size-(n?n+2:0);
        if(header!=28 && !(heading && header==32))return false;
        unsigned out=cpu.r[7].w[0];
        if(out<stack-8192 || out>stack-size || ld32(out)!=0xbd3f || ld32(out+4)!=frame ||
           ld8(out+8)!=(((1u<<seats)-1)<<4|id) || ld32(out+header-4)!=0xffffffffu)return false;
        // The fixed relay envelope keeps the terminator at 24. As with
        // the axes, rebuild the variable bits locally before parsing.
        if(send && wire){
            std::memcpy(wire,g_ram+out,24);
            std::memset(wire+24,255,4);
        }else if(!send && (std::memcmp(wire,g_ram+out,24) || std::memcmp(wire+24,g_ram+out+header-4,4)))return false;
        if(n && std::memcmp(g_ram+out+header,tail,n+2))return false;
        std::memcpy(g_ram+data,g_ram+out,size);
        st32(row+0x44ac,0);
        if(n)std::memset(g_ram+row+0x24ac,0,n);
        // 137ED8 operates on a private copy at FP+13A0. Keep this
        // before the reader reuses the stack. The encoder tracks both
        // the raw previous angle and the last transmitted angle.
        if(encoder)std::memcpy(encoder,g_ram+stack-0x14c0+0x13a0,76);
        prepare(false);
        std::memset(g_ram+slot,0,24);
        Cpu parser{};
        set32(parser.r[29],stack);set32(parser.r[31],0x100000);
        set32(parser.r[4],data);set32(parser.r[5],size);
        if(!roomDatagram(parser,false) || ld32(slot)!=frame || ld32(row+0x44bc)!=frame ||
           ld32(row+0x44ac)!=n || ld16(slot+4)!=ld16(data+12))return false;
        if(n && (ld32(slot+20)!=n || std::memcmp(g_ram+row+0x24ac,tail+2,n)))return false;
        std::memcpy(history.bytes,g_ram+row+16,76);
        if(!wire)return true;
        // Use the decoder's integer predictor for the residual. Floating-point
        // smoothing and rounding may differ between Linux and Windows.
        if(send){
            for(unsigned k=0;k<4;++k)wire[28+k]=pad[2+k]-history.axis(k);
            std::memcpy(wire+32,pad+6,2);
        }else{
            std::memcpy(pad,g_ram+slot+4,2);
            for(unsigned k=0;k<4;++k)pad[2+k]=history.axis(k)+wire[28+k];
            std::memcpy(pad+6,wire+32,2);
        }
        return true;
    }
    bool process(unsigned char *wire,unsigned char *pads,bool send,unsigned char (*tails)[tailBytes]=nullptr){
        Preserve<4*0x44e0> rows(layout().records);
        Preserve<4> endpoint(layout().table-4);
        Preserve<1> online(layout().online);
        Preserve<0x24> counters(discAddr::tick());
        std::memset(g_ram+layout().records,0,sizeof rows.bytes);
        st8(layout().online,1);st32(layout().count,seats);
        for(unsigned i=0;i<seats;++i)std::memcpy(g_ram+layout().records+i*0x44e0,roster[i],8);
        if(send)return sample(localSeat,++sent,outgoing,wire,pads,true,tails?tails[localSeat]:nullptr,tails?&camera:nullptr);
        const unsigned char neutral[]={0,0,128,128,128,128,255,255};
        if(sent<=3){
            for(unsigned i=0;i<seats;++i)std::memcpy(pads+8*i,neutral,8);
            return true;
        }
        ++played;
        for(auto& extra:extras)if(extra.enabled){
            Preserve<0x44e0> row(layout().records+3*0x44e0);
            auto flag=extra.wire[35];
            extra.pickupPressed=flag>=2;
            extra.requestedId=flag>=3?flag-2:0;
            extra.wire[35]=0;
            if(flag==1){
                std::memcpy(extra.pad,neutral,8);
                extra.tail[1]=0;
            }else if(!sample(3,played,extra.predictor,extra.wire,extra.pad,false,extra.tail,&extra.view))
                return false;
        }
        for(unsigned i=0;i<seats;++i){
            unsigned char *packet=wire+36*i;
            if(packet[35]==1){
                // A peer already entered the loader. Its predictor is retired
                // until the next committed area, just like its pad stream.
                st32(layout().records+i*0x44e0+0xac+(played&255)*24,played);
                std::memcpy(pads+8*i,neutral,8);
            }else if(packet[35] || !sample(i,played,incoming[i],packet,pads+8*i,false,tails?tails[i]:nullptr,tails?&rawView[i]:nullptr))return false;
        }
        for(unsigned i=0;i<seats;++i)st8(layout().records+i*0x44e0+0x44d4,i==localSeat);
        return ready(played);
    }
} session;
bool discMode=false, controllers=false, gold=false, loot=false, combat=false, drops=false, worldLoot=false, items=false;
bool intent=false;
unsigned itemPromptTick=0, promptId=0, requestedId[4]{};
bool pickupPressed[4]{};

bool controllerReady(){
    if(!session.begin())return false;
    unsigned char packet[36]{},sample[8]{},decoded[8]{};
    Preserve<4*0x44e0> rows(layout().records);
    Preserve<4> endpoint(layout().table-4);
    Preserve<1> online(layout().online);
    Preserve<0x24> counters(discAddr::tick());
    std::memset(g_ram+layout().records,0,sizeof rows.bytes);
    st8(layout().online,1);st32(layout().count,seats);
    if(session.ready(1))return false;
    const unsigned samples=os::env("RTA_FRAME_TEST")=="1"?270:12;
    unsigned seed=17;
    for(unsigned id=0;id<seats;++id){
        Predictor enc=session.incoming[id],dec=enc;
        for(unsigned frame=1;frame<=samples;++frame){
            for(unsigned k=0;k<8;++k){
                seed=1664525*seed+1013904223;
                sample[k]=frame<=12?(frame*73+id*101+k*37)&255:seed>>24;
            }
            // 1993B8 emits just the channel and zero length. Exercise
            // the native packet builder/parser across a ring wrap too.
            unsigned char empty[54]={0,2,1,0};
            auto tail=samples>256 && frame==256 && os::env("RTA_ORIGINAL_LOOP")=="1" ? empty : nullptr;
            const unsigned short angle=seed>>16;
            bool original=os::env("RTA_ORIGINAL_LOOP")=="1";
            if(!session.sample(id,frame,enc,packet,sample,true,tail,original?&angle:nullptr) ||
               !session.sample(id,frame,dec,packet,decoded,false,tail,original?&angle:nullptr) ||
               std::memcmp(sample,decoded,8)){
                std::fprintf(stderr,"[room] controller self-test failed seat %u frame %u\n",id,frame);
                return false;
            }
        }
    }
    if(!session.ready(samples))return false;
    st32(layout().records+(seats-1)*0x44e0+0xac+(samples&255)*24,samples-1);
    return !session.ready(samples);
}

// Each event has its own one-frame command ring. The party layer supplies
// ordering, area and tick. The separate pad stream owns analog history.
bool codec(unsigned char *wire,unsigned char *record,bool build){
    const unsigned row=layout().records, stack=0x1fff000, data=stack+32;
    constexpr unsigned char header[]={0x3f,0xbd,0,0,1,0,0,0,0x30,1,1,0xff,0,0,
        0x42,8,0x84,0x10,0x5a,0x1a,0,0x50,0,0x50,255,255,255,255,0};
    unsigned n=build?record[1]+2:wire[29];
    if(n<3 || n>52 || (!build && (std::memcmp(wire,header,29) || wire[31]+2!=n || wire[30]>=16)))return false;
    Preserve<0x2100> scratch(stack-8192);
    Preserve<2*0x44e0> rows(row);
    Preserve<4> endpoint(layout().table-4);
    Preserve<1> online(layout().online);
    Preserve<0x24> counters(discAddr::tick());
    std::memset(g_ram+stack-8192,0,0x2100);
    std::memset(g_ram+row,0,2*0x44e0);
    for(unsigned j=0;j<2;++j){
        unsigned base=row+j*0x44e0;
        st32(base,j+1);st32(base+4,0x100+j);
        st8(base+0x44d4,j==unsigned(!build));
        for(unsigned k=0;k<4;++k){
            st32(base+0x14+16*k,128);
            st32(base+0x18+16*k,0x43000000);
        }
    }
    st8(layout().online,1);st32(layout().count,2);st32(discAddr::tick(),0);st32(discAddr::epoch(),0);
    Cpu cpu{};
    set32(cpu.r[29],stack);set32(cpu.r[31],0x100000);
    if(build){
        st32(row+0x44ac,n);st32(row+0xd8,n);
        std::memset(g_ram+row+0xca,128,4);
        std::memcpy(g_ram+row+0x24ac,record,n);
        set32(cpu.r[4],1);set32(cpu.r[5],1);set32(cpu.r[6],1);
        set32(cpu.r[7],0xbd3f);set32(cpu.r[9],row+16);
        if(!roomDatagram(cpu,true) || cpu.r[8].w[0]!=30+n){
            std::fprintf(stderr,"[room] BD3F builder stopped (%u)\n",cpu.r[8].w[0]);return false;
        }
        unsigned out=cpu.r[7].w[0];
        if(out<stack-8192 || out>stack-82 || std::memcmp(g_ram+out,header,29) ||
           ld8(out+29)!=n || std::memcmp(g_ram+out+30,record,n))return false;
        std::memcpy(wire,g_ram+out,30+n);
    }else{
        std::memcpy(g_ram+data,wire,30+n);
        set32(cpu.r[4],data);set32(cpu.r[5],30+n);
        if(!roomDatagram(cpu,false) || ld32(row+0x44bc)!=1 || ld32(row+0x44ac)!=n ||
           std::memcmp(g_ram+row+0x24ac,wire+30,n))return false;
        std::memcpy(record,g_ram+row+0x24ac,n);
    }
    return true;
}
bool datagramReady(){
    unsigned char wire[82]{},command[]={3,4,0,0,0,2},result[55]{};
    bool built=codec(wire,command,true);
    if(!built)std::fprintf(stderr,"[room] BD3F header unavailable\n");
    bool ok=built && codec(wire,result,false) && !std::memcmp(command,result,6);
    std::fprintf(stderr,"[room] BD3F codec self-test %s\n",ok?"passed":"failed");
    return ok;
}
unsigned observedProducers[64]{}, observedCount=0;
static void traceLocalProducer(unsigned caller,unsigned handler,unsigned type,unsigned length){
    if(!hostEvents || observedCount==64)return;
    for(unsigned i=0;i<observedCount;++i)if(observedProducers[i]==caller)return;
    observedProducers[observedCount++]=caller;
    // Only record code locations and shapes. Never log save or packet contents.
    std::fprintf(stderr,"[room] local event pc=%x handler=%x type=%u bytes=%u\n",caller,handler,type,length);
}
// Both the original session loop (133420) and local loop (174B5C)
// call 17421C. Run its packet writer on a temporary controller report.
// The inverse is also the lossless wire fallback for a changed code image.
void swapPadOrder(unsigned char* pad){
    std::swap(pad[0],pad[1]);
    std::swap(pad[2],pad[4]);
    std::swap(pad[3],pad[5]);
}
bool packPad(unsigned char* pad){
    const unsigned raw=regional(0x7cbc00,0x7ce600u), output=0x1ffdf00;
    Preserve<18> report(raw);
    Preserve<8> encoded(output);
    st8(raw+2,~pad[0]);st8(raw+3,~pad[1]);
    std::memcpy(g_ram+raw+4,pad+2,4);
    std::memcpy(g_ram+raw+16,pad+6,2);
    Cpu cpu{};
    set32(cpu.r[17],output);
    if(!interpretRoomSlice(cpu,regional(0x174374,0x174658u),regional(0x1743ec,0x1746d0u),regional(0x10c493aa,0x622275aau),0))return false;
    std::memcpy(pad,g_ram+output,8);
    return true;
}
bool padReady(){
    unsigned char test[]={0x27,0xb1,1,77,129,255,13,219};
    constexpr unsigned char expected[]={0xb1,0x27,129,255,1,77,13,219};
    return packPad(test) && !std::memcmp(test,expected,8);
}
struct ExitResult { unsigned flags, delay; };
bool run(unsigned char* wire,bool receive,unsigned player=0,bool session=false,ExitResult* result=nullptr){
    const auto& p=*profile();
    const bool saveExit=session || os::env("RTA_NATIVE_PROBE")=="save";
    if(saveExit && ld32(p.cases+8)!=p.handler+0xb0)return false;
    const auto id=ld32(p.selector);
    if((session && id!=3) || id>=16 || ld32(p.table+4*id)!=p.handler || ld32(p.cases)!=p.handler+0x50){
        std::fprintf(stderr,"[room] native probe skipped: player handler not registered (id=%u)\n",id);
        return false;
    }
    // Fixed channel, length, subtype, player and field. The test value is
    // derived locally from the room size; no untrusted payload is executed.
    const unsigned char expected[]={static_cast<unsigned char>(id),4,
        static_cast<unsigned char>(saveExit?2:0),static_cast<unsigned char>(player),0,static_cast<unsigned char>(saveExit?0:seats)};
    if(receive && std::memcmp(wire,expected,sizeof expected))return false;
    constexpr unsigned stack=0x01fff000, data=stack+16, ret=0x100000;
    Preserve<704> scratch(stack-640);
    Preserve<4> count(p.count);
    Preserve<1> online(p.online);
    if(seats<1 || seats>4 || localSeat>=seats)return false;
    const bool pal=&p==&eu;
    const unsigned delta=pal?16:0, config=pal?0x404330:0x402a30;
    Preserve<0x13c> configuration(config);
    Preserve<4*0x44e0> roster(p.records);
    st8(config+7,seats);
    st8(config+9,localSeat);
    for(unsigned i=0;i<seats;++i){
        // Synthetic endpoint identities only. No original sockets are opened.
        for(unsigned j=0;j<4;++j)st8(config+0x10b+4*i+j,j==3?i+1:0);
        st32(config+0x12c+4*i,0x100+i);
    }
    Cpu init{};
    set32(init.r[3],0x400000);
    if(!interpretRoomSlice(init,0x1375e0+delta,0x13767c+delta,
                           pal?0xe9d85e13:0x6478e913,0) || ld32(p.count)!=seats)return false;
    for(unsigned i=0;i<seats;++i){
        const unsigned row=p.records+0x44e0*i;
        if(ld32(row)!=i+1 || ld32(row+4)!=0x100+i || ld8(row+0x44d4)!=(i==localSeat))return false;
    }
    std::fprintf(stderr,"[room] native roster %u local P%u verified\n",seats,localSeat+1);
    st8(p.online,1);
    Cpu cpu{};
    cpu.budget=100000;
    set32(cpu.r[29],stack);
    set32(cpu.r[31],ret);
    if(!receive){
        // Local player 0, cursor nearby the end to exercise ring wraparound.
        if(localSeat!=player)return false;
        const auto row=p.records+player*0x44e0, cursor=row+0x44ac, ring=row+0x24ac;
        st32(cursor,8192-3);
        // Both save completion and cancellation pass (player,0,0) to
        // the subtype 2 producer. Neither path includes slot or file data.
        set32(cpu.r[4],player);set32(cpu.r[5],0);set32(cpu.r[6],saveExit?0:seats);
        call(cpu,saveExit?(pal?0x1dee84:0x1de0dc):p.producer,0);
        if(cpu.pc!=ret || ld32(cursor)!=3)return false;
        for(unsigned i=0;i<6;++i)wire[i]=ld8(ring+((8189+i)&8191));
        return !std::memcmp(wire,expected,6);
    }
    const unsigned record=p.record+player*0x4c30;
    // Model the sender as remote to avoid the local notification/audio path.
    st8(p.records+player*0x44e0+0x44d4,0);
    const auto field=record+0x4a84;
    Preserve<2> savedField(field);
    st8(field,0);st8(field+1,0);
    // Use a private actor and timer for the save-exit handler. It clears
    // one actor flag and resets the player's delay and network timers.
    const unsigned actor=stack+32, timer=(pal?0x5d35c8:0x5d0bc8)+player*12;
    Preserve<4> pointer(record+0x43d8);
    Preserve<1> delay(record+0x4bc8);
    Preserve<12> timers(timer);
    if(saveExit){
        st32(record+0x43d8,actor);
        st32(actor+12,result?result->flags:0x00c00001);
        st8(record+0x4bc8,0);
        st32(timer,0);st32(timer+4,0);st32(timer+8,1);
    }
    // Enter the original ring reader with the registers normally prepared
    // by the packet loop. Its indirect call must resolve to the checked handler.
    for(unsigned i=0;i<6;++i)st8(p.records+0x24ac+((8189+i)&8191),wire[i]);
    set32(cpu.r[17],8189);
    set32(cpu.r[18],p.records+12);
    set32(cpu.r[19],6);
    set32(cpu.r[20],data);
    set32(cpu.r[21],p.table);
    if(!interpretRoomSlice(cpu,0x13acc0+delta,0x13ad44+delta,0x2d17eb26,p.handler)
       || cpu.r[17].w[0]!=3 || cpu.r[19].w[0])return false;
    if(!saveExit)return ld8(field)==seats && !ld8(field+1);
    const unsigned flags=ld32(actor+12);
    const bool cleared=flags==((result?result->flags:0x00c00001u)&~0x00800000u) && ld8(record+0x4bc8)==10 &&
        ld32(timer)==(pal?50u:60u) && ld32(timer+4)==240 && ld32(timer+8)==0;
    if(cleared && result)*result={flags,ld8(record+0x4bc8)};
    if(cleared)std::fprintf(stderr,"[room] native save exit verified\n");
    return cleared;
}
bool ready(){
    if(os::env("RTA_NATIVE_LIVE")!="1" || !profile() || ld8(layout().online))return false;
    if(profile()==&eu && !supportsCampaign())return false;
    unsigned char test[6]{};
    return run(test,false,localSeat,true) && run(test,true,localSeat,true);
}

// The outcome is private-save control data. The other six bytes are the
// game's complete subtype 2 record. Keep the normal envelope on failure.
void encode(unsigned char* sample){
    if(!live || std::memcmp(sample,"RTASAV",6) || sample[6]!=localSeat)return;
    unsigned char record[6]{};
    if(!ld8(layout().online) && run(record,false,localSeat,true)){
        std::memcpy(sample,record,6);
        sample[6]=0xd4;
    }
}
void decode(unsigned char* sample,unsigned sender){
    if(!live || sample[6]!=0xd4 || sample[0]!=3 || sample[1]!=4 ||
       sample[2]!=2 || sample[3]!=sender || sample[4] || sample[5] ||
       (sample[7]!=1 && sample[7]!=2))return;
    if(privateSave.stage==PrivateSave::active && privateSave.owner==sender && !privateSave.outcome){
        std::memcpy(privateSave.command,sample,6);
        std::memcpy(sample,"RTASAV",6);
        sample[6]=sender;
    }else{
        const unsigned char neutral[]={0,0,128,128,128,128,255,255};
        std::memcpy(sample,neutral,8);
    }
}
}

void setupLocal(const unsigned char* tags){
    localTick=0;
    if(five::active)return; // The two party layouts cannot share EE snapshots.
    const auto root=os::env("RTA_SAVES");
    if(root.empty() || os::env("RTA_INSTANCE").empty())return;
    for(unsigned i=1;i<seats;i++){
        if(localSeat && localSeat!=i)continue;
        unsigned long long tag=0;
        std::memcpy(&tag,tags+7*(i-1),7);
        if(!tag)continue;
        auto& p=siblings[i];
        p.base=os::path(root)/(".room-"+std::to_string(tag));
        if(localSeat)std::ofstream(p.file(".join"))<<"1";
    }
}
void localSample(){
    ++localTick;
    std::error_code ec;
    for(auto& p:siblings){
        if(p.base.empty())continue;
        if(localTick==12 && !localSeat && fs::exists(p.file(".join"),ec)){
            std::ofstream ack(p.file(".host"));
            p.active=bool(ack);
        }
        if(localTick==22 && localSeat)p.active=fs::exists(p.file(".host"),ec);
        if(!p.active)continue;
        // finishArea resets localTick. A full restore also replaces the guest's
        // display and private browser, so only align at startup and area entry.
        if(localTick==32 && importSignal.owner==4 && privateSave.owner==4)
            checkpointDue=true;
    }
}
bool callLauncher(unsigned op,unsigned n=0,unsigned code=0,unsigned char *pads=nullptr) {
    if(bridge==INVALID_HANDLE_VALUE){
        const char *name=std::getenv("RTA_ROOM_PIPE");
#ifdef _WIN32
        if(!name || std::strncmp(name,"champions-",10)!=0 || std::strlen(name)!=42)return false;
        std::string path="\\\\.\\pipe\\";
        bridge=CreateFileA((path+name).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
#else
        sockaddr_un addr{};
        addr.sun_family=AF_UNIX;
        if(!name || *name!='/' || std::strlen(name)>=sizeof(addr.sun_path))return false;
        std::strcpy(addr.sun_path,name);
        bridge=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
        if(bridge<0)return false;
        timeval timeout{32,0};
        if(connect(bridge,(sockaddr*)&addr,sizeof(addr)) ||
           setsockopt(bridge,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout)) ||
           setsockopt(bridge,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout))){
            ::close(bridge);bridge=-1;return false;
        }
#endif
        if(bridge==INVALID_HANDLE_VALUE)return false;
    }
    unsigned char request[16]{},reply[33]{};
    request[0]=op;request[1]=n;
    if(op==11 || op==6)request[2]=static_cast<unsigned char>(retiredGuests);
    if(op==2 && !hosting && supportsCampaign() && !lobbyState.active)request[1]=1;
    std::memcpy(request+4,&code,4);
    // The create/join command has ten unused bytes, split by the room code.
    if(op==22){
        request[1]=0;
        if(!hostAuthority || !pads || !n || n>authorityLimit)return false;
        std::memcpy(request+8,&authoritySerial,4);
        std::memcpy(request+12,&n,4);
    }
    if(op==1){
        hostAuthority=false;
        authoritySerial=0;
        if(lobbyState.active){
            if(os::env("RTA_AUTHORITY_BRIDGE")=="3" && os::env("RTA_HOST_AUTHORITY")!="0" &&
               os::env("RTA_ORIGINAL_LOOP")=="1" && os::env("RTA_US_SIMULATION")=="1")
                request[1]|=16;
            if(n>=5 && !os::env("RTA_NATIVE_PARTY").empty())request[1]|=32;
            request[1]|=128;
            if(os::env("RTA_US_SIMULATION")=="1")request[1]|=64;
        }
        for(auto& name:lobbyNames)name.clear();
        for(unsigned i=0;i<profileName.size() && i<10;++i)request[i<2?2+i:6+i]=profileName[i];
    }
    if((op==4 || op==14) && pads)std::memcpy(request+8,pads,8);
    unsigned char hero[15]{};
    if(op==14 && hosting && lobbyState.requestLimit){
        request[3]=lobbyState.requestLimit;
        lobbyState.requestLimit=0;
    }
    if(op==14 && lobbyState.nameBridge){
        request[2]=1;
        const auto& row=lobbyState.character;
        for(unsigned i=0;i<sizeof hero && i<row.size() && row[i];++i)
            hero[i]=row[i]>=32 && row[i]<127 && row[i]!='%'?row[i]:'?';
    }
    const bool first=op==4 && !sequence;
    const bool candidate=first && nativeProbe::ready();
    if(candidate){
        request[1]=0xd4;
        request[2]=os::env("RTA_NATIVE_GAMEPLAY")=="1";
        request[3]=request[2] && os::env("RTA_NATIVE_EXTENDED")=="1" && nativeProbe::padReady();
        request[4]=request[3] && os::env("RTA_HOST_EVENTS")=="1";
        request[5]=request[4] && os::env("RTA_DATAGRAMS")=="1" && nativeProbe::datagramReady();
        request[6]=request[5] && os::env("RTA_FRAME_SYNC")=="1" && nativeProbe::controllerReady();
        request[7]=request[6]?(os::env("RTA_ORIGINAL_LOOP")=="1"?12:10):0; // v10 also sends container gold before pickup
        if(request[5] && !request[6])std::fprintf(stderr,"[room] native controller sync unavailable or disabled\n");
    }
    const bool probe=first && !candidate && nativeProbe::enabled();
    if(probe){
        request[1]=0xd3;
        if(!localSeat && !nativeProbe::run(request+2,false)){
            std::memset(request+2,0,6);
            std::fprintf(stderr,"[room] native queue probe unavailable\n");
        }
    }
    // A guest can wait twice for 29s (offer, load). Resume also includes
    // the 8s party handshake. Do not cut either exchange short at 32s.
    const int waitMs=op==6?64000:op==7?42000:32000;
    // One budget for the command, any payload and the complete response.
    // A partial transfer or interrupted syscall must not restart the clock.
    const auto started=GetTickCount64();
    const auto remaining=[&](){
        const auto elapsed=GetTickCount64()-started;
        return elapsed>=static_cast<unsigned>(waitMs)?0:waitMs-static_cast<int>(elapsed);
    };
#ifdef _WIN32
    auto transfer=[&](bool write,unsigned char *bytes,DWORD size){
        while(size){
            if(!remaining())return false;
            OVERLAPPED io{};
            DWORD done=0;
            BOOL ok=write?WriteFile(bridge,bytes,size,&done,&io):ReadFile(bridge,bytes,size,&done,&io);
            if(!ok && GetLastError()==ERROR_IO_PENDING){
                if(WaitForSingleObject(bridge,remaining())!=WAIT_OBJECT_0){
                    CancelIoEx(bridge,&io);
                    GetOverlappedResult(bridge,&io,&done,TRUE);
                    return false;
                }
                ok=GetOverlappedResult(bridge,&io,&done,FALSE);
            }
            if(!ok || !done)return false;
            bytes+=done;
            size-=done;
        }
        return true;
    };
#else
    auto transfer=[&](bool write,unsigned char *bytes,size_t size){
        while(size){
            const int left=remaining();
            if(!left)return false;
            auto n=write?send(bridge,bytes,size,MSG_NOSIGNAL|MSG_DONTWAIT):recv(bridge,bytes,size,MSG_DONTWAIT);
            if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)){
                pollfd fd{bridge,static_cast<short>(write?POLLOUT:POLLIN),0};
                const int ready=poll(&fd,1,left);
                if(ready>0 || (ready<0 && errno==EINTR))continue;
                return false;
            }
            if(n<0 && errno==EINTR)continue;
            if(n<=0)return false;
            bytes+=n;size-=n;
        }
        return true;
    };
#endif
    const unsigned frameSize=n==242?370:n==nativeProbe::discStride?nativeProbe::discStride:36;
    unsigned char extraPad[32]{};
    auto receiveAuthority=[&](){
        unsigned length;
        std::memcpy(&length,reply+4,4);
        if(reply[0]!=1 || !length || length>authorityLimit)return false;
        if(!transfer(false,pads,length))return false;
        if(!localSeat){
            unsigned reasons,bags;
            std::memcpy(&reasons,reply+8,4);
            std::memcpy(&bags,reply+12,4);
            authorityRecovery::receive(reasons,bags);
        }
        std::memcpy(pads+authorityLimit,&length,4);
        return true;
    };
    if(!transfer(true,request,sizeof(request)) ||
       (op==22 && !transfer(true,pads,n)) ||

       (op==14 && request[2] && !transfer(true,hero,sizeof hero)) ||
       (op==11 && !transfer(true,pads,frameSize)) ||
       (op==10 && !transfer(true,pads,five::active?4*five::capacity:16)) ||
       (op==9 && !transfer(true,pads,n==4 || n==5?82:55)) ||
       (op==12 && !transfer(true,pads,0x4bc78)) ||
       (op==8 && !transfer(true,pads,0x4c30)) ||
       !transfer(false,reply,sizeof(reply)) ||
       (op==22 && !reply[32] && !receiveAuthority()) ||
       (op==4 && five::active && !reply[32] && !transfer(false,extraPad,8*(five::capacity-4))) ||
       (op==14 && five::extendedLobby && !reply[32] && !transfer(false,pads+32,7*(lobbyState.lobbyWidth-4))) ||
       (op==14 && request[2] && !reply[32] &&
        !transfer(false,lobbyState.heroNames[0],five::extendedLobby?15*lobbyState.lobbyWidth:60)) ||
       (op==11 && !reply[32] && !transfer(false,pads,(five::active?five::capacity:4)*frameSize)) ||
       (op==9 && !reply[32] && !transfer(false,pads,n==4 || n==5?82:55)) ||
       (op==13 && !reply[32] && reply[0]==1 && !transfer(false,pads,0x4bc78)) ||
       (op==8 && !reply[32] && !transfer(false,pads,0x4c30))){
#ifdef _WIN32
        CloseHandle(bridge);
#else
        ::close(bridge);
#endif
        bridge=INVALID_HANDLE_VALUE;
        const int left=remaining();
        std::fprintf(stderr,"[room] bridge transfer failed op=%u input=%u P%u area=%08x elapsed=%dms budget=%dms\n",
                     op,sequence,participant(),areaKey,waitMs-left,waitMs);
        if(op==11 || op==4)problem=left?linkProblem:timeoutProblem;
        return false;
    }
    if(reply[32]){
        std::fprintf(stderr,"[room] bridge rejected op=%u status=%u input=%u P%u area=%08x\n",
                     op,reply[32],sequence,participant(),areaKey);
        if(op==6 || op==7 || op==11 || op==4){
            problem=reply[32]==2?timeoutProblem:reply[32]==3?areaProblem:
                    reply[32]==4?linkProblem:op==6 || op==7?areaProblem:inputProblem;
        }
        return false;
    }
    if(op==23)return reply[0]==1;
    if(op==11 || op==12 || op==22)return true;
    if(op==13){
        if(reply[0]==0){transferPercent=reply[1];return true;}
        if(reply[0]!=1 || !ps2::campaign::transferDefeats(campaign,worldDefeats,false) ||
           !validCampaign(campaign))return false;
        if(lobbyState.committed && lobbyState.cards[0][4]!=1+(unsigned char)campaign[0x6c])return false;
        std::fprintf(stderr,"[room] validated campaign received %s\n",campaign.c_str());
        state=aligning;
        return true;
    }
    if(op==10){
        pads[0]=reply[0];
        // Older launchers only send the packed warning byte.
        pads[1]=reply[1]?reply[1]:reply[0]>>1;
        return true;
    }
    if(first){
        nativeProbe::observedCount=0;
        useUsSimulation=candidate && request[7]==12 && reply[0]==0xe4;
        hostAuthority=useUsSimulation && reply[1]==0xa3;
        // The first input negotiates AUTH3 after align() enters the
        // session. Standard rooms also need transactional card writes.
        saveAccess.authoritative=hostAuthority;
        if(hostAuthority)reply[1]=0;
        if(hostAuthority)std::fprintf(stderr,"[room] host authority negotiated P%u\n",participant());
        nativeProbe::discMode=useUsSimulation || (candidate && request[7]==12 && reply[0]==0xe3);
        if(five::active && !nativeProbe::discMode)return false;
        // Loaded campaigns can start in combat just like Arena. Actors cache
        // rates and AI deadlines before the first area tick in either mode.
        champions::room::usTiming=useUsSimulation && lobbyState.committed && lobbyState.mode!=0;
        if(useUsSimulation)std::fprintf(stderr,"[room] US 2.00 simulation negotiated\n");
        // The legacy host-event path is US-only. Never use it as a fallback
        // for a PAL session that failed original-loop negotiation.
        if(!nativeProbe::discMode && (!campaign.empty() ||
            (nativeProbe::profile()==&nativeProbe::eu && lobbyState.active)))return false;
        if(request[7]==12)std::fprintf(stderr,"[room] disc loop %s\n",nativeProbe::discMode?"negotiated":"unavailable, using fallback");
        nativeProbe::intent=(candidate && request[7]>=10 && reply[0]==0xe2);
        nativeProbe::items=nativeProbe::intent || (candidate && request[7]>=7 && reply[0]==0xdf);
        if(nativeProbe::intent)std::fprintf(stderr,"[room] pickup target and gold prompts v10 enabled\n");
        nativeProbe::worldLoot=nativeProbe::items || (candidate && request[7]>=6 && reply[0]==0xde);
        if(nativeProbe::items)std::fprintf(stderr,"[room] host item descriptors v7 enabled\n");
        nativeProbe::drops=nativeProbe::worldLoot || (candidate && request[7]>=5 && reply[0]==0xdd);
        if(nativeProbe::worldLoot)std::fprintf(stderr,"[room] host world loot v6 enabled\n");
        else if(nativeProbe::drops)std::fprintf(stderr,"[room] host loot rolls v5 enabled\n");
        nativeProbe::combat=nativeProbe::drops || (candidate && request[7]>=4 && reply[0]==0xdc);
        if(nativeProbe::combat)std::fprintf(stderr,"[room] host combat enabled, positions v4\n");
        nativeProbe::loot=nativeProbe::combat || (candidate && request[7]>=2 && reply[0]==0xdb);
        if(nativeProbe::loot)std::fprintf(stderr,"[room] host item sync enabled\n");
        nativeProbe::gold=nativeProbe::loot || (candidate && request[7] && reply[0]==0xda);
        if(nativeProbe::gold)std::fprintf(stderr,"[room] host gold pickups enabled\n");
        nativeProbe::controllers=nativeProbe::discMode || nativeProbe::gold || (candidate && request[6] && reply[0]==0xd9);
        if(nativeProbe::controllers)std::fprintf(stderr,"[room] native controller sync and roster enabled\n");
        nativeProbe::datagrams=nativeProbe::controllers || (candidate && request[5] && reply[0]==0xd8);
        if(nativeProbe::datagrams)std::fprintf(stderr,"[room] BD3F relay enabled\n");
        nativeProbe::hostEvents=(!nativeProbe::discMode && nativeProbe::datagrams) || (candidate && request[4] && reply[0]==0xd7);
        nativeProbe::drained=0;
        nativeProbe::extended=nativeProbe::discMode || nativeProbe::hostEvents || (candidate && request[3]==1 && reply[0]==0xd6);
        nativeProbe::gameplay=nativeProbe::extended || (candidate && request[2]==1 && reply[0]==0xd5);
        if(nativeProbe::extended)std::fprintf(stderr,"[room] original controller codec enabled\n");
        nativeProbe::live=nativeProbe::gameplay || (candidate && reply[0]==0xd4);
        areaSamples=0;
        nativeEvents=nativeProbe::gameplay?1u:0u;
        if(nativeProbe::hostEvents){
            nativeEvents.fetch_or(1024);
            std::fprintf(stderr,"[room] host events enabled\n");
        }
        if(nativeProbe::gameplay)std::fprintf(stderr,"[room] native gameplay enabled\n");
        if(nativeProbe::live)reply[0]=0;
        if(os::env("RTA_NATIVE_LIVE")=="1")
            nativeStatus=nativeProbe::live?NativeStatus::ready:NativeStatus::fallback;
        if(candidate)std::fprintf(stderr,"[room] native save commands %s\n",
                                  nativeProbe::live?"enabled":"unavailable, using fallback");
    }
    if(probe){
        // Only the initial, guaranteed-neutral local pipe reply can carry
        // a probe. The encrypted controller stream is never modified.
        if(reply[0]==0xd3 && reply[1]==1){
            const bool ok=nativeProbe::run(reply+2,true);
            std::fprintf(stderr,"[room] native channel %u P%u %s\n",reply[2],localSeat+1,
                         ok?"handler verified":"probe rejected");
            const unsigned char neutral[]={0,0,128,128,128,128,255,255};
            std::memcpy(reply,neutral,8);
        }else std::fprintf(stderr,"[room] native probe unavailable, using pad sync\n");
    }
    if(op==5 || op==6 || op==7 || op==8 || op==9)return true;
    if(pads){
        std::memcpy(pads,reply,32);
        if(op==4 && five::active && five::local>=4)std::memcpy(pads+24,extraPad+8*(five::local-4),8);
        return true;
    }
    if(reply[0]==6){gameplayMismatch=true;return false;}
    if(reply[0]==5){editionMismatch=true;return false;}
    if(reply[0]==1){state=connecting;return true;}
    if(reply[0]!=2 && reply[0]!=3)return false;
    const unsigned capacity=five::extendedLobby?five::capacity:4;
    if(!reply[1] || reply[1]>capacity || reply[2]>=reply[1] || reply[3]>reply[1])return false;
    // The local pipe format stays extended even when an older relay
    // negotiates four seats. Only advertise seats the relay granted.
    if(reply[0]==2 && lobbyState.active && lobbyState.relayCapacity!=reply[1]){
        lobbyState.relayCapacity=reply[1];
        std::fprintf(stderr,"[room] lobby requested=%u capacity=%u seat=P%u\n",capacity,reply[1],reply[2]+1);
    }
    if(reply[0]==2 && lobbyState.lobbyWidth==8 && reply[21]>=2 && reply[21]<=8)
        lobbyState.maxPlayers=reply[21];
    // Lobby snapshots keep all eight rows through the final acknowledgement.
    // Gameplay packets use only the seats frozen by the relay at GO.
    if(reply[0]==3 && lobbyState.lobbyWidth==8 && reply[1]>4)
        five::capacity=reply[1];
    five::active=reply[0]==3 && reply[1]>4 && reply[1]==five::capacity && reply[3]==reply[1];
    five::local=reply[2];
    fifth::needPartyFloor.store(five::active);
    seats=std::min<unsigned>(4,reply[1]);localSeat=std::min<unsigned>(3,reply[2]);occupied=reply[3];
    std::memcpy(&invitation,reply+4,4);
    if(seats==1 && (!hosting || occupied!=1 || reply[0]!=3))return false;
    if(reply[0]==3){
        if(lobbyState.active){
            state=staging;sequence=0;
            setupLocal(reply+9);
            std::fprintf(stderr,"[room] P%u of %u, %u direct connections at start\n",localSeat+1,seats,reply[8]);
            return true;
        }
        if(op==3 && !campaign.empty()){state=checkingStart;return true;}
        if(reply[30]==1){state=checkingStart;return true;}
        if(reply[30]==2 && campaign.empty()){state=needTrust;return true;}
        if(reply[30]==0 && !hosting && !campaign.empty())return false;
        state=aligning;sequence=0;
        setupLocal(reply+9);
        std::fprintf(stderr,"[room] P%u of %u, %u direct connections at start\n",localSeat+1,seats,reply[8]);
    }else{
        if(reply[9]>=1 && reply[9]<=capacity){
            std::string name;
            for(unsigned i=10;i<20 && profileChar(reply[i]);++i)name+=char(reply[i]);
            lobbyNames[reply[9]-1]=name;
        }
        state=hosting && occupied>=1?approve:waiting;
    }
    return true;
}

bool privateAddress(in_addr ip) {
    unsigned v = ntohl(ip.s_addr);
    return (v >> 24) == 127 || (v >> 24) == 10 || (v >> 16) == 0xc0a8 || (v >> 20) == 0xac1 ||
           (v >> 22) == 0x191;
}
#ifdef _WIN32
bool startup() {
    static bool ok = []() {
        WSADATA w;
        return WSAStartup(MAKEWORD(2, 2), &w) == 0;
    }();
    return ok;
}
bool nonblocking(SOCKET s, bool flag) {
    u_long mode = flag;
    return ioctlsocket(s, FIONBIO, &mode) == 0;
}
void release(SOCKET &s) {
    if (s != INVALID_SOCKET)
        closesocket(s);
    s = INVALID_SOCKET;
}
#else
bool startup(){return true;}
bool nonblocking(int s,bool flag){
    int flags=fcntl(s,F_GETFL);
    return flags>=0 && fcntl(s,F_SETFL,flag?flags|O_NONBLOCK:flags&~O_NONBLOCK)==0;
}
void release(int &s){if(s>=0)::close(s);s=-1;}
int WSAGetLastError(){return errno;}
constexpr int WSAEWOULDBLOCK=EWOULDBLOCK;
#endif
unsigned disconnectDiscRoster();
unsigned survivor=4;
void fail(const char* fallback="Room session ended - rejoin from title",
          std::source_location source=std::source_location::current()) {
    onlineChat.disable();
    const char* reason=problem?problem:fallback;
    problem=nullptr;
    if(state==playing)roomNotice.store(reason);
    std::fprintf(stderr,"[room] connection ended at input %u local=P%u seats=%u area=%08x phase=%u site=%s:%u reason=%s\n",
                 sequence,participant(),partySize(),areaKey,unsigned(state),source.function_name(),source.line(),reason);
    // Expanded parties have no safe four-slot survivor roster. End the
    // session on the host too, before a projected hero can be saved as P4.
    const bool endParty=state==playing && managed && saveAccess.nativeOwner;
    const bool endGuest=state==playing && managed && localSeat && nativeProbe::discMode;
    const auto exitState=regional(0x41b508,0x41ce08u);
    const unsigned remaining=!endParty && state==playing && nativeProbe::discMode ? disconnectDiscRoster() : 4;
    close();
    if(endParty || endGuest){
        // Same return-to-intro request as Exit Multiplayer at 1DBE80
        // (PAL 1DCC1C). Never resume the local party after losing P1.
        returningGuest=true;
        st32(exitState,201);
        std::fprintf(stderr,"[room] disconnected %s returning to title\n",endParty?"native party":"guest");
    }
    survivor=remaining;
    state = failed;
}
void start() {
    release(listener);
#ifdef _WIN32
    DWORD ms = 3000;
#else
    timeval ms{3,0};
#endif
    int yes = 1;
    if (!nonblocking(peer, false) || setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof(ms)) ||
        setsockopt(peer, SOL_SOCKET, SO_SNDTIMEO, (char *)&ms, sizeof(ms)) ||
        setsockopt(peer, IPPROTO_TCP, TCP_NODELAY, (char *)&yes, sizeof(yes)))
        return fail();
    state = aligning;
    sequence = 0;
    std::fprintf(stderr, "[room] connected as P%d\n", hosting ? 1 : 2);
}
} // namespace
bool needsCheckpoint(){return checkpointDue;}
void checkpoint(){
    checkpointDue=false;
    if(!managed || state!=playing || loadingArea)return;
    for(auto& p:siblings){
        if(!p.active)continue;
        const auto path=p.file(".state"), skip=p.file(".skip");
        std::error_code ec;
        if(!localSeat){
            if(!save_state(os::utf8(path))){
                std::ofstream(skip)<<"1";
                std::fprintf(stderr,"[room] checkpoint unavailable at %u\n",localTick);
            }else std::fprintf(stderr,"[room] published local checkpoint at %u\n",localTick);
        }else{
            const auto until=GetTickCount64()+5000;
            while(!fs::exists(path,ec) && !fs::exists(skip,ec) && GetTickCount64()<until)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if(fs::remove(skip,ec))continue;
            if(!fs::exists(path,ec)){
                std::fprintf(stderr,"[room] local checkpoint timed out\n");
                fail();return;
            }
            // Only consume complete, atomically published local snapshots.
            std::ifstream file(path,std::ios::binary|std::ios::ate);
            const auto length=file.tellg();
            if(length<=0 || length>128*1024*1024){fail();return;}
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
            file.seekg(0);
            if(!file.read(reinterpret_cast<char*>(bytes.data()),length)){fail();return;}
            file.close();
            const bool ok=load_state(bytes.data(),bytes.size());
            fs::remove(path,ec);
            if(!ok){fail();halt("Local checkpoint failed to load");return;}
            std::fprintf(stderr,"[room] restored host checkpoint at %u\n",localTick);
        }
    }
}
Phase phase() { return state; }
unsigned campaignProgress() { return transferPercent; }
unsigned size(){return seats;}
unsigned seat(){return five::extendedLobby && state!=playing?five::local+1:localSeat+1;}
unsigned retainedSlot(unsigned fallback){return survivor<4 ? survivor : fallback;}
bool guestReturning(){return returningGuest;}
// NetLaunch uses 1BE0D0 and 1BFA38. The import browser has already
// serialized the character and 220598 will install it, so run just the
// original zero-run writer/reader between those two operations.
static bool discCharacter(std::string& record,bool encode){
    constexpr unsigned bytes=0x4c30, image=0x1fe0000, stream=image+bytes+16;
    if(record.size()!=bytes)return false;
    nativeProbe::Preserve<3*bytes+32> scratch(image);
    Cpu c{};c.budget=2000000;
    set32(c.r[29],stream);
    unsigned length=4;
    if(encode){
        std::memcpy(g_ram+image,record.data(),bytes);
        st8(image+bytes,0);
        set32(c.r[2],image);
        if(!interpretRoomSlice(c,regional(0x1be0fc,0x1bee1cu),regional(0x1be19c,0x1beebcu),0x8ac20641,0))return false;
        length=c.r[8].w[0]-stream;
        if(length<=4 || length>bytes)return false;
        std::memcpy(record.data(),g_ram+stream,length);
        std::memset(record.data()+length,0,bytes-length);
    }else{
        // Reject truncation, expansion past the row, or nonzero padding
        // before the original decoder can read an untrusted length.
        if(record.find_first_not_of(char(0))!=4)return false;
        for(unsigned out=0;out<bytes;){
            if(length==bytes)return false;
            ++out;
            if(!record[length++]){
                if(length==bytes)return false;
                out+=static_cast<unsigned char>(record[length++]);
                if(out>bytes)return false;
            }
        }
        if(record.find_first_not_of(char(0),length)!=std::string::npos)return false;
        std::memcpy(g_ram+stream,record.data(),bytes);
        set32(c.r[16],image);set32(c.r[17],stream+4);
        if(!interpretRoomSlice(c,regional(0x1bfa74,0x1c078cu),regional(0x1bfabc,0x1c07d4u),regional(0x0e16bf31,0x22ac3871u),0) ||
           c.r[16].w[0]!=image+bytes || c.r[17].w[0]!=stream+length)return false;
        std::memcpy(record.data(),g_ram+image,bytes);
    }
    std::fprintf(stderr,"[room] disc character %s %u bytes\n",encode?"packed":"unpacked",length);
    return true;
}
static bool validHero(const std::string&);
bool exchangeCharacter(unsigned owner,std::string& record){
    if(state!=playing || !managed || owner>=(five::active?five::capacity:seats) || record.size()!=0x4c30)return false;
    const unsigned self=five::active?five::local:localSeat;
    if(nativeProbe::discMode){
        const auto original=record;
        if((owner!=self || discCharacter(record,true)) &&
           callLauncher(8,owner,0,reinterpret_cast<unsigned char*>(record.data())) &&
           discCharacter(record,false) && (owner!=self || original==record) && validHero(record))return true;
    }else if(callLauncher(8,owner,0,reinterpret_cast<unsigned char*>(record.data())) && validHero(record))return true;
    fail();
    return false;
}
bool supportsCampaign(){
    return os::env("RTA_ORIGINAL_LOOP")=="1" && os::env("RTA_FRAME_SYNC")=="1";
}
bool openCampaignBrowser(){
    // Same mode-4 slot browser and title flag as the USA Load Game handler.
    if(!supportsCampaign() || (state!=idle && !(lobbyState.active && hosting)) || ld32(discAddr::browser())!=0xffffffffu ||
       ld32(regional(0x88d3c8,0x88fdc8u)) || ld32(regional(0x88d3c0,0x88fdc0u)))return false;
    constexpr unsigned top=0x1fff000;
    nativeProbe::Preserve<4096> stack(top-4096);
    Cpu c{};c.budget=100000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],0);set32(c.r[5],1);
    call(c,regional(0x2176e0,0x218310u),0);
    return c.pc==0x100000 && ld32(discAddr::browser())==4;
}
unsigned joined(){return occupied;}
unsigned code(){return invitation;}
void openRoom(unsigned players,unsigned code,bool lobby){
    close();
    problem=nullptr;
    editionMismatch=gameplayMismatch=false;
    lobbyState.active=lobby;
    lobbyState.relayCapacity=lobbyState.maxPlayers=lobbyState.requestLimit=0;
    lobbyState.lobbyWidth=4;
    const auto requested=os::env("RTA_NATIVE_PARTY");
    five::extendedLobby=lobby && requested.size()==1 && requested[0]>='5' && requested[0]<='8';
    if(five::extendedLobby){
        players=five::limit;
        lobbyState.lobbyWidth=five::capacity=players;
    }
    hosting=code==0;managed=true;
    if(!callLauncher(1,players,code))fail();
}
std::string address() { return endpoint; }
// Called at the original command boundary before its local handler dispatch.
// Never take a target address, object reference or level name from the wire.
// Only the local disc catalog supplies a travel string to the handler.
// Reject paths, prefixes and unknown destinations even from the host.
static unsigned catalogLevel(const unsigned char *name,unsigned size){
    if(size<2 || size>9 || name[size-1] || std::memchr(name,0,size-1))return 0;
    for(unsigned at=discAddr::levels();at<discAddr::levelsEnd();at+=8)
        if(!std::memcmp(g_ram+at,name,size))return at;
    return 0;
}

// Shared full level image. Only accept a simple catalog destination.
// The remaining opaque level script state still requires a trusted host.
static constexpr unsigned firstPlayer=0x320, playerStride=0x4c3e;
// Called only after validating the host world. Preserve occupied spawn points
// and place additional players at the leader, without sharing private heroes.
static void clearCampaignParty(std::string &world){
    const unsigned occupied=static_cast<unsigned char>(world[0x6a]);
    for(unsigned i=0;i<4;++i){
        char *row=world.data()+firstPlayer+i*playerStride;
        if(i>=occupied)std::memcpy(row,world.data()+firstPlayer,14);
        char *hero=row+14;
        std::memset(hero,0,playerStride-14);
        // Card index zero is a real item. Empty bags require all 17 slots unequipped.
        std::memset(hero+0x43f0,0xff,17*sizeof(std::uint32_t));
    }
}
static const items::Collection &itemCollection(){
    static const auto collection=[]{
        items::Collection result;
        const char *env=std::getenv("RTA_CONTENT_V1");
        std::string_view data=env?env:"";
        data=data.substr(0,data.find('~'));
        auto start=data.find('|',2);
        auto labels=std::getenv("RTA_ITEM_NAMES");
        std::string_view names=labels?labels:"";
        names=names.substr(0,names.find('~'));
        if(start!=data.npos && !result.load(data.substr(start+1),names) &&
           !result.load(data.substr(start+1)))
            std::fprintf(stderr,"[RTA_ITEMS_V1] invalid weapon registry\n");
        return result;
    }();
    return collection;
}

// Keep the owner's base tree available after choosing one specialization.
// Use the same donor table for imported heroes and live purchase checks.
static unsigned nativeTreeLevel(unsigned treeId,unsigned id,unsigned attr){
    const auto &book=skills::registry();
    unsigned baseJob=book.base(treeId);
    if(baseJob>=7)return 61;
    static constexpr unsigned native[7][20]={
        {60,61,0,0,2,0,49,53,38,0,35,62,64,41,63,51,9},
        {60,16,0,34,55,54,10,15,17,20,21,31,39,22,70,69,68},
        {60,61,4,0,59,6,0,36,67,5,9,11,49,40,97,91,42},
        {60,48,61,33,46,0,75,44,43,19,32,45,47,50,74,0,93},
        {60,23,0,37,58,0,1,0,92,96,57,12,8,7,14,52,13,18,56,95},
        {60,61,79,76,72,0,78,98,81,83,82,71,73,0,0,99,84,77},
        {60,61,89,0,88,87,0,86,26,90,94,80,0,65,66,85},
    };
    static constexpr unsigned unlock[7][20]={
        {1,1,3,3,5,5,5,8,15,10,15,10,19,10,24,20,15},
        {1,1,5,5,8,8,8,10,10,10,15,20,15,25,25,25,25},
        {1,1,3,5,5,8,8,10,12,10,15,15,15,20,22,30,25},
        {1,1,1,10,3,8,4,5,10,15,12,15,20,20,21,20,25},
        {1,1,3,5,8,8,10,10,13,9,15,12,18,20,15,23,20,28,25,29},
        {1,1,1,3,5,8,8,10,10,12,15,15,20,17,17,25,20,25},
        {1,1,1,5,3,8,9,10,14,15,16,19,20,21,24,26},
    };
    // Non-spell passives live in the base class attribute bank, even
    // when the active tree borrows a node from a different class.
    static constexpr unsigned passive[7][20]={
        {0,0,4,1,0,2,0,0,0,5,0,0,0,0,0,0,0},
        {0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,1,0,0,2,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,5,0},
        {0,0,3,0,0,2,0,1,0,0,0,0,0,0,0,0,0,0,0,0},
        {0,0,0,0,0,2,0,0,0,0,0,0,0,1,5,0,0,0},
        {0,0,0,3,0,0,2,0,0,0,0,0,1,0,0,0},
    };
    const auto &tree=book.branches[treeId];
    unsigned first=61;
    for(unsigned i=0;i<(tree.size?tree.size:skills::nativeCount[baseJob]);++i){
        unsigned src=tree.size?tree.nodes[i].source:i,donor=baseJob;
        if(src>=skills::donorStart){
            src-=skills::donorStart;
            donor=src/20;src%=20;
        }
        if(donor<7 && src<20 && native[donor][src]==id && passive[donor][src]==attr)
            first=std::min(first,unlock[donor][src]);
    }
    return first;
}
// Only restrict records corresponding to an actual specialization node.
// The original game also sends non-tree actions through the ability handler.
static bool lockedNative(unsigned job,unsigned slot,unsigned id,unsigned attr=0){
    const auto& book=skills::registry();
    if(book.specializations.empty() || nativeTreeLevel(job,id,attr)<=60)return false;
    if(slot && nativeTreeLevel(skills::classEnd+slot,id,attr)<=60)return false;
    for(auto& spec:book.specializations)
        if(spec.job==job && nativeTreeLevel(skills::classEnd+spec.slot,id,attr)<=60)return true;
    return false;
}

// Wire records use the card layout. Never count equipped or temporary bonuses
// at +144 against the four permanent attributes at +120.
static bool validCharacter(const unsigned char *hero,bool allowEmpty){
    auto word=[&](unsigned a){return unsigned(hero[a])+(unsigned(hero[a+1])<<8);};
    auto dword=[&](unsigned a){return word(a)|(word(a+2)<<16);};
    if(!hero[0]){
        if(!allowEmpty)return false;
        for(unsigned i=0;i<0x4c30;++i)
            if(hero[i]!=(i>=0x43f0 && i<0x43f0+68?255:0))return false;
        return true;
    }
    auto end=static_cast<const unsigned char*>(std::memchr(hero,0,32));
    if(!end || std::any_of(hero,end,[](unsigned char ch){return ch<32 || ch=='%';}))return false;
    const auto &book=skills::registry();
    unsigned baseJob=dword(80),race=dword(84),job=book.identity(baseJob,dword(skills::classOffset));
    if(job==7 || race>=12)return false;
    auto profile=book.profile(job);
    if(profile && !(profile->races&(1u<<race)))return false;
    unsigned level=hero[88],earned=std::max(level,unsigned(hero[89]));
    if(!level || earned>60 || earned>level+1)return false;
    const unsigned tagged=dword(skills::classOffset),slot=book.choice(job,tagged);
    if(skills::isSpecialized(tagged) && (!slot || level<book.specializationLevel))return false;
    // Native tables mirror rta_content.BASE_STATS and rta_skill_trees.
    static constexpr unsigned initial[7][4]={
        {35,20,25,35},
        {26,36,27,26},
        {28,30,27,30},
        {28,25,35,27},
        {23,39,25,28},
        {32,22,31,30},
        {26,37,24,28},
    };
    unsigned pool=profile?profile->points:20,used=hero[236];
    for(unsigned i=0;i<4;++i){
        unsigned stat=dword(120+4*i);
        if(!stat || stat>999)return false;
        used+=stat;
        pool+=profile?profile->stats[i]:initial[baseJob][i];
    }
    // Allow permanent campaign rewards. Original completed cards have four
    // extra points. Do not grant reward headroom on fresh characters.
    unsigned rewards=earned==1?0:4*(1+(earned-1)/20);
    if(used>pool+3*(earned-1)+rewards)return false;
    static constexpr unsigned offsets[7][5]={
        {4,3,42,2,5},
        {5,4,6,43,44},
        {4,3,5,43,2},
        {40,4,42,43,3},
        {2,5,6,43,44},
        {2,1,3,43,0},
        {2,1,3,43,0},
    };
    auto nativeLevel=[&](unsigned id,unsigned attr=0u){
        auto first=nativeTreeLevel(job,id,attr);
        if(slot)first=std::min(first,nativeTreeLevel(skills::classEnd+slot,id,attr));
        return first;
    };
    for(unsigned k=0;k<5;++k){
        auto first=nativeLevel(0,k+1);
        unsigned rank=hero[239+offsets[baseJob][k]];
        if(first>60){
            if(rank && lockedNative(job,slot,0,k+1))return false;
            continue;
        }
        if(rank && (rank>20 || first+rank-1>earned))return false;
    }
    bool learned[skills::skillEnd]={};
    for(unsigned i=0;i<48;i++){
        unsigned id=word(0x4b08+i*4),rank=word(0x4b0a+i*4);
        if(id==65535)break;
        if(i==47 || !id || id>=skills::skillEnd || learned[id] || !rank || rank>20)return false;
        if(id>=102){
            auto skill=book.find(id);
            if(!skill || rank>skill->ranks || !book.allows(*skill,job,slot) || earned<skill->level+rank-1)return false;
        }else if(earned<nativeLevel(id)+rank-1)return false;
        learned[id]=true;
    }
    for(unsigned i=0;i<8;i++){
        unsigned id=word(0x4460+i*104);
        if(id>=102 && id!=65535 && (id>=skills::skillEnd || !learned[id] || skills::registry().find(id)->passive()))return false;
    }
    // The card writer converts catalogue pointers to indices. Validate the active
    // bags only, never stale descriptors past their count.
    unsigned equipped[17];
    std::memcpy(equipped,hero+0x43f0,sizeof equipped);
    for(auto index:equipped){
        if(index==~0u)continue;
        if(index/1000>=3)return false;
        unsigned count;
        std::memcpy(&count,hero+0x1330+(index/1000)*0x1208,4);
        if(index%1000>=count)return false;
    }
    for(unsigned group=0;group<3;++group){
        const auto *bag=hero+0x130+group*0x1208;
        unsigned count;
        std::memcpy(&count,bag+0x1200,4);
        if(count>64)return false;
        for(unsigned i=0;i<count;++i){
            auto p=bag+i*items::stride;
            unsigned base;
            std::memcpy(&base,p,4);
            // Original named definitions occupy catalogue offsets -836 through -2.
            if(base>=items::count && !(base>=unsigned(-836) && base<=unsigned(-2)))return false;
            if(base<items::count && items::supportedBase(base)){
                unsigned expected=items::weaponBaseId(base)||items::projectile(base)?0:
                    ((base>=307 && base<=329)||items::enhancement(base)?2:1);
                if(group!=expected)return false;
            }
            const unsigned tag=p[42]+256u*p[43];
            const bool custom=tag==items::signature || tag==items::extendedSignature;
            auto v=custom?itemCollection().identify(base,p):nullptr;
            if(custom && (!v || v->bag()!=group))return false;
            const bool worn=std::find(equipped,equipped+17,1000*group+i)!=equipped+17;
            unsigned equipment=profile?profile->equipment:baseJob;
            if(worn && v && v->classMask){
                unsigned who=v->classMask&128?job:equipment;
                if(who<16){
                    if(!(v->classMask&(1u<<who)))return false;
                }else{
                    unsigned index=itemCollection().position(v);
                    if(!profile || index>=64 || !profile->explicitGear[index])return false;
                }
            }
            for(unsigned off=36;off<68;off+=8){
                const unsigned kind=p[off]+256u*p[off+1], value=p[off+2]+256u*p[off+3];
                if(kind==65535)continue;
                if(kind>(custom?35u:36u))return false;
                if(!custom && value>10000 && value<65536-10000)return false;
                if(kind<14 || kind>19)continue;
                if(value>255 || (kind==14 && value>60) || (kind==19 && value>7))return false;
                if(!worn)continue;
                if(kind==14 && value>earned)return false;
                if(kind==19 && value && value!=equipment+1)return false;
                if(kind>=15 && kind<=18){
                    unsigned stat;
                    std::memcpy(&stat,hero+144+4*(kind-15),4);
                    if(stat<value)return false;
                }
            }
        }
    }
    return true;
}
bool validCampaign(const std::string &data){
    if(data.size()!=0x4bc78)return false;
    auto p=reinterpret_cast<const unsigned char*>(data.data());
    auto word=[&](unsigned i){return p[i]+256u*p[i+1];};
    auto end=static_cast<const unsigned char*>(std::memchr(p,0,9));
    unsigned n=word(0x6a);
    if(!end || !catalogLevel(p,unsigned(end-p)+1) || p[0x14] ||
       !std::memcmp(p,"pvp",3) || !std::memcmp(p,"comp",4) ||
       word(0x68)!=0x4c30 || n<1 || n>4 || word(0x31c)!=n || word(0x31e) ||
       word(0x6c)>3)return false;
    for(unsigned i=0;i<n;++i)
        if(!validCharacter(p+firstPlayer+i*playerStride+14,true))return false;
    for(unsigned i=0;i<n;++i)for(unsigned j=0;j<3;++j){
        float coord;
        std::memcpy(&coord,p+firstPlayer+i*playerStride+2+j*4,4);
        if(!std::isfinite(coord) || std::fabs(coord)>1000000)return false;
    }
    for(unsigned i=0x13418;i<0x16118;i+=36){
        if(!p[i])return true;
        if(!std::memchr(p+i,0,32))return false;
    }
    return false;
}

// Resolve only complete local level names. The room supplies an area hash,
// never a command, pointer or string to execute on the host.
static bool travelRecord(unsigned key,unsigned char *packet){
    using namespace nativeProbe;
    const unsigned channel=ld32(layout().selector);
    if(!key || channel>=16 || ld32(layout().table+4*channel)!=layout().handler ||
       ld32(layout().cases+28)!=regional(0x1d9004,0x1d9d14u))return false;
    unsigned found=0,size=0;
    for(unsigned at=discAddr::levels();at<discAddr::levelsEnd();at+=8){
        unsigned hash=2166136261u,n=0;
        while(n<8 && ld8(at+n)){
            const unsigned b=ld8(at+n);
            if(!((b>='a' && b<='z') || (b>='0' && b<='9')))break;
            hash=(hash^b)*16777619u;
            ++n;
        }
        if(!n || ld8(at+n) || hash!=key)continue;
        if(found)return false;
        found=at;size=n;
    }
    if(!found)return false;
    packet[0]=static_cast<unsigned char>(channel);
    packet[1]=static_cast<unsigned char>(size+2);
    packet[2]=7;
    std::memcpy(packet+3,g_ram+found,size+1);
    return true;
}

// 1C5F78 searches three 64-entry merchant lists. Send only list and
// item indices plus an identity check. Never dispatch a remote pointer.
static unsigned merchantItem(unsigned group,unsigned index){
    if(group>=3 || index>=64)return 0;
    unsigned list=discAddr::stock()+group*4616;
    unsigned count=ld32(list+4608);
    if(count>64 || index>=count)return 0;
    unsigned address=list+72*index, definition=ld32(address);
    return definition>=0x100000 && definition<=0x1ffff80 ? address : 0;
}
static void writeItemFields(unsigned desc,unsigned index,unsigned char *out){
    std::memset(out,0,72);
    std::memcpy(out,&index,4);
    std::memcpy(out+4,g_ram+desc+4,2);
    std::memcpy(out+8,g_ram+desc+8,26);
    for(unsigned i=36;i<68;i+=8)
        std::memcpy(out+i,g_ram+desc+i,ld16(desc+i)==65535?2:8);
}
// Use the same initialized fields for pickups, stock, upgrades and equipment.
// The wire carries the independently checked bag/slot outside this descriptor.
static unsigned itemDigest(unsigned address,unsigned slot=0){
    unsigned definition=ld32(address);
    const unsigned base=regional(0x3f7650,0x3f8f50);
    if(definition-base<607*64 && (definition-base)%64==0)
        definition=0x3f7650+(definition-base);
    unsigned char fields[72];
    writeItemFields(address,definition,fields);
    fields[34]=static_cast<unsigned char>(slot);
    unsigned hash=2166136261u;
    for(auto byte:fields)hash=(hash^byte)*16777619u;
    return hash;
}
static bool encodeMerchant(unsigned char *packet,unsigned local){
    if(local<discAddr::stock())return false;
    const auto offset=local-discAddr::stock();
    unsigned group=offset/4616, index=(offset%4616)/72;
    if(merchantItem(group,index)!=local)return false;
    packet[4]=static_cast<unsigned char>(group);
    packet[5]=static_cast<unsigned char>(index);
    unsigned hash=itemDigest(local);
    std::memcpy(packet+6,&hash,4);
    return true;
}
static unsigned resolveMerchant(const unsigned char *packet){
    unsigned local=merchantItem(packet[4],packet[5]), hash=0;
    std::memcpy(&hash,packet+6,4);
    return local && itemDigest(local)==hash?local:0;
}

// Record layout at 22FA50: counted identifier, alignment, actor and flags,
// three coordinates and two 16-bit values. No guest memory addresses.
// Private relay extension. Never use a peer-supplied function pointer or
// pass this payload to the original channel handler table.
constexpr unsigned goldEvent=4096, goldChannel=15, goldCommand=0x47;
constexpr unsigned itemEvent=8192, itemCommand=0x49, dropSeed=0x404464;
struct GroundItem { unsigned object, seen, id=0, key=0; };
constexpr unsigned spawnEvent=65536, spawnCommand=0x53, placedCommand=0x54;
struct Spawn {
    unsigned char descriptor[72], xyz[12];
    unsigned id;
};
static_assert(sizeof(Spawn)==88);
static Spawn incoming{};
static unsigned serial, partial, partialCommand;
static std::vector<GroundItem> ground;
struct Award { unsigned since; unsigned char bytes[55]; };
static std::vector<Award> awards;
// At most one pending pair. A failed preview must leave both records
// available to the normal event dispatcher in their original order.
struct BufferedEvent { unsigned char bytes[55]; };
static std::deque<BufferedEvent> preview;
static bool readEvent(unsigned char *packet);
static unsigned attemptedObject, replayObject;
static bool replayGranted;
static unsigned char attempt[55]{};
constexpr unsigned rollEvent=32768, rollCommand=0x52;
constexpr unsigned rollSites[]={0x23c168,0x23c1bc,0x23c210};
static bool hostRecord(bool send,unsigned char *packet);
constexpr unsigned containerCmd=0x51;
struct ContainerGold { unsigned area, kind, amount, xyz[3]; };
static std::deque<ContainerGold> containers;
static void resetLoot(){
    containers.clear();
    ground.clear();
    replayObject=0;
    serial=partial=0;
    nativeProbe::itemPromptTick=nativeProbe::promptId=0;
    for(auto &id:nativeProbe::requestedId)id=0;
    for(auto &flag:nativeProbe::pickupPressed)flag=false;
    incoming={};
    awards.clear();
    preview.clear();
    attemptedObject=0;
}

static bool itemSync(){
    return nativeProbe::loot && managed && sequence && state==playing && !loadingArea &&
           !ld8(nativeProbe::usa.online);
}

static float dropDistance(const unsigned char *a,const unsigned char *b){
    float x[3],y[3];
    std::memcpy(x,a,12);std::memcpy(y,b,12);
    float distance=0;
    for(unsigned i=0;i<3;++i)distance+=(x[i]-y[i])*(x[i]-y[i]);
    return distance;
}

// The USA loot generator has 71 direct callers. All use the same six
// floating-point arguments and ignore the return. A special ingredient
// can be selected by name. Send only an index into this local table.
constexpr unsigned worldCommand=0x57, namedCommand=0x4e;
constexpr unsigned ingredients[]={0,0x542f30,0x545d80,0x54a168,0x54b648,0x54bf60,0x54c708,0x54d2d8};
static bool dropPosition(const unsigned char *bytes){
    float xyz[3];
    std::memcpy(xyz,bytes,12);
    for(float v:xyz)if(!(v>=-16777216 && v<=16777216))return false;
    return true;
}
static unsigned catalogName(unsigned i){
    if(i>=607)return 0;
    unsigned name=ld32(regional(0x3f7650,0x3f8f50)+64*i);
    return name>=0x100000 && name<=0x2000000-128 && ld8(name) &&
        std::memchr(g_ram+name,0,128)?name:0;
}
static unsigned namedIndex(const unsigned char *p){
    return p[20]+256u*p[21];
}
static bool validWorldRoll(const unsigned char *p){
    if(p[1]!=46 || p[3]!=0 || p[22]>=sizeof ingredients/sizeof *ingredients ||
       p[23]>1 || !dropPosition(p+4))return false;
    float f[6];
    std::memcpy(f,p+24,sizeof f);
    for(float v:f)if(!(v>=-65536 && v<=65536))return false;
    // The game indexes its probability table with the clamped f16.
    // Several per-player calls explicitly pass 2.0, e.g. 10F4E4.
    return f[4]>=0 && f[4]<=9 && f[5]>=0 && f[5]<=2;
}
static void dropHeader(unsigned char *p,unsigned pos){
    std::memcpy(p+4,g_ram+pos,12);
    std::memcpy(p+16,g_ram+dropSeed,4);
}
// Container scripts that consume the descriptor immediately cannot be
// replayed as asynchronous drops. Keep the output buffer local and match
// a host roll by source, position and input window. The ordinary 1017FC
// call is already inside a host replay. Never intercept shops or imports.
// Observe the disc's world without substituting guest damage or drops.
// The game's built-in checksum omits enemies and inventory.
namespace {
struct DiscTrace {
    unsigned actors=0,hits=0,awards=0,items=0,pickups=0,gold=0,hash=2166136261u;
    void add(unsigned word){hash=(hash^word)*16777619u;}
    void print(unsigned tick){
        std::fprintf(stderr,"[room] disc world %u actors %u hits %u awards %u items %u pickups %u gold %u hash %08x\n",
                     tick,actors,hits,awards,items,pickups,gold,hash);
    }
} trace;
}
bool directLoot(Cpu &cpu){
    if(nativeProbe::items)return false;
    if(!nativeProbe::worldLoot || !itemSync())return false;
    unsigned site=cpu.r[31].w[0];
    unsigned reg=site==0x23bf88?20:site==0x292f74?19:site==0x28ea0c?16:0;
    if(!reg)return false;
    unsigned actor=cpu.r[reg].w[0];
    if(actor<0x100000 || actor>0x2000000-28 || (actor&3))return false;
    unsigned char p[55]{};
    std::memcpy(p,&site,4);
    dropHeader(p,actor+16);
    std::memcpy(p+20,&cpu.r[5].w[0],4);
    std::memcpy(p+24,&cpu.r[6].w[0],4);
    if(!callLauncher(9,6,0,p)){fail();return false;}
    if(!localSeat)return false;
    unsigned source,level,category;
    std::memcpy(&source,p,4);
    std::memcpy(&level,p+20,4);
    std::memcpy(&category,p+24,4);
    if(source!=site || !(dropDistance(p+4,g_ram+actor+16)<=16.f) ||
       category>2 || level>255){
        std::fprintf(stderr,"[room] unmatched direct loot input %u site %x\n",sequence,site);
        // Both world emitters branch around allocation on a zero result.
        // The third caller uses its original fallback item.
        set32(cpu.r[2],0);
        return true;
    }
    std::memcpy(g_ram+dropSeed,p+16,4);
    set32(cpu.r[5],level);
    set32(cpu.r[6],category);
    return false;
}

bool namedDrop(Cpu &cpu){
    if(!nativeProbe::worldLoot || !itemSync() || cpu.r[31].w[0]==0x174410)return false;
    if(nativeProbe::items)return localSeat!=0;
    unsigned pos=cpu.r[4].w[0], name=cpu.r[5].w[0];
    if(pos<0x100000 || pos>0x2000000-12 || name<0x100000 || name>0x2000000-128)return false;
    // Preserve scripted names with extra modifiers until their grammar is verified.
    for(unsigned i=0;i<607;++i){
        unsigned n=catalogName(i);
        if(!n || std::strncmp(reinterpret_cast<const char*>(g_ram+n),
                             reinterpret_cast<const char*>(g_ram+name),128))continue;
        if(localSeat)return true;
        unsigned char p[55]{goldChannel,20,namedCommand,0};
        dropHeader(p,pos);
        p[20]=i&255;p[21]=i>>8;
        if(!hostRecord(true,p))fail();
        return false;
    }
    std::fprintf(stderr,"[room] local scripted item input %u site %x\n",sequence,cpu.r[31].w[0]);
    return false;
}
bool lootRoll(Cpu &cpu){
    if(!itemSync())return false;
    unsigned pos=cpu.r[4].w[0], site=cpu.r[31].w[0];
    if(!site || pos>0x2000000-12)return false;
    if(site==0x174410)return false;
    if(nativeProbe::worldLoot){
        if(localSeat)return true;
        unsigned char p[55]{goldChannel,46,worldCommand,0};
        dropHeader(p,pos);
        std::memcpy(p+20,&cpu.r[5].w[0],2);
        unsigned selector=cpu.r[6].w[0];
        for(unsigned j=1;j<sizeof ingredients/sizeof *ingredients;++j)
            if(selector==ingredients[j])p[22]=j;
        p[23]=cpu.r[7].w[0]!=0;
        std::memcpy(p+24,cpu.f+12,24);
        if((selector && !p[22]) || !validWorldRoll(p)){
            std::fprintf(stderr,"[room] unsupported host roll input %u site %x selector %u\n",
                         sequence,site,unsigned(selector!=0));
            return false;
        }
        if(!hostRecord(true,p))fail();
        return false;
    }
    // These three return sites ignore the result. Only replay the host
    // invocation, even if the local interaction never ran or ran late.
    if(nativeProbe::drops)for(unsigned index=0;index<3;++index){
        if(site!=rollSites[index])continue;
        if(localSeat)return true;
        unsigned char p[55]{goldChannel,20,rollCommand,static_cast<unsigned char>(index)};
        std::memcpy(p+4,g_ram+pos,12);
        std::memcpy(p+16,g_ram+dropSeed,4);
        std::memcpy(p+20,&cpu.r[5].w[0],2);
        if(!hostRecord(true,p))fail();
        return false;
    }
    unsigned char roll[55]{};
    std::memcpy(roll,&site,4);
    std::memcpy(roll+4,g_ram+pos,12);
    std::memcpy(roll+16,g_ram+dropSeed,4);
    if(!callLauncher(9,6,0,roll)){fail();return false;}
    unsigned source;
    std::memcpy(&source,roll,4);
    if(site!=source || !(dropDistance(roll+4,g_ram+pos)<=16.f)){
        std::fprintf(stderr,"[room] missing or unmatched host drop at input %u\n",sequence);
        return false;
    }
    if(localSeat)std::memcpy(g_ram+dropSeed,roll+16,4);
    std::fprintf(stderr,"[room] host item roll input %u site %x\n",sequence,site);
    return false;
}

// Use only objects observed in local update routines. The disc stores a
// catalog pointer at +328. Convert it to the same index as its serializer.
static unsigned hashItem(unsigned index,const unsigned char *p){
    unsigned hash=(2166136261u^index)*16777619u;
    for(unsigned i=4;i<34;++i){
        if(i==6 || i==7)continue;
        hash=(hash^p[i])*16777619u;
    }
    if(items::Collection::marked(p) && !itemCollection().empty())
        for(unsigned i=36;i<(p[42]==(items::extendedSignature&255)?68u:52u);++i)hash=(hash^p[i])*16777619u;
    return hash?hash:1;
}
static unsigned descriptorKey(unsigned desc){
    unsigned offset=ld32(desc)-regional(0x3f7650,0x3f8f50);
    if(offset>=607*64 || (offset&63))return 0;
    return hashItem(offset/64,g_ram+desc);
}
static unsigned itemKey(unsigned obj){
    if(obj<0x100000 || obj>0x2000000-580 || (obj&3))return 0;
    unsigned table=ld32(obj+72);
    if(table!=regional(0x511ba8,0x513de8) && table!=regional(0x511c38,0x513e78))return 0;
    return descriptorKey(obj+328);
}

// Placed items can sleep indefinitely. Keep their identity until the
// native destructor, pickup, landing transfer or area reset. Only
// observations without an authoritative ID need the old age limit.
static bool expired(const GroundItem &entry){
    return !entry.id && sequence-entry.seen>120;
}
namespace worldAuthority {
    void observeEnemy(unsigned);
    void observeLoot(unsigned);
    void forgetLoot(unsigned);
    void reset();
    bool target(Cpu&);
}
void forgetItem(unsigned obj){
    if(hostAuthority)worldAuthority::forgetLoot(obj);
    if(!nativeProbe::items || !obj)return;
    for(auto &entry:ground)if(entry.object==obj)entry={};
    if(attemptedObject==obj)attemptedObject=0;
}

// The disc's 13E150 result is only meaningful with the online roster
// installed. Reuse its verified answer from Session::begin for this pass.
// Leave the original return register alone when there is no verified mask.
void localPrompt(Cpu &cpu){
    // Native Party never negotiates the legacy pickup-intent protocol.
    // Only the presentation query needs remapping. Keep input and awards
    // on their original disc paths.
    const bool expanded=five::active && nativeProbe::extra.enabled;
    if(!expanded && (!nativeProbe::intent || !itemSync()))return;
    unsigned actor=cpu.r[21].w[0];
    const unsigned mask=nativeProbe::session.localMask;
    if(!mask || actor<0x100000 || actor>0x2000000-972)return;
    unsigned seat=ld32(actor+968);
    if(seat==3 && expanded)
        set32(cpu.r[2],markerSeat(actor)==five::local);
    else if(!expanded && seat<seats)set32(cpu.r[2],(mask>>seat)&1u);
}

static unsigned groundId(unsigned obj){
    unsigned key=itemKey(obj);
    if(key)for(const auto &entry:ground)
        if(entry.object==obj && entry.key==key)return entry.id;
    return 0;
}

// 23B7D8 and 2929BC read the remaining gold directly from the
// container. The subsequent 1DC268 award is a separate operation.
static bool cacheContainer(const ContainerGold &g){
    if(g.area!=areaKey || g.kind>2 || !g.kind || g.amount>32767)return false;
    for(unsigned v:g.xyz)if((v&0x7fffffff)>0x4b800000)return false;
    for(auto &c:containers)if(c.kind==g.kind && !std::memcmp(c.xyz,g.xyz,12)){
        if(g.amount==c.amount)return false;
        c.amount=g.amount;
        return true;
    }
    if(containers.size()>=256)containers.pop_front();
    containers.push_back(g);
    return true;
}
static void containerPrompt(unsigned obj){
    if(obj<0x100000 || obj>0x2000000-224 || (obj&3))return;
    unsigned table=ld32(obj+72);
    unsigned kind=table==0x513168 || table==0x513468?1:table==0x5118d8?2:0;
    if(!kind)return;
    unsigned field=obj+(kind==1?220:76);
    ContainerGold g{areaKey,kind,ld16(field),{}};
    std::memcpy(g.xyz,g_ram+obj+16,12);
    if(!localSeat){
        if(!cacheContainer(g))return;
        unsigned char p[55]{goldChannel,sizeof g+2,containerCmd,0};
        std::memcpy(p+4,&g,sizeof g);
        if(!hostRecord(true,p))fail();
        std::fprintf(stderr,"[room] host container input %u type %u gold %u\n",sequence,kind,g.amount);
        return;
    }
    // Once the disc has cleared an opened container, never refill it
    // from a late preview. The host sends the actual credit separately.
    if(!g.amount && ld32(obj+(kind==1?216:132)))return;
    for(const auto &c:containers)if(c.kind==kind && !std::memcmp(c.xyz,g.xyz,12)){
        if(g.amount!=c.amount){
            std::fprintf(stderr,"[room] guest container input %u gold %u -> %u\n",sequence,g.amount,c.amount);
            st16(field,c.amount);
        }
        return;
    }
}

// 1B27E0 has the complete native nearby list and its nearest index.
// Keep the native selection for every local action and every selected
// item. Only recover a remote pickup that would trigger a non-item
// action on this host. blockInteraction still rejects conflicting IDs.
void interactionTarget(Cpu &cpu){
    if(!nativeProbe::intent || !itemSync())return;
    unsigned actor=cpu.r[17].w[0], list=cpu.r[16].w[0];
    if(actor<0x100000 || actor>0x2000000-972 || list<0x100000 ||
       list>0x2000000-1024 || list!=cpu.r[29].w[0]+64)return;
    unsigned index=cpu.r[9].w[0];
    if(index>=256)return;
    unsigned selected=ld32(list+index*4);
    containerPrompt(selected);
    if(localSeat || cpu.r[23].w[0])return;
    unsigned seat=ld32(actor+968);
    if(!seat || seat>=seats || !nativeProbe::requestedId[seat] || itemKey(selected))return;
    for(unsigned i=0;i<256;++i){
        unsigned obj=ld32(list+i*4);
        if(!obj)break;
        if(groundId(obj)==nativeProbe::requestedId[seat] && (ld32(obj+12)&0x100000)){
            set32(cpu.r[9],i);
            return;
        }
    }
}

void interactionPrompt(Cpu &cpu){
    if(!nativeProbe::intent || !itemSync())return;
    unsigned actor=cpu.r[17].w[0];
    if(actor<0x100000 || actor>0x2000000-972 || ld32(actor+968)!=localSeat)return;
    if(localSeat==3 && five::active && nativeProbe::extra.enabled && markerSeat(actor)!=five::local)return;
    if(!cpu.r[23].w[0] || (nativeProbe::session.localMask && !(nativeProbe::session.localMask&(1u<<localSeat))))return;
    nativeProbe::itemPromptTick=(cpu.r[2].w[0] && itemKey(cpu.r[18].w[0]))?sequence:0;
    nativeProbe::promptId=nativeProbe::itemPromptTick?groundId(cpu.r[18].w[0]):0;
}
bool blockInteraction(Cpu &cpu){
    unsigned player=cpu.r[8].w[0];
    if(!nativeProbe::intent || player>=seats || !nativeProbe::pickupPressed[player] ||
       !itemSync())return false;
    unsigned id=nativeProbe::requestedId[player],obj=cpu.r[18].w[0];
    if(id?groundId(obj)==id:itemKey(obj)!=0)return false;
    std::fprintf(stderr,"[room] blocked conflicting pickup input %u P%u id %u\n",sequence,player+1,id);
    return true;
}

static void remember(GroundItem item){
    for(auto &entry:ground)if(entry.object==item.object){entry=item;return;}
    for(auto &entry:ground)if(!entry.object || expired(entry)){entry=item;return;}
    if(ground.size()<1024)ground.push_back(item);
}
void trackItem(unsigned obj){
    if(hostAuthority && inDiscLoop())worldAuthority::observeLoot(obj);
    if(!nativeProbe::loot || (!localSeat && !nativeProbe::items) || !itemSync())return;
    unsigned key=itemKey(obj);
    if(!key)return;
    for(auto &entry:ground)if(entry.object==obj && (!entry.id || entry.key==key)){
        entry.seen=sequence;
        return;
    }
    remember({obj,sequence});
}

static unsigned resolvePickup(const unsigned char *packet){
    unsigned key;
    std::memcpy(&key,packet+4,4);
    if(!key)return 0;
    unsigned id=0;
    if(packet[1]==22)std::memcpy(&id,packet+20,4);
    if(packet[1]==22 && !id)return 0;
    unsigned found=0;
    bool ambiguous=false;
    float nearest=17;
    for(auto entry:ground){
        if(expired(entry) || itemKey(entry.object)!=key)continue;
        if(id){
            if(entry.id==id && entry.key==key)return entry.object;
            continue;
        }
        float d=dropDistance(packet+8,g_ram+entry.object+16);
        if(!(d<=16.f))continue;
        if(d==nearest)ambiguous=true;
        if(d<nearest){nearest=d;found=entry.object;ambiguous=false;}
    }
    return ambiguous?0:found;
}

constexpr unsigned xpEvent=16384, xpCommand=0x58;
static bool validExperience(unsigned seat,unsigned amount){
    if(seat>=seats || !amount)return false;
    const unsigned level=ld8(nativeProbe::usa.record+seat*0x4c30+89);
    if(!level || level>80)return false;
    // Same per-kill cap and verified USA level table as 1120AC / 1121AC.
    constexpr unsigned table=0x41b558;
    const unsigned at=table+4*level;
    unsigned limit=level<80?ld32(at+4)-ld32(at):ld32(at);
    return amount<=limit && amount<=9999999;
}
static unsigned hostCategory(const unsigned char *packet){
    const unsigned channel=packet[0], length=packet[1], type=packet[2];
    if(channel>=16 || !length || length>50)return 0;
    if(channel==goldChannel && type==worldCommand)
        return nativeProbe::worldLoot && validWorldRoll(packet)?rollEvent:0;
    if(channel==goldChannel && type==namedCommand)
        return nativeProbe::worldLoot && length==20 && !packet[3] &&
            dropPosition(packet+4) && catalogName(namedIndex(packet))?rollEvent:0;
    if(channel==goldChannel && type==rollCommand){
        if(!nativeProbe::drops || nativeProbe::worldLoot || length!=20 || packet[3]>=3)return 0;
        float xyz[3];
        std::memcpy(xyz,packet+4,sizeof xyz);
        for(float v:xyz)if(!(v>=-16777216 && v<=16777216))return 0;
        return rollEvent;
    }
    if(channel==goldChannel && type==xpCommand){
        if(!nativeProbe::combat || length!=6)return 0;
        unsigned amount;
        std::memcpy(&amount,packet+4,4);
        return validExperience(packet[3],amount)?xpEvent:0;
    }
    if(channel==goldChannel && type==itemCommand)
        return nativeProbe::loot && (length==18 || (nativeProbe::items && length==22)) && packet[3]<seats ? itemEvent : 0;
    if(channel==goldChannel && type==goldCommand){
        if(!nativeProbe::gold || length!=18 || packet[3]>=seats)return 0;
        unsigned amount;
        std::memcpy(&amount,packet+4,4);
        if(!amount || amount>99999999)return 0;
        for(unsigned i=0;i<3;++i){
            unsigned bits;
            std::memcpy(&bits,packet+8+i*4,4);
            if((bits&0x7fffffff)>0x4b800000)return 0;
        }
        return goldEvent;
    }
    const unsigned handler=ld32(nativeProbe::layout().table+4*channel);
    if(channel==ld32(discAddr::inventoryChannel()) && handler==discAddr::inventoryHandler() && packet[3]<seats){
        if(length==3 && (type==5 || type==9))return 64;
        if(length==4 && type==6 && packet[4]<8 && !packet[5])return 64;
    }
    if(channel==ld32(discAddr::merchantChannel()) && handler==regional(0x1c5d28,0x1c6a20u) && type==0 && length==8 &&
       packet[3]<seats && resolveMerchant(packet))return 128;
    if(channel==ld32(discAddr::dialogChannel()) && handler==regional(0x22ee2c,0x230104u)){
        if(!type && length>=24){
            const unsigned n=packet[3], tail=(n+5)&~3u;
            if(!n || tail+20!=length || packet[2+tail]>=seats || packet[2+tail+3])return 0;
            for(unsigned i=0;i<n;++i){
                unsigned b=packet[4+i];
                if(!((b>='a' && b<='z') || (b>='A' && b<='Z') ||
                     (b>='0' && b<='9') || b=='_' || b=='-'))return 0;
            }
            for(unsigned i=0;i<3;++i){
                unsigned bits;
                std::memcpy(&bits,packet+2+tail+4+i*4,4);
                if((bits&0x7fffffff)>0x4b800000)return 0;
            }
            return 2;
        }
        if((length==1 && (type==1 || type==3 || type==4)) ||
           (length==2 && type==2 && (packet[3]==1 || packet[3]==255)))return 4;
    }
    if(channel==ld32(nativeProbe::layout().selector) && handler==nativeProbe::layout().handler &&
       type==7 && ld32(nativeProbe::layout().cases+28)==regional(0x1d9004,0x1d9d14u) &&
       catalogLevel(packet+3,length-1))return 8;
    return 0;
}

// Some original handlers call synchronous IOP services. They can yield
// across a scheduler boundary. Keep the continuation on this EE thread's
// own stack so the scheduler can resume the actual handler and its caller.
constexpr unsigned padEntry=0x174410, eventFrame=352, frameTag=0x52544145;
// Match the disc's 107EA4 serializer. Only the catalog index and
// initialized fields cross the wire. Never copy stack padding or pointers.
static unsigned catalogWord(unsigned word,bool restore){
    // Both leaf routines operate on just the first descriptor word.
    unsigned base=regional(0x3f7650,0x3f8f50);
    unsigned fallback=restore?base+word*64:(word-base)/64;
    if(!nativeProbe::intent)return fallback;
    constexpr unsigned scratch=0x1ffdf00;
    nativeProbe::Preserve<4> saved(scratch);
    st32(scratch,word);
    Cpu codec{};codec.budget=128;
    set32(codec.r[4],scratch);set32(codec.r[31],0x100000);
    call(codec,restore?regional(0x107ec0,0x107ee8):regional(0x107ea4,0x107ecc),0);
    return codec.pc==0x100000 && ld32(scratch)==fallback?ld32(scratch):fallback;
}
static bool encodeItem(unsigned desc,unsigned char *out){
    if(desc<0x100000 || desc>0x2000000-72 || (desc&3) || !descriptorKey(desc))return false;
    writeItemFields(desc,catalogWord(ld32(desc),false),out);
    return true;
}

static bool decodeItem(unsigned char *in){
    unsigned index;
    std::memcpy(&index,in,4);
    if(!catalogName(index))return false;
    if(items::Collection::marked(in) && !itemCollection().identify(index,in))return false;
    unsigned def=catalogWord(index,true);
    if(ld8(def+29)>2 || in[6] || in[7] || in[34] || in[35])return false;
    // 1083F8 indexes the 134 models by base plus optional variant.
    unsigned model=ld16(def+52);
    if(in[12]&16)model+=(in[9]>>3)&31;
    if(model>=134 || !ld32(regional(0x3e9ce0,0x3eb5e0)+16*model))return false;
    for(unsigned i=36;i<68;i+=8){
        unsigned slot=in[i]+256u*in[i+1];
        if(slot!=65535 && slot>=607)return false;
    }
    std::memcpy(in,&def,4);
    return true;
}

static void syncInline(unsigned desc,unsigned pos,unsigned site);
// This script keeps a descriptor inline at actor+80. Its caller uses
// the result immediately, including the fallback quantity set at 28EA30.
void embeddedLoot(Cpu &cpu){
    if(!nativeProbe::items || !itemSync())return;
    unsigned desc=cpu.r[17].w[0];
    if(desc<0x100050 || desc>0x2000000-72 || ld32(desc-8)!=0x50d6d8)return;
    syncInline(desc,desc-64,0x28ea38);
}
void mapLoot(Cpu &cpu){
    if(!nativeProbe::items || !itemSync())return;
    unsigned obj=cpu.r[21].w[0];
    if(obj>=0x100000 && obj<=0x2000000-400 && ld32(obj+72)==0x511c38)
        syncInline(obj+328,obj+16,0x159568);
}

static void syncInline(unsigned desc,unsigned pos,unsigned site){
    unsigned char data[72]{};
    if(!localSeat && !encodeItem(desc,data))return;
    for(unsigned i=0;i<2;++i){
        unsigned char p[55]{};
        // Tie the second half to the selected first half even when two
        // scripts run at the same coordinates in reverse order.
        unsigned tag=i?(0x80000000u | (hashItem(site,data)>>1)):site;
        std::memcpy(p,&tag,4);
        std::memcpy(p+4,g_ram+pos,12);
        std::memcpy(p+16,data+36*i,36);
        if(!callLauncher(9,6,0,p)){fail();return;}
        if(std::memcmp(p,&tag,4) || !(dropDistance(p+4,g_ram+pos)<=16.f)){
            std::fprintf(stderr,"[room] unmatched embedded item input %u\n",sequence);
            return;
        }
        std::memcpy(data+36*i,p+16,36);
    }
    if(localSeat){
        if(decodeItem(data))std::memcpy(g_ram+desc,data,72);
        else std::fprintf(stderr,"[room] invalid inline item input %u\n",sequence);
    }
}

// Only the verified 584-byte descriptor callers branch safely on null.
// Leave effects and other uses of the shared allocator alone.
static constexpr unsigned dropReturns[]={
    0x100c90,0x101198,0x10135c,0x1014cc,0x10180c,
    0x23bb5c,0x23bd18,0x23bf98,0x23c2e4,0x23f254,0x23f690,0x23f8f8,
    0x291828,0x291a94,0x292b58,0x292d08,0x292f84
};
static constexpr unsigned placedReturns[]={0x145c48,0x145c90,0x145eb4,0x1460fc,0x146200,0x1c2490,0x1c47e0};
static unsigned replayFrame(const Cpu &cpu){
    unsigned sp=cpu.r[29].w[0], outer=sp+240;
    if(!localSeat || sp<0x100000 || sp>0x2000000-eventFrame-240 ||
       ld32(sp+232)!=padEntry || ld32(outer+64)!=frameTag ||
       ld32(outer+68)!=outer+eventFrame || ld32(outer+72)!=spawnEvent)return 0;
    return outer+256;
}
// The four ordinary generator branches finish their own descriptor
// before allocating. Let the disc finish the spawn only when the next
// complete host pair agrees. Never wait for a future controller frame.
static unsigned rollDescriptor(const Cpu &cpu,unsigned site){
    unsigned sp=cpu.r[29].w[0];
    unsigned offset=site==0x101198?16:site==0x10135c?160:site==0x1014cc?304:site==0x10180c?448:0;
    if(!offset || sp<0x100000 || sp>0x2000000-752-eventFrame)return 0;
    unsigned parent=sp+752;
    if(ld32(sp+696)!=padEntry || ld32(parent+64)!=frameTag ||
       ld32(parent+68)!=parent+eventFrame || ld32(parent+72)!=rollEvent ||
       ld8(parent+77)!=worldCommand)return 0;
    return sp+offset;
}

static unsigned matchingRoll(unsigned desc){
    if(partial || !desc)return 0;
    unsigned id=0;
    for(unsigned part=0;part<2;++part){
        if(preview.size()<=part){
            BufferedEvent record{};
            if(!hostRecord(false,record.bytes)){fail();return 0;}
            if(!record.bytes[1])return 0;
            preview.push_back(record);
        }
        auto p=preview[part].bytes;
        if(p[0]!=goldChannel || p[1]!=50 || p[2]!=spawnCommand || p[3]!=part)return 0;
        unsigned tag;
        std::memcpy(&tag,p+4,4);
        if(!tag || tag<=serial || (part && tag!=id))return 0;
        id=tag;
    }
    auto tail=preview[1].bytes;
    unsigned char local[72];
    if(std::memcmp(tail+48,&id,4) || !dropPosition(tail+36) || !encodeItem(desc,local) ||
       std::memcmp(local,preview[0].bytes+8,44) || std::memcmp(local+44,tail+8,28))return 0;
    return id;
}

bool itemAllocate(Cpu &cpu){
    if(!nativeProbe::items || !localSeat)return false;
    unsigned size=cpu.r[4].w[0];
    if((size!=400 && size!=584) || !itemSync())return false;
    unsigned ra=cpu.r[31].w[0];
    if(size==400){
        for(unsigned site:placedReturns)if(ra==site){
            set32(cpu.r[2],0);
            return true;
        }
        return false;
    }
    if(ra==0x100c90){
        if(unsigned record=replayFrame(cpu)){
            if(ld8(record-256+77)==placedCommand)set32(cpu.r[4],400);
            return false;
        }
    }
    if(nativeProbe::intent && matchingRoll(rollDescriptor(cpu,ra)))return false;
    for(unsigned site:dropReturns)if(ra==site){
        set32(cpu.r[2],0);
        return true;
    }
    return false;
}

// Enter after the original named-drop prologue. Skip its randomization
// and use the disc's model selection, allocator, registration and cleanup.
bool itemReplay(Cpu &cpu){
    if(!nativeProbe::items)return false;
    unsigned record=replayFrame(cpu);
    if(!record)return false;
    unsigned sp=cpu.r[29].w[0];
    std::memcpy(g_ram+sp+16,g_ram+record,72);
    std::memcpy(g_ram+sp+112,g_ram+record+72,12);
    set32(cpu.r[16],sp+112);
    return true;
}
// Reuse the same saved frame for direct placement. Its constructor
// returns to the named routine's epilogue, including after an IOP yield.
bool placedReplay(Cpu &cpu){
    if(!nativeProbe::items)return false;
    unsigned record=replayFrame(cpu);
    if(!record || ld8(record-256+77)!=placedCommand)return false;
    unsigned obj=cpu.r[2].w[0];
    set32(cpu.r[20],obj);
    if(!obj){cpu.pc=0x100d34;return true;}
    set32(cpu.r[4],obj);set32(cpu.r[5],record+72);
    set32(cpu.r[6],record);set32(cpu.r[7],0);
    set32(cpu.r[31],0x100d34);
    call(cpu,0x1590ec,0);
    return true;
}

// A thrown drop becomes a different, smaller object when it lands.
// Transfer its identity before the old object goes back to the pool.
void itemLanded(Cpu &cpu){
    if(!nativeProbe::items || !itemSync() || cpu.r[31].w[0]!=0x156c54)return;
    unsigned desc=cpu.r[6].w[0], obj=cpu.r[4].w[0];
    for(auto &entry:ground)if(entry.id && entry.object+328==desc && entry.key==itemKey(entry.object)){
        GroundItem landed{obj,sequence,entry.id,entry.key};
        entry={};
        remember(landed);
        return;
    }
}
void itemResult(Cpu &cpu){
    if(!nativeProbe::items)return;
    unsigned record=replayFrame(cpu);
    if(!record)return;
    unsigned obj=cpu.r[20].w[0], key=itemKey(obj), id=ld32(record+84);
    if(!key || key!=descriptorKey(record)){
        std::fprintf(stderr,"[room] item construction failed input %u id %u\n",sequence,id);
        nativeEvents.fetch_or(16);
        return;
    }
    remember({obj,sequence,id,key});
    std::fprintf(stderr,"[room] guest item input %u id %u key %08x\n",sequence,id,key);
}

static void sendItem(unsigned obj,unsigned desc,unsigned pos,unsigned char command,unsigned quantity);
void placedConstruct(Cpu &cpu){
    if(!nativeProbe::items || localSeat || !itemSync())return;
    // Two inventory split paths overwrite the count immediately after construction.
    unsigned ra=cpu.r[31].w[0];
    unsigned count=ra==0x1c24ac?cpu.r[17].w[0]&65535:ra==0x1c47fc?cpu.r[20].w[0]&65535:65536;
    sendItem(cpu.r[4].w[0],cpu.r[6].w[0],cpu.r[5].w[0],placedCommand,count);
}
void itemConstruct(Cpu &cpu){
    if(inDiscLoop()){
        if(cpu.r[10].w[0]==1089 && cpu.r[11].w[0]>=0x100000 && cpu.r[11].w[0]<=0x2000000-72){
            if(hostAuthority)worldAuthority::observeLoot(cpu.r[4].w[0]);
            ++trace.items;
            trace.add(descriptorKey(cpu.r[11].w[0]));
        }
        return;
    }
    if(!nativeProbe::items || cpu.r[10].w[0]!=1089 || !cpu.r[11].w[0])return;
    unsigned pos=cpu.r[5].w[0];
    if(pos<0x100000 || pos>0x2000000-12)return;
    if(localSeat){
        // The allocator may have returned null. Commit only on actual
        // constructor entry, with the original local descriptor intact.
        if(nativeProbe::intent && preview.size()==2){
            unsigned ra=cpu.r[31].w[0];
            unsigned site=ra==0x101238?0x101198:ra==0x1013fc?0x10135c:
                          ra==0x101568?0x1014cc:ra==0x1018b0?0x10180c:0;
            unsigned desc=rollDescriptor(cpu,site);
            if(desc && desc==cpu.r[11].w[0]){
                if(unsigned id=matchingRoll(desc)){
                    std::memcpy(g_ram+pos,preview[1].bytes+36,12);
                    serial=id;
                    preview.clear();
                    unsigned key=descriptorKey(desc);
                    remember({cpu.r[4].w[0],sequence,id,key});
                    std::fprintf(stderr,"[room] native roll matched input %u id %u key %08x\n",sequence,id,key);
                    return;
                }
            }
        }
        // Replace the named routine's +36 offset with the exact final XYZ.
        if(cpu.r[31].w[0]==0x100d34)
            if(unsigned record=replayFrame(cpu))std::memcpy(g_ram+pos,g_ram+record+72,12);
        return;
    }
    if(!itemSync())return;
    sendItem(cpu.r[4].w[0],cpu.r[11].w[0],pos,spawnCommand,65536);
}
static void sendItem(unsigned obj,unsigned desc,unsigned pos,unsigned char command,unsigned quantity){
    if(pos<0x100000 || pos>0x2000000-12)return;
    Spawn drop{};
    if(!encodeItem(desc,drop.descriptor) || !dropPosition(g_ram+pos))return;
    std::memcpy(drop.xyz,g_ram+pos,12);
    drop.id=++serial;
    unsigned key=descriptorKey(desc);
    if(quantity<=65535){
        std::memcpy(drop.descriptor+4,&quantity,2);
        key=hashItem((ld32(desc)-regional(0x3f7650,0x3f8f50))/64,drop.descriptor);
    }
    remember({obj,sequence,drop.id,key});
    for(unsigned char part=0;part<2;++part){
        unsigned char p[55]{goldChannel,50,command,part};
        std::memcpy(p+4,&drop.id,4);
        std::memcpy(p+8,reinterpret_cast<const unsigned char*>(&drop)+44*part,44);
        if(!hostRecord(true,p)){fail();return;}
    }
    std::fprintf(stderr,"[room] host item input %u id %u key %08x\n",sequence,drop.id,key);
}

// Reliable host stream, scoped to one area. Only a complete pair can
// schedule a native call. The second fragment repeats the serial at tail.
static bool spawnFragment(const unsigned char *p){
    unsigned id;
    std::memcpy(&id,p+4,4);
    if(!nativeProbe::items || !localSeat || p[1]!=50 || p[3]>1 || !id || id<=serial)return false;
    if(!p[3]){
        partial=id;partialCommand=p[2];
        std::memcpy(&incoming,p+8,44);
        return true;
    }
    if(partial!=id || partialCommand!=p[2])return false;
    partial=0;
    std::memcpy(reinterpret_cast<unsigned char*>(&incoming)+44,p+8,44);
    if(incoming.id!=id || !dropPosition(incoming.xyz) || !decodeItem(incoming.descriptor))return false;
    serial=id;
    return true;
}

static bool finishHostEvent(Cpu &cpu){
    unsigned sp=cpu.r[29].w[0];
    if(cpu.r[31].w[0]!=padEntry || sp<0x100000 || sp>0x2000000-eventFrame ||
       ld32(sp+64)!=frameTag || ld32(sp+68)!=sp+eventFrame)return false;
    if(ld32(sp+72)==itemEvent && replayObject){
        std::fprintf(stderr,"[room] guest inventory %s input %u P%u id %u\n",
                     replayGranted?"credited":"declined",sequence,ld32(sp+248)+1,ld32(sp+252));
        replayObject=0;
    }
    nativeEvents.fetch_or(ld32(sp+72)|2048);
    std::fprintf(stderr,"[room] applied host event input %u channel %u command %u\n",
                 sequence,ld8(sp+76),ld8(sp+77));
    if(ld32(sp+72)==rollEvent || ld32(sp+72)==spawnEvent)std::memcpy(cpu.f+12,g_ram+sp+224,24);
    st32(sp+64,0);
    std::memcpy(cpu.r+4,g_ram+sp+80,8*sizeof(Reg128));
    std::memcpy(cpu.r+31,g_ram+sp+208,sizeof(Reg128));
    set32(cpu.r[29],sp+eventFrame);
    return true;
}

static void prepareRoll(Cpu &cpu,const unsigned char *packet,unsigned data){
    set32(cpu.r[4],data);
    // Recreate the constant arguments of the three disc call sites.
    // No guest object, inventory address or function pointer is sent.
    static constexpr unsigned weights[]={0x40a00000,0x40c00000,0x41100000};
    static constexpr unsigned odds[]={0x3f733333,0x3ca3d70a,0x3ba3d70a};
    std::memcpy(g_ram+data,packet+4,12);
    std::memcpy(g_ram+dropSeed,packet+16,4);
    if(packet[2]==namedCommand){
        set32(cpu.r[5],catalogName(namedIndex(packet)));
        return;
    }
    if(packet[2]==worldCommand){
        std::memcpy(cpu.f+12,packet+24,24);
        set32(cpu.r[6],ingredients[packet[22]]);
        set32(cpu.r[7],packet[23]);
    }else{
        cpu.f[12]=0x42100000;cpu.f[13]=0x40000000;cpu.f[14]=cpu.f[15]=0;
        cpu.f[16]=weights[packet[3]];cpu.f[17]=odds[packet[3]];
        set32(cpu.r[6],0);set32(cpu.r[7],0);
    }
    short angle;
    std::memcpy(&angle,packet+20,2);
    set32(cpu.r[5],angle);
}

static bool applyHostEvent(Cpu &cpu,const unsigned char *packet){
    unsigned kind=hostCategory(packet);
    if(packet[0]==goldChannel && (packet[2]==spawnCommand || packet[2]==placedCommand)){
        if(packet[3]!=1 || !spawnFragment(packet))return false;
        kind=spawnEvent;
    }
    if(!kind)return false;
    const unsigned item=kind==itemEvent?resolvePickup(packet):0;
    if(kind==itemEvent && !item)return false;
    const unsigned stack=cpu.r[29].w[0];
    if(stack<0x110000 || stack>0x2000000 || (stack&15))return false;
    const unsigned sp=stack-eventFrame, data=stack-64;
    st32(sp+64,frameTag);st32(sp+68,stack);st32(sp+72,kind);
    st8(sp+76,packet[0]);st8(sp+77,packet[2]);
    std::memcpy(g_ram+sp+80,cpu.r+4,8*sizeof(Reg128));
    std::memcpy(g_ram+sp+208,cpu.r+31,sizeof(Reg128));
    std::memcpy(g_ram+data,packet+2,packet[1]);
    if(kind==128){
        st16(data+2,0);
        st32(data+4,resolveMerchant(packet));
    }
    // Inventory subtype 9 reads a halfword but consumes its low byte only.
    if(kind==64 && packet[2]==9)st8(data+3,0);
    if(kind==8){
        const auto level=catalogLevel(packet+3,packet[1]-1);
        std::memcpy(g_ram+data+1,g_ram+level,packet[1]-1);
        st8(0x44f208,0);
    }
    set32(cpu.r[29],sp);
    set32(cpu.r[4],data);
    set32(cpu.r[5],packet[1]);
    set32(cpu.r[31],padEntry);
    if(kind==spawnEvent){
        std::memcpy(g_ram+sp+224,cpu.f+12,24);
        std::memcpy(g_ram+sp+256,&incoming,sizeof incoming);
        set32(cpu.r[4],sp+328);
        call(cpu,0x100ba0,0);
    }else if(kind==rollEvent){
        std::memcpy(g_ram+sp+224,cpu.f+12,24);
        prepareRoll(cpu,packet,data);
        call(cpu,packet[2]==namedCommand?0x100ba0:0x100d54,0);
    }else if(kind==xpEvent){
        unsigned amount;
        std::memcpy(&amount,packet+4,4);
        set32(cpu.r[4],packet[3]);set32(cpu.r[5],amount);
        call(cpu,0x1d3150,0);
    }else if(kind==itemEvent){
        replayObject=item;
        replayGranted=false;
        st32(sp+248,packet[3]);
        st32(sp+252,0);
        for(auto &entry:ground)if(entry.object==item){
            st32(sp+252,entry.id);
            // The native destructor releases tracked IDs on success.
            if(!entry.id)entry={};
        }
        set32(cpu.r[4],item);
        set32(cpu.r[5],packet[3]);
        call(cpu,ld32(item+72)==0x511ba8?0x155020:0x159b38,0);
    }else if(kind==goldEvent){
        set32(cpu.r[4],packet[3]);
        set32(cpu.r[5],data);
        unsigned amount;
        std::memcpy(&amount,packet+4,4);
        set32(cpu.r[6],amount);
        std::memcpy(g_ram+data,packet+8,12);
        std::fprintf(stderr,"[room] guest award input %u P%u gold %u\n",sequence,packet[3]+1,amount);
        call(cpu,0x1dc268,0);
    }else call(cpu,ld32(nativeProbe::usa.table+4*packet[0]),0);
    return true;
}

static bool readEvent(unsigned char *packet){
    if(preview.empty())return hostRecord(false,packet);
    std::memcpy(packet,preview.front().bytes,55);
    preview.pop_front();
    return true;
}

static bool hostRecord(bool send,unsigned char *packet){
    using namespace nativeProbe;
    if(!datagrams)return callLauncher(9,send?1:2,0,packet);
    unsigned char wire[82]{};
    if(send && !codec(wire,packet,true)){
        std::fprintf(stderr,"[room] BD3F build failed, using legacy event\n");
        return callLauncher(9,1,0,packet);
    }
    if(!callLauncher(9,send?4:5,0,wire))return false;
    if(!send){
        if(!wire[0]){std::memcpy(packet,wire+1,52);return true;}
        if(!codec(wire,packet,false))return false;
    }
    if(packet[0]==goldChannel && packet[2]==0x50)return true;
    std::fprintf(stderr,"[room] BD3F %s channel %u command %u\n",send?"sent":"parsed",packet[0],packet[2]);
    return true;
}

// The disc accumulates damage at 116750, then consumes it once at
// 110D30. Send that aggregate, including the host's post-hit HP. Only
// touch actors at their own update hook, never through a network address.
namespace battle {
constexpr unsigned enemyCmd=0x43, healthCmd=0x48, hurtCmd=0x44, motionCmd=0x50;
struct Enemy {
    unsigned kind;
    float spawn[3], position[3], hp, damage;
    unsigned effects;
    unsigned short direction;
    unsigned char credit, target;
    float maximum;
};
static_assert(sizeof(Enemy)==48);
struct Health { float current, maximum; };
struct Observed {
    unsigned object, seen, sent, credit;
    Enemy state;
    unsigned target=255, targetTick=0, bound=256;
    float adjustment[3]{};
    unsigned remaining=0, adjustedAt=0, held=0;
    float lastHost[3]{};
};
struct Pending {
    unsigned id, received;
    Enemy state;
};
static Observed actors[256]{};
static std::vector<Pending> pending;
static unsigned hits, corrections, unmatched, denied, xpAwards;
static unsigned cursor, healthTick[4]{}, healthSeen[4]{};
static Health health[4]{};
struct Hurt { Health before; float damage; unsigned effects, direction; };
struct QueuedHurt { Hurt hit; unsigned received; };
static std::vector<QueuedHurt> hurt[4];
struct Motion { unsigned area, tick; float xyz[3]; };
struct Trail {
    unsigned actor, sent, applied;
    Motion frames[32], incoming[64];
};
static Trail trails[4]{};
static unsigned playerHits, positions, moves, remaps;
static bool validPosition(const float *pos){
    for(unsigned i=0;i<3;++i)if(!(pos[i]>=-16777216 && pos[i]<=16777216))return false;
    return true;
}

static void clear(){
    for(auto &actor:actors)actor={};
    pending.clear();
    for(auto &queue:hurt)queue.clear();
    for(auto &t:trails)t={};
    positions=moves=remaps=playerHits=0;
    hits=corrections=unmatched=denied=xpAwards=0;
    cursor=0;
    for(unsigned i=0;i<4;++i){healthTick[i]=healthSeen[i]=0;health[i]={};}
}
static bool active(){
    return nativeProbe::combat && itemSync() && privateSave.owner==4 && importSignal.owner==4;
}
static bool valid(Health h){
    return h.maximum>0 && h.maximum<=10000000 && h.current>=0 && h.current<=h.maximum;
}
static bool valid(const Enemy &e){
    if(!e.kind || e.kind>0x8000 || (e.target<254 && e.target>=seats) || (e.credit!=255 && e.credit>=seats) ||
       !(e.maximum>0 && e.maximum<=10000000 && e.hp>=-10000000 && e.hp<=e.maximum &&
         e.damage>=0 && e.damage<=10000000))return false;
    for(auto p:{e.spawn,e.position})for(unsigned i=0;i<3;++i)
        if(!(p[i]>=-16777216 && p[i]<=16777216))return false;
    return true;
}
static float distance2(const float *a,const float *b){
    float d=0;
    for(unsigned i=0;i<3;++i)d+=(a[i]-b[i])*(a[i]-b[i]);
    return d;
}
static bool same(const Enemy &a,const Enemy &b){
    return a.kind==b.kind && a.maximum==b.maximum && distance2(a.spawn,b.spawn)<=16;
}
// +560 comes from a wrapping allocation counter (109EB8..109EF4).
// Use it as a hint. The constructor also retains the spawn at +948.
// Resolve only against recently observed actors and keep the binding
// one-to-one. Max HP can differ after a local difficulty/random roll.
static bool matches(unsigned slot,const Pending &p){
    auto &candidate=actors[slot];
    auto eligible=[&](const Observed &a){
        return a.object && sequence-a.seen<=8 && a.state.kind==p.state.kind &&
            distance2(a.state.spawn,p.state.spawn)<=16;
    };
    if(!eligible(candidate))return false;
    if(candidate.bound==p.id)return true;
    if(candidate.bound!=256 && sequence-candidate.targetTick<=120)return false;
    float best=distance2(candidate.state.spawn,p.state.spawn);
    for(unsigned i=0;i<256;++i){
        if(i==slot)continue;
        const auto &other=actors[i];
        if(!eligible(other))continue;
        if(other.bound==p.id)return false;
        if(other.bound!=256 && sequence-other.targetTick<=120)continue;
        float d=distance2(other.state.spawn,p.state.spawn);
        if(d<best || (d==best && slot!=p.id))return false;
    }
    return true;
}
static bool receive(const unsigned char *packet){
    if(!active() || !localSeat)return false;
    unsigned id=packet[3];
    if(packet[2]==motionCmd){
        if(id>=seats || packet[1]!=sizeof(Motion)+2)return false;
        Motion m;
        std::memcpy(&m,packet+4,sizeof m);
        if(!validPosition(m.xyz) || !m.tick)return false;
        auto &t=trails[id];
        if(m.area==areaKey && m.tick>t.applied && m.tick<=sequence+32 &&
           m.tick+31>=sequence)t.incoming[m.tick%64]=m;
        return true;
    }
    if(packet[2]==hurtCmd){
        if(packet[1]!=sizeof(Hurt)+2 || id>=seats || hurt[id].size()>=60)return false;
        Hurt h;
        std::memcpy(&h,packet+4,sizeof h);
        if(!valid(h.before) || !h.before.current || !(h.damage>0 && h.damage<=10000000) ||
           h.direction>65535)return false;
        hurt[id].push_back({h,sequence});
        healthSeen[id]=0; // discard any older health snapshot
        return true;
    }
    if(packet[2]==healthCmd){
        if(packet[1]!=10 || id>=seats)return false;
        Health h;
        std::memcpy(&h,packet+4,sizeof h);
        if(!valid(h))return false;
        health[id]=h;healthSeen[id]=sequence;
        return true;
    }
    if(packet[1]!=50 || packet[2]!=enemyCmd)return false;
    Enemy e;
    std::memcpy(&e,packet+4,sizeof e);
    if(!valid(e))return false;
    for(auto it=pending.begin();it!=pending.end();){
        if(it->id==id && !it->state.damage && same(it->state,e))
            it=pending.erase(it);
        else ++it;
    }
    if(pending.size()>=256)return false;
    pending.push_back({id,sequence,e});
    return true;
}
static void send(unsigned cmd,unsigned id,const void *data,unsigned size){
    unsigned char packet[55]{goldChannel,static_cast<unsigned char>(size+2),
                             static_cast<unsigned char>(cmd),static_cast<unsigned char>(id)};
    std::memcpy(packet+4,data,size);
    if(!hostRecord(true,packet))fail();
}
// Compare the same input on each peer. Applying only the displacement
// preserves movement since that frame instead of replaying a late position.
static void motion(unsigned id,unsigned obj){
    auto &t=trails[id];
    if(t.actor && t.actor!=obj)t={};
    t.actor=obj;
    Motion now{areaKey,sequence,{}};
    std::memcpy(now.xyz,g_ram+obj+16,12);
    if(!validPosition(now.xyz))return;
    if(!localSeat){
        t.frames[sequence%32]=now;
        if(!t.sent || (sequence!=t.sent && sequence%8==id*2)){
            send(motionCmd,id,&now,sizeof now);
            t.sent=sequence;
            ++positions;
        }
        return;
    }
    auto &frame=t.frames[sequence%32];
    if(frame.tick!=sequence)frame=now;
    // A guest can be a few inputs behind. Do not replace a usable
    // correction with one for a future frame.
    Motion remote{};
    for(unsigned i=0;i<32 && i<sequence;++i){
        unsigned tick=sequence-i;
        if(tick<=t.applied)break;
        const auto &m=t.incoming[tick%64];
        if(m.tick==tick && m.area==areaKey && t.frames[tick%32].tick==tick){
            remote=m;
            break;
        }
    }
    if(!remote.tick)return;
    t.applied=remote.tick;
    auto &past=t.frames[remote.tick%32];
    if(past.area!=remote.area)return;
    ++positions;
    if(distance2(remote.xyz,past.xyz)<=0.0625f)return;
    float delta[3];
    for(unsigned i=0;i<3;++i){
        delta[i]=remote.xyz[i]-past.xyz[i];
        now.xyz[i]+=delta[i];
    }
    if(!validPosition(now.xyz))return;
    // Later comparisons must include corrections already applied.
    for(auto &f:t.frames)if(f.tick>=remote.tick)
        for(unsigned i=0;i<3;++i)f.xyz[i]+=delta[i];
    std::memcpy(g_ram+obj+16,now.xyz,12);
    ++moves;
}
// Spread background corrections over frames. Hits are sent immediately.
static void refresh(){
    if(!active())return;
    if(sequence%300==0 && (hits || corrections || unmatched || denied || xpAwards || playerHits || positions))
        std::fprintf(stderr,"[room] combat input %u hits %u corrections %u unmatched %u guest hits held %u XP awards %u player hits %u positions %u moved %u remaps %u\n",
                     sequence,hits,corrections,unmatched,denied,xpAwards,playerHits,positions,moves,remaps);
    if(localSeat){
        for(auto it=pending.begin();it!=pending.end();){
            if(sequence-it->received<=60){++it;continue;}
            if(it->state.damage>0){
                ++unmatched;
                float nearest=-1;
                unsigned count=0;
                for(const auto &a:actors)if(a.object && sequence-a.seen<=60 && a.state.kind==it->state.kind){
                    ++count;
                    float d=distance2(a.state.spawn,it->state.spawn);
                    if(nearest<0 || d<nearest)nearest=d;
                }
                std::fprintf(stderr,"[room] unmatched host hit input %u id %u kind %u candidates %u nearest squared %.2f\n",
                             it->received,it->id,it->state.kind,count,nearest);
            }
            it=pending.erase(it);
        }
        return;
    }
    // The allocation counter spans the entire map. Give nearby combat
    // its own budget so a crowd of idle actors cannot delay it by a
    // full rotation. Keep the background scan fair for distant actors.
    if(nativeProbe::intent && sequence%2){
        unsigned best=256, age=0;
        for(unsigned i=0;i<256;++i){
            const auto &a=actors[i];
            if(!a.object || sequence-a.seen>3 || a.state.hp<=0 || a.state.damage)continue;
            unsigned elapsed=sequence-a.sent;
            if(elapsed<5 || elapsed<=age)continue;
            bool nearby=a.state.target<seats;
            for(unsigned seat=0;seat<seats && !nearby;++seat){
                const auto &trail=trails[seat];
                const auto &pos=trail.frames[trail.sent%32];
                nearby=trail.sent && sequence-trail.sent<=10 && pos.tick==trail.sent &&
                     distance2(pos.xyz,a.state.position)<=192*192;
            }
            if(nearby){best=i;age=elapsed;}
        }
        if(best<256){
            auto &a=actors[best];
            send(enemyCmd,best,&a.state,sizeof a.state);
            a.sent=sequence;
        }
        return;
    }
    if(sequence%(nativeProbe::intent?2:4))return;
    for(unsigned i=0;i<256;++i){
        unsigned id=cursor++ & 255;
        auto &a=actors[id];
        if(!a.object || sequence-a.seen>3 || sequence-a.sent<(nativeProbe::intent && a.state.target<seats?10u:30u) || a.state.hp<=0 || a.state.damage)continue;
        send(enemyCmd,id,&a.state,sizeof a.state);
        a.sent=sequence;
        break;
    }
}
// Spread a bounded displacement over updates, preserving AI movement
// since the snapshot. Never keep pulling towards an old absolute point.
static void adjust(Observed &a){
    if(!a.remaining || a.adjustedAt==sequence)return;
    if(sequence-a.targetTick>14 || a.state.hp<=0){a.remaining=0;return;}
    a.adjustedAt=sequence;
    --a.remaining;
    for(unsigned i=0;i<3;++i)a.state.position[i]+=a.adjustment[i];
    std::memcpy(g_ram+a.object+16,a.state.position,12);
}
static unsigned playerRecord(unsigned i){return nativeProbe::usa.record+i*0x4c30;}
// Intrusive references stay local. Encode only a room seat, none (254),
// or an unrecognized/non-player source (255).
static unsigned ownerOf(unsigned ref){
    if(!ref)return 254;
    if(ref>=0x100000 && ref<=0x2000000-16 && !(ref&3)){
        unsigned owner=ld32(ref+12);
        if(owner)for(unsigned i=0;i<seats;++i)
            if(ld32(playerRecord(i)+0x43d8)==owner)return i;
    }
    return 255;
}
static bool read(unsigned obj,Enemy &e){
    if(obj<0x100000 || obj>0x2000000-968 || (obj&3) || (ld32(obj+12)&40)!=32)return false;
    const unsigned table=ld32(obj+72);
    if(table<0x500000 || table>=0x520000 || (table&3))return false;
    // The original player update has a different path. Explicitly exclude
    // player objects even when they share base actor flags.
    for(unsigned i=0;i<seats;++i)if(ld32(playerRecord(i)+0x43d8)==obj)return false;
    e.kind=1+(table-0x500000)/4;
    std::memcpy(e.spawn,g_ram+obj+948,12);
    std::memcpy(e.position,g_ram+obj+16,12);
    std::memcpy(&e.hp,g_ram+obj+552,4);
    std::memcpy(&e.maximum,g_ram+obj+556,4);
    std::memcpy(&e.damage,g_ram+obj+200,4);
    e.direction=ld16(obj+736);
    e.effects=ld32(obj+732);
    unsigned credit=ownerOf(ld32(obj+740));
    e.credit=credit<seats?credit:255;
    e.target=ownerOf(ld32(obj+564));
    return valid(e);
}
} // namespace battle

// The two projections share P1..P3. The host owns the enemy simulation.
// P5's own directed attacks cross to the four identical host projections
// at the same delayed input boundary. Never serialize an EE pointer.
namespace projection {
struct Enemy {
    float spawn[3]{},position[3]{},hp{},maximum{},damage{};
    unsigned char id{},kind{};
    unsigned short heading{};
};
struct Extension {
    five::Snapshot owner{};
    unsigned char reserved[120]{}; // Keep the existing 192-byte snapshot layout.
    unsigned tick{},digest{};
};
static_assert(sizeof(Extension)==192);
struct History {unsigned tick{},digest{};};
struct Session {
    History history[256]{};
    unsigned tick{};
    bool seen{},placed{};
};
static Session session;
static bool sample(unsigned obj,Enemy& out){
    if(obj<0x100000 || obj>0x2000000-1280 || (obj&3) || (ld32(obj+12)&0x24021)!=32 ||
       (ld32(obj+168)&0x04000800))return false;
    for(unsigned i=0;i<4;++i)if(obj==ld32(discAddr::party()+0x4c30*i+0x43d8))return false;
    unsigned table=ld32(obj+72);
    if(table<0x500000 || table>=0x520000 || (table&3))return false;
    out.id=ld8(obj+560);
    out.kind=ld8(obj+784);
    out.heading=ld16(obj+56);
    std::memcpy(out.spawn,g_ram+obj+948,12);
    std::memcpy(out.position,g_ram+obj+16,12);
    std::memcpy(&out.hp,g_ram+obj+552,8);
    return out.maximum>0 && out.maximum<=1e7f;
}
static void separateSpawn(unsigned obj,unsigned index,unsigned fourth){
    if((session.placed && index==4) || session.tick>90)return;
    std::lock_guard guard(fifth::surfaceLock);
    if(fifth::surface.patches.empty())return;
    auto read=[](unsigned p){return std::bit_cast<float>(ld32(p));};
    const float x=read(obj+16),y=read(obj+20),z=read(obj+24);
    if(!(std::abs(x)<1e6f && std::abs(y)<1e6f && std::abs(z)<1e6f))return;
    // A private world has one marker. The four original players spread
    // out from it during their first collision steps. Reserve room for that
    // motion before trying the usual rings on narrower terrain.
    const bool restored=fourth && lobbyState.mode==1;
    for(unsigned n=restored?0:8;n<24;++n){
        const float angle=.78539816f*(n%8),radius=n<8?96.f:n<16?60.f:36.f;
        float dx=-radius*std::cos(angle),dy=radius*std::sin(angle);
        if(fourth && std::hypot(x+dx-read(fourth+16),y+dy-read(fourth+20))<32)continue;
        bool clear=true;
        for(unsigned i=0;i<3;++i){
            unsigned other=ld32(discAddr::party()+i*0x4c30+0x43d8);
            if(other<0x100000 || other>0x2000000-1280 || (other&3))return;
            if(std::hypot(x+dx-read(other+16),y+dy-read(other+20))<32)clear=false;
        }
        if(!clear)continue;
        for(unsigned i=4;i<index;++i){
            auto other=nativeProbe::extras[i-4].actor;
            if(other && std::hypot(x+dx-read(other+16),y+dy-read(other+20))<32)clear=false;
        }
        if(!clear)continue;
        // The native spawn marker is shared with P4. Only move to a
        // connected, nearly flat patch. Keep the marker if none is free.
        for(unsigned i=1;i<=5;++i){
            auto floor=fifth::surface.floorAt(x+dx*i/5,y+dy*i/5,z,10);
            if(!floor || std::abs(*floor-z)>6){clear=false;break;}
        }
        if(!clear)continue;
        st32(obj+16,std::bit_cast<unsigned>(x+dx));
        st32(obj+20,std::bit_cast<unsigned>(y+dy));
        session.placed=true;
        return;
    }
}
static void send(Extension& ext){
    unsigned record=discAddr::party()+localSeat*0x4c30,obj=ld32(record+0x43d8);
    auto& s=ext.owner;
    if((five::local<4 || nativeProbe::localExtra().localView) &&
       obj>=0x100000 && obj<=0x2000000-1280 && !(obj&3) && ld32(obj+968)==localSeat){
        std::memcpy(&s.x,g_ram+obj+16,12);
        std::memcpy(&s.hp,g_ram+record+0xac,8);
        std::memcpy(&s.mana,g_ram+record+0xc0,8);
        s.heading=ld16(obj+56);
        s.action=ld8(record+88);
        if(s.valid())five::capture(s,localSeat);
        else s={};
    }
    auto previous=session.history[session.tick%256];
    ext.tick=previous.tick;ext.digest=previous.digest;
}
constexpr unsigned stride=nativeProbe::discStride+sizeof(Extension);
static bool receive(const unsigned char* wire){
    Extension rows[five::limit]{};
    for(unsigned i=0;i<five::capacity;++i){
        auto p=wire+i*stride;
        if(i && p[35]==1 && p[48]==1 && !p[0] && !p[49])continue;
        if(p[35]==1 || !p[0])return true;
        if(p[8]!=(0xf0|i))return false;
        std::memcpy(&rows[i],p+nativeProbe::discStride,sizeof(Extension));
    }
    // Compare the complete input batch before mapping logical seats to disc slots.
    for(auto& row:rows)if(row.tick){
        auto entry=session.history[row.tick%256];
        if(row.tick!=entry.tick || row.digest!=entry.digest){
            std::fprintf(stderr,"[room] five input mismatch tick=%u local=%u\n",row.tick,session.tick);
            return false;
        }
    }
    unsigned digest=2166136261u;
    for(unsigned i=0;i<five::capacity*stride;++i)digest=(digest^wire[i])*16777619u;
    ++session.tick;
    session.history[session.tick%256]={session.tick,digest};
    for(unsigned i=0;i<five::capacity;++i)if(rows[i].owner.valid())five::party[i]=rows[i].owner;
    for(unsigned k=0;k<five::capacity-4;++k)five::receive(rows[five::omitted(k)].owner,k);
    if(five::local<3)five::receive(rows[3].owner,4);
    auto& remote=rows[five::remoteIndex()].owner;
    if(remote.valid()){
        five::remote=remote;

        if((session.tick%300==0 || session.tick==375 || session.tick==465) && os::env("RTA_FIVE_REPLAY")=="1")
            std::fprintf(stderr,"[room] remote motion P%u tick=%u layer=%u pose=%u\n",
                five::remoteIndex()+1,session.tick,(remote.equipment[1]>>16)&15,five::outfit::remotePose&15);
        if(!session.seen || session.tick%300==0)
            std::fprintf(stderr,"[room] five snapshot P%u sees P%u xyz=%.1f,%.1f,%.1f hp=%.1f/%.1f tick=%u\n",
                five::local+1,five::remoteIndex()+1,remote.x,remote.y,remote.z,remote.hp,remote.maxHp,session.tick);
        session.seen=true;
    }
    return true;
}
}

namespace combatDecision {
    void enemy(unsigned actor);
    void strike(Cpu& cpu);
    void player(unsigned actor);
    unsigned killer(unsigned enemy,unsigned nativeIndex);
    void experience(Cpu& cpu);
}

bool combatExperience(Cpu &cpu){
    if(hostAuthority)combatDecision::experience(cpu);
    // The Creature damage handler retains the victim in s2 on both discs.
    // Record the original spawn independently of the actor pool slot.
    const unsigned caller=cpu.r[31].w[0],victim=cpu.r[18].w[0];
    if((caller==0x1121f0 || caller==0x112208 || caller==0x1120ec || caller==0x112104) &&
       victim>=0x100000 && victim<=0x2000000-960){
        unsigned area=regional(0x44fdc8,0x4516c8)+0x50;
        std::string slot;
        for(unsigned i=0;i<8 && ld8(area+i);++i){
            unsigned ch=ld8(area+i);
            if(ch>='A' && ch<='Z')ch+='a'-'A';
            if(!(ch>='a' && ch<='z') && !(ch>='0' && ch<='9')){slot.clear();break;}
            slot+=char(ch);
        }
        // CON reuses host slots (including arena slots) for ordinary maps.
        // Native repeatable challenges must still reset their waves.
        bool con=campaign::kelethin.selected.load();
        if(!slot.empty() && (con || (!slot.starts_with("pvp") && !slot.ends_with("arena") &&
           !slot.ends_with("medal") && !slot.starts_with("comp")))){
            auto file=disc::find("bg/data/"+slot+".gob");
            if(file && !file->directory && file->size>disc::kSector)
                campaign::kelethin.defeat((std::uint64_t(file->sector)+1)*disc::kSector,
                    file->size-disc::kSector,{ld32(victim+948),ld32(victim+952),ld32(victim+956)},slot);
        }
        if(con && os::env("RTA_CON_REWARD_TRACE")=="1")
            std::fprintf(stderr,"[campaign-xp] seat=%u amount=%u spawn=%08x%08x%08x max=%08x\n",
                cpu.r[4].w[0],cpu.r[5].w[0],ld32(victim+948),ld32(victim+952),
                ld32(victim+956),ld32(victim+556));
    }
    if(inDiscLoop()){++trace.awards;trace.add(cpu.r[4].w[0]);trace.add(cpu.r[5].w[0]);return false;}
    // Keep scripted grants, quest rewards and the replay itself local.
    unsigned ret=cpu.r[31].w[0];
    if((ret!=0x1120ec && ret!=0x1121f0) || !battle::active())return false;
    unsigned id=cpu.r[4].w[0], amount=cpu.r[5].w[0];
    if(id>=seats)return false;
    if(localSeat)return true;
    if(validExperience(id,amount)){++battle::xpAwards;battle::send(xpCommand,id,&amount,4);}
    return false;
}

void enemyUpdate(Cpu &cpu){
    if(inDiscLoop()){
        unsigned obj=cpu.r[4].w[0];
        if(obj>=0x100000 && obj<=0x2000000-968){
            if(hostAuthority){
                combatDecision::enemy(obj);
                worldAuthority::observeEnemy(obj);
            }
            ++trace.actors;
            for(unsigned offset:{16u,20u,24u,200u,552u,556u})trace.add(ld32(obj+offset));
        }
        return;
    }
    using namespace battle;
    if(!active())return;
    unsigned obj=cpu.r[4].w[0];
    Enemy e{};
    if(!read(obj,e))return;
    unsigned id=ld8(obj+560);
    auto &a=actors[id];
    if(a.object!=obj || !same(e,a.state))a={obj,sequence,0,255,e};
    bool changedTarget=a.state.target!=e.target;
    a.seen=sequence;
    a.state=e;
    if(!localSeat){
        // Only the disc's hit accumulator establishes a damage event.
        // A scripted health change alone is not a hit.
        if(e.damage>0){
            ++hits;
            if(nativeProbe::intent)std::fprintf(stderr,"[room] host enemy input %u id %u hp %.2f damage %.2f xyz %.1f %.1f %.1f\n",
                sequence,id,e.hp,e.damage,e.position[0],e.position[1],e.position[2]);
        }
        if(e.damage>0 || (changedTarget && sequence-a.sent>=8)){
            send(enemyCmd,id,&e,sizeof e);
            a.sent=sequence;
        }
        return;
    }
    a.credit=255;
    for(auto it=pending.begin();it!=pending.end();++it){
        if(sequence-it->received>60 || !matches(id,*it))continue;
        if(a.bound!=it->id && (it->id!=id || it->state.maximum!=e.maximum)){
            if(++remaps<=8)std::fprintf(stderr,"[room] enemy binding input %u host %u local %u max %.1f/%.1f\n",
                sequence,it->id,id,it->state.maximum,e.maximum);
        }
        a.bound=it->id;
        const auto host=it->state;
        pending.erase(it);
        std::memcpy(a.lastHost,host.position,12);
        if(host.damage>0){
            a.held=0;
            if(nativeProbe::intent)std::fprintf(stderr,"[room] guest enemy input %u host %u local %u hp %.2f damage %.2f\n",
                sequence,a.bound,id,host.hp,host.damage);
        }
        a.target=host.target;
        a.targetTick=sequence;
        // Reconcile drift only for a nearby, unambiguously matched actor.
        float d=distance2(host.position,e.position);
        a.remaining=0;
        if(d>16 && (d<=256*256 || (nativeProbe::intent && d<=512*512 && host.hp>0 && a.bound==id && distance2(host.spawn,e.spawn)<0.01f))){
            ++corrections;
            if(nativeProbe::intent && !host.damage && host.hp>0 && e.hp>0){
                a.remaining=d>256*256?12:5;
                for(unsigned i=0;i<3;++i)a.adjustment[i]=(host.position[i]-e.position[i])/float(a.remaining);
            }else std::memcpy(g_ram+obj+16,host.position,12);
        }
        if(host.damage>0 || (host.hp>0 && e.hp>0)){
            std::memcpy(g_ram+obj+556,&host.maximum,4);
            std::memcpy(g_ram+obj+552,&host.hp,4);
            a.state.maximum=host.maximum;
            a.state.hp=host.hp;
        }
        if(host.damage>0){
            ++hits;
            std::memcpy(g_ram+obj+200,&host.damage,4);
            st32(obj+732,host.effects);
            st16(obj+736,host.direction);
            a.credit=host.credit;
        }
        break;
    }
    adjust(a);
}

namespace nativeBattle {
using nativeProbe::ExtraActor;
static unsigned fourth(){return discAddr::party()+3*0x4c30;}
static ExtraActor* owner(unsigned actor){
    if(actor)for(auto& x:nativeProbe::extras)
        if(x.enabled && x.actor==actor)return &x;
    return nullptr;
}
static unsigned tracedPlayer(unsigned actor){
    if(!nativeProbe::extra.enabled || !actor || !fifth::melee::trace())return 0;
    if(auto* x=owner(actor))return x->index+1;
    if(actor==ld32(fourth()+0x43d8))return 4;
    return 0;
}
static bool ready(const ExtraActor& x){
    if(!x.enabled || !x.actor || x.stepping || x.localView ||
       !five::active || !inDiscLoop() || !fifth::melee::valid(x.actor) ||
       ld32(x.actor+968)!=3 || ld32(fourth()+0x43d8)==x.actor)return false;
    unsigned bound;
    std::memcpy(&bound,x.hero+0x43d8,sizeof bound);
    return bound==x.actor;
}
static void traceTarget(unsigned enemy,unsigned candidate,const ExtraActor& x){
    if(fifth::melee::trace() && fifth::melee::valid(enemy)){
        unsigned link=ld32(enemy+564);
        if(!fifth::melee::valid(link) || ld32(link+12)!=candidate)
            std::fprintf(stderr,"[room] native target enemy=%x P%u actor=%x\n",
                         enemy,x.index+1,candidate);
    }
}
static unsigned target(unsigned enemy,unsigned candidate){
    // 10DFE4 scans the spatial index, including the extra native actor.
    // Preserve the disc's hostility, sight and last-attacker priorities.
    auto* found=owner(candidate);
    if(!found)return candidate;
    auto& x=*found;
    if(x.stepping)return candidate;
    if(!ready(x) || enemy==x.actor)return 0;
    float hp;
    std::memcpy(&hp,x.hero+172,sizeof hp);
    if(!(hp>0) || (ld32(x.actor+12)&8))return 0;
    traceTarget(enemy,candidate,x);
    return candidate;
}

// Run only synchronous disc functions while the extra hero owns the row.
// No live frame or controller ever sees a five-wide party count.
static unsigned rewardActor(const ExtraActor& x){
    if(ready(x))return x.actor;
    // A synchronous kill can occur inside an extra actor's update.
    // Its own hero is already in the original award loop as P4.
    // Use its parked copy of P4 as the additional recipient instead.
    if(!x.enabled || !x.stepping || !x.actor || !five::active || !inDiscLoop() ||
       ld32(fourth()+0x43d8)!=x.actor)return 0;
    unsigned parked;
    std::memcpy(&parked,x.hero+0x43d8,4);
    return fifth::melee::valid(parked) && !owner(parked) && ld32(parked+968)==3?parked:0;
}
static Cpu* rewardPass=nullptr;
static bool invoke(Cpu& cpu,unsigned pc,ExtraActor& x){
    using namespace nativeProbe;
    unsigned recipient=rewardActor(x);
    if(!recipient)return false;
    constexpr unsigned top=0x1fff000;
    const unsigned row=fourth();
    Preserve<0x8000> stack(top-0x8000);
    Preserve<0x4c30> fourthHero(row);
    five::BorrowMotion motion(g_ram,x.index);
    std::memcpy(g_ram+row,x.hero,sizeof x.hero);
    cpu.budget=4000000;
    set32(cpu.r[29],top);
    set32(cpu.r[31],0x100000);
    call(cpu,pc,0);
    if(cpu.pc!=0x100000 || ld32(row+0x43d8)!=recipient){
        std::fprintf(stderr,"[room] native reward failed entry=%x pc=%x\n",pc,cpu.pc);
        fail(inputProblem);
        return false;
    }
    std::memcpy(x.hero,g_ram+row,sizeof x.hero);
    return true;
}
}

// The native draw call may arrive with a borrowed hero installed. The
// allocated actor, unlike the current fourth row, has a stable owner.
unsigned markerSeat(unsigned actor){
    if(!nativeProbe::extra.enabled)return five::logical(3);
    if(auto* owner=nativeBattle::owner(actor))return owner->index;
    // The online presentation pass draws the local prediction clone in
    // place of its owner. It shares slot 3 but has a different allocation.
    // The disc may draw before restoring the local view or after retiring
    // its prediction pointer. Identify the resident fourth actor from the
    // row that currently owns it. All scheduled extras were resolved above.
    if(five::local>=4 && five::local<five::capacity && five::local<five::limit){
        const auto& local=nativeProbe::extras[five::local-4];
        if(local.enabled && actor){
            unsigned fourth=ld32(nativeBattle::fourth()+0x43d8);
            if(local.localView || local.stepping)
                std::memcpy(&fourth,local.hero+0x43d8,4);
            // Only the local player gets a predicted copy. During the
            // presentation pass the live row may itself hold that copy.
            const unsigned prediction=ld32(discAddr::actor());
            const bool clone=actor!=fourth && (actor==prediction ||
                (fourth && local.actor && ld32(actor+968)==3));
            static const bool trace=std::getenv("RTA_FIVE_REPLAY")!=nullptr;
            if(trace){
                static unsigned samples=0;
                if(samples<12){
                    ++samples;
                    std::fprintf(stderr,"[room] marker P%u actor=%x fourth=%x prediction=%x local=%x view=%u seat=%u\n",
                        five::local+1,actor,fourth,prediction,local.actor,unsigned(local.localView),clone?five::local+1:4);
                }
            }
            if(clone)return five::local;
        }
    }
    return 3;
}

// 14DB08 moves actors between active and sleeping lists. The four-position
// cache at 4039C8 ends immediately before other scheduler state. Repeat
// the native 3-D squared-distance test directly against each extra actor.
// After a miss the disc advances the position cursor by 12. Derive the
// next slot from that cursor, so an interrupted query needs no host state.
bool extraActivation(Cpu& cpu){
    unsigned n=cpu.r[6].w[0];
    if(!nativeProbe::extra.enabled || cpu.r[17].w[0] || !n || n>4 || cpu.r[7].w[0]<n)return false;
    unsigned cursor=cpu.r[3].w[0];
    bool next=cursor==regional(0x4039c8,0x4052c8u)+12*n && cpu.r[7].w[0]==n;
    for(const auto& x:nativeProbe::extras){
        if(!next){
            next=x.enabled && x.actor && cursor==x.actor+28;
            continue;
        }
        if(!nativeBattle::ready(x))continue;
        set32(cpu.r[3],x.actor+16);
        cpu.f[0]=ld32(x.actor+16);
        return true;
    }
    return false;
}

// 1E77C0 is a separate creature proximity query. Only when all four
// tests missed, feed the original comparison loop one extra actor per
// pass. The advancing record cursor is never dereferenced outside P1-P4.
bool extraProximity(Cpu& cpu){
    if(!nativeProbe::extra.enabled || cpu.r[5].w[0]!=4 || cpu.r[6].w[0]!=4)return false;
    unsigned base=nativeBattle::fourth()+0x43d8+0x4c30;
    unsigned delta=cpu.r[3].w[0]-base;
    if(delta%0x4c30)return false;
    for(unsigned i=delta/0x4c30;i<nativeProbe::extras.size();++i){
        auto& x=nativeProbe::extras[i];
        if(!nativeBattle::ready(x))continue;
        set32(cpu.r[3],base+i*0x4c30);
        set32(cpu.r[2],x.actor);
        set32(cpu.r[5],3);
        return true;
    }
    return false;
}

// The native owner save projects the local logical seat to record zero.
// In couch co-op the four records retain their party order.
static comfort::HeroStats* statistics(unsigned logical){
    if(phase()==playing){
        if(logical!=(five::active?five::local:localSeat))return nullptr;
        logical=0;
    }else if(phase()!=idle || logical>=ld32(discAddr::players()))return nullptr;
    return logical<4?&comfort::playClock.heroes[logical]:nullptr;
}

const unsigned char* statisticsHero(unsigned seat){
    const bool online=phase()==playing;
    if(online && five::active && five::local>=4){
        auto &x=nativeProbe::localExtra();
        if(!x.enabled)return nullptr;
        if(!x.localView && !x.stepping)return x.hero;
    }
    unsigned slot=online?localSeat:seat;
    return slot<4?g_ram+discAddr::party()+19504*slot:nullptr;
}

void sampleStatistics(bool gameplay){
    const bool online=phase()==playing;
    unsigned present=0;
    for(unsigned i=0;i<4;++i){
        auto& stats=comfort::playClock.heroes[i];
        if(!gameplay || (online?i!=0:i>=ld32(discAddr::players()))){
            stats.actor=0;
            continue;
        }
        auto* record=statisticsHero(i);
        if(!record){stats.actor=0;continue;}
        unsigned actor;
        float hp,xyz[3];
        std::memcpy(&actor,record+0x43d8,4);
        if(actor<0x100000 || actor>0x2000000-972 || (actor&3)){stats.actor=0;continue;}
        std::memcpy(&hp,record+172,4);
        std::memcpy(xyz,g_ram+actor+16,12);
        stats.sample(actor,hp>0,xyz[0],xyz[1],xyz[2]);
        ++present;
    }
    if(present){
        // Online stats are stored only for the local hero, but all active
        // logical seats (including the projected ones) count for party size.
        if(online){
            unsigned mask=five::active ? ((1u<<five::capacity)-1)&~parkedGuests : activeSeats();
            present=std::popcount(mask & ~crashedGuests);
        }
        auto& peak=comfort::playClock.peakParty;
        peak=std::max(peak,present);
    }
}

static void defeated(unsigned enemy,unsigned logical){
    auto* stats=statistics(logical);
    if(!stats || !fifth::melee::valid(enemy))return;
    ++stats->kills;
    if(phase()==playing)++stats->onlineKills;
    const unsigned archive=ld32(enemy+36);
    if(archive<0x100000 || archive>0x2000000-16 || (archive&3))return;
    unsigned name=ld32(archive+8);
    if(name<0x100000 || name>0x2000000-64)return;
    std::string mesh;
    for(unsigned i=0;i<64 && ld8(name+i);++i)mesh+=char(std::tolower(ld8(name+i)));
    // Match dedicated boss meshes, not the area, HP or shared XP awards.
    static constexpr std::string_view named[]={"antqueen.vif","spiderboss.vif","dozekar.vif",
        "innoruuk.vif","raloszek.vif","rondo.vif","cazicthule.vif","vamplord.vif"};
    if(mesh.find("boss")!=mesh.npos || std::find(std::begin(named),std::end(named),mesh)!=std::end(named)){
        ++stats->bosses;
        if(phase()==playing)++stats->onlineBosses;
    }
}

// The disc checks the attacker's reference against its four resident rows.
// For the omitted killer, query skill 59 in its own record then rejoin the
// original RNG and effect code. Logical IDs only participate in comparisons.
bool extraKillerSkill(Cpu& cpu){
    unsigned enemy=cpu.r[18].w[0];
    if(!nativeProbe::extra.enabled && !hostAuthority){
        defeated(enemy,cpu.r[19].w[0]);
        return false;
    }
    if(!fifth::melee::valid(enemy))return false;
    unsigned link=ld32(enemy+740);
    unsigned killer=fifth::melee::valid(link)?ld32(link+12):0;
    nativeProbe::ExtraActor* x=nullptr;
    if(killer && nativeProbe::extra.enabled)for(auto& parked:nativeProbe::extras)
        if(nativeBattle::rewardActor(parked)==killer){x=&parked;break;}
    if(hostAuthority){
        auto index=combatDecision::killer(enemy,x?x->index:cpu.r[19].w[0]);
        defeated(enemy,index);
        if(index<4 || index>=five::limit){
            set32(cpu.r[19],index);
            return false;
        }
        x=&nativeProbe::extras[index-4];
    }
    else defeated(enemy,x?x->index:cpu.r[19].w[0]);
    if(!x)return false;
    Cpu lookup{};
    set32(lookup.r[4],3);set32(lookup.r[5],59);
    if(!nativeBattle::invoke(lookup,regional(0x1bf330,0x1c0048u),*x))return false;
    set32(cpu.r[19],x->index);
    cpu.r[2]=lookup.r[2];
    return true;
}

// 112028 computes the per-hero award, level cap, dead-player penalty,
// level-up and mana return. Re-enter it for one row and return at its
// increment test, before processing another hero or finalizing the death.
bool extraPartyExperience(Cpu& cpu){
    using namespace nativeBattle;
    if(rewardPass==&cpu){
        cpu.pc=0x100000;
        return true;
    }
    if(rewardPass || cpu.r[17].w[0]!=4 || !nativeProbe::extra.enabled)return false;
    unsigned killer=cpu.r[19].w[0];
    for(auto& x:nativeProbe::extras){
        if(!rewardActor(x))continue;
        Cpu pass=cpu;
        // Only the actual killer may receive the fourth-slot bonus.
        if(killer==3 || killer==x.index)set32(pass.r[19],killer==3?x.index:3);
        set32(pass.r[17],3);
        set32(pass.r[16],3*0x4c30);
        rewardPass=&pass;
        bool done=invoke(pass,regional(0x112028,0x112040u),x);
        rewardPass=nullptr;
        if(!done)break;
        if(fifth::melee::trace()){
            unsigned xp;
            std::memcpy(&xp,x.hero+92,sizeof xp);
            std::fprintf(stderr,"[room] native reward P%u killer=%d xp=%u\n",
                         x.stepping?4:x.index+1,int(killer),xp);
        }
    }
    return false;
}

// The living list at 1E72F8 holds only four indices. Extend the wipe
// decision after the game checks that list, without writing past it.
void extraPartySurvivors(Cpu &cpu){
    if(!five::active || !inDiscLoop())return;
    for(auto& x:nativeProbe::extras)x.partyDefeated=false;
    if(cpu.r[2].d[0])return;
    for(auto& x:nativeProbe::extras)if(x.enabled){
        // A local camera view can leave the resident P4 row in x.hero.
        unsigned actor;
        std::memcpy(&actor,x.hero+0x43d8,sizeof actor);
        if((actor==x.actor || x.localView || x.stepping) &&
           fifth::melee::valid(actor) && ld32(actor+968)==3 && !(ld32(actor+12)&8)){
            set32(cpu.r[2],1);
            return;
        }
    }
    // A checkpoint reload skips deathTask's direct HP restoration loop.
    // Carry the zero-survivor decision until the outgoing actors retire.
    for(auto& x:nativeProbe::extras)if(x.enabled)x.partyDefeated=true;
}

// Mirror deathTask's HP restore once, when it visits the first hero.
// Leave the actor's dead flag and respawn to the normal player task.
void extraPartyRestore(Cpu &cpu){
    if(!five::active || !inDiscLoop() || cpu.r[2].w[0]!=discAddr::party()+0xac)return;
    if(nativeProbe::wipeReplay.phase==nativeProbe::WipeReplay::down)
        std::fprintf(stderr,"[room] native wipe death task restored HP\n");
    for(auto& x:nativeProbe::extras)if(x.enabled)
        std::memcpy(x.hero+0xac,x.hero+0xb0,4);
}

// 221AA8/222C24 runs for each of the four checkpoint records. Record all
// extra positions once, independently of who owns the borrowed fourth row.
void captureExtraCheckpoint(){
    if(!five::active || !nativeProbe::extra.enabled || ld32(discAddr::players())!=4)return;
    for(auto& x:nativeProbe::extras)if(x.enabled){
        x.checkpoint.capture(x.actor);
        if(x.checkpoint.valid && os::env("RTA_FIVE_REPLAY")=="1")
            std::fprintf(stderr,"[room] native anchor P%u actor=%x\n",x.index+1,x.actor);
    }
}

static bool extraDown(const nativeProbe::ExtraActor& x){
    float health;
    std::memcpy(&health,x.hero+0xac,4);
    return health<=0;
}

static void restoreDefeatedExtra(nativeProbe::ExtraActor& x){
    if(!x.partyDefeated)return;
    x.partyDefeated=false;
    if(!extraDown(x))return;
    std::memcpy(x.hero+0xac,x.hero+0xb0,4);
    std::fprintf(stderr,"[room] native party defeat restored P%u on reload\n",x.index+1);
}

// Count only confirmed world steps, before any local view or hero swap.
static void extraReviveTimers(){
    if(!nativeProbe::extra.enabled || ld32(regional(0x41b4f4,0x41cdf4u)))return;
    for(auto& x:nativeProbe::extras)
        if(x.reviveDelay && nativeBattle::ready(x) && extraDown(x))--x.reviveDelay;
}

// Extend the checkpoint's inner and outer radii at the end of 28D6DC.
// Keep the local prompt separate from the shared activation count.
void extraCheckpointRange(Cpu &cpu){
    if(!nativeProbe::extra.enabled)return;
    unsigned point=cpu.r[16].w[0];
    if(!fifth::melee::valid(point))return;
    // Row four may be the resident or a borrowed hero. Recompute only
    // the local prompt even when the disc already counted that row.
    if(five::local>=4)st8(point+201,0);
    for(auto& x:nativeProbe::extras){
        const bool mounted=x.localView || x.stepping;
        if(mounted){
            if(five::local!=x.index || !x.enabled || !fifth::melee::valid(x.actor))continue;
        }else if(!nativeBattle::ready(x))continue;
        if(ld32(x.actor+12)&8)continue;
        float distance=0;
        for(unsigned off:{16u,20u,24u}){
            float delta=fifth::melee::value(x.actor+off)-fifth::melee::value(point+off);
            distance+=delta*delta;
        }
        if(five::local==x.index && distance<14400)st8(point+201,1);
        if(mounted)continue;
        if(ld32(x.actor+12)&0x400000)set32(cpu.r[21],1);
        if(distance<22500)set32(cpu.r[20],cpu.r[20].w[0]+1);
        if(distance<14400){
            set32(cpu.r[19],cpu.r[19].w[0]+1);
            st8(point+200,ld8(point+200)+1);
        }
    }
}

// Decide from the confirmed party rows. The disc also runs checkpoint
// logic for local presentation, where P4 can represent a different hero
// and the proximity bytes and predicted positions are not authoritative.
static bool checkpointRescuer(unsigned point){
    auto inRange=[&](unsigned actor){
        if(!fifth::melee::valid(actor) || (ld32(actor+12)&8))return false;
        float distance=0;
        for(unsigned off:{16u,20u,24u}){
            float d=fifth::melee::value(actor+off)-fifth::melee::value(point+off);
            distance+=d*d;
        }
        return distance<14400;
    };
    for(unsigned i=0;i<4;++i){
        unsigned row=discAddr::party()+i*0x4c30;
        if(fifth::melee::value(row+0xac)>0 && inRange(ld32(row+0x43d8)))return true;
    }
    for(auto& x:nativeProbe::extras)
        if(nativeBattle::ready(x) && !extraDown(x) && inRange(x.actor))return true;
    return false;
}

static bool reservedRevival=false;
static bool reviveNativeAt(unsigned seat,unsigned point){
    constexpr unsigned top=0x1fff000;
    nativeProbe::Preserve<0x8000> stack(top-0x8000);
    unsigned seed=ld32(discAddr::seed())*1664525u+1013904223u;
    st32(discAddr::seed(),seed);
    Cpu revive{};
    revive.budget=4000000;
    set32(revive.r[29],top);
    set32(revive.r[31],0x100000);
    set32(revive.r[4],seat);
    set32(revive.r[5],point+16);
    set32(revive.r[6],static_cast<int>(seed)>>16);
    set32(revive.r[7],1);
    set32(revive.r[8],12);
    call(revive,regional(0x1bd040,0x1bdd60u),0);
    unsigned row=discAddr::party()+seat*0x4c30;
    unsigned actor=ld32(row+0x43d8);
    return revive.pc==0x100000 && fifth::melee::valid(actor) &&
           ld32(actor+968)==seat && fifth::melee::value(row+0xac)>0;
}

static bool reviveExtraAt(nativeProbe::ExtraActor& x,unsigned point){
    using namespace nativeProbe;
    unsigned row=nativeBattle::fourth(),timer=regional(0x4f84ae,0x4f9daeu);
    unsigned fourthActor=ld32(row+0x43d8);
    Preserve<0x4c30> resident(row);
    Preserve<2> delay(timer);
    Preserve<0x34> living(regional(0x4f841c,0x4f9d1cu));
    Preserve<1> local(layout().records+3*0x44e0+0x44d4);
    st8(local.at,five::local==x.index);
    five::BorrowMotion motion(g_ram,x.index);
    std::memcpy(g_ram+row,x.hero,sizeof x.hero);
    st16(timer,0);
    bool ok=reviveNativeAt(3,point);
    unsigned actor=ld32(row+0x43d8);
    if(!ok || actor==fourthActor)return false;
    x.actor=actor;
    x.reviveDelay=ld16(timer);
    x.respawned=true;
    std::memcpy(x.hero,g_ram+row,sizeof x.hero);
    five::scheduledActors[x.index-4]=actor;
    five::scheduledActor=five::scheduledActors[0];
    std::fprintf(stderr,"[room] native checkpoint revived P%u actor=%x\n",x.index+1,actor);
    return true;
}

// The scroll can yield while changing scenes. Keep it on the disc command
// thread, and borrow the hero row only for the validated 18C230 call.
void beginExtraGate(Cpu &cpu){
    unsigned owner=cpu.r[4].w[0];
    if(owner<4 || owner>=five::limit || !nativeProbe::extra.enabled ||
       cpu.r[31].w[0]!=regional(0x1d8e20,0x1d9b30u))return;
    auto& x=nativeProbe::extras[owner-4];
    unsigned row=nativeBattle::fourth();
    if(!nativeBattle::ready(x) || x.gateBorrowed){
        set32(cpu.r[4],3);
        fail(inputProblem);
        return;
    }
    x.displacedActor=ld32(row+0x43d8);
    x.gateBorrowed=true;
    five::parkedMotion[owner-4].exchange(g_ram);
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    set32(cpu.r[4],3);
}
void endExtraGate(){
    for(auto& x:nativeProbe::extras)if(x.gateBorrowed){
        five::parkedMotion[x.index-4].exchange(g_ram);
        std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+nativeBattle::fourth());
        x.gateBorrowed=false;
        x.displacedActor=0;
    }
}
// 18C230 has already emitted one recall effect per living resident.
// An extra initiating the scroll occupies slot 3 for that call. In that
// case its effect already exists and the displaced P4 still needs one.
void extraGateEffects(Cpu &cpu){
    using namespace nativeProbe;
    auto top=cpu.r[29].w[0];
    if(!extra.enabled || top<0x102000 || top>kRamSize)return;
    Preserve<0x2000> stack(top-0x2000);
    for(auto& x:extras)if(x.enabled && x.actor){
        unsigned actor=x.actor;
        if(x.displacedActor){
            unsigned count=ld32(regional(0x4f8420,0x4f9d20u));
            for(unsigned i=0;i<count && i<4;++i)
                if(ld32(regional(0x4f8440,0x4f9d40u)+4*i)==3)actor=x.displacedActor;
        }
        if(!fifth::melee::valid(actor) || ld32(actor+968)!=3 || (ld32(actor+12)&8))continue;
        Cpu c{};
        c.budget=200000;
        set32(c.r[29],top);
        set32(c.r[31],0x100000);
        set32(c.r[4],0x60);
        call(c,regional(0x14fdb8,0x14fda8u),0);
        if(c.pc!=0x100000){fail(inputProblem);return;}
        if(!c.r[2].w[0])continue;
        set32(c.r[4],c.r[2].w[0]);
        set32(c.r[5],actor+16);
        set32(c.r[31],0x100000);
        call(c,regional(0x1ee248,0x1eefd8u),0);
        if(c.pc!=0x100000){fail(inputProblem);return;}
    }
}

// The native pickup check (145B7C US / 145B88 PAL) compares these two
// floats. Sample on the EE thread, before the HUD is handed to the GPU.
bool hudWeight(unsigned panel,float& carried,float& limit){
    const bool online=five::active || state==playing;
    if(online && panel)return false; // only the local panel shows the full HUD
    unsigned i=five::active?five::local:online?localSeat:panel;
    const unsigned char* hero;
    if(i<4){
        if(i>=ld32(discAddr::players()))return false;
        hero=g_ram+discAddr::party()+0x4c30*i;
    }else{
        if(!five::active || i>=five::capacity || i>=five::limit)return false;
        const auto& x=nativeProbe::localExtra();
        if(!x.enabled)return false;
        hero=(x.localView || x.stepping)?g_ram+nativeBattle::fourth():x.hero;
    }
    std::memcpy(&carried,hero+0x120,4);
    std::memcpy(&limit,hero+0x124,4);
    return true;
}

// 1B6254 follows the per-hero anchor write. The level is common, but
// each living hero returns to the place where they used the scroll.
void extraGateTravel(bool returning){
    if(!five::active || !nativeProbe::extra.enabled)return;
    auto first=discAddr::party();
    for(auto& x:nativeProbe::extras)if(x.enabled && fifth::melee::valid(x.actor)){
        // The level switch can run during a local presentation callback.
        auto hero=(x.localView || x.stepping)?g_ram+nativeBattle::fourth():x.hero;
        unsigned actor;
        std::memcpy(&actor,hero+0x43d8,4);
        if(actor!=x.actor || ld32(actor+968)!=3)continue;
        if(returning){
            x.gateReturn=hero[0x24] && !std::strncmp(reinterpret_cast<const char*>(hero+0x24),
                reinterpret_cast<const char*>(g_ram+first+0x24),32);
        }else{
            float hp;
            std::memcpy(&hp,hero+0xac,4);
            std::memcpy(hero+0x24,g_ram+first+0x24,32);
            std::memcpy(hero+0x44,g_ram+(hp>0?actor+16:first+0x44),12);
        }
    }
}

// Re-enter the original cutscene actor cleanup and animation calls for
// each remaining row. Keep the cursor in the native callee-saved register
// so a script yielding inside either call resumes on the next hero.
bool extraCutsceneActor(Cpu &cpu,bool finishing){
    if(!nativeProbe::extra.enabled || !five::active)return false;
    auto& cursor=cpu.r[finishing?16:17];
    unsigned next=cursor.w[0];
    if(next<4 || next>=five::limit || ld32(discAddr::players())!=4)return false;
    for(unsigned i=next;i<five::limit;++i){
        auto& x=nativeProbe::extras[i-4];
        if(!x.enabled || !x.actor || (finishing && extraDown(x)))continue;
        unsigned actor;
        std::memcpy(&actor,x.hero+0x43d8,4);
        if(!fifth::melee::valid(actor) || ld32(actor+968)!=3 ||
           (!x.localView && !x.stepping && actor!=x.actor))continue;
        set32(cursor,i+1);
        set32(cpu.r[finishing?4:16],actor);
        return true;
    }
    return false;
}

// 10E23C compares the selected target before unlinking the previous
// reference. Let the disc own both linked lists and the reference pool.
void enemyTarget(Cpu &cpu){
    if(hostAuthority && inDiscLoop() && worldDecision::target(cpu)){
        // Guests bind the approved target directly, skipping local selection.
        if(localSeat && fifth::melee::trace()){
            unsigned candidate=cpu.r[19].w[0];
            if(auto x=nativeBattle::owner(candidate))nativeBattle::traceTarget(cpu.r[18].w[0],candidate,*x);
        }
        return;
    }
    if(hostAuthority && inDiscLoop() && worldAuthority::target(cpu))return;
    if(five::active && inDiscLoop()){
        set32(cpu.r[19],nativeBattle::target(cpu.r[18].w[0],cpu.r[19].w[0]));
        return;
    }
    using namespace battle;
    if(!localSeat || !active())return;
    unsigned obj=cpu.r[18].w[0];
    if(obj<0x100000 || obj>0x2000000-968 || (obj&3))return;
    const auto &a=actors[ld8(obj+560)];
    if(a.object!=obj || !a.targetTick || sequence-a.targetTick>120 ||
       sequence-a.seen>2 || ld16(obj+562)==20)return;
    if(a.target==254){set32(cpu.r[19],0);return;}
    if(a.target>=seats)return;
    unsigned actor=ld32(playerRecord(a.target)+0x43d8);
    if(actor>=0x100000 && actor<=0x2000000-972 && !(actor&3) &&
       ld32(actor+968)==a.target && !(ld32(actor+12)&8))set32(cpu.r[19],actor);
}

void enemyDamage(Cpu &cpu){
    if(hostAuthority)combatDecision::strike(cpu);
    if(auto player=nativeBattle::tracedPlayer(cpu.r[17].w[0]))
        std::fprintf(stderr,"[room] native P%u strike enemy=%x damage=%.2f\n",
                     player,cpu.r[16].w[0],std::bit_cast<float>(cpu.f[20]));
    if(inDiscLoop()){++trace.hits;return;}
    using namespace battle;
    if(!localSeat || !active())return;
    unsigned obj=cpu.r[16].w[0];
    if(obj<0x100000 || obj>0x2000000-968)return;
    auto &a=actors[ld8(obj+560)];
    // Keep the native hit reaction. The host supplies the HP and damage
    // accumulator at the next update, including when the guest missed.
    if(a.object==obj && sequence-a.seen<=30 && ld32(obj+72)==0x500000+4*(a.state.kind-1)){
        ++denied;
        if(nativeProbe::intent && (++a.held==1 || a.held%8==0))
            std::fprintf(stderr,"[room] held hit input %u local %u host %u age %u hp %.2f drift2 %.1f count %u\n",
                sequence,ld8(obj+560),a.bound,a.targetTick?sequence-a.targetTick:0,a.state.hp,
                a.bound==256?-1.f:distance2(a.state.position,a.lastHost),a.held);
        cpu.f[20]=0;
    }
}

void enemyCredit(Cpu &cpu){
    using namespace battle;
    if(!localSeat || !active())return;
    unsigned obj=cpu.r[18].w[0];
    if(obj<0x100000 || obj>0x2000000-968)return;
    auto &a=actors[ld8(obj+560)];
    if(a.object==obj && a.seen==sequence && a.credit<seats)set32(cpu.r[19],a.credit);
}

// Normal player tick only. Leave scripted forced deaths on their own path.
// Supply the aggregate before native reactions, subtraction and death checks.
void playerDamage(Cpu &cpu){
    if(hostAuthority)combatDecision::player(cpu.r[4].w[0]);
    if(auto player=nativeBattle::tracedPlayer(cpu.r[4].w[0])){
        float hit=fifth::melee::value(cpu.r[4].w[0]+200);
        if(hit>0)std::fprintf(stderr,"[room] native P%u received damage=%.2f stepping=%u\n",
                             player,hit,unsigned(player>=5 && nativeProbe::extras[player-5].stepping));
    }
    using namespace battle;
    if(cpu.r[31].w[0]!=0x1a5b98 || !active())return;
    unsigned obj=cpu.r[4].w[0];
    if(obj<0x100000 || obj>0x2000000-972 || (obj&3))return;
    unsigned id=ld32(obj+968);
    if(id>=seats || ld32(playerRecord(id)+0x43d8)!=obj)return;
    unsigned hp=playerRecord(id)+172;
    Hurt h{};
    std::memcpy(&h.before,g_ram+hp,sizeof h.before);
    std::memcpy(&h.damage,g_ram+obj+200,4);
    if(!valid(h.before) || !h.before.current)return;
    if(!localSeat){
        if(!(h.damage>0 && h.damage<=10000000))return;
        h.effects=ld32(obj+732);
        h.direction=ld16(obj+736);
        if(nativeProbe::intent){
            float xyz[3];
            std::memcpy(xyz,g_ram+obj+16,12);
            std::fprintf(stderr,"[room] host damage input %u P%u hp %.2f hit %.2f effects %08x direction %u xyz %.1f %.1f %.1f\n",
                         sequence,id+1,h.before.current,h.damage,h.effects,h.direction,xyz[0],xyz[1],xyz[2]);
        }
        send(hurtCmd,id,&h,sizeof h);
        ++playerHits;
        return;
    }
    auto &queue=hurt[id];
    if(h.damage>0){
        st32(obj+200,0);
        st32(obj+732,0);
        ++denied;
    }
    if(queue.empty() || sequence-queue.front().received>60 ||
       h.before.maximum!=queue.front().hit.before.maximum)return;
    h=queue.front().hit;
    queue.erase(queue.begin());
    std::memcpy(g_ram+hp,&h.before.current,4);
    std::memcpy(g_ram+obj+200,&h.damage,4);
    st32(obj+732,h.effects);
    st16(obj+736,h.direction);
    ++playerHits;
}

void playerHealth(Cpu &cpu){
    using namespace battle;
    if(auto* x=nativeBattle::owner(cpu.r[30].w[0])){
        if(!x->stepping)++x->automatic;
        return;
    }
    if(!active())return;
    unsigned obj=cpu.r[30].w[0];
    if(obj<0x100000 || obj>0x2000000-972 || (obj&3))return;
    unsigned id=ld32(obj+968);
    if(id>=seats || ld32(playerRecord(id)+0x43d8)!=obj)return;
    unsigned hp=playerRecord(id)+172;
    motion(id,obj);
    auto &queue=hurt[id];
    while(!queue.empty() && sequence-queue.front().received>60){
        queue.erase(queue.begin());
        ++unmatched;
    }
    if(!queue.empty())return;
    Health h;
    std::memcpy(&h,g_ram+hp,sizeof h);
    if(!valid(h))return;
    if(!localSeat){
        if(!healthTick[id] || sequence-healthTick[id]>=60 ||
           (h.current!=health[id].current && (sequence-healthTick[id]>=4 || !h.current))){
            if(nativeProbe::intent && healthTick[id] && h.current<health[id].current)
                std::fprintf(stderr,"[room] host health input %u P%u %.2f -> %.2f\n",
                             sequence,id+1,health[id].current,h.current);
            send(healthCmd,id,&h,sizeof h);
            health[id]=h;healthTick[id]=sequence;
        }
    }else if(healthSeen[id] && sequence-healthSeen[id]<=60 && h.maximum==health[id].maximum){
        if(h.current!=health[id].current)++corrections;
        std::memcpy(g_ram+hp,&health[id].current,4);
        healthSeen[id]=0;
    }
}

// Both placed and dropped party items iterate the four resident rows.
// At the final grant, replay the same inventory helper for each parked
// row. If an extra actor picked it up, its parked row belongs to P4.
// Leave the success check and the one-time despawn to the original loop.
void extraSharedPickup(Cpu& cpu){
    if(!nativeProbe::extra.enabled || !inDiscLoop() || cpu.r[17].w[0]!=4)return;
    const auto fourth=nativeBattle::fourth();
    for(auto& x:nativeProbe::extras){
        if(!x.enabled || !x.actor)continue;
        const unsigned held=ld32(fourth+0x43d8);
        unsigned parked;
        std::memcpy(&parked,x.hero+0x43d8,4);
        if(!parked || parked==held || (parked!=x.actor && held!=x.actor)){
            fail(inputProblem);return;
        }
        nativeProbe::Preserve<0x4c30> resident(fourth);
        five::BorrowMotion motion(g_ram,x.index);
        std::memcpy(g_ram+fourth,x.hero,sizeof x.hero);
        Cpu grant{};
        grant.budget=1000000;
        set32(grant.r[29],cpu.r[29].w[0]-64);
        set32(grant.r[31],0x100000);
        set32(grant.r[4],3);
        set32(grant.r[5],cpu.r[16].w[0]+328);
        call(grant,regional(0x154dbc,0x154d9cu),0);
        if(grant.pc!=0x100000 || ld32(fourth+0x43d8)!=parked){
            fail(inputProblem);return;
        }
        std::memcpy(x.hero,g_ram+fourth,sizeof x.hero);
        if(grant.r[2].w[0])set32(cpu.r[2],1);
    }
}

// Delayed coins store only a physical slot. Use the disc's immediate
// (queue-full) grant for multiplexed rows so a later frame cannot deposit
// this actor's coins into a different player's wallet.
void extraGoldDelivery(Cpu& cpu){
    if(nativeProbe::extra.enabled && inDiscLoop() && cpu.r[17].w[0]==3)
        set32(cpu.r[16],8);
}

bool itemPickup(Cpu &cpu){
    if(inDiscLoop()){
        if(hostAuthority && !transaction::pickup(1,cpu.r[5].w[0],itemKey(cpu.r[4].w[0])))return true;
        ++trace.pickups;trace.add(cpu.r[5].w[0]);trace.add(itemKey(cpu.r[4].w[0]));return false;}
    if(!itemSync() || cpu.r[31].w[0]==padEntry)return false;
    const unsigned obj=cpu.r[4].w[0], player=cpu.r[5].w[0], key=itemKey(obj);
    if(!key || player>=seats)return false;
    if(localSeat)return true;
    unsigned char packet[55]{goldChannel,18,itemCommand,static_cast<unsigned char>(player)};
    std::memcpy(packet+4,&key,4);
    std::memcpy(packet+8,g_ram+obj+16,12);
    if(nativeProbe::items)for(auto entry:ground){
        if(entry.object==obj && entry.id && entry.key==key){
            packet[1]=22;
            std::memcpy(packet+20,&entry.id,4);
            break;
        }
    }
    // Capture the pre-grant key. Stacking can change the quantity.
    attemptedObject=obj;
    std::memcpy(attempt,packet,sizeof attempt);
    return false;
}

static unsigned weaponBase(unsigned desc);
static bool wearable(unsigned def){
    unsigned bag=ld8(def+29),slot=ld8(def+28);
    return (bag<2 && slot<16 && slot!=8) || (bag==2 && (slot==5 || slot==7 || slot==14));
}

// Let pickup complete immediately. Only the same uninterrupted press may
// equip the exact inventory copy that the native grant just appended.
struct EquipRequest {
    unsigned actor,bag,index,press;
    unsigned char descriptor[72];
};
static thread_local EquipRequest equipRequests[4]{};
static void quickEquip(Cpu &cpu){
    const auto added=newGear::addition;
    newGear::addition={};
    const unsigned seat=cpu.r[16].w[0],source=cpu.r[17].w[0];
    if(seat>=4 || added.source!=source || added.index>=64)return;
    const bool online=phase()==playing;
    const auto& hold=comfort::pickup[online?0:seat];
    if(!hold.ticks || (online && seat!=localSeat))return;
    unsigned hero=discAddr::party()+seat*19504,actor=ld32(hero+0x43d8);
    if(!actor || (online && seat==3 && five::active && markerSeat(actor)!=five::local))return;
    if(weaponBase(source)>=items::count || !wearable(ld32(source)))return;
    const unsigned bag=hero+0x130+ld8(ld32(source)+29)*0x1208;
    if(added.bag!=bag || ld32(bag+4608)!=added.index+1)return;
    const unsigned item=bag+72*added.index;
    if(ld32(item)!=ld32(source) || ld16(item+34)!=added.index)return;
    auto &request=equipRequests[seat];
    request={actor,bag,added.index,hold.press,{}};
    std::memcpy(request.descriptor,g_ram+item,72);
}

void updateQuickEquip(Cpu &cpu){
    const auto actor=cpu.r[21].w[0];
    if(actor<0x100000 || actor>0x2000000-972 || (actor&3))return;
    const auto seat=ld32(actor+968);
    if(seat>=4 || equipRequests[seat].actor!=actor)return;
    auto &request=equipRequests[seat];
    const bool online=phase()==playing;
    const auto& hold=comfort::pickup[online?0:seat];
    if(!hold.ticks || hold.press!=request.press || (online && (seat!=localSeat ||
       (seat==3 && five::active && markerSeat(actor)!=five::local)))){
        request={};
        return;
    }
    if(hold.ticks<regional(21u,18u))return;
    const auto saved=request;
    request={};
    const unsigned item=saved.bag+72*saved.index;
    if(ld32(discAddr::party()+seat*19504+0x43d8)!=actor ||
       ld32(saved.bag+4608)<=saved.index || std::memcmp(g_ram+item,saved.descriptor,72))return;
    // Submit exactly the inventory menu's request. The native receiver
    // enforces class/level restrictions and chooses the destination slot.
    Cpu c=cpu;
    set32(c.r[4],seat);set32(c.r[5],item);set32(c.r[6],0);
    set32(c.r[31],0x100000);c.budget=200000;
    call(c,regional(0x1c5800,0x1c64f8),0);
}

// The common inventory helper reaches 154FF4 only after adding the
// item. A shared item may grant to several seats but despawns once.
void pickupGranted(Cpu &cpu){
    quickEquip(cpu);
    if(localSeat && replayObject && cpu.r[17].w[0]==replayObject+328)replayGranted=true;
    if(!attemptedObject || localSeat || !itemSync() ||
       cpu.r[17].w[0]!=attemptedObject+328)return;
    for(auto &entry:ground)if(entry.object==attemptedObject)entry={};
    attemptedObject=0;
    unsigned key;
    std::memcpy(&key,attempt+4,4);
    if(!hostRecord(true,attempt))fail();
    else{
        unsigned id=0;
        if(attempt[1]==22)std::memcpy(&id,attempt+20,4);
        std::fprintf(stderr,"[room] host item pickup input %u P%u key %08x id %u\n",sequence,attempt[3]+1,key,id);
    }
}

static unsigned weaponBase(unsigned desc){
    if(desc<0x100000 || desc>0x2000000-items::stride || (desc&3))return items::count;
    auto offset=ld32(desc)-regional(0x3f7650,0x3f8f50);
    return offset%64 ? items::count : offset/64;
}

// Both discs finish generating all three lists here, before their price sort.
// Reopening the trade UI without restocking bypasses this hook.
void rebornMerchant(Cpu &){
    const auto &collection=itemCollection();
    if(!collection.hasOffers())return;
    constexpr std::string_view areas[]={"hub","hub2","islgnome","stobonus"};
    auto level=reinterpret_cast<const char*>(g_ram+regional(0x41b721,0x41d021));
    unsigned area=0;
    while(area<4 && std::strncmp(level,areas[area].data(),areas[area].size()+1))++area;
    if(area==4)return;
    for(unsigned group=0;group<3;++group){
        const unsigned stock=discAddr::stock()+group*4616, count=ld32(stock+4608);
        if(count>=64)continue;
        auto append=[&](unsigned slot,const items::Variant &v,unsigned units){
            const unsigned def=regional(0x3f7650,0x3f8f50)+64*v.base;
            // Existing spear offers still sell single units.
            unsigned batch=v.base>=61 && v.base<=68?40:items::offerUnits(v.base);
            if(ld8(def+29)!=group || ld16(def+12)!=batch || units>batch)return false;
            // Same defaults as the disc item parser, with model variation zero.
            // Zero padding as well, since both peers hash the complete descriptor.
            const unsigned item=stock+slot*items::stride;
            std::memset(g_ram+item,0,items::stride);
            st32(item,def);
            st16(item+4,units);
            // Bits 11..15 hold a variant count in the catalogue but a zero-based
            // index on an instance. Copying the count selects a missing icon and
            // the shop grid drops the weapon when measuring its footprint.
            st64(item+8,(v.potion() || items::enhancement(v.base))?ld64(def+40):ld64(def+40) & ~(31ull<<11));
            st16(item+32,65535);
            st16(item+34,slot);
            std::memcpy(g_ram+item+36,v.effects.data(),32);
            return true;
        };
        const unsigned total=collection.restock(area,count,ld32(discAddr::seed()),append,group);
        if(total!=count)st32(stock+4608,total);
        if(!group && os::env("RTA_FRAME_TEST")=="1")
            std::fprintf(stderr,"[room] disc shop RTA_SHOPS_V3 %s weapon stock %u -> %u\n",level,count,total);
    }
}

void rebornItemRoll(Cpu &cpu){
    auto &collection=itemCollection();
    if(collection.empty())return;
    // Success epilogue of the disc generator. Exclude scripted grants and starters.
    auto sp=cpu.r[29].w[0];
    if(sp<0x100000 || sp>0x2000000-768)return;
    auto caller=ld32(sp+760);
    bool shop=caller==regional(0x1c7dec,0x1c8b04) || caller==regional(0x1c8034,0x1c8d4c) ||
              caller==regional(0x1c83f0,0x1c9108);
    if(!shop && caller!=regional(0x1017fc,0x101830) && caller!=regional(0x23bf88,0x23d190) &&
       caller!=regional(0x292f74,0x2940ec))return;
    unsigned desc=ld32(sp+592), base=weaponBase(desc);
    if(!items::supportedBase(base))return;
    unsigned area=2166136261u;
    auto level=g_ram+regional(0x41b721,0x41d021);
    for(unsigned i=0;i<32 && level[i];++i)area=(area^level[i])*16777619u;
    collection.roll(base,g_ram+desc,shop,ld32(discAddr::seed()),area);
}

static const items::Variant *namedWeapon(unsigned desc){
    auto &collection=itemCollection();
    if(collection.empty())return nullptr;
    auto base=weaponBase(desc);
    return items::supportedBase(base) ? collection.identify(base,g_ram+desc) : nullptr;
}

// After the native class/cloth check, before the level and attribute checks.
// Leave untagged equipment and packs without an explicit mask on the original path.
void rebornArmorClasses(Cpu &cpu){
    auto v=namedWeapon(cpu.r[19].w[0]);
    if(!v || !v->classMask)return;
    unsigned hero=cpu.r[20].w[0],offset=hero-discAddr::party();
    if(offset>=4*19504 || offset%19504)return;
    unsigned job=ld32(hero+0x50);
    auto &book=skills::registry();
    auto actual=book.identity(job,ld32(hero+skills::classOffset));
    if((v->classMask&128) && actual>=16){
        auto i=itemCollection().position(v);
        auto p=book.profile(actual);
        set32(cpu.r[17],p && i<64 && p->explicitGear[i]?0:1);
        return;
    }
    if(v->classMask&128)job=actual;
    else if(auto p=book.profile(actual))job=p->equipment;
    set32(cpu.r[17],job!=7 && job<16 && (v->classMask & (1u<<job)) ? 0 : 1);
}

// The disc checks only the catalogue and flags when merging stacks.
bool rebornSeparateStack(Cpu &cpu){
    if(itemCollection().empty())return false;
    unsigned a=cpu.r[17].w[0],b=cpu.r[19].w[0];
    unsigned base=weaponBase(a);
    if(!(items::projectile(base) || items::enhancement(base) || (base>=61 && base<=68) || (base>=307 && base<=329)) ||
       base!=weaponBase(b))return false;
    return itemCollection().separate(base,g_ram+a,g_ram+b);
}

static items::Collection::Gear equippedItems(unsigned hero){
    items::Collection::Gear gear{};
    for(unsigned i=0;i<gear.size();++i){
        unsigned item=ld32(hero+0x43f0+i*4);
        if(item)gear[i]=namedWeapon(item);
    }
    return gear;
}

// At entry to the first derived-attribute iteration the disc has already
// reset the working stats and applied equipment. Never write the saved base.
void rebornSets(Cpu &cpu){
    if(cpu.r[6].w[0])return;
    unsigned hero=cpu.r[16].w[0],offset=hero-discAddr::party();
    if(offset>=4*19504 || offset%19504)return;
    const auto &book=skills::registry();
    book.eachLearned(hero,regional(0x4ef538,0x4f0e38),ld32,ld8,[&](const skills::Skill &skill,unsigned rank){
        auto s=&skill;
        if(s->attribute()){
            unsigned addr=hero+144+(s->type-5)*4;
            st32(addr,ld32(addr)+s->bonusAt(rank));
        }
        for(auto &e:s->effects)if(e.kind>=skills::Effect::Strength){
            unsigned addr=hero+144+(e.kind-skills::Effect::Strength)*4;
            st32(addr,ld32(addr)+e.value(rank));
        }
    });
    if(book.advanced && skills::attributeRule)for(unsigned i=0;i<4;i++){
        unsigned a=hero+144+i*4;
        st32(a,ld32(a)+skills::attributeRule(offset/19504,i));
    }
    if(!itemCollection().hasSets())return;
    auto gear=equippedItems(hero);
    items::Collection::bonuses(gear,[&](unsigned stat,unsigned amount){
        unsigned addr=hero+144+(stat-7)*4;
        st32(addr,ld32(addr)+amount);
    });
}

// The two discs use the same tooltip stack layout and modifier records.
namespace {
bool &groundPreference(){
    static bool value=[]{
        auto p=std::getenv("RTA_GROUND_DETAILS");
        return p && std::strcmp(p,"1")==0;
    }();
    return value;
}

std::string compareKey(){
    if(!prompts::keyboard)return prompts::xboxIcons?"LS":"L3";
    std::string key;
    for(unsigned v=prompts::labels[9];v;v>>=8)key+=char(v&255);
    return key.empty()?"X":key;
}

unsigned comparisonItem(unsigned seat,unsigned desc,unsigned &side){
    if(seat>=4 || weaponBase(desc)>=items::count)return 0;
    unsigned slot=ld8(ld32(desc)+28);
    if(slot>=16 || slot==8)return 0;
    auto equipped=[&](unsigned i){return ld32(discAddr::party()+seat*19504+0x43f0+4*i);};
    for(unsigned i=0;i<17;++i)if(equipped(i)==desc)return 0;
    const bool weapon=slot==0 || slot==2;
    auto valid=[&](unsigned i){
        auto item=equipped(i);
        if(weaponBase(item)>=items::count)return 0u;
        auto kind=ld8(ld32(item)+28);
        return kind==slot || (weapon && (kind==0 || kind==2))?item:0u;
    };
    unsigned first=valid(slot),second=0;
    if(weapon){
        if(!first)first=valid(2-slot);
        second=valid(1);
    }else if(slot==5 || slot==14)second=valid(slot+1);
    if(!first)return second;
    if(!second || first==second)return first;
    side=(comfort::rawButtons[phase()==playing?0:seat]&2)?2:1;
    return side==2?second:first;
}

int modifierValue(unsigned desc,unsigned id,unsigned field=0){
    for(unsigned i=desc+36;i<desc+68;i+=8)
        if(ld16(i)==id)return static_cast<int16_t>(ld16(i+2+field));
    return 0;
}

struct Tooltip {
    Cpu &cpu;
    unsigned sp=cpu.r[29].w[0], desc=ld32(sp+2012), side=0, other=comparisonItem(ld32(sp+2000),desc,side);
    unsigned buffer=sp+176;
    bool ground=false;
    unsigned armor(unsigned item){return invoke(regional(0x103ec8,0x103efc),item);}
    std::pair<int,int> damage(unsigned item){
        nativeProbe::Preserve<8> saved(buffer);
        invoke(regional(0x104100,0x104134),item,buffer,buffer+4);
        return {int(ld32(buffer)),int(ld32(buffer+4))};
    }
    unsigned invoke(unsigned pc,unsigned a,unsigned b=0,unsigned d=0,unsigned e=0){
        Cpu c=cpu;
        c.budget=1000000;
        set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],d);set32(c.r[7],e);
        set32(c.r[31],0x100000);
        call(c,pc,0);
        return c.r[2].w[0];
    }
    unsigned measure(unsigned ptr,bool ascii=false){
        return invoke(ascii?regional(0x181a60,0x182190):regional(0x181bf8,0x182368),
            ld32(regional(0x4f7104,0x4f8a04)),ptr,1000000);
    }
    void color(unsigned value){invoke(regional(0x1802e0,0x180818),value,~0u);}
    void append(int low,int high,bool centered,bool measureOnly=false){
        const bool paired=side && !ground && (!centered || ld8(ld32(desc)+29)==2);
        if(!low && !high && !paired)return;
        nativeProbe::Preserve<128> scratch(buffer);
        unsigned x,y,width;
        if(centered){
            width=measure(cpu.r[6].w[0]);
            x=cpu.r[4].w[0];y=cpu.r[5].w[0];
        }else{
            bool armor=ld8(ld32(desc)+29)==1;
            width=measure(sp+32,true);
            x=ld32(sp+2004)-(armor?11:10);y=ld32(sp+2008)-(armor?3:4);
        }
        auto signedValue=[](int n){return (n>0?"+":"")+std::to_string(n);};
        std::string text="("+signedValue(low);
        // Share the sign for a uniform range. Split mixed changes so each
        // endpoint retains its own sign and color, including unchanged ends.
        bool split=low!=high && !((low>0 && high>0) || (low<0 && high<0));
        if(split)text+="/";
        else{
            if(low!=high)text+="-"+std::to_string(std::abs(high));
            text+=")";
        }
        auto label=[&](unsigned ptr,const std::string &text){
            unsigned p=ptr;
            for(char ch:text){st16(p,ch);p+=2;}
            st16(p,0);
            return measure(ptr);
        };
        if(paired){
            const unsigned slot=ld8(ld32(desc)+28);
            const char* label=slot==5?"Ring ":slot==14?"Ear ":"Hand ";
            text=label+std::to_string(side)+" "+text;
        }
        unsigned first=label(buffer,text), second=split?label(buffer+64,signedValue(high)+")"):0;
        unsigned extra=4+first+second;
        if(centered){
            x-=extra/2;
            set32(cpu.r[4],x);
            x+=width/2;
            width+=extra;
        }else{
            x+=width;
            width=2*(x+extra-ld32(sp+2004));
        }
        if(width>ld32(sp+2024))st32(sp+2024,width);
        if(measureOnly)return;
        auto draw=[&](int value,unsigned at,unsigned w,unsigned ptr){
            color(value>0?0x803a8036u:value<0?0x80252580u:0x80666666u);
            invoke(regional(0x181ca0,0x182450),at+w/2,y,ptr,1000000);
        };
        draw(low,x+4,first,buffer);
        if(second)draw(high,x+4+first,second,buffer+64);
        color(0x80000000u | ld32(sp+2016)*0x10101u);
    }
};
}

static bool &beamPreference(){
    static bool value=[]{
        auto p=std::getenv("RTA_LOOT_BEAMS");
        return p && std::strcmp(p,"1")==0;
    }();
    return value;
}
bool lootBeams(){return beamPreference();}
void setLootBeams(bool enabled){
    beamPreference()=enabled;
    std::fprintf(stderr,"[rta-loot-beams] %d\n",int(enabled));
    std::fflush(stderr);
}
bool groundDetails(){return groundPreference();}
void setGroundDetails(bool enabled){
    groundPreference()=enabled;
    std::fprintf(stderr,"[rta-ground-details] %d\n",int(enabled));
}

// The same world-to-clip matrix used by the disc for trails and particles.
// Convert field coordinates to the shared 640 x 448 HUD, once per draw.
static bool dropAnchor(unsigned obj,int &x,int &y){
    float m[16],p[3];
    std::memcpy(m,g_ram+regional(0x44fdc8,0x4516c8)-0xc88,sizeof m);
    std::memcpy(p,g_ram+obj+16,sizeof p);
    auto axis=[&](int i){return p[0]*m[i]+p[1]*m[i+4]+p[2]*m[i+8]+m[i+12];};
    float w=axis(3);
    if(!(w>0.01f && std::isfinite(w)))return false;
    float u=axis(0)/w/regional(640,512),v=axis(1)/w/regional(224,256);
    if(!(std::abs(u)<=1 && std::abs(v)<=1))return false;
    x=int(std::lround(320*(1+u)));
    y=int(std::lround(224*(1+v)));
    return true;
}

// The inventory archive is normally unloaded while walking around.
static unsigned groundIcon(unsigned index){
    static const auto icons=[]{
        lmp::Archive inventory("inventry");
        std::array<std::vector<unsigned char>,3> data;
        const char *names[]={"tinyweight.tex","tinyab.tex","tinydamage.tex"};
        for(unsigned i=0;i<data.size();++i){
            auto b=inventory.get(names[i]);
            if(b.size()==regional(2208,1888) && lmp::word(b,0)==regional(0x140014,0x160010) &&
               (lmp::word(b,4)>>16)*16+128==b.size() && lmp::word(b,16)==128)
                data[i].assign(b.begin(),b.end());
        }
        return data;
    }();
    auto &data=icons[index];
    if(data.empty())return 0;
    unsigned p=drop::start+drop::stride*index;
    if(ld32(p+16)==p+128 && ld32(p)==lmp::word(data,0) && ld16(p+6)*16+128==data.size())return p;
    if(std::any_of(g_ram+p,g_ram+p+data.size(),[](auto v){return v!=0;}))return 0;
    std::memcpy(g_ram+p,data.data(),data.size());
    st32(p+16,p+128);
    st32(p+28,~0u);
    return p;
}

// Both the pickup card and the world effect use inventory title colours
// (US 1CC318 / EU 1CD048). Zero excludes non-item physics objects.
unsigned groundItemColor(unsigned obj){
    if(obj<0x100000 || obj>0x2000000-580 || (obj&3))return 0;
    unsigned table=ld32(obj+72);
    if(table!=regional(0x511ba8,0x513de8) && table!=regional(0x511c38,0x513e78))return 0;
    unsigned desc=obj+328,def=ld32(desc),base=regional(0x3f7650,0x3f8f50);
    // The original named catalogue precedes the ordinary item bases.
    if((def-base)%64 || def<base-836*64 || def==base-64 || def>=base+607*64)return 0;
    if(auto piece=namedWeapon(desc))return piece->nameColor();
    if(ld8(desc+33)!=0xff)return 0x805c2913u;
    if(ld64(desc+8)&(1ull<<37))return 0x80004444u;
    return 0x806e6e6e;
}
void beamRect(const Cpu &cpu,int x,int y,int w,int h,unsigned color){
    Cpu c=cpu;
    nativeProbe::Preserve<256> saved(c.r[29].w[0]-256);
    c.budget=100000;
    set32(c.r[4],x);set32(c.r[5],y);set32(c.r[6],x+w);set32(c.r[7],y+h);
    set32(c.r[8],7);set32(c.r[9],color);set32(c.r[31],0x100000);
    call(c,regional(0x17bd30,0x17c118),0);
}
void rebornGroundDetails(Cpu &cpu){
    if(!groundDetails() || cpu.r[31].w[0]!=regional(0x1b2c8c,0x1b39d4))return;
    unsigned seat=cpu.r[6].w[0],obj=cpu.r[18].w[0];
    if(seat>=4 || !cpu.r[5].w[0] || obj<0x100000 || obj>0x2000000-580 || (obj&3))return;
    int anchorX,anchorY;
    unsigned titleColor=groundItemColor(obj);
    if(!titleColor)return;
    if(!dropAnchor(obj,anchorX,anchorY))return;
    // Keep the actual prompt, its input glyph and pickup logic.
    unsigned desc=obj+328,def=ld32(desc),kind=ld8(def+29);
    Cpu c=cpu;
    unsigned sp=c.r[29].w[0]-2208;
    nativeProbe::Preserve<2208> scratch(sp);
    set32(c.r[29],sp);c.budget=1000000;
    st32(sp+2000,seat);st32(sp+2012,desc);st32(sp+2016,110);st32(sp+2024,0);
    Tooltip t{c};
    t.ground=true;
    struct Line{std::string text;int low,high;};
    std::vector<Line> rows;
    auto scalar=[&](std::string text,int delta=0){rows.push_back({text,delta,delta});};
    auto range=[](int low,int high){
        return std::to_string(low)+(low==high?"":"-"+std::to_string(high));
    };
    if(kind==1){
        int n=t.armor(desc);
        scalar("Armor "+std::to_string(n),t.other?n-int(t.armor(t.other)):0);
    }else if(kind==0 && ld8(def+28)!=8){
        auto [lo,hi]=t.damage(desc);
        auto [a,b]=t.other?t.damage(t.other):std::pair{lo,hi};
        rows.push_back({"Damage "+range(lo,hi),lo-a,hi-b});
        unsigned attack=regional(0x103f88,0x103fbc);
        int bonus=t.invoke(attack,desc);
        scalar("Attack bonus "+std::to_string(bonus),t.other?bonus-int(t.invoke(attack,t.other)):0);
    }
    static constexpr const char *labels[]={
        "Fire resist","Cold resist","Poison resist","Disease resist","Magic resist",
        "Health","Mana","Strength","Intelligence","Dexterity","Stamina","Health regen","Mana regen",
        "Armor bonus","Required level","Required strength","Required intelligence","Required dexterity",
        "Required stamina","","Attack speed","Fire damage","Cold damage","Poison damage","Lightning damage",
        "Bug zapper","Bug exploder","Undead bonus","Undead destroy","Critical hit","Stun resist",
        "Fire burst","Frost burst","Poison burst","Lightning burst","","","","Disease damage",
        "Requires blunt","Requires slashing","","All resist"};
    for(unsigned p=desc+36;p<desc+68;p+=8){
        unsigned id=ld16(p);
        if(id>=std::size(labels) || !*labels[id] || (id==13 && kind==1))continue;
        int n=static_cast<int16_t>(ld16(p+2));
        bool pair=id>=21 && id<=24;
        int hi=pair?int(ld16(p+4)):n;
        bool compare=t.other && (id<14 || id>=20) && id!=39 && id!=40;
        rows.push_back({std::string(labels[id])+" "+range(n,hi),
            compare?n-modifierValue(t.other,id):0,compare?hi-modifierValue(t.other,id,pair?2:0):0});
    }
    auto piece=namedWeapon(desc);
    if(piece && piece->group){
        auto gear=equippedItems(discAddr::party()+seat*19504);
        scalar((piece->setTitle.empty()?"Set":piece->setTitle)+" ("+
            std::to_string(items::Collection::worn(gear,piece->group))+" equipped)");
    }
    set32(c.r[4],seat);set32(c.r[5],desc);set32(c.r[31],0x100000);
    call(c,regional(0x1b6338,0x1b7060),0);
    float weight;
    std::memcpy(&weight,&c.f[0],4);
    char value[40];
    std::snprintf(value,sizeof value,"Weight %.1f",double(weight));


    // Resolve the same localized, affixed name as the inventory, including
    // pack overrides. Keep a copy before the shared name buffer is reused.
    nativeProbe::Preserve<512> savedName(regional(0x564420,0x566e20));
    unsigned name=t.invoke(regional(0x101e48,0x101e7c),desc,1);
    std::u16string title;
    if(name==regional(0x564420,0x566e20)){
        for(unsigned i=0;i<120 && ld16(name+2*i);++i)title+=char16_t(ld16(name+2*i));
    }
    if(title.empty())return;
    if(ld16(desc+4)>1){
        auto count=" x"+std::to_string(ld16(desc+4));
        title.append(count.begin(),count.end());
    }
    constexpr unsigned body=0x806e6e6e;
    t.invoke(regional(0x1800b8,0x1805f0),ld32(regional(0x4f7104,0x4f8a04)),7,body,~0u);
    unsigned ptr=sp+400;
    auto write=[&](const auto &text){
        unsigned end=ptr;
        for(auto ch:text){st16(end,static_cast<unsigned short>(ch));end+=2;}
        st16(end,0);
        return t.measure(ptr);
    };
    std::vector<std::u16string> heading;
    while(!title.empty()){
        auto n=title.size();
        while(n>1 && write(title.substr(0,n))>260)--n;
        if(n<title.size()){
            auto space=title.rfind(u' ',n);
            if(space!=title.npos && space>0)n=space;
        }
        heading.push_back(title.substr(0,n));
        title.erase(0,n);
        while(!title.empty() && title.front()==u' ')title.erase(0,1);
        if(heading.size()==3 && !title.empty()){
            auto &last=heading.back();
            if(last.size()>3)last.replace(last.size()-3,3,u"...");
            break;
        }
    }
    unsigned width=0;
    for(auto &line:heading)width=std::max(width,write(line));
    auto lineAt=[&](int x,int y){
        set32(c.r[4],x);set32(c.r[5],y);set32(c.r[6],ptr);
    };
    bool gear=kind==1 || (kind==0 && ld8(def+28)!=8);
    if(t.side)scalar(std::string(ld8(def+28)==5?"Ring ":ld8(def+28)==14?"Earring ":"Hand ")+
        std::to_string(t.side)+(t.side==1?"  Hold "+compareKey()+" for second":"  Release "+compareKey()+" for first"));
    if(wearable(def))scalar("Hold pickup to equip");
    unsigned scales=groundIcon(0),stat=gear?groundIcon(kind==1?1:2):0;
    std::string mass=scales?value+7:value;
    constexpr int iconSpace=30; // 11 display units plus a four-unit gap at half scale
    int massWidth=write(mass),prefix=massWidth+(scales?iconSpace:0);
    if(gear){
        if(stat)rows.front().text.erase(0,kind==1?6:7);
        prefix+=14+(stat?iconSpace:0);
    }else rows.insert(rows.begin(),{"",0,0});
    int summary=prefix;
    for(auto &row:rows){
        st32(sp+2024,0);
        unsigned size=write(row.text);
        lineAt(320,0);
        t.append(row.low,row.high,true,true);
        size=std::max(size,ld32(sp+2024));
        if(&row==&rows.front()){
            summary+=size;
            size=summary;
        }
        width=std::max(width,size);
    }
    constexpr int padding=8,step=12,gap=6;
    int half=std::max(38,int((std::min(592u,width)+3)/4)+padding+2);
    int height=2*padding+step*int(heading.size()+rows.size())+gap;
    int x=std::clamp(anchorX,half+8,632-half);
    int top=anchorY-16-height;
    if(top<8 && anchorY+16+height<=374)top=anchorY+16;
    top=std::clamp(top,8,374-height);
    // Lay out each run at the centre to avoid clipping before scaling.
    int y=top+padding;
    auto draw=[&](int center,int low=0,int high=0){
        lineAt(center,224);
        drop::text={true,int(std::lround((x-320)*(regional(640,512)/20.f))),
            int(std::lround((y-224)*(regional(224,256)/14.f)))};
        t.append(low,high,true);
        t.invoke(regional(0x181ca0,0x182450),c.r[4].w[0],224,ptr,1000000);
        drop::text={};
    };
    t.color(titleColor);
    for(auto &line:heading){write(line);draw(320);y+=step;}
    t.color(body);
    int divider=y+gap/2-1;
    y+=gap;
    int left=320-summary/2;
    float iconY=float(y+1);
    write(mass);
    draw(left+(scales?iconSpace:0)+massWidth/2);
    for(auto &row:rows){
        if(!row.text.empty()){
            write(row.text);
            draw(320+(&row==&rows.front()?prefix/2:0),row.low,row.high);
        }
        y+=step;
    }
    t.invoke(regional(0x180500,0x180aa8),0);
    auto icon=[&](unsigned tex,int offset){
        if(!tex)return;
        c.f[12]=std::bit_cast<unsigned>(x+(offset-320)*.5f);
        c.f[13]=std::bit_cast<unsigned>(iconY);
        c.f[14]=std::bit_cast<unsigned>(11.f*regional(640,512)/640.f/ld16(tex));
        c.f[15]=std::bit_cast<unsigned>(11.f*regional(448,512)/448.f/ld16(tex+2));
        // Brighten the dark bronze inventory art against the world panel.
        t.invoke(regional(0x17fb18,0x17ffa8),tex,7,0x80ffffff);
    };
    icon(scales,left);
    icon(stat,left+prefix-iconSpace);
    // Resolve all nine interfac tiles first. The standard dialog assumes
    // 32-pixel corners even on a short stack.
    constexpr const char* names[]={
        "tiletopleft.tex","tiletop.tex","tiletopright.tex",
        "tileleft.tex","tilecenter.tex","tileright.tex",
        "tilebotleft.tex","tilebot.tex","tilebotright.tex"};
    unsigned tiles[9]{};
    unsigned archive=t.invoke(regional(0x173558,0x1737e4),regional(0x534090,0x536300));
    bool framed=archive!=0;
    for(unsigned i=0;framed && i<9;++i){
        std::memcpy(g_ram+ptr,names[i],std::strlen(names[i])+1);
        unsigned entry=t.invoke(regional(0x171de4,0x172070),archive,ptr);
        unsigned tex=tiles[i]=entry && entry<=0x1fffff8?ld32(entry+4):0;
        framed=tex && tex<=0x2000000-32 && ld16(tex) && ld16(tex+2);
    }
    set32(c.r[8],7);set32(c.r[9],0x38263741);
    t.invoke(regional(0x17bd30,0x17c118),x-half+padding,divider,x+half-padding,divider+1);
    if(framed){
        float sx=regional(640,512)/640.f,sy=regional(448,512)/448.f;
        using engine::ui::Rect;
        engine::ui::NineSlice<unsigned> panel;
        panel.borders={11,11,11,11};
        for(int i=0;i<9;++i){
            auto tex=tiles[i];
            panel.pieces[i]={tex,{0,0,float(ld16(tex)),float(ld16(tex+2))}};
        }
        // The disc trim is hollow. Extend its backing under the rails,
        // following the inner curve of the small corner caps.
        float l=x-half,r=x+half,a=top,b=top+height;
        const Rect paper[]={{l+6,a+2,r-6,a+3},{l+4,a+3,r-4,a+5},
                            {l+2,a+5,r-2,b-5},{l+4,b-5,r-4,b-3},{l+6,b-3,r-6,b-2}};
        auto sprite=[&](unsigned tex,Rect dst,Rect src){
            c.f[12]=std::bit_cast<unsigned>(dst.left);
            c.f[13]=std::bit_cast<unsigned>(dst.top);
            c.f[14]=std::bit_cast<unsigned>(dst.width()*sx/src.width());
            c.f[15]=std::bit_cast<unsigned>(dst.height()*sy/src.height());
            drop::slice={2*(dst.left-320)*sx,(dst.top-224)*sy,
                         2*(dst.right-320)*sx,(dst.bottom-224)*sy};
            t.invoke(regional(0x17fb18,0x17ffa8),tex,6,0x80808080);
            drop::slice={};
        };
        if(panel.draw({l,a,r,b},sprite,{},paper))return;
    }
    // Inventory-style fallback when the interface archive is unavailable.
    set32(c.r[8],6);set32(c.r[9],0x80000000);
    set32(c.r[10],0);set32(c.r[11],0);st32(sp,0);
    t.invoke(regional(0x17c118,0x17c568),x-half,top,2*half,height);
}

void rebornSockets(Cpu &cpu){
    // Both disc layouts supply (75,2), (87,2), (75,14), (87,14).
    // Translate the native 2x2 grid as a unit, centered beside the stat.
    // Counted weapons put a quantity line above damage (native offset +2032).
    unsigned sp=cpu.r[29].w[0];
    unsigned def=ld32(ld32(sp+2012));
    // Stat icons stay fixed relative to the center even when long names
    // widen the panel. The weapon icon sits slightly above the armor icon.
    constexpr int left=-71;
    int top=ld8(def+29)==0?int(ld32(sp+2032))-3:-1;
    set32(cpu.r[16],left-75);
    set32(cpu.r[17],top-2);
}

void rebornArmorDelta(Cpu &cpu){
    Tooltip t{cpu};
    if(!t.other)return;
    int delta=int(t.armor(t.desc))-int(t.armor(t.other));
    t.append(delta,delta,false);
}

void rebornDamageDelta(Cpu &cpu){
    Tooltip t{cpu};
    if(!t.other)return;
    auto [low,high]=t.damage(t.other);
    t.append(int(ld32(t.sp+160))-low,int(ld32(t.sp+164))-high,false);
}

void rebornModifierDelta(Cpu &cpu){
    // Match the stat renderer's draw sites, never requirements or set text.
    unsigned ra=cpu.r[31].w[0];
    if(ra==regional(0x1ca370,0x1cb088)){
        Tooltip t{cpu};
        if(t.other){
            unsigned attack=regional(0x103f88,0x103fbc);
            int delta=int(t.invoke(attack,t.desc))-int(t.invoke(attack,t.other));
            t.append(delta,delta,true);
        }
        return;
    }
    if(ra!=regional(0x1cadec,0x1cbb04) && ra!=regional(0x1caec4,0x1cbbdc))return;
    unsigned id=cpu.r[17].w[0];
    if((id>=14 && id<=19) || id==39 || id==40 || id>=43)return;
    Tooltip t{cpu};
    if(!t.other)return;
    auto diff=[&](unsigned field){return modifierValue(t.desc,id,field)-modifierValue(t.other,id,field);};
    int delta=diff(0);
    t.append(delta,id>=21 && id<=24?diff(2):delta,true);
}

// Append to the disc's stat text batch before it closes and sizes the background.
void rebornSetTooltip(Cpu &cpu){
    if(cpu.r[17].w[0]!=43)return; // last iteration of the disc's modifier loop
    auto &collection=itemCollection();
    if(!collection.hasSets())return;
    unsigned sp=cpu.r[29].w[0];
    if(sp<0x1000 || sp>0x2000000-0x890)return;
    auto piece=namedWeapon(ld32(sp+0x7dc));
    unsigned seat=ld32(sp+0x7d0);
    if(!piece || !piece->group || seat>=4)return;
    auto gear=equippedItems(discAddr::party()+seat*19504);
    unsigned count=items::Collection::worn(gear,piece->group);
    unsigned x=cpu.r[22].w[0]+cpu.r[23].w[0], y=ld32(sp+0x7d8)+ld32(sp+0x7fc);
    unsigned lines=regional(0x86a690,0x86d090)+4*seat;
    unsigned buffer=sp+0x40;
    nativeProbe::Preserve<128> scratch(buffer);
    auto draw=[&](std::string text,unsigned color){
        Cpu c=cpu;
        auto invoke=[&](unsigned pc,unsigned a,unsigned b,unsigned d,unsigned e){
            set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],d);set32(c.r[7],e);
            set32(c.r[31],0x100000);
            call(c,pc,0);
            return c.r[2].w[0];
        };
        auto measure=[&](){
            unsigned p=buffer;
            for(char ch:text){st16(p,ch);p+=2;}
            st16(p,0);
            return invoke(regional(0x181bf8,0x182368),ld32(regional(0x4f7104,0x4f8a04)),buffer,1000000,0);
        };
        unsigned width=measure();
        while(width>ld32(sp+0x7f4) && text.size()>4){
            text.resize(text.size()-1);
            text.replace(text.size()-3,3,"...");
            width=measure();
        }
        invoke(regional(0x1802e0,0x180818),color,~0u,0,0);
        invoke(regional(0x181ca0,0x182450),x,y,buffer,1000000);
        y+=20;
        st32(lines,ld32(lines)+1);
    };
    // The disc font doubles RGB channels. Values above 0x80 clip to white.
    constexpr unsigned green=0x803a8036,grey=0x80444444,gold=0x80286880;
    static constexpr const char *stats[]={"Strength","Intelligence","Dexterity","Stamina"};
    std::vector<std::pair<const items::Variant*,bool>> members;
    collection.setMembers(*piece,gear,[&](auto &v,bool worn){members.emplace_back(&v,worn);});
    // Keep the title and count visible while longer lists cycle in the remaining space.
    const unsigned perPage=5, rows=unsigned(piece->bonuses.size()+members.size());
    unsigned pages=(rows+perPage-1)/perPage, page=(frame_count()/240)%pages;
    draw(piece->setTitle.empty()?"Set":piece->setTitle,gold);
    std::string header=std::to_string(count)+"/"+std::to_string(members.size())+" equipped";
    if(pages>1)header+="  ("+std::to_string(page+1)+"/"+std::to_string(pages)+")";
    draw(header,gold);
    for(unsigned i=page*perPage;i<rows && i<(page+1)*perPage;++i){
        if(i<piece->bonuses.size()){
            auto b=piece->bonuses[i];
            draw(std::to_string(b.pieces)+" pcs: +"+std::to_string(b.amount)+" "+stats[b.stat-7],
                 count>=b.pieces?green:grey);
        }else{
            auto [v,worn]=members[i-piece->bonuses.size()];
            draw(v->title,worn?green:grey);
        }
    }
}

// The shop and inventory share this title draw. Use the native text color
// command after prefix/suffix coloring and before the original title draw.
void rebornTitleColor(Cpu &cpu){
    auto v=namedWeapon(cpu.r[18].w[0]);
    if(!v)return;
    // Reserve space for the set rows when the tooltip opens below the cursor.
    if(v->group && int(cpu.r[30].w[0])>120){
        set32(cpu.r[30],120);
        set32(cpu.r[5],120);
    }
    Cpu color=cpu;
    set32(color.r[4],v->nameColor());
    set32(color.r[5],~0u);
    set32(color.r[6],0);
    set32(color.r[31],0x100000);
    call(color,regional(0x1802e0,0x180818),0);
}

// Override only the final merchant amounts, leaving native generation and
// sorting alone. The buy check and the synchronized payment use different
// item registers. Set the multiplier to unity to avoid a second markup.
static void buyPrice(Cpu &cpu,unsigned desc){
    auto v=namedWeapon(desc);
    if(!v || v->price<0)return;
    set32(cpu.r[2],v->price);
    cpu.f[20]=0x3f800000;
}
void rebornCanBuy(Cpu &cpu){buyPrice(cpu,cpu.r[17].w[0]);}
void rebornCharge(Cpu &cpu){buyPrice(cpu,cpu.r[16].w[0]);}

void rebornTooltipPrice(Cpu &cpu){
    auto v=namedWeapon(cpu.r[18].w[0]);
    if(!v || v->price<0)return;
    bool selling=ld32(cpu.r[29].w[0]+1092)!=0;
    float amount=float(selling ? v->price/10 : v->price);
    std::memcpy(&cpu.f[20],&amount,sizeof(amount));
}
void rebornSale(Cpu &cpu){
    auto v=namedWeapon(cpu.r[16].w[0]);
    if(v && v->price>=0)set32(cpu.r[6],v->price/10);
}

void rebornItemName(Cpu &cpu){
    auto &collection=itemCollection();
    if(collection.empty())return;
    unsigned desc=cpu.r[19].w[0], base=weaponBase(desc);
    auto dest=cpu.r[2].w[0];
    if(!items::supportedBase(base) || dest!=regional(0x564420,0x566e20))return;
    // Replace only the UTF-16 name buffer. The game draws the native icon and stat lines.
    if(auto v=collection.identify(base,g_ram+desc)){
        for(char c:v->title){st16(dest,c);dest+=2;}
        st16(dest,0);
    }
}

void contentPickup(Cpu &cpu){
    static const auto registry=[] {
        content::Registry r;
        if(auto blob=std::getenv("RTA_CONTENT_V1"); blob && *blob && !r.load(std::string_view(blob).substr(0,std::string_view(blob).find_first_of("|~",2))))
            std::fprintf(stderr,"[content] invalid gameplay registry\n");
        return r;
    }();
    unsigned amount=cpu.r[6].w[0];
    auto adjusted=registry.apply(content::Event::pickup,content::Stat::gold,amount,99999999);
    if(amount!=adjusted)set32(cpu.r[6],adjusted);
}

static void countGold(Cpu& cpu){
    unsigned owner=cpu.r[4].w[0],amount=cpu.r[6].w[0];
    if(owner>=4 || !amount || amount>99999999)return;
    if(owner==3 && five::active)owner=markerSeat(ld32(discAddr::party()+3*19504+0x43d8));
    if(auto* stats=statistics(owner))stats->gold+=amount;
}
bool goldPickup(Cpu &cpu){
    contentPickup(cpu);
    if(inDiscLoop()){
        if(hostAuthority && !transaction::pickup(2,cpu.r[4].w[0],cpu.r[6].w[0]))return true;
        countGold(cpu);
        trace.gold+=cpu.r[6].w[0];trace.add(cpu.r[4].w[0]);trace.add(cpu.r[6].w[0]);return false;
    }
    using namespace nativeProbe;
    if(!gold || !managed || !sequence || state!=playing || loadingArea || ld8(usa.online)){
        countGold(cpu);return false;
    }
    // Only intercept the three disc pickup sites. In particular the replay
    // returning to padEntry must execute the original animation and credit.
    const unsigned ret=cpu.r[31].w[0];
    if(ret!=0x157b38 && ret!=0x23ba24 && ret!=0x293188)return false;
    const unsigned player=cpu.r[4].w[0], pos=cpu.r[5].w[0], amount=cpu.r[6].w[0];
    if(player>=seats || pos>0x2000000-12 || !amount || amount>99999999)return false;
    if(localSeat)return true;
    unsigned char packet[55]{goldChannel,18,goldCommand,static_cast<unsigned char>(player)};
    std::memcpy(packet+4,&amount,4);
    std::memcpy(packet+8,g_ram+pos,12);
    if(hostCategory(packet)!=goldEvent || !hostRecord(true,packet))fail();
    else std::fprintf(stderr,"[room] host pickup input %u P%u gold %u\n",sequence,player+1,amount);
    return false;
}

// The scheduler can yield to another EE thread. Keep the frame context
// until the original return label, never on the host's C++ call stack.
namespace {
// Sample only held simulation frames. A single long OS pause, loading
// screen, private save or ordinary relay wait is not evidence of a loop.
struct HeldFrameWatch {
    struct Site {
        unsigned input,tick,pc,ra,sp;
        int thread;
        bool operator==(const Site&) const = default;
    } site{};
    unsigned held=0,same=0;
    unsigned long long since=0,previous=0;
    bool observe(Site next,unsigned long long now){
        if(!held || next.input!=site.input || next.tick!=site.tick || now-previous>1000)
            held=same=0;
        if(!same || !(site==next)){since=now;same=0;}
        ++held;++same;
        site=next;previous=now;
        return site.pc && same>=180 && now-since>=15000;
    }
};
struct DiscLoop {
    struct Action {
        unsigned tick, binding;
        unsigned char bytes[nativeProbe::tailBytes];
    };
    struct Actions {
        std::deque<Action> pending[five::limit];
        unsigned busy=0, reported=0, injected=0;
        bool supported=false;
    } actions;
    HeldFrameWatch watch;
    struct Recovery {
        // Allow a full eight-seat sweep (24 bags, one per tick) plus
        // request latency and fresh comparisons before isolating a peer.
        static constexpr unsigned repairTicks=36;
        unsigned staleSince[8]{};
        unsigned first[8]{},last[8]{},good[8]{},unconfirmed=0,pending=0;
        unsigned isolating=0;
        void departed(unsigned peer){
            unconfirmed&=~(1u<<peer);
            isolating&=~(1u<<peer);
            staleSince[peer]=first[peer]=last[peer]=good[peer]=0;
        }
        // A history hole cannot confirm a match. Give the peer a bounded
        // window to supply fresh reports, measured on our own clock.
        bool missing(unsigned peer,unsigned now){
            if(!staleSince[peer])staleSince[peer]=now;
            good[peer]=0;
            unconfirmed|=1u<<peer;
            return now-staleSince[peer]<repairTicks;
        }
        bool enemyTested=false;
        bool observe(unsigned peer,unsigned tick,bool match){
            // Late/replayed reports cannot reopen a settled disagreement
            // or count as a second confirmation of the same tick.
            if(tick<=last[peer])return true;
            if(tick!=last[peer]+1)good[peer]=0;
            last[peer]=std::max(last[peer],tick);
            if(!match){
                if(!first[peer])first[peer]=tick;
                good[peer]=0;
                unconfirmed|=1u<<peer;
                return last[peer]-first[peer]<repairTicks;
            }
            if((first[peer] || staleSince[peer]) && tick>first[peer] && ++good[peer]>=3){
                staleSince[peer]=first[peer]=good[peer]=0;
                unconfirmed&=~(1u<<peer);
                std::fprintf(stderr,"[room] host convergence P%u tick=%u\n",peer+1,tick);
            }
            return true;
        }
    } recovery;
    unsigned guestOffer=0;
    bool sendCheckpoint=false,guestSaving=false,partyCheckpoints=false;
    unsigned queuedSpecialization=0;
    bool specializationSent=false;
    bool collecting=false, running=false, callbacks=false, authorityFailure=false;
    unsigned mask=0, tick=0, completed=0, consumed=0, commands=0;
    unsigned char tails[4][nativeProbe::tailBytes]{}, input[4][8]{}, oldPads[352]{}, rows[4*0x44e0]{}, saved[0x50]{};
    unsigned char table[4*0x44e0]{};
    unsigned menuButtons[3]{}, savedMenuButtons[3]{}, menuPad{};
    unsigned seen=0, comparisons=0, controlHash=0;
    bool reset=false, seeded=false, campaignStarted=false, presenting=false, ending=false;
    unsigned simulationSeed=0, speaker=five::limit, closingSeats=0;
    unsigned checkReplies=0, departing=0, announced=0, active=0;
    int savedSolo=-1;
    unsigned short view[4]{}, futureView[4]{};
    struct Checkpoint { unsigned object,key,tick; };
    std::vector<Checkpoint> checkpoints;
    unsigned rescueSeat=0,rescueKey=0;
    unsigned actor=0, cursor=0, pending=0, predictions=0, epoch=0, predictionStart=0;
    unsigned char future[4][8]{};
    unsigned cameraStick[2]{};
    bool cameraStickValid=false;
    bool latched=false;
    unsigned char held[4][8]{};
} loop;
// 146CC4 calls 13DEF8 on loss of the online session. The routine
// identifies remote players via 13E150 and marks only those rows gone.
// Export the surviving seat before returning the borrowed table.
unsigned disconnectDiscRoster(){
    using namespace nativeProbe;
    if(loop.running || !loop.tick || seats<1 || seats>4 || localSeat>=seats)return 4;
    constexpr unsigned top=0x1fff000;
    Preserve<4096> stack(top-4096);
    Preserve<4*0x44e0> rows(layout().records);
    Preserve<0x50> globals(discAddr::session());
    std::memcpy(g_ram+layout().records,loop.table,sizeof loop.table);
    st32(layout().count,seats);
    st8(layout().online,1);
    st8(regional(0x4027d8,0x4040d8u),0);
    Cpu c{};c.budget=100000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    call(c,regional(0x13def8,0x13df40u),0);
    if(c.pc!=0x100000 || !ld8(regional(0x4027d8,0x4040d8u)))return 4;
    unsigned remaining=0;
    for(unsigned i=0;i<seats;++i)
        if(!ld8(layout().records+i*0x44e0+0x44d5))remaining|=1u<<i;
    if(remaining!=session.localMask || remaining!=(1u<<localSeat))return 4;
    std::fprintf(stderr,"[room] disc disconnect retained P%u\n",localSeat+1);
    return localSeat;
}
void resetDiscLoop(){
    loop.watch={};
    loop.actions={};
    loop.recovery={};
    projection::session={};
    five::remote={};
    for(auto& peer:five::outfit::peers)peer.travel={};
    five::party={};
    five::presentation={};
    onlineChat.disable();
    endDiscBrowser();
    endDiscCallbacks();
    if(loop.running){loop.reset=true;return;}
    authorityRecovery::reset();
    scriptDecision::reset();
    questDecision::reset();
    loop.guestOffer=0;
    loop.sendCheckpoint=loop.guestSaving=loop.partyCheckpoints=false;
    loop.queuedSpecialization=0;
    loop.specializationSent=false;
    loop.actor=loop.cursor=loop.pending=loop.predictions=0;
    loop.tick=loop.commands=loop.completed=loop.comparisons=0;
    loop.checkReplies=loop.departing=loop.announced=0;
    loop.ending=loop.reset=loop.collecting=loop.authorityFailure=false;
    loop.speaker=five::limit;loop.closingSeats=0;
    loop.checkpoints.clear();
    loop.rescueSeat=loop.rescueKey=0;
    reservedRevival=false;
    worldAuthority::reset();
    lifecycle::reset();
    loop.latched=false;
    std::memset(loop.tails,0,sizeof loop.tails);
}
bool loopExperiment(){
    return nativeProbe::discMode && nativeProbe::controllers && managed && state==playing && !loadingArea &&
           seats>=1 && seats<=4 && localSeat<seats && privateSave.owner==4 && importSignal.owner==4;
}
// Specialization choices travel as one isolated command on the same
// delayed, ordered stream as purchases. Never pass this channel to the
// native jump table, and derive the hero address solely from the sender.
constexpr unsigned specializationChannel=0xfe;
bool availableSpecialization(unsigned hero,unsigned slot){
    const auto& book=skills::registry();
    const auto* spec=book.specialization(slot);
    return spec && slot && slot<=255 && ld8(hero+88)>=book.specializationLevel &&
           book.identity(ld32(hero+80),ld32(hero+skills::classOffset))==spec->job &&
           !skills::isSpecialized(ld32(hero+skills::classOffset));
}
void commitSpecialization(unsigned hero,unsigned slot){
    const auto* spec=skills::registry().specialization(slot);
    st32(hero+skills::classOffset,skills::specializationWord(spec->job,slot));
}
bool validSpecialization(unsigned sender,const unsigned char* tail){
    return sender<seats && sender<4 && !tail[0] && tail[1]==4 && tail[2]==specializationChannel &&
           tail[3]==2 && tail[4]==sender &&
           availableSpecialization(nativeProbe::layout().record+sender*0x4c30,tail[5]);
}
}
void requestPartyCheckpoint(){
    if(loopExperiment() && !localSeat && loop.tick && !loop.reset && !loop.ending &&
       saveAccess.network && !saveAccess.watching())
        loop.sendCheckpoint=true;
}
bool guestCheckpointRequested(){
    return loop.guestSaving && localSeat && !loop.reset && !loop.ending;
}
bool chooseSpecialization(unsigned hero,unsigned slot){
    auto player=[&](unsigned base){return hero>=base && (hero-base)%0x4c30==0 && (hero-base)/0x4c30<4;};
    if((!player(nativeProbe::usa.record) && !player(nativeProbe::eu.record)) ||
       !availableSpecialization(hero,slot))return false;
    if(state==idle || state==failed){
        commitSpecialization(hero,slot);
        return true;
    }
    if(!loopExperiment() || !loop.tick || loop.reset || loop.ending || (loop.departing & ~retiredGuests) ||
       hero!=nativeProbe::layout().record+localSeat*0x4c30 || loop.queuedSpecialization)return false;
    loop.queuedSpecialization=slot;
    return true;
}
// 28CB90 constructs the checkpoint. Observe its actual 28CDD0 update
// rather than accepting an address from another player's memory.
static unsigned checkpointKey(unsigned obj){
    if(obj<0x100000 || obj>0x2000000-0x200 || (obj&3) || ld32(obj+72)!=regional(0x50dc78,0x50feb8u))return 0;
    unsigned hash=areaKey;
    for(unsigned i=16;i<28;++i)hash=(hash^ld8(obj+i))*16777619u;
    return hash;
}
void discCheckpoint(unsigned object){
    if(!loop.running || loop.presenting || loop.reset)return;
    unsigned key=checkpointKey(object);
    if(!key)return;
    for(auto &entry:loop.checkpoints)if(entry.object==object){
        entry={object,key,loop.tick};
        return;
    }
    loop.checkpoints.push_back({object,key,loop.tick});
    if(os::env("RTA_FRAME_TEST")=="1")
        std::fprintf(stderr,"[room] disc checkpoint observed %08x tick %u\n",key,loop.tick);
}
// At 28D534 / PAL 28E6A8 the game has already run the eight-tick range
// scan. Keep the disc's highest eligible index and its individual timer.
// Only the host queues a decision, committed at the next confirmed step.
bool extraCheckpointRevive(Cpu &cpu){
    if(!hostAuthority)return nativeProbe::extra.enabled && reservedRevival;
    if(!inDiscLoop() || loop.presenting || localSeat || reservedRevival ||
       loop.reset || loop.ending || loadingArea)return true;
    const unsigned point=cpu.r[17].w[0],key=checkpointKey(point);
    if(!key || !ld8(point+200) || (loop.rescueKey && loop.rescueKey<=key))return true;
    unsigned n=ld32(discAddr::players());
    if(n<2 || n>4 || n==ld32(regional(0x4f8420,0x4f9d20u)))return true;
    const auto& p=nativeProbe::layout();
    while(n){
        unsigned seat=--n;
        // Original 13DD40 skips disconnected rows in online mode.
        if(seat>=ld32(p.count) || ld8(p.records+seat*0x44e0+0x44d5) ||
           !(fifth::melee::value(p.record+seat*0x4c30+0xac)<=0))continue;
        if(!ld16(regional(0x4f84a8,0x4f9da8u)+seat*2)){
            loop.rescueSeat=seat+1;
            loop.rescueKey=key;
        }
        break;
    }
    return true;
}
// The stock checkpoint checks every eight ticks. Resolve overlapping
// points by their cross-region position key, never by guest RAM address.
static void stepCheckpointRevival(unsigned* decision=nullptr){
    reservedRevival=false;
    if(!nativeProbe::extra.enabled || loop.reset || loop.ending || loadingArea)return;
    extraReviveTimers();
    if((loop.tick&7)!=1 || ld32(regional(0x41b4f4,0x41cdf4u)))return;
    auto& actors=nativeProbe::extras;
    for(auto it=actors.rbegin();it!=actors.rend();++it){
        if(!nativeBattle::ready(*it) || !extraDown(*it))continue;
        reservedRevival=true;
        if(it->reviveDelay)return;
        unsigned key=0,point=0;
        for(auto& entry:loop.checkpoints){
            if(loop.tick-entry.tick>2 || (key && entry.key>=key) ||
               checkpointKey(entry.object)!=entry.key || !checkpointRescuer(entry.object))continue;
            point=entry.object;
            key=entry.key;
        }
        if(point && decision){decision[0]=it->index+1;decision[1]=key;return;}
        if(point){
            std::fprintf(stderr,"[room] shared rescue tick=%u checkpoint=%08x P%u\n",loop.tick,key,it->index+1);
            if(!reviveExtraAt(*it,point))fail(inputProblem);
        }
        return;
    }
}
// Only a confirmed host rescue can bridge a skipped checkpoint update.
// Resolve one recently observed object in this area, checking the current
// vtable and coordinates again. Local save and travel requests stay strict.
static unsigned rescueCheckpoint(unsigned key){
    unsigned point=0;
    for(const auto& entry:loop.checkpoints){
        if(entry.key!=key || loop.tick-entry.tick>12 || checkpointKey(entry.object)!=key)continue;
        if(point)return 0;
        point=entry.object;
    }
    return point;
}
static unsigned resolveCheckpoint(unsigned value,bool sending){
    unsigned result=0;
    for(const auto &entry:loop.checkpoints){
        if((sending?entry.object:entry.key)!=value || loop.tick-entry.tick>2 ||
           checkpointKey(entry.object)!=entry.key)continue;
        if(result)return 0;
        result=sending?entry.key:entry.object;
    }
    return result;
}
// 1C1868 and 1C1CB0 index each player's bags by the definition byte
// at +1D. Each bag is 64 72-byte items, count, then four bytes of padding.
// 1C4310 trusts the bag and item indices, so validate before dispatch.
static unsigned discItem(unsigned owner,unsigned bag,unsigned slot,const char** reason=nullptr){
    auto reject=[&](const char* why){if(reason)*reason=why;return 0u;};
    if(owner>=seats || owner>=4 || bag>=3 || slot>=64)return reject("bounds");
    const unsigned base=nativeProbe::layout().record+owner*0x4c30+0x130+bag*0x1208;
    const unsigned count=ld32(base+0x1200);
    if(count>64 || slot>=count)return reject("bag-count");
    const unsigned item=base+slot*72, def=ld32(item);
    if(def<0x100000 || def>0x1ffff80 || (def&3))return reject("definition");
    if(ld8(def+0x1d)!=bag)return reject("bag-kind");
    if(ld16(item+0x22)!=slot)return reject("slot-index");
    return item;
}
// Keep the same wire layout (24-bit item check, two bag bits, six slot bits).
// Only hash fields sent by the loot serializer. Scratch bytes and the unused
// payload of empty effect slots can differ even on two identical inventories.
static unsigned equipmentToken(unsigned item,unsigned bag,unsigned slot){
    const unsigned offset=ld32(item)-regional(0x3f7650,0x3f8f50);
    if(offset>=items::count*64 || (offset&63))return 0;
    unsigned hash=itemDigest(item,slot);
    // Zero is the invalid-reference sentinel, including for bag 0 slot 0.
    unsigned token=(hash&0xffffff00u)|(bag<<6)|slot;
    return token?token:0x100u;
}
// 1C5800 / 1C5840 use an EE reference. Rebuild it only after checking
// the sender, bag, slot and canonical descriptor on this machine.
static unsigned discEquipment(unsigned owner,const unsigned char *record,bool sending,
                              const char* stage=nullptr){
    unsigned bag=0,slot=0;
    auto reject=[&](const char* why,unsigned received=0,unsigned expected=0){
        if(stage)std::fprintf(stderr,
            "[room] equipment rejected stage=%s reason=%s local=P%u sender=P%u input=%u tick=%u area=%08x type=%u bag=%u slot=%u received=%08x expected=%08x\n",
            stage,why,localSeat+1,owner+1,sequence,loop.tick,areaKey,record[2],bag,slot,received,expected);
        return 0u;
    };
    if(owner>=seats || owner>=4 || record[1]!=8 || (record[2]!=1 && record[2]!=2) ||
       record[4]!=owner || record[5] || record[3]>(record[2]==1?1u:0u))return reject("header");
    unsigned value;
    std::memcpy(&value,record+6,4);
    if(sending){
        const unsigned base=nativeProbe::layout().record+owner*0x4c30+0x130;
        if(value<base)return reject("reference");
        unsigned offset=value-base;
        bag=offset/0x1208;
        slot=offset%0x1208/72;
    }else{
        bag=(value>>6)&3;
        slot=value&63;
    }
    const char* reason=nullptr;
    unsigned item=discItem(owner,bag,slot,&reason);
    if(!item)return reject(reason);
    if(sending && item!=value)return reject("alignment");
    unsigned token=equipmentToken(item,bag,slot);
    if(!token)return reject("catalog");
    if(!sending && token!=value)return reject("item-check",value,token);
    return sending?token:item;
}
// 1C5D70 (sell) forwards the same payload as 1BFDE8 to 1C4310.
// 1BFC80 initializes four UI lists, three bags, nine pages and 75 cells.
// The consumer uses those coordinates directly when clearing a local cell.
static bool discInventoryCell(unsigned sender,const unsigned char *record){
    if(record[1]!=13 || record[3]!=sender || record[13]>=4 || record[14]>2)return false;
    unsigned slot;
    std::memcpy(&slot,record+6,4);
    const unsigned actor=ld32(nativeProbe::layout().record+sender*0x4c30+0x43d8);
    return actor>=0x100000 && actor<=0x1fffb80 && !(actor&3) &&
           (record[4] | record[5]<<8)<9 && (record[10] | record[11]<<8)<75 &&
           discItem(sender,record[12],slot);
}
// 1BED48 searches the class-specific 48-entry list. 16A924 walks
// the separate one-based spell registry up to the first null (102).
// Never let a wire ID index the spell table before checking it.
static bool discAbility(unsigned seat,unsigned kind,unsigned low,unsigned high,bool assigning=false){
    if(seat>=4)return false;
    const auto& book=skills::registry();
    const unsigned hero=nativeProbe::layout().record+seat*0x4c30;
    const unsigned job=book.identity(ld32(hero+80),ld32(hero+skills::classOffset));
    if(job==7)return false;
    const unsigned slot=book.choice(job,ld32(hero+skills::classOffset));
    if(slot && ld8(hero+88)<book.specializationLevel)return false;
    if(kind==1){
        if(high || !low)return false;
        if(low>=102){
            auto skill=book.find(low);
            if(!skill || !book.allows(*skill,job,slot) || ld8(hero+88)<skill->level)return false;
            if(!assigning)return true;
            if(skill->passive())return false;
            for(unsigned i=0;i<48;i++){
                auto at=hero+0x4b08+4*i;
                if(ld16(at)==65535)break;
                if(ld16(at)==low)return ld16(at+2)>0 && ld16(at+2)<=skill->ranks;
            }
            return false;
        }
        if(lockedNative(job,slot,low))return false;
        const unsigned object=ld32(regional(0x41b170,0x41ca70u)+4*low);
        return object==(low<=98?regional(0x6e1470,0x6e3e70u)+104*low:
                        low==99?regional(0x6e3dc8u,0x6e67c8u):low==100?regional(0x6e3f50u,0x6e6950u):regional(0x6e3fb8u,0x6e69b8u));
    }
    const unsigned cls=ld32(nativeProbe::layout().record+seat*0x4c30+0x50);
    if(kind || cls>=8 || !(low|high))return false;
    constexpr unsigned passiveMasks[]={16,64,512,131072,262144};
    for(unsigned k=0;k<5;++k)
        if(!high && low==passiveMasks[k] && lockedNative(job,slot,0,k+1))return false;
    for(unsigned i=0;i<48;++i){
        const unsigned entry=regional(0x4ef538,0x4f0e38u)+cls*0xa88+i*56;
        if(ld32(entry)==low && ld32(entry+4)==high)return true;
    }
    return false;
}
// Evaluate the same host election as 13DECC and 1DE438. Only the
// local flags change for this query. The wire sender supplies no rows.
static bool discAuthority(unsigned sender,unsigned leaving=4){
    using namespace nativeProbe;
    Preserve<4*0x44e0> rows(layout().records);
    Preserve<4> count(layout().count),party(discAddr::players());
    Preserve<1> online(layout().online);
    st8(layout().online,1);st32(layout().count,seats);
    // 13DECC elects immediately after retiring the target. In a pair
    // both ends can be winding down by the time the acknowledgement
    // arrives. Query the sender's roster at emission, before its own exit.
    const bool closingPair=seats==2 && leaving<2 && loop.departing==3;
    if(closingPair)st32(discAddr::players(),seats);
    for(unsigned i=0;i<seats;++i){
        unsigned flags=layout().records+i*0x44e0+0x44d4;
        st8(flags,i==sender);
        st8(flags+1,i==leaving || (!closingPair && loop.table[i*0x44e0+0x44d5]));
    }
    Cpu c{};c.budget=256;
    set32(c.r[31],0x100000);
    call(c,regional(0x13d668,0x13d6b0u),0);
    return c.pc==0x100000 && c.r[2].w[0]==1;
}
static unsigned dialogueSeats(){
    return five::active && nativeProbe::extra.enabled ? ((1u<<five::capacity)-1)&~parkedGuests : activeSeats();
}
static bool isDiscChat(unsigned channel){
    return channel<16 && channel==ld32(regional(0x8e8ed8,0x8eb8d8u)) &&
           ld32(nativeProbe::layout().table+4*channel)==regional(0x31d82c,0x31e9acu);
}
static void retiredSpeaker(unsigned owner){
    // All peers consume the same seat retirement. Give P1 control of
    // the existing conversation, without re-running the NPC's trigger.
    if(loop.speaker!=owner && !(loop.closingSeats&(1u<<owner)))return;
    loop.closingSeats&=~(1u<<owner);
    if(!loop.closingSeats)loop.speaker=five::limit;
    else if(loop.speaker==owner)loop.speaker=0;
    std::fprintf(stderr,"[room] dialogue retired P%u, remaining=%x\n",owner+1,loop.closingSeats);
}
static void trackDialogue(unsigned owner,unsigned type){
    if(type==0){loop.speaker=owner;loop.closingSeats=dialogueSeats();}
    if(type==3){
        loop.closingSeats&=~(1u<<owner);
        if((!useUsSimulation && !nativeProbe::extra.enabled) || !loop.closingSeats)loop.speaker=five::limit;
    }
}
static bool validDiscCommand(unsigned sender,const unsigned char *tail,unsigned speaker=loop.speaker,
                             const char* stage=nullptr,unsigned owner=five::limit){
    if(owner==five::limit)owner=sender;
    const auto *record=tail+2;
    if(sender>=seats || tail[0] || tail[1]<2 || tail[1]>nativeProbe::commandBytes || record[1]+2!=tail[1] ||
       record[0]>=16)return false;
    const unsigned handler=ld32(nativeProbe::layout().table+4*record[0]);
    if(!record[1])return record[0]==ld32(regional(0x83d1c8,0x83fbc8u)) && handler==regional(0x198f64,0x19983cu);
    // 31DA74 writes the length, submitted cursor, 13E268 seat and
    // terminated keyboard text. Never interpret remote formatting codes.
    if(isDiscChat(record[0])){
        const unsigned n=record[2];
        if(!n || n>121 || record[1]!=n+5 || record[3]!=255 ||
           record[4]!=sender || record[5+n])return false;
        for(unsigned k=0;k<n;++k)
            if(!OnlineChat::allowed(record[5+k]))return false;
        return true;
    }
    if(tail[1]>52)return false;
    // 31F1C8 / 31F204 change only the originating participant's bit.
    if(record[0]==ld32(regional(0x505b14,0x507cecu)) && handler==regional(0x31f354,0x3205d4u))
        return record[1]==1 && (record[2]&0x7f)==sender;
    if(record[0]==ld32(regional(0x86aa60,0x86d460u)) && handler==regional(0x1e01b0,0x1e0f7cu))
        return (record[1]==1 && !record[2]) ||
               (record[1]==2 && record[2]==1 && record[3]==sender);
    // Only the seat that owns the row can issue its inventory changes.
    if(record[0]==ld32(discAddr::inventoryChannel()) && handler==discAddr::inventoryHandler()){
        // 1C00B8 -> 1C5628 writes the menu pane first, then the
        // living local player chosen by 1C5B48 and the level-up flag.
        if(record[2]==4)
            return record[1]==4 && record[3]<2 && record[4]==sender && record[5]<=1 &&
                   ld32(discAddr::inventoryCases()+16)==regional(0x1bfe80,0x1c0b90u);
        if(record[2]==1 || record[2]==2)
            return ld32(discAddr::inventoryCases()+record[2]*4)==(record[2]==1?regional(0x1bfe38u,0x1c0b48u):regional(0x1bfe60u,0x1c0b70u)) &&
                   discEquipment(sender,record,false,stage);
        if(record[1]<3 || record[3]!=sender)return false;
        if(record[2]==0 && ld32(discAddr::inventoryCases())==regional(0x1bfde8,0x1c0af8u))
            return discInventoryCell(sender,record);
        if(record[2]==7 && record[1]==8 && !record[5] && ld32(discAddr::inventoryCases()+28)==regional(0x1bfef8,0x1c0c08u)){
            unsigned id;
            std::memcpy(&id,record+6,4);
            return discAbility(sender,record[4],id,id>>31?~0u:0u);
        }
        // 1C55E0 -> 1BFF78 forwards four signed shorts to 1B9CB8.
        // Only accept the two potion forms observed at 1A5998/1A59F0.
        if(record[2]==10){
            const auto actor=ld32(nativeProbe::layout().record+sender*0x4c30+0x43d8);
            return record[1]==10 && record[4]<=1 && !record[5] && !record[6] && !record[7] &&
                   !record[8] && !record[9] && record[10]==255 && record[11]==255 &&
                   ld32(discAddr::inventoryCases()+40)==regional(0x1bff78,0x1c0c88u) && actor>=0x100000 && actor<=0x1fffb80 &&
                   !(actor&3) && ld32(actor+0x3c8)==sender;
        }
        if(hostCategory(record)!=64)return false;
        switch(record[2]){
            case 5:return ld32(discAddr::inventoryCases()+5*4)==regional(0x1bfea8,0x1c0bb8u);
            case 6:return ld32(discAddr::inventoryCases()+6*4)==regional(0x1bfed8,0x1c0be8u);
            case 9:return ld32(discAddr::inventoryCases()+9*4)==regional(0x1bff50,0x1c0c60u);
            default:return false;
        }
    }
    if(record[0]==ld32(discAddr::merchantChannel()) && handler==regional(0x1c5d28,0x1c6a20u)){
        if(record[2]==1)return record[14]==1 && discInventoryCell(sender,record);
        return record[1]==8 && record[3]==sender && hostCategory(record)==128;
    }
    // Never dispatch a wire-supplied function, pointer or unchecked channel.
    // Player subtype 2 is also produced on entering/leaving dialogue.
    // Bind the flag update to its owner, including when P2 initiates it.
    if(record[0]==3 && record[0]==ld32(nativeProbe::layout().selector) &&
       handler==nativeProbe::layout().handler){
        const auto cases=nativeProbe::layout().cases;
        switch(record[2]){
            case 0: // 1DDC9C assigns one of the two quick slots.
                return record[1]==4 && record[3]==sender && record[4]<2 &&
                       record[5]<8 && ld32(cases)==regional(0x1d8cf0,0x1d9a00u);
            case 1:{ // 1DE3EC -> 1DE61C, eight assignable slots
                if(record[1]!=16 || record[3]!=sender || record[4]>=8 || record[5] ||
                   ld32(cases+4)!=regional(0x1d8d10,0x1d9a20u))return false;
                unsigned fields[3];
                std::memcpy(fields,record+6,sizeof fields);
                return discAbility(sender,fields[0],fields[1],fields[2],true);
            }
            case 2:
                return record[1]==4 && record[3]==sender && record[4]<=2 &&
                       ld32(cases+8)==regional(0x1d8d50,0x1d9a60u);
            case 3:
                return record[1]==2 && record[3]==sender && ld32(cases+12)==regional(0x1d8df4,0x1d9b04u);
            case 5:{ // 1DE1A0 -> 1D8F00 -> 28CDC4 sets checkpoint +CC
                if(record[1]!=8 || record[3]!=5 || record[4]!=5 || record[5]!=5 ||
                   ld32(cases+20)!=regional(0x1d8f00,0x1d9c10u))return false;
                unsigned key;
                std::memcpy(&key,record+6,4);
                return resolveCheckpoint(key,false)!=0;
            }
            case 4: // 13DE68 -> 1DE16C announces an already requested exit.
                // 13D668 elects the first remaining seat. When the
                // host leaves a pair, the other player sends this too.
                return record[1]==2 && record[3]<seats && sender!=record[3] &&
                       (loop.departing & (1u<<record[3])) &&
                       discAuthority(sender,record[3]) && ld32(cases+16)==regional(0x1d8e40,0x1d9b50u);
            case 6: // 1DE1E0 requests departure for the local seat only.
                return record[1]==2 && record[3]==sender && ld32(cases+24)==regional(0x1d8f5c,0x1d9c6cu);
            case 7:return !sender && hostCategory(record)==8;
            case 8:return !sender && record[1]==1 && ld32(cases+32)==regional(0x1d9064,0x1d9d74u);
            case 9:return record[1]==1 && ld32(cases+36)==regional(0x1d908c,0x1d9d9cu) && discAuthority(sender);
            // 1DE46C sends the two 1BDC98 character checksums for the
            // local row. 1D90A4 uses the signed seat as an array index.
            case 10:return record[1]==12 && record[3]==sender && !record[4] && !record[5] &&
                           ld32(cases+40)==regional(0x1d90a4,0x1d9db4u);
            // Both producers compare the local index with the owner
            // assigned by 232040 (default 0 at 1E6208).
            case 12:return record[1]==1 && sender==ld8(regional(0x4f7148,0x4f8a48u)) && ld32(cases+48)==regional(0x1d921c,0x1d9f2cu);
            case 13: // 1DDCC4 uses the same eight-entry table.
                return record[1]==3 && record[3]==sender && record[4]<8 &&
                       ld32(cases+52)==regional(0x1d8d38,0x1d9a48u);
            default:return false;
        }
    }
    if(record[0]!=ld32(discAddr::dialogChannel()))return false;
    unsigned kind=hostCategory(record);
    if(kind==2)return record[2+((record[3]+5)&~3u)]==sender;
    if(kind!=4 || speaker>=five::limit)return false;
    // Each participant produces the one-byte 230304/230090 completion
    // records. Only the initiator may advance pages or make choices.
    if((useUsSimulation || nativeProbe::extra.enabled) && record[2]==3)return sender<seats && (loop.closingSeats & (1u<<owner));
    if(record[2]==3 || record[2]==4)return sender<seats;
    if(useUsSimulation && loop.closingSeats!=dialogueSeats())return false;
    return speaker==owner;
}
// A BD3F tail is a byte count, not a command count. The original
// 13ACC0 consumer loops back at 13AD3C. Keep events from the same
// simulation step together, including across the 8192-byte ring wrap.
enum class DiscStage { send, validate, dispatch };
// 1D0D6C selects an effect by ingredient name and destination bag.
// 1D0F94 and 1D0FBC enqueue the upgrade and ingredient consumption
// together. Resolve both references locally before 1CEEB8 copies text.
static bool discUpgrade(unsigned sender,unsigned char *record,unsigned left,DiscStage stage){
    if(left<33 || sender>=seats || record[3]!=sender || record[4] || record[5] ||
       ld32(nativeProbe::layout().table+4*record[0])!=discAddr::inventoryHandler() ||
       ld32(discAddr::inventoryCases()+32)!=regional(0x1bff20,0x1c0c30u))return false;
    const auto consume=record+18;
    if(consume[0]!=record[0] || consume[2] || consume[14]!=2 ||
       !discInventoryCell(sender,consume))return false;
    unsigned bag,effect,target,slot;
    std::memcpy(&bag,record+6,4);
    std::memcpy(&effect,record+10,4);
    std::memcpy(&target,record+14,4);
    std::memcpy(&slot,consume+6,4);
    if(bag>=2)return false;
    const unsigned ingredient=discItem(sender,consume[12],slot);
    if(!ingredient)return false;
    const unsigned name=ld32(ld32(ingredient));
    if(name<0x100000 || name>0x1ffffc0)return false;
    unsigned row=0;
    for(;row<123;++row){
        unsigned key=ld32(regional(0x4f42a8,0x4f5ba8u)+12*row);
        if(key<0x100000 || key>0x1ffffc0)return false;
        if(!std::strncmp(reinterpret_cast<const char*>(g_ram+name),
                         reinterpret_cast<const char*>(g_ram+key),64))break;
    }
    if(row==123)return false;
    const unsigned text=ld32(regional(0x4f42ac,0x4f5bacu)+12*row+4*bag);
    if(!text)return false;
    const bool sending=stage==DiscStage::send;
    if(effect!=(sending?text:row))return false;
    const unsigned index=sending?(target-discItem(sender,bag,0))/72:target&63;
    const unsigned item=discItem(sender,bag,index);
    if(!item || item==ingredient || ld8(item+0x21)!=255 || ld8(ld32(item)+0x1c)==8 ||
       (ld32(item+8)&0x1000000))return false;
    const unsigned token=(itemDigest(item)&~63u)|index;
    if(target!=(sending?item:token))return false;
    if(stage!=DiscStage::validate){
        std::memcpy(record+10,sending?&row:&text,4);
        std::memcpy(record+14,sending?&token:&item,4);
    }
    return true;
}
static bool discBatch(unsigned sender,unsigned char *tail,DiscStage stage,unsigned *pending=nullptr,unsigned *failedOffset=nullptr,
                      unsigned owner=five::limit){
    if(owner==five::limit)owner=sender;
    if(tail[0] || tail[1]<2 || tail[1]>nativeProbe::commandBytes)return false;
    if(tail[2]==specializationChannel)return validSpecialization(sender,tail);
    // Validate in consumer order without committing a partial batch.
    unsigned speaker=loop.speaker;
    unsigned exits=loop.departing,announced=loop.announced;
    const bool local=stage==DiscStage::send && sender==localSeat && sender<seats;
    const char* phase=stage==DiscStage::send?"send":stage==DiscStage::validate?"receive":"dispatch";
    for(unsigned offset=0;offset<tail[1];){
        if(failedOffset)*failedOffset=offset;
        unsigned left=tail[1]-offset;
        if(left<2)return false;
        auto record=tail+2+offset;
        unsigned size=record[1]+2;
        if(size>left)return false;
        auto discard=[&](const char* why){
            std::fprintf(stderr,"[room] ignored local action reason=%s P%u tick=%u input=%u channel=%u type=%u\n",
                         why,sender+1,loop.tick,sequence,record[0],record[1]?unsigned(record[2]):256u);
            std::memmove(record,record+size,left-size);
            tail[1]-=size;
            std::memset(tail+2+tail[1],0,size);
        };
        // The exit countdown may emit the same request more than once.
        // Suppress only a local repeat of an already accepted retirement.
        if(local && size==4 && record[0]==3 && record[0]==ld32(nativeProbe::layout().selector)){
            if(record[2]==6 && record[3]==sender && (exits&(1u<<sender))){
                discard("duplicate-exit");continue;
            }
            if(record[2]==4 && record[3]<seats && record[3]!=sender && (announced&(1u<<record[3]))){
                discard("duplicate-retirement");continue;
            }
        }
        const bool equipment=size==10 && record[0]==ld32(discAddr::inventoryChannel()) &&
                             (record[2]==1 || record[2]==2);
        const bool merchant=size==10 && record[0]==ld32(discAddr::merchantChannel()) && !record[2];
        const bool checkpoint=size==10 && record[0]==3 && record[2]==5;
        if(stage==DiscStage::send){
            if(checkpoint){
                unsigned obj;
                std::memcpy(&obj,record+6,4);
                unsigned key=resolveCheckpoint(obj,true);
                if(!key)return false;
                std::memcpy(record+6,&key,4);
            }else if(equipment){
                unsigned token=discEquipment(sender,record,true,"send");
                if(!token){
                    // A single stale local request can be cancelled before any
                    // peer sees it. Never drop part of a batch or a received
                    // command: either would let peers apply different actions.
                    if(!local || tail[1]!=size)return false;
                    discard("invalid-equipment");
                    return true;
                }
                std::memcpy(record+6,&token,4);
            }else if(merchant){
                unsigned stockItem;
                std::memcpy(&stockItem,record+6,4);
                if(record[4] || record[5])return false;
                if(!encodeMerchant(record,stockItem)){
                    if(sender!=localSeat || record[3]!=sender || tail[1]!=size)return false;
                    discard("stale-stock");return true;
                }
            }
        }
        unsigned char single[nativeProbe::tailBytes]={0,static_cast<unsigned char>(size)};
        std::memcpy(single+2,record,size);
        const bool upgrade=size==18 && record[0]<16 && record[0]==ld32(discAddr::inventoryChannel()) && record[2]==8;
        if(upgrade?!discUpgrade(sender,record,left,stage):!validDiscCommand(sender,single,speaker,
                stage==DiscStage::send?"encode":stage==DiscStage::validate?"receive":"dispatch",owner)){
            // Cross can reach the local dialogue producer while another player
            // owns the scene (e.g. when confirming a save). Consume only a
            // well-formed local page/choice input. Keep peer validation strict.
            if(local && record[0]==ld32(discAddr::dialogChannel()) && record[1] &&
               hostCategory(single+2)==4 && (record[2]==1 || record[2]==2 ||
               ((record[2]==3 || record[2]==4) && (speaker>=five::limit || !(loop.closingSeats&(1u<<owner)))))){
                discard("stale-dialogue");continue;
            }
            // An upgrade and consumption of its gem form one transaction.
            // Cancel only a complete, isolated local pair, never just one half.
            if(local && upgrade && !offset && left==33 && record[3]==sender && record[18]==record[0] &&
               record[19]==13 && !record[20] && record[21]==sender && record[32]==2){
                size=33;discard("stale-upgrade");return true;
            }
            std::fprintf(stderr,"[room] rejected action stage=%s local=P%u sender=P%u input=%u tick=%u area=%08x offset=%u bytes=%u speaker=%u departing=%x announced=%x\n",
                         phase,localSeat+1,sender+1,sequence,loop.tick,areaKey,offset,tail[1],speaker,exits,announced);
            std::fprintf(stderr,"[room] unsupported disc command P%u channel %u size %u type %u\n",
                         sender+1,record[0],record[1],single[4]);
            return false;
        }
        if(five::active && saveAccess.nativeOwner && record[0]==3 && size==4 &&
           (record[2]==6 || record[2]==4))return false;
        if(local && record[0]==3 && size==4 && record[3]<seats){
            if(record[2]==6)exits|=1u<<sender;
            if(record[2]==4)announced|=1u<<record[3];
        }
        // 1D90A4 counts messages, not unique players. Validate the
        // entire frame against one outstanding request before dispatch.
        if(pending && record[0]==3){
            if(record[2]==9){
                if(loop.checkReplies || *pending)return false;
                *pending=activeSeats();
            }else if(record[2]==10){
                if(!(loop.checkReplies & *pending & (1u<<sender)))return false;
                *pending&=~(1u<<sender);
            }
        }
        if(record[0]==ld32(discAddr::dialogChannel()) && record[1]){
            if(record[2]==0)speaker=owner;
            if(record[2]==3)speaker=five::limit;
        }
        if(stage==DiscStage::dispatch && checkpoint){
            unsigned key;
            std::memcpy(&key,record+6,4);
            unsigned obj=resolveCheckpoint(key,false);
            if(!obj)return false;
            std::memcpy(record+6,&obj,4);
        }
        if(stage==DiscStage::dispatch && (equipment || merchant)){
            unsigned local=equipment?discEquipment(sender,record,false):resolveMerchant(record);
            if(!local)return false;
            if(merchant)record[4]=record[5]=0;
            std::memcpy(record+6,&local,4);
        }
        offset+=size;
    }
    return true;
}
static bool liveBatch(unsigned sender,unsigned char* tail,DiscStage stage,unsigned* pending=nullptr,unsigned owner=five::limit){
    unsigned offset=0;
    // Before the scheduler swaps P4 back in, slot 3 may carry the local
    // extended actor. Keep that identity separate from the EE row index.
    if(owner==five::limit && stage!=DiscStage::dispatch && nativeProbe::extra.enabled)
        owner=five::logical(sender);
    if(discBatch(sender,tail,stage,pending,&offset,owner))return true;
    unsigned channel=tail[1]>=offset+2?tail[offset+2]:256u;
    problem=channel==ld32(discAddr::inventoryChannel()) || channel==ld32(discAddr::merchantChannel()) ?
            itemProblem:channel==ld32(discAddr::dialogChannel())?"Dialogue sync failed - rejoin from title":
            channel==3 && tail[1]>=offset+4 && (tail[offset+4]==4 || tail[offset+4]==6)?
                (five::active && saveAccess.nativeOwner?"Party member left - rejoin from title":"Party exit failed - rejoin from title"):commandProblem;
    std::fprintf(stderr,"[room] batch failed stage=%u sender=P%u tick=%u bytes=%u channel=%u\n",
                 unsigned(stage),sender+1,loop.tick,tail[1],channel);
    return false;
}
// Exercise the local producer and remote validator without sending test inputs.
static bool testDialogueOverlap(){
    const auto channel=static_cast<unsigned char>(ld32(discAddr::dialogChannel()));
    const unsigned speaker=loop.speaker, closing=loop.closingSeats;
    loop.speaker=(localSeat+1)%seats;
    loop.closingSeats=dialogueSeats();
    unsigned char advance[nativeProbe::tailBytes]={0,3,channel,1,1};
    unsigned char batch[nativeProbe::tailBytes]={0,10,channel,1,1,channel,2,2,255,channel,1,4};
    unsigned char malformed[nativeProbe::tailBytes]={0,4,channel,2,2,42};
    bool ok=!validDiscCommand(localSeat,advance) && validDiscCommand(loop.speaker,advance) &&
            !validDiscCommand(loop.speaker,malformed) &&
            discBatch(localSeat,advance,DiscStage::send) && !advance[1] &&
            discBatch(localSeat,batch,DiscStage::send) && batch[1]==3 && batch[4]==4 &&
            discBatch(localSeat,batch,DiscStage::validate);
    if(nativeProbe::extra.enabled){
        for(unsigned i=4;i<five::capacity;++i){
            trackDialogue(i,0);
            unsigned char page[nativeProbe::tailBytes]={0,3,channel,1,1};
            ok=ok && validDiscCommand(3,page,loop.speaker,nullptr,i) && !validDiscCommand(3,page);
            trackDialogue(3,3);
            ok=ok && (loop.closingSeats&(1u<<i));
        }
    }
    loop.speaker=five::limit;loop.closingSeats=0;
    unsigned char late[nativeProbe::tailBytes]={0,3,channel,1,3};
    ok=ok && !validDiscCommand(localSeat,late) && discBatch(localSeat,late,DiscStage::send) && !late[1];
    loop.speaker=speaker;loop.closingSeats=closing;
    const unsigned departing=loop.departing,announced=loop.announced;
    const auto other=static_cast<unsigned char>((localSeat+1)%seats);
    loop.departing=(1u<<localSeat)|(1u<<other);
    loop.announced=1u<<other;
    unsigned char repeated[nativeProbe::tailBytes]={0,8,3,2,6,(unsigned char)localSeat,3,2,4,other};
    unsigned char wrongSeat[nativeProbe::tailBytes]={0,4,3,2,6,(unsigned char)localSeat};
    ok=ok && !validDiscCommand(other,wrongSeat) &&
       discBatch(localSeat,repeated,DiscStage::send) && !repeated[1];
    loop.departing=departing;loop.announced=announced;
    return ok;
}
static bool collectDiscCommand(){
    auto tail=loop.tails[localSeat];
    std::memset(tail,0,nativeProbe::tailBytes);
    if(!loop.tick || loop.running)return true;
    auto row=loop.table+localSeat*0x44e0;
    unsigned first,last;
    std::memcpy(&first,row+0x44b0,4);std::memcpy(&last,row+0x44ac,4);
    unsigned count=(last-first)&8191;
    if(!count && loop.queuedSpecialization && !loop.specializationSent){
        tail[1]=4;tail[2]=specializationChannel;tail[3]=2;
        tail[4]=localSeat;tail[5]=loop.queuedSpecialization;
        if(!liveBatch(localSeat,tail,DiscStage::send))return false;
        loop.specializationSent=true;
        return true;
    }
    if(!count){
        // Gameplay takes precedence. An extra player's draft remains queued
        // until an entire frame is free, including for a 121-byte message.
        if(nativeProbe::extra.enabled && five::local>=4 && onlineChat.available){
            const unsigned channel=ld32(regional(0x8e8ed8,0x8eb8d8u));
            if(isDiscChat(channel) && onlineChat.packExtra(channel,loop.tails[localSeat]))
                return liveBatch(localSeat,tail,DiscStage::send);
        }
        return true;
    }
    const auto ring=row+0x24ac;
    while(count){
        if(count<2)return false;
        unsigned size=ring[(first+1)&8191]+2;
        if(size>count || size>nativeProbe::commandBytes)return false;
        const bool upgrade=size==18 && ring[first]==ld32(discAddr::inventoryChannel()) && ring[(first+2)&8191]==8;
        if(tail[1]+size+(upgrade?15:0)>nativeProbe::commandBytes)break;
        for(unsigned j=0;j<size;++j)tail[2+tail[1]+j]=ring[(first+j)&8191];
        tail[1]+=size;
        first=(first+size)&8191;
        count-=size;
    }
    if(!liveBatch(localSeat,tail,DiscStage::send))return false;
    std::memcpy(row+0x44b0,&first,4);
    return true;
}
static bool authorityFaultTest(){
    static const bool enabled=os::env("RTA_AUTHORITY_FAULT")=="1" &&
        os::env("ROOM_LOOPBACK_ONLY")=="1" && os::env("RTA_READONLY")=="1";
    return enabled && hostAuthority && localSeat!=0;
}
// Compare delayed peer checks against the matching past tick.
// A page, choice or completion can arrive after the owner changed or
// the last acknowledgement closed the scene. Only P1 adjudicates these
// standalone, well-formed intents. Never split a compound action.
static bool dialogueIntent(const unsigned char* tail){
    return !tail[0] && (tail[1]==3 || tail[1]==4) && tail[3]+2==tail[1] &&
           tail[2]==ld32(discAddr::dialogChannel()) && hostCategory(tail+2)==4;
}
static bool staleDialogue(unsigned owner,const unsigned char* tail){
    return dialogueIntent(tail) &&
           !validDiscCommand(std::min(owner,3u),tail,loop.speaker,nullptr,owner);
}
// Only actor-bound intents can wait. Never split an upgrade/consumption
// pair or delay a retirement, checksum, chat or dialogue acknowledgement.
static bool actorAction(const unsigned char* tail){
    if(tail[0] || !tail[1] || tail[1]>nativeProbe::commandBytes)return false;
    for(unsigned at=0;at<tail[1];){
        const auto r=tail+2+at;
        if(at+3>tail[1] || !r[1] || at+2+r[1]>tail[1])return false;
        if(r[0]!=ld32(discAddr::inventoryChannel()) && r[0]!=ld32(discAddr::merchantChannel()) &&
           r[0]!=specializationChannel && !(r[0]==ld32(discAddr::dialogChannel()) && !r[2]) &&
           !(r[0]==3 && (r[2]<=3 || r[2]==5 || r[2]==13)))return false;
        at+=2+r[1];
    }
    return true;
}
static bool discExchange(unsigned char *pads){
    constexpr unsigned stride=nativeProbe::discStride, base=6316;
    unsigned char wire[five::limit*projection::stride]{};
    unsigned char confirmed[five::limit][12]{};
    const bool native=five::active && nativeProbe::extra.enabled;
    std::memcpy(wire,pads,36);
    // The confirmed host frame carries only the request. Card publication
    // is local, so no machine waits on another player's filesystem.
    if(!localSeat && loop.sendCheckpoint && loop.partyCheckpoints){
        loop.sendCheckpoint=false;
        wire[35]=2;
        std::fprintf(stderr,"[room] host checkpoint requested\n");
    }
    auto local=loop.table+localSeat*0x44e0+base;
    if(loop.tick && !loop.running)
        std::memcpy(wire+36,local+12*(loop.tick&255),12);
    if(loop.tick>=605 && loop.tick<620 && authorityFaultTest())wire[44]^=1;
    auto view=nativeProbe::session.camera;
    loop.futureView[nativeProbe::session.sent&3]=view;
    std::memcpy(wire+40,&view,2);
    std::memcpy(wire+48,loop.tails[localSeat],nativeProbe::tailBytes);
    // The relay envelope carries a 16-bit heading between the tick and
    // checksum. Use its two spare bytes for a capability and a readiness
    // hint from the last confirmed simulation, never a replacement action.
    constexpr unsigned actionVersion=0xc7;
    if(hostAuthority){
        wire[42]=loop.actions.busy;
        wire[43]=actionVersion;
        static const bool inject=os::env("RTA_COMMAND_FAULT")=="1" &&
            os::env("ROOM_LOOPBACK_ONLY")=="1" && os::env("RTA_READONLY")=="1";
        if(inject && !loop.actions.injected && actorAction(wire+48)){
            wire[42]|=1u<<(participant()-1);
            loop.actions.injected=1;
        }
    }
    // The first sample carries no actions. Advertise automatic saving in
    // its otherwise empty readiness mask. Older RTA clients reject byte 35
    // and older CON hosts sent an invitation requiring local consent.
    constexpr unsigned checkpointCapability=0xb6;
    if(nativeProbe::session.sent==1)wire[42]=checkpointCapability;
    // Separate gaps in this client's input production from relay waits.
    // Keep wall-clock measurements strictly outside the simulation.
    static unsigned long long previous=0,lastReport=0;
    auto begin=GetTickCount64();
    auto readiness=[&](unsigned count,unsigned width){
        if(nativeProbe::session.sent==4){ // three-frame input delay
            loop.partyCheckpoints=true;
            for(unsigned i=0;i<count;++i){
                auto sample=wire+i*width;
                if(sample[35]!=1 && sample[42]!=checkpointCapability)loop.partyCheckpoints=false;
                sample[42]=0;
            }
        }
        if(!hostAuthority)return;
        loop.actions.reported=0;
        loop.actions.supported=true;
        for(unsigned i=0;i<count;++i){
            const auto sample=wire+i*width;
            if(!sample[0] && sample[35]==1)continue;
            if(sample[43]!=actionVersion)loop.actions.supported=false;
            else loop.actions.reported|=sample[42];
        }
    };
    if(five::active){
        projection::Extension ext{};
        projection::send(ext);
        std::memcpy(wire+stride,&ext,sizeof(ext));
        wire[8]=0xf0|five::local;
        if(!callLauncher(11,242,0,wire) || !projection::receive(wire))return false;
        readiness(five::capacity,projection::stride);
        if(native)for(unsigned i=0;i<five::capacity;++i){
            const auto p=wire+i*projection::stride;
            const unsigned bit=1u<<i;
            if(p[35]==1 && p[48]==1){
                if(!i || i==five::local || p[0] || p[49])return false;
                // Area entry clears the scheduler tick but not previously
                // parked seats. Repeated neutral frames have no side effects.
                if(!(parkedGuests&bit)){
                    if(!loop.tick)return false;
                    // Never invent a response to a command already in flight.
                    if(!hostAuthority && (loop.speaker==i || (loop.checkReplies&bit)))return false;
                    if(hostAuthority)retiredSpeaker(i);
                    // Drain remaining disc replies without treating the
                    // lost seat as an acknowledgement. Resume saves only
                    // on a fresh launcher check of all surviving replicas.
                    loop.checkReplies&=~bit;
                    loop.recovery.departed(i);
                    parkedGuests|=bit;
                    loop.closingSeats&=~bit;
                    if(!loop.closingSeats)loop.speaker=five::limit;
                    saveAccess.guestLost();
                    roomNotice.store("Player disconnected - checking party");
                    std::fprintf(stderr,"[room] parked guest P%u input=%u tick=%u area=%08x mask=%x saves=pending\n",
                                 i+1,sequence,loop.tick,areaKey,parkedGuests);
                }
                // LOST uses the first command byte as a transport marker.
                // Consume it before projection. Otherwise P5–8 keep it in
                // the displaced P4 row while P1–3 see an empty command.
                p[48]=0;
            }else if(parkedGuests&bit)return false;
        }
        // Projecting pads onto four inputs discards the other clients'
        // confirmation records. Keep those indexed by logical seat.
        if(native)for(unsigned i=0;i<five::capacity;++i)
            std::memcpy(confirmed[i],wire+i*projection::stride+36,12);
        for(auto& extra:nativeProbe::extras)if(extra.enabled){
            unsigned peer=five::omitted(extra.index-4);
            auto source=wire+peer*projection::stride;
            if(source[0] && source[8]!=(0xf0|peer))return false;
            std::memcpy(extra.wire,source,36);
            extra.wire[8]=0xf3;
            std::memcpy(&extra.view,source+40,2);
            std::memcpy(extra.tail,source+48,sizeof extra.tail);
        }
        for(unsigned i=0;i<4;++i){
            auto from=wire+five::logical(i)*projection::stride;
            if(from[0] && from[8]!=(0xf0|five::logical(i)))return false;
            if(from[0])from[8]=0xf0|i;
            std::memmove(wire+i*stride,from,stride);
        }
    }else if(!callLauncher(11,stride,0,wire))return false;
    else readiness(seats,stride);
    auto end=GetTickCount64();
    auto gap=previous?begin-previous:0;
    previous=end;
    if((gap>=80 || end-begin>=80) && end-lastReport>=1000){
        lastReport=end;
        std::fprintf(stderr,"[room] P%u input %u local gap %llu ms exchange %llu ms effects %u\n",
            participant(),sequence,gap,static_cast<unsigned long long>(end-begin),effectCount.load());
    }
    if(wire[35]==2){
        wire[35]=0;
        if(localSeat && loop.partyCheckpoints && loop.tick && !loop.reset && !loop.ending){
            if(os::env("RTA_READONLY")=="1")
                roomNotice.store("Temporary session - progress was not saved");
            else loop.guestOffer=loop.tick;
        }
    }
    std::memset(loop.tails,0,sizeof loop.tails);
    for(unsigned i=0;i<seats;++i){
        const auto record=wire+i*stride+36;
        std::memcpy(&nativeProbe::session.rawView[i],record+4,2);
        std::memcpy(pads+36*i,wire+i*stride,36);
        // Only the bridge can set this marker on a neutral frame. Submit
        // the missing guest's Exit Multiplayer through the usual dispatcher.
        if(!native && pads[36*i+35]==1 && record[12]==1 && i && i!=localSeat &&
           !((loop.departing|retiredGuests)&(1u<<i))){
            const unsigned char exit[]={0,4,3,2,6,static_cast<unsigned char>(i)};
            std::memcpy(loop.tails[i],exit,sizeof exit);
            if(!liveBatch(i,loop.tails[i],DiscStage::validate))return false;
            crashedGuests|=1u<<i;
            if(hostAuthority)retiredSpeaker(i);
            saveAccess.guestLost();
            loop.recovery.departed(i);
            std::fprintf(stderr,"[room] lost guest P%u exit tick %u\n",i+1,loop.tick);
        }
        if(record[13]){
            // A projected P4 may currently contain a different hero. Keep
            // the canonical bytes until startDiscFrame restores the owner.
            if(!(hostAuthority && (dialogueIntent(record+12) ||
                 (loop.actions.supported && actorAction(record+12)))) &&
               !liveBatch(i,record+12,DiscStage::validate))return false;
            std::memcpy(loop.tails[i],record+12,nativeProbe::tailBytes);
        }
    }
    const unsigned self=native?five::local:localSeat;
    // A guest compares its own simulation against P1. Only P1 can
    // adjudicate other guests. Never retire a seat locally: every peer
    // must first consume the relay's identical prefix through LOST.
    auto isolate=[&](unsigned peer,unsigned tick){
        if(!hostAuthority || self || !peer)return false;
        unsigned bit=1u<<peer;
        if(!(loop.recovery.isolating&bit)){
            saveAccess.setRecovering(true);
            if(!callLauncher(23,peer))return false;
            loop.recovery.isolating|=bit;
            loop.recovery.unconfirmed|=bit;
            std::fprintf(stderr,"[room] isolating P%u checksum tick=%u input=%u area=%08x\n",
                         peer+1,tick,sequence,areaKey);
        }
        return true;
    };
    for(unsigned i=0;i<(native?five::capacity:seats);++i){
        const auto record=native?confirmed[i]:wire+i*stride+36;
        unsigned tick;
        std::memcpy(&tick,record,4);
        if(!tick || i==self || !loop.tick)continue;
        if(hostAuthority && (loop.recovery.isolating&(1u<<i)))continue;
        // Keep the all-peer comparison diagnostics. A guest disagreement
        // with another guest cannot invalidate the host's decision.
        const bool diagnostic=hostAuthority && self && i;
        // A retiring peer stops consuming the other rows. Continue
        // comparing the players who are still simulating together.
        if(loop.departing & ((1u<<i)|(1u<<self)))continue;
        if(hostAuthority && !diagnostic && tick<=loop.recovery.last[i])continue;
        auto deferMissing=[&](){
            if(!hostAuthority || diagnostic || tick>loop.tick)return false;
            saveAccess.setRecovering(true);
            return loop.recovery.missing(i,loop.tick);
        };
        if(tick>loop.tick || loop.tick-tick>=256){
            if(diagnostic || deferMissing() || isolate(i,tick))continue;
            problem="Out of sync - rejoin before saving";
            std::fprintf(stderr,"[room] checksum outside history P%u tick %u current %u area %08x\n",i+1,tick,loop.tick,areaKey);
            return false;
        }
        auto entry=local+12*(tick&255);
        // Only feed locally indexed data to the verified comparison.
        // Keep remote bytes out of live player rows and the command queue.
        constexpr unsigned scratch=0x1ffdf00;
        nativeProbe::Preserve<32> temp(scratch);
        std::memcpy(g_ram+scratch,entry,12);
        std::memcpy(g_ram+scratch+12,record,12);
        // The game skips unmatched ring slots. A relayed record must
        // actually match the local epoch before it can count as verified.
        if(ld32(scratch)!=tick){
            if(diagnostic || deferMissing() || isolate(i,tick))continue;
            problem="Out of sync - rejoin before saving";
            std::fprintf(stderr,"[room] disc checksum stale P%u tick %u recorded %u area %08x\n",i+1,tick,ld32(scratch),areaKey);
            return false;
        }
        auto compare=[&](){
            Cpu c{};
            const unsigned remote=scratch+12-12*(tick&255);
            set32(c.r[16],scratch);set32(c.r[17],scratch+24);set32(c.r[19],0);
            set32(c.r[20],remote-base);set32(c.r[22],remote);
            st8(scratch+31,0);
            return interpretRoomChecksum(c);
        };
        if(!loop.comparisons && os::env("RTA_FRAME_TEST")=="1"){
            // Exercise the original mismatch path on a private copy only.
            unsigned received=ld32(scratch+20);
            st32(scratch+20,ld32(scratch+8)^1u);
            if(!compare() || ld8(scratch+31)!=1)return false;
            st32(scratch+20,received);
            std::fprintf(stderr,"[room] disc mismatch flag verified\n");
        }
        // The only guest in a pair cannot receive its own damaged report.
        // Corrupt its private copy of P1's report too, never P1's game.
        if(!i && tick>=605 && tick<620 && authorityFaultTest())st32(scratch+20,ld32(scratch+8)^1u);
        if(!compare())return false;
        if(diagnostic && ld8(scratch+31))continue;
        if(hostAuthority && !diagnostic){
            bool match=!ld8(scratch+31);
            bool within=loop.recovery.observe(i,tick,match);
            if(!match && within){
                saveAccess.setRecovering(true);
                std::fprintf(stderr,"[room] awaiting host convergence P%u tick=%u local=%08x peer=%08x\n",
                             i+1,tick,ld32(scratch+8),ld32(scratch+20));
                continue;
            }
        }
        if(ld8(scratch+31)){
            if(isolate(i,tick))continue;
            problem="Out of sync - rejoin before saving";
            std::fprintf(stderr,"[room] disc checksum mismatch P%u tick %u local %08x remote %08x area %08x seat %u input %u\n",
                         i+1,tick,ld32(scratch+8),ld32(scratch+20),areaKey,self+1,sequence);
            return false;
        }
        if(++loop.comparisons%(native?300*(five::capacity-1):300)==0)
            std::fprintf(stderr,"[room] disc checks verified %u tick %u\n",loop.comparisons,tick);
    }
    return true;
}

// 217678 opens mode 3 on the owning machine only. 218A48 invokes
// the card UI outside 139E88. Give that call the same online roster so
// 2190D4/219310 enqueue the disc's own exit through 1DE0DC.
// Card I/O can yield to the EE dispatcher before 21C520. Keep the
// roster until the actual return PC, across any number of host calls.
static void enterDiscUI(){
    using namespace nativeProbe;
    std::memcpy(loop.rows,g_ram+layout().records,sizeof loop.rows);
    std::memcpy(loop.saved,g_ram+discAddr::session(),sizeof loop.saved);
    std::memcpy(g_ram+layout().records,loop.table,sizeof loop.table);
    st32(layout().count,seats);
    st32(discAddr::tick(),loop.tick);
    st8(layout().online,1);
}
static void leaveDiscUI(){
    using namespace nativeProbe;
    std::memcpy(loop.table,g_ram+layout().records,sizeof loop.table);
    std::memcpy(g_ram+layout().records,loop.rows,sizeof loop.rows);
    std::memcpy(g_ram+discAddr::session(),loop.saved,sizeof loop.saved);
}
// 323284 invokes the second 19E798 pass (mask 1) after prediction.
// It owns UI producers including 1C56A8. Keep 13E1F0 and 1DE0DC
// on the same seat until the actual return, even across EE yields.
void beginDiscCallbacks(){
    if(!loopExperiment() || !loop.tick || loop.running || loop.callbacks || discBrowserActive)return;
    enterDiscUI();
    // The second pass reads both pad banks after prediction has advanced
    // the camera. Give navigation the same confirmed press as the opener.
    if(five::active && five::local>=4 && nativeProbe::localExtra().localView){
        for(auto base:{discAddr::pads(),discAddr::padMirror()})
            std::memcpy(g_ram+base+3*88+8,loop.menuButtons,sizeof loop.menuButtons);
    }
    loop.callbacks=true;
}
void endDiscCallbacks(){
    if(!loop.callbacks)return;
    loop.callbacks=false;
    leaveDiscUI();
}
void beginDiscBrowser(){
    if(!loopExperiment() || !loop.tick || loop.running || discBrowserActive ||
       ld32(discAddr::browser())!=3 || ld8(regional(0x4f923c,0x4fab3cu))!=localSeat)return;
    if(!loop.callbacks)enterDiscUI();
    discBrowserActive=true;
    if(saveAccess.nativeOwner){
        const auto& hero=lobbyState.character;
        const unsigned row=discAddr::party()+localSeat*0x4c30;
        auto& x=nativeProbe::localExtra();
        const bool mapped=five::local<4 || (x.enabled && x.localView && !x.stepping &&
             x.actor && x.index==five::local && ld32(row+0x43d8)==x.actor);
        saveAccess.nativeBound=five::active && five::local<five::capacity && !(parkedGuests&(1u<<five::local)) &&
             mapped && !loadingArea && !loop.reset &&
             !loop.ending && !(nativeEvents.load()&512u) && state==playing &&
             saveAccess.nativeOwner==five::local+1 && localSeat==std::min(five::local,3u) &&
             hero.size()==0x4c30 && !std::memcmp(g_ram+row,hero.data(),32) &&
             !std::memcmp(g_ram+row+80,hero.data()+80,8);
    }
}
// The online writer copies the local seat out of the last four-player
// checkpoint into the private card. Extras have no entry in that snapshot.
// Use the disc's own item/pointer serializer with the actual local hero and
// replace only the private copy, before compression. Never edit the checkpoint.
void serializeExtraOwner(unsigned dest){
    using namespace nativeProbe;
    if(!saveAccess.network || saveAccess.nativeOwner<5)return;
    auto& x=localExtra();
    const unsigned row=layout().record+3*0x4c30;
    const unsigned packed=regional(0x879ec0,0x87c8c0u)+3*0x4c30;
    const auto& hero=lobbyState.character;
    bool valid=dest==regional(0x895580,0x897f80u)+0x32e && !saveAccess.temporary() &&
        five::active && x.enabled && x.index==five::local && saveAccess.nativeOwner==x.index+1 &&
        x.localView && !x.stepping && !x.thread && x.actor && ld32(row+0x43d8)==x.actor &&
        hero.size()==0x4c30 && !(nativeEvents.load()&512u) && !loadingArea && state==playing;
    if(valid){
        constexpr unsigned top=0x1fff000;
        Preserve<0x8000> scratch(top-0x8000);
        Preserve<0x4c30> output(packed),resident(row);
        Cpu c{};c.budget=4000000;
        set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],3);
        call(c,regional(0x216c80,0x2178b0u),0);
        valid=c.pc==0x100000 && !std::memcmp(g_ram+packed,hero.data(),32) &&
              !std::memcmp(g_ram+packed+80,hero.data()+80,8);
        if(valid)valid=x.checkpoint.write(dest);
        if(valid)std::memcpy(g_ram+dest,g_ram+packed,0x4c30);
    }
    if(!valid)saveAccess.permitted=false;
    std::fprintf(stderr,"[room] native save snapshot P%u dest=%x view=%u valid=%u\n",
                 saveAccess.nativeOwner,dest,unsigned(x.localView),unsigned(valid));
}
void endDiscBrowser(){
    if(!discBrowserActive)return;
    discBrowserActive=false;
    if(!loop.callbacks)leaveDiscUI();
}
bool inDiscLoop(){return loop.running;}
static void fifthLocalView(bool show);
bool skipDiscPrediction(){
    if(!loop.running)return false;
    if(!loop.pending)return true;
    // US 13B204 / EU 13B214 runs after the confirmed simulation but
    // before presentDiscFrame. The camera follows the clone made here.
    // Select the local hero before the native clone reads slot 3, and
    // retain that view until finishDiscFrame restores the world order.
    if(five::active && five::local>=4)fifthLocalView(true);
    return false;
}
void collectDiscFrame(){
    loop.collecting=loopExperiment() && !loop.running && !ld8(nativeProbe::layout().online);
    if(!loop.collecting)return;
    // The inverse also happens after a slow display frame. Two EE steps
    // may run before vblank. Fetch the next sample before 174A10 reads it.
    if(loop.tick && !loop.latched)latch_pads_now();
    loop.mask=0;
    std::memcpy(loop.oldPads,g_ram+discAddr::pads(),sizeof loop.oldPads);
}
void observeDiscPad(Cpu &cpu){
    // The paired test leaves both sticks centred after dialogue.
    if(loop.running && loop.tick==1860 && cpu.r[31].w[0]==regional(0x132b64,0x132b74u) &&
       areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_VIEW")=="1"){
        unsigned src=cpu.r[5].w[0];
        // Check the original dead zone, including its float rounding.
        constexpr unsigned dst=0x1ffdf00;
        nativeProbe::Preserve<8> temp(dst);
        bool neutral=true;
        for(unsigned k:{2u,4u}){
            Cpu stick{};stick.budget=256;
            st32(dst,~0u);st32(dst+4,~0u);
            set32(stick.r[4],ld8(src+k));set32(stick.r[5],ld8(src+k+1));
            set32(stick.r[6],dst);set32(stick.r[7],dst+4);set32(stick.r[31],0x100000);
            call(stick,regional(0x174ce0,0x174fc4u),0);
            neutral &= stick.pc==0x100000 && !ld32(dst) && !ld32(dst+4);
        }
        std::fprintf(stderr,"[room] predicted sticks neutral=%u %02x %02x %02x %02x view %04x\n",
                     neutral,ld8(src+2),ld8(src+3),ld8(src+4),ld8(src+5),loop.view[localSeat]);
    }
    if(loop.running && cpu.r[31].w[0]==regional(0x13ac8c,0x13ac9cu)){
        static const bool checkControls=os::env("RTA_FRAME_TEST")=="1";
        if(checkControls && areaKey==0xe48d64ec && loop.tick<=1200){
            unsigned p=cpu.r[5].w[0];
            for(unsigned k=0;k<10;++k)loop.controlHash=(loop.controlHash^ld8(p+k))*16777619u;
            if(loop.tick==1200 && loop.consumed+1==seats)
                std::fprintf(stderr,"[room] confirmed controls %08x\n",loop.controlHash);
        }
        ++loop.consumed;
        const unsigned offset=cpu.r[4].w[0]-discAddr::pads();
        if(offset<352 && offset%88==0)loop.seen|=1u<<(offset/88);
        return;
    }
    if(!loop.collecting || cpu.r[31].w[0]!=regional(0x174bc8,0x174eacu))return;
    unsigned offset=cpu.r[4].w[0]-discAddr::pads(), src=cpu.r[5].w[0];
    if(offset>=352 || offset%88 || src<0x100000 || src>0x2000000-8)return;
    const unsigned index=offset/88;
    auto input=loop.input[index];
    if(index<seats && loop.latched && naming<0){
        // SIO2 may still expose the previous report. Reuse 17421C's
        // packet writer on the sample confirmed for this exact tick.
        std::memcpy(input,loop.held[index],8);
        if(!nativeProbe::packPad(input))nativeProbe::swapPadOrder(input);
    }else std::memcpy(input,g_ram+src,8);
    loop.mask|=1u<<(offset/88);
}
// Both save paths call 1DE0DC(player,0,0). The owner's validated
// command survives the private browser checkpoint. Run the disc reader
// against the restored character, including its real 13E540 timers.
static bool applyDiscSaveExit(unsigned player,const unsigned char *record){
    using namespace nativeProbe;
    if(player>=seats || player>=4 || ld32(layout().selector)!=3 ||
       ld32(layout().table+12)!=layout().handler || ld32(layout().cases+8)!=regional(0x1d8d50,0x1d9a60u))return false;
    const unsigned char expected[]={3,4,2,static_cast<unsigned char>(player),0,0};
    if(std::memcmp(expected,record,sizeof expected))return false;
    const unsigned base=layout().record+player*0x4c30;
    unsigned actor=ld32(base+0x43d8);
    if(actor<0x100000 || actor>0x01fffff0 || (actor&3))return false;
    constexpr unsigned stack=0x1fff000, ring=stack+64;
    Preserve<1152> scratch(stack-1024);
    Preserve<1> online(layout().online);
    st8(layout().online,1);
    std::memcpy(g_ram+ring,expected,sizeof expected);
    Cpu c{};c.budget=10000;
    set32(c.r[29],stack);set32(c.r[31],0x100000);
    set32(c.r[17],0);set32(c.r[18],ring-0x24a0);
    set32(c.r[19],sizeof expected);set32(c.r[20],stack+16);set32(c.r[21],layout().table);
    const unsigned timer=regional(0x5d0bc8,0x5d35c8u)+12*player;
    return interpretRoomSlice(c,regional(0x13acc0,0x13acd0u),regional(0x13ad44,0x13ad54u),0x2d17eb26,layout().handler) &&
           !c.r[19].w[0] && !(ld32(actor+12)&0x00800000u) && ld8(base+0x4bc8)==10 &&
           ld32(timer+4)==240 && !ld32(timer+8);
}

// P4 through P8 send native seat 3 references. Keep each extended
// owner's commands outside the resident ring and resolve item tokens only
// while that owner's actual bag is visible to the disc.
static bool dispatchExtraInventory(nativeProbe::ExtraActor& x,bool validateOnly){
    using namespace nativeProbe;
    if(!x.enabled || !x.tail[1])return true;
    unsigned char commands[tailBytes]{};
    if(x.tail[0] || x.tail[1]>commandBytes)return false;
    const unsigned inv=ld32(discAddr::inventoryChannel());
    const unsigned merchant=ld32(discAddr::merchantChannel());
    for(unsigned offset=0;offset<x.tail[1];){
        unsigned left=x.tail[1]-offset;
        if(left<2)return false;
        auto record=x.tail+2+offset;
        unsigned bytes=record[1]+2;
        if(bytes>left)return false;
        // Dispatch hero commands and resolved checkpoint activations here.
        // Never pass an extended departure to the resident P4 slot.
        if(saveAccess.nativeOwner && record[0]==3 && bytes==4 && (record[2]==6 || record[2]==4))return false;
        if(record[0]==inv || record[0]==merchant || record[0]==specializationChannel ||
           record[0]==ld32(discAddr::dialogChannel()) || isDiscChat(record[0]) ||
           (record[0]==3 && record[1] && (record[2]<=3 || record[2]==5 || record[2]==13))){
            if(record[0]==specializationChannel && bytes!=x.tail[1])return false;
            std::memcpy(commands+2+commands[1],record,bytes);
            commands[1]+=bytes;
        }
        offset+=bytes;
    }
    if(!validateOnly)x.tail[1]=0;
    if(!commands[1])return true;
    // Chat needs no hero, motion bank or inventory, including while dead.
    // Keep validation side-effect free. Display once, after host approval,
    // using the stream owner and never the shared seat in the payload.
    if(commands[1]==commands[3]+2 && isDiscChat(commands[2])){
        if(!liveBatch(3,commands,validateOnly?DiscStage::validate:DiscStage::dispatch,nullptr,x.index))
            return false;
        if(!validateOnly){
            onlineChat.receive(x.index,commands+7,commands[4]);
            if(std::getenv("RTA_FIVE_REPLAY") && std::getenv("RTA_DISC_CHAT") &&
               commands[4]==OnlineChat::limit && std::all_of(commands+7,commands+7+commands[4],
                   [&](unsigned ch){return ch=='A'+x.index;}))
                std::fprintf(stderr,"[room] extra chat delivered 121 P%u\n",x.index+1);
        }
        return true;
    }
    if(!x.actor || seats!=4 || !profile() || x.stepping || x.localView){
        std::fprintf(stderr,"[room] extra action unavailable P%u actor=%x stepping=%d view=%d channel=%u type=%u\n",
                     x.index+1,x.actor,int(x.stepping),int(x.localView),commands[2],commands[4]);
        return false;
    }
    const unsigned row=layout().record+3*0x4c30;
    Preserve<0x4c30> resident(row);
    five::BorrowMotion motion(g_ram,x.index);
    std::memcpy(g_ram+row,x.hero,sizeof x.hero);
    if(ld32(row+0x43d8)!=x.actor || ld32(x.actor+968)!=3 ||
       !liveBatch(3,commands,DiscStage::validate,nullptr,x.index))return false;
    if(validateOnly)return true;
    if(!liveBatch(3,commands,DiscStage::dispatch,nullptr,x.index))return false;
    if(commands[2]==specializationChannel){
        commitSpecialization(row,commands[5]);
        if(five::local==x.index){
            loop.queuedSpecialization=0;
            loop.specializationSent=false;
        }
    }else{
        constexpr unsigned top=0x1fff000, payload=top+32;
        Preserve<0x8100> scratch(top-0x8000);
        Preserve<4> seed(discAddr::seed());
        Preserve<1> online(layout().online);
        Preserve<1> local(layout().records+3*0x44e0+0x44d4);
        Preserve<12> timer(regional(0x5d0bc8,0x5d35c8u)+12*3);
        st8(layout().online,1);
        st8(layout().records+3*0x44e0+0x44d4,0);
        for(unsigned offset=0;offset<commands[1];){
            auto record=commands+2+offset;
            offset+=record[1]+2;
            // Type 4 opens a local UI pane, which would steal the resident
            // seat's menu. The owner already performs that action locally.
            if(record[0]==inv && record[2]==4)continue;
            if(isDiscChat(record[0])){
                onlineChat.receive(x.index,record+5,record[2]);
                continue;
            }
            if(record[0]==ld32(discAddr::dialogChannel())){
                trackDialogue(x.index,record[2]);
                // The disc counts four participants. Extra acknowledgements
                // belong to the logical roster only, never repeat the disc's
                // close or page-finished handler through physical P4.
                if(record[2]==3 || record[2]==4){
                    std::fprintf(stderr,"[room] dialogue ack P%u type=%u tick=%u remaining=%x\n",
                                 x.index+1,record[2],loop.tick,loop.closingSeats);
                    continue;
                }
            }
            auto handler=ld32(layout().table+4*record[0]);
            if(handler!=discAddr::inventoryHandler() && handler!=layout().handler &&
               handler!=regional(0x1c5d28,0x1c6a20u) && handler!=regional(0x22ee2c,0x230104u))return false;
            auto worn=[&](){
                unsigned count=0;
                for(unsigned i=0;i<17;++i)count+=ld32(row+0x43f0+i*4)!=0;
                return count;
            };
            auto before=worn();
            std::memset(g_ram+payload,0,commandBytes);
            std::memcpy(g_ram+payload,record+2,record[1]);
            Cpu c{};c.budget=4000000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],payload);set32(c.r[5],record[1]);
            if(record[0]==3 && record[2]==3){
                x.gatePending=true;
                continue;
            }
            call(c,handler,0);
            if(c.pc!=0x100000 || ld32(row+0x43d8)!=x.actor || ld32(x.actor+968)!=3){
                std::fprintf(stderr,"[room] extra action failed P%u pc=%x channel=%u type=%u\n",x.index+1,c.pc,record[0],record[2]);
                return false;
            }
            if(record[0]==inv && record[2]==7)
                std::fprintf(stderr,"[room] five native skill P%u remaining %u rank %u\n",x.index+1,ld32(row+0xe8),ld8(row+0xef));
            std::fprintf(stderr,"[room] five native inventory P%u type=%u tick=%u worn=%u -> %u channel=%u\n",
                         x.index+1,record[2],loop.tick,before,worn(),record[0]);
        }
    }
    std::memcpy(x.hero,g_ram+row,sizeof x.hero);
    return true;
}

static bool extraInventory(bool validateOnly=false,unsigned stale=0){
    for(auto& x:nativeProbe::extras){
        if(validateOnly && x.enabled && (stale&(1u<<x.index)))continue;
        if(!dispatchExtraInventory(x,validateOnly)){
            std::fprintf(stderr,"[room] native inventory rejected P%u tick=%u\n",x.index+1,loop.tick);
            return false;
        }
    }
    return true;
}

bool mapOwner(unsigned slot){
    return phase()!=playing || slot==localSeat;
}
unsigned mapInput(unsigned original,unsigned index){
    if(phase()!=playing || !five::active || five::local<4 || !loop.running)return original;
    return nativeProbe::localExtra().enabled?loop.menuButtons[index]:0;
}

// The camera can poll outside the clone's lifetime, when the fourth pad
// belongs to P4. Only the local rotation and zoom loads use this sample.
unsigned localCameraAxis(unsigned original,unsigned axis){
    if(!five::active || five::local<4 || !loop.cameraStickValid || loadingArea ||
       loop.ending || loop.reset || ld32(discAddr::pads()+4*88))return original;
    const auto& owner=nativeProbe::localExtra();
    return owner.enabled && owner.actor ? loop.cameraStick[axis] : original;
}

// The world always runs in seat order. The fourth hero, controller and
// camera word (including the interaction mode bit) must move together.
static void exchangeViewControls(nativeProbe::ExtraActor& x){
    std::swap_ranges(std::begin(x.controller),std::end(x.controller),g_ram+discAddr::pads()+3*88);
    const auto camera=regional(0x5d0bc6,0x5d35c6u);
    const auto view=ld16(camera);
    st16(camera,x.actorView);
    x.actorView=view;
    // 1B2640 (PAL 1B3388) caches the prompt during simulation, then
    // reads it in the HUD pass. Each actor needs its own fourth-slot
    // fade, style and 256-character buffer between those calls.
    auto exchangeWord=[](unsigned address,unsigned& saved){
        unsigned value=ld32(address);
        st32(address,saved);
        saved=value;
    };
    exchangeWord(discAddr::party()-48+3*4,x.promptFade);
    exchangeWord(discAddr::party()-32+3*4,x.promptStyle);
    std::swap_ranges(std::begin(x.promptText),std::end(x.promptText),
                     g_ram+regional(0x864f50,0x867950u)+3*512);
}
static void fifthLocalView(bool show){
    auto& x=nativeProbe::localExtra();
    if(!x.enabled || five::local<4 || !x.actor || x.localView==show || x.thread)return;
    five::parkedMotion[x.index-4].exchange(g_ram);
    const unsigned row=discAddr::party()+3*0x4c30;
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    exchangeViewControls(x);
    auto& visible=five::scheduledActors[x.index-4];
    visible=x.actor;
    if(show)std::memcpy(&visible,x.hero+0x43d8,4);
    five::scheduledActor=five::scheduledActors[0];
    x.localView=show;
}
// The simulation polls Select on the pad mirror and Start on the live pad.
// Both checks happen outside the extra actor's scheduled turn. Mount only
// for that fourth-row check, leaving the rest of the simulation on P4.
void beginDiscMenuPoll(bool inventory){
    if(!loop.running || loop.presenting || !five::active || five::local<4 || loop.menuPad)return;
    auto& x=nativeProbe::localExtra();
    if(!x.enabled || !x.actor || x.stepping || x.localView)return;
    const unsigned pad=(inventory?discAddr::padMirror():discAddr::pads())+3*88;
    if(!((loop.menuButtons[1]|ld32(pad+12)) & (inventory?0x100u:0x800u)))return;
    fifthLocalView(true);
    if(!x.localView)return;
    loop.menuPad=pad;
    std::memcpy(loop.savedMenuButtons,g_ram+pad+8,sizeof loop.savedMenuButtons);
    std::memcpy(g_ram+pad+8,loop.menuButtons,sizeof loop.menuButtons);
}
void endDiscMenuPoll(){
    if(!loop.menuPad)return;
    std::memcpy(g_ram+loop.menuPad+8,loop.savedMenuButtons,sizeof loop.savedMenuButtons);
    loop.menuPad=0;
    fifthLocalView(false);
}

#include "rta_authority_heroes.inc"
#include "rta_authority_world.inc"
#include "rta_authority_lifecycle.inc"
#include "rta_authority_drops.inc"
#include "rta_authority_decisions_world.inc"
#include "rta_authority_combat.inc"
#include "rta_authority_recovery.inc"
#include "rta_authority.inc"
#include "rta_authority_quests.inc"
#include "rta_authority_scripts.inc"
#include "rta_authority_transactions.inc"

static bool commitHostStep(){
    if(!transaction::commit())return false;
    authorityHeroes::presentParty();
    loop.actions.busy=0;
    for(unsigned i=0;i<authorityHeroes::roster();++i)
        if(!authorityHeroes::actor(i))loop.actions.busy|=1u<<i;
    if(!localSeat)return true;
    using namespace authorityRecovery;
    unsigned flags=0;
    if(combatDecision::needsRefresh() || worldDecision::needsRefresh() ||
       transaction::needsRefresh())flags|=world|heroes;
    if(scriptDecision::needsRefresh() || questDecision::needsRefresh())flags|=checks;
    if(flags){
        corrected(flags);
        loop.recovery.pending|=authorityHeroes::pendingMask;
        saveAccess.setRecovering(true);
    }
    if(scriptDecision::pending() || questDecision::pending())saveAccess.setRecovering(true);
    return true;
}

// PAL 1ED030 can initialize deathTask during local setup, before the
// negotiated simulation clock starts. Later resets already use that
// clock via rta_simulation.py. Convert only untouched four-second timers
// once, never a running countdown on subsequent area transitions.
static void startSimulationClock(){
    if(!useUsSimulation || champions::room::usTiming)return;
    if(nativeProbe::profile()==&nativeProbe::eu){
        unsigned converted=0;
        auto normalize=[&](unsigned p){
            if(ld16(p)==200){st16(p,240);++converted;}
        };
        normalize(0x4f8a94); // party defeat
        for(unsigned i=0;i<4;++i)normalize(0x4f9da8+2*i); // individual revival
        if(converted)std::fprintf(stderr,"[room] normalized %u PAL death timers at simulation start\n",converted);
    }
    champions::room::usTiming=true;
}
// A dialogue open can follow a player action in the same BD3F batch.
// Inspect record boundaries only, never payload bytes that happen to match
// the channel. The normal validators still own the payload and seat checks.
static bool dialogueOpen(const unsigned char* tail){
    const unsigned channel=ld32(discAddr::dialogChannel());
    for(unsigned pos=0;pos<tail[1];){
        const unsigned remaining=tail[1]-pos;
        if(remaining<2)return false;
        const auto p=tail+2+pos;
        const unsigned length=2+p[1];
        if(length>remaining)return false;
        if(length>=3 && p[0]==channel && !p[2])return true;
        pos+=length;
    }
    return false;
}
// Checks run outside loop.running, after restoring P4. A gate task can
// yield with a different owner mounted in this row for several frames.
static bool actionReady(unsigned seat){
    if(seat>=3)for(const auto& x:nativeProbe::extras)
        if(x.enabled && (x.stepping || x.gateBorrowed || x.localView))return false;
    auto actor=authorityHeroes::read(authorityHeroes::hero(seat)+0x43d8);
    return fifth::melee::valid(actor) && ld32(actor+968)==std::min(seat,3u) &&
           (seat<4 || actor==nativeProbe::extras[seat-4].actor);
}
// Sell/drop/consume use a mutable bag index rather than an item token.
// Pin that slot's contents before waiting. A changed cell cancels the
// entire operation, including both halves of an upgrade.
static unsigned actionBinding(unsigned seat,const unsigned char* tail){
    unsigned digest=2166136261u;
    for(unsigned pos=0;pos<tail[1];){
        const auto p=tail+2+pos;
        pos+=2+p[1]; // actorAction already checked the record boundaries
        if(p[1]!=13 || (p[0]!=ld32(discAddr::inventoryChannel()) &&
           p[0]!=ld32(discAddr::merchantChannel())))continue;
        const unsigned slot=authorityHeroes::read(p+6);
        if(slot>=64 || p[12]>=3)return 0;
        auto bag=authorityHeroes::hero(seat)+0x130+0x1208*p[12];
        if(slot>=authorityHeroes::read(bag+0x1200))return 0;
        digest=authorityHeroes::mix(digest,bag+72*slot,72);
    }
    return digest;
}
// Commit only the actions the host validated against the canonical roster.
// A relay input is an intent. Require the identical ordered batch from P1
// before resolving item tokens, consuming a gem or advancing dialogue.
static bool approveDiscActions(){
    using namespace nativeProbe;
    const unsigned count=authorityHeroes::roster();
    if(count<2 || count>five::limit)return false;
    unsigned char batch[20+five::limit*tailBytes]{};
    unsigned length=20,mask=0,pending=loop.checkReplies,deny=0;
    unsigned opener=loop.speaker,stale=0,hold=0,cancel=0,queued=0;
    auto& actions=loop.actions;
    for(unsigned i=0;i<count;++i){
        auto tail=i<4?loop.tails[i]:extras[i-4].tail;
        if(tail[1]>commandBytes)return false;
        const unsigned bit=1u<<i;
        auto& queue=actions.pending[i];
        const bool gone=(parkedGuests|retiredGuests|crashedGuests|loop.departing)&bit;
        if(gone)queue.clear();
        // Do not stall the simulation or delay control records. Each seat
        // has an independent bounded FIFO of original wire bytes only.
        if((!tail[1] || actorAction(tail)) && (!queue.empty() || (actions.supported && tail[1]))){
            if(tail[1]){
                if(queue.size()<16){
                    auto& next=queue.emplace_back();
                    next.tick=loop.tick;
                    next.binding=localSeat?0:actionBinding(i,tail);
                    std::memcpy(next.bytes,tail,tailBytes);
                }else if(participant()==i+1){
                    roomNotice.store("Action queue full - try again");
                    if(tail[2]==specializationChannel)loop.queuedSpecialization=loop.specializationSent=0;
                }
            }
            auto& first=queue.front();
            queued|=bit;
            std::memcpy(tail,first.bytes,tailBytes);
            if(!localSeat){
                // A final in-flight action can trail the owner's exit.
                // Acknowledge its bytes but never reopen a retired row.
                if(gone || loop.tick-first.tick>=30)cancel|=bit;
                else if((actions.reported&bit) || !actionReady(i))hold|=bit;
                else if(!first.binding || first.binding!=actionBinding(i,tail))cancel|=bit;
            }
        }
        if(tail[1]){
            mask|=1u<<i;
            if(!localSeat && (queued&bit)){
                if(!((hold|cancel)&bit)){
                    // Revalidate against the current actor and bag before any
                    // EE handler runs. A stale retry cannot partially apply.
                    const auto prior=problem;
                    if(!(i<4?liveBatch(i,tail,DiscStage::validate,&pending,i):
                         dispatchExtraInventory(extras[i-4],true))){
                        if(queue.front().tick==loop.tick)return false;
                        problem=prior;
                        cancel|=bit;
                    }
                }
            }else if(!localSeat && staleDialogue(i,tail)){
                stale|=1u<<i;
                std::fprintf(stderr,"[room] host denied late dialogue P%u tick=%u type=%u speaker=%u closing=%x\n",
                             i+1,loop.tick,tail[4],loop.speaker,loop.closingSeats);
            }else if(!localSeat && i<4 && !liveBatch(i,tail,DiscStage::validate,&pending,i))return false;
            // Two simultaneous NPC interactions must not take turns owning
            // the same scene. P1 grants the first seat's whole interaction.
            // Never discard just one part of a compound transaction.
            if(!localSeat && !((hold|cancel)&bit) && dialogueOpen(tail)){
                if(opener==five::limit)opener=i;
                else if(opener!=i)deny|=1u<<i;
            }
        }
        std::memcpy(batch+length,tail,2+tail[1]);
        length+=2+tail[1];
    }
    if(!mask)return true;
    if(!localSeat && !extraInventory(true,stale|queued))return false;
    deny|=stale|(hold<<8)|(cancel<<16);
    if(!++authoritySerial)return false;
    const unsigned header[]={0x31434143,authoritySerial,loop.tick,count};
    std::memcpy(batch,header,sizeof header);
    std::memcpy(batch+16,&deny,4);
    static unsigned char reply[authorityLimit+4];
    if(!localSeat)std::memcpy(reply,batch,length);
    else reply[0]=0;
    if(!callLauncher(22,localSeat?1:length,areaKey,reply))return false;
    unsigned received;
    std::memcpy(&received,reply+authorityLimit,4);
    if(received!=length || std::memcmp(batch,reply,16) ||
       std::memcmp(batch+20,reply+20,length-20))return false;
    std::memcpy(&deny,reply+16,4);
    // All participants compare the same head before changing their FIFO.
    // Older rooms use only the original low byte for dialogue denial.
    hold=(deny>>8)&255;
    cancel=deny>>16;
    deny&=255;
    if((deny&~mask) || ((hold|cancel)&~queued) || (hold&cancel) || (deny&(hold|cancel)))return false;
    for(unsigned i=0;i<count;++i)if(queued&(1u<<i)){
        auto tail=i<4?loop.tails[i]:extras[i-4].tail;
        auto& queue=actions.pending[i];
        const unsigned age=loop.tick-queue.front().tick;
        if(hold&(1u<<i)){
            if(age>=30)return false;
            if(!age)std::fprintf(stderr,"[room] host deferred P%u tick=%u channel=%u\n",i+1,loop.tick,tail[2]);
            tail[1]=0;
            continue;
        }
        if(cancel&(1u<<i)){
            std::fprintf(stderr,"[room] host cancelled P%u tick=%u age=%u channel=%u\n",i+1,loop.tick,age,tail[2]);
            if(participant()==i+1){
                roomNotice.store("Action no longer available - try again");
                if(tail[2]==specializationChannel)loop.queuedSpecialization=loop.specializationSent=0;
            }
            tail[1]=0;
        }else if(age && !(deny&(1u<<i)))
            std::fprintf(stderr,"[room] host resumed P%u tick=%u age=%u channel=%u\n",i+1,loop.tick,age,tail[2]);
        queue.pop_front();
    }
    for(unsigned i=0;i<count;++i)if(deny&(1u<<i)){
        auto tail=i<4?loop.tails[i]:extras[i-4].tail;
        if(!dialogueOpen(tail) && !dialogueIntent(tail))return false;
        tail[1]=0;
    }
    if(os::env("RTA_FRAME_TEST")=="1")
        std::fprintf(stderr,"[room] host actions serial=%u tick=%u mask=%x\n",authoritySerial,loop.tick,mask);
    return true;
}
bool startDiscFrame(Cpu &cpu){
    using namespace nativeProbe;
    if(!loop.collecting)return false;
    loop.collecting=false;
    if(!loopExperiment() || !session.played || ld8(layout().online))return false;
    if(session.localMask!=(1u<<localSeat) || loop.mask!=15){
        if(loop.tick){
            std::fprintf(stderr,"[room] disc scheduler invalid roster %x pads %x\n",session.localMask,loop.mask);
            fail();
        }
        return false;
    }
    if(loop.tick && !loop.latched){
        std::fprintf(stderr,"[room] disc scheduler invalid missing sample tick %u\n",loop.tick);
        fail();
        return false;
    }
    if(extra.enabled && five::local>=4){
        auto& extra=localExtra();
        // collectDiscFrame snapshots the *displayed* pad before polling.
        // Restore that history to its owner, then keep the resident P4
        // history for the four-row scheduler's restore below.
        if(extra.localView){
            auto prior=loop.oldPads+3*88;
            std::memcpy(g_ram+discAddr::pads()+3*88,prior,sizeof extra.controller);
            std::memcpy(prior,extra.controller,sizeof extra.controller);
        }
        fifthLocalView(false);
        std::swap(extra.pad,loop.input[3]);
        // Preview the confirmed packet through the disc decoder before
        // either task can run. Keep repeat history and Start suppression
        // private to the preview so gameplay still advances exactly once.
        constexpr unsigned top=0x1fff000, pad=top+64;
        Preserve<0x10a0> scratch(top-0x1000);
        Preserve<4> suppress(discAddr::pads()-24);
        std::memcpy(g_ram+top+32,extra.pad,8);
        std::memcpy(g_ram+top+48,extra.buttons,8);
        std::memcpy(g_ram+pad,extra.controller,88);
        Cpu ui{};ui.budget=200000;
        set32(ui.r[29],top);set32(ui.r[31],0x100000);
        set32(ui.r[4],pad);set32(ui.r[5],top+32);set32(ui.r[6],top+48);
        call(ui,regional(0x174410,0x1746f4u),0);
        if(ui.pc!=0x100000){fail(inputProblem);return false;}
        std::memcpy(loop.menuButtons,g_ram+pad+8,sizeof loop.menuButtons);
        std::swap(extra.view,loop.view[3]);
        std::swap(extra.tail,loop.tails[3]);
        std::swap(extra.pickupPressed,pickupPressed[3]);
        std::swap(extra.requestedId,requestedId[3]);
    }
    if(hostAuthority && !approveDiscActions()){
        saveAccess.setRecovering(true);
        std::fprintf(stderr,"[room] host action rejected tick=%u P%u\n",loop.tick,participant());
        fail(problem?problem:commandProblem);
        return false;
    }
    if(hostAuthority)transaction::beforeActions();
    unsigned pending=loop.checkReplies;
    for(unsigned i=0;i<seats;++i){
        auto tail=loop.tails[i];
        if(!tail[1])continue;
        if(!liveBatch(i,tail,DiscStage::dispatch,&pending)){fail();return false;}
    }
    if(!extraInventory()){
        fail(itemProblem);return false;
    }
    loop.checkReplies=pending;
    if(!loop.tick){
        Preserve<4*0x44e0> rows(layout().records);
        Preserve<0xd0> network(discAddr::session());
        Preserve<0x50> socketState(regional(0x5d0bc0,0x5d35c0u));
        Preserve<0xb0> serviceState(regional(0x5d1450,0x5d3e50u));
        Preserve<0x13c> cfg(discAddr::config());
        Preserve<1024> startupStack(0x1fff000-1024);
        Cpu startup{}; startup.budget=100000;
        set32(startup.r[29],0x1fff000);
        // 1397A0 resets the online clock, histories and queues. Stop
        // before opening the retired platform sockets at 139D9C.
        if(!loop.seeded && !interpretRoomSlice(startup,regional(0x1397a0,0x1397b0u),regional(0x139d9c,0x139dacu),regional(0x3897aa86,0x66c198c6u),0)){
            std::fprintf(stderr,"[room] disc session reset failed\n");fail();return false;
        }
        std::memset(g_ram+layout().records,0,sizeof loop.table);
        st8(regional(0x402a37,0x404337u),seats);st8(regional(0x402a39,0x404339u),localSeat);
        for(unsigned i=0;i<seats;++i){
            for(unsigned j=0;j<4;++j)st8(regional(0x402b3b,0x40443bu)+i*4+j,session.roster[i][3-j]);
            std::memcpy(g_ram+regional(0x402b5c,0x40445cu)+i*4,session.roster[i]+4,4);
        }
        Cpu roster{};set32(roster.r[3],0x400000);
        if(!interpretRoomSlice(roster,regional(0x1375e0,0x1375f0u),regional(0x1376a4,0x1376b4u),regional(0x3c2bd268,0x61b19768u),0) ||
           ld32(layout().count)!=seats || !session.initHistory()){fail();return false;}
        // Run the complete session initializer, including 184E2C and
        // the prediction epoch. Keep the network clocks scoped to the loop.
        if(!loop.seeded){
            constexpr unsigned top=0x1fff000;
            Preserve<256> stack(top-256);
            Preserve<0x50> globals(discAddr::session());
            Preserve<1> mode(regional(0x44f090,0x450990u));
            Cpu init{};init.budget=1000;
            set32(init.r[29],top);set32(init.r[31],0x100000);
            call(init,regional(0x13dce0,0x13dd28u),0);
            loop.epoch=ld32(discAddr::epoch());
            loop.predictionStart=ld32(regional(0x4027d4,0x4040d4u));
            if(init.pc!=0x100000 || ld32(regional(0x4027a4,0x4040a4u))!=loop.epoch ||
               loop.predictionStart!=loop.epoch-10u){fail();return false;}
            loop.seeded=true;
            std::fprintf(stderr,"[room] disc clock initialized epoch %u\n",loop.epoch);
        }
        std::memcpy(loop.table,g_ram+layout().records,sizeof loop.table);
        for(unsigned i=0;i<seats;++i){
            const auto row=loop.table+i*0x44e0;
            if(retiredGuests&(1u<<i))row[0x44d5]=1;
            if(std::memcmp(row,session.roster[i],8) || row[0x44d4]!=(i==localSeat) || row[0x44c0]!=1){
                fail();return false;
            }
        }
        std::fprintf(stderr,"[room] disc session roster initialized %u P%u\n",seats,localSeat+1);
        trace={};
        loop.simulationSeed=ld32(discAddr::seed());
        // The disc HUD (31E060) skips sender -2. Zero-filled slots
        // otherwise appear as eight empty messages from player one.
        for(unsigned i=0;i<8;++i){
            const unsigned row=regional(0x8e8ac8,0x8eb4c8u)+126*i;
            if(!ld8(row))st8(row+2,0xfe);
        }
        loop.controlHash=2166136261u;
        loop.tick=1;
        std::fprintf(stderr,"[room] disc scheduler started P%u input %u\n",participant(),sequence);
    }
    // 139E88 repacks only the local player. Remote records must pass
    // through 13B5D0 after stripping the launcher's private menu markers.
    {
        Preserve<4*0x44e0> rows(layout().records);
        Preserve<0x50> globals(discAddr::session());
        Preserve<1> online(layout().online);
        st32(layout().count,seats);st8(layout().online,1);
        std::memset(g_ram+layout().records,0,sizeof loop.rows);
        for(unsigned i=0;i<seats;++i)
            std::memcpy(g_ram+layout().records+i*0x44e0,session.roster[i],8);
        for(unsigned i=0;i<seats;++i){
            if(i==localSeat || loop.table[i*0x44e0+0x44d5])continue;
            auto state=loop.table+i*0x44e0+16;
            Predictor history;
            std::memcpy(history.bytes,state,sizeof history.bytes);
            if(!session.sample(i,loop.tick,history,nullptr,loop.input[i],true,nullptr,&loop.view[i],state+80)){
                fail();return false;
            }
            std::memcpy(state,history.bytes,sizeof history.bytes);
            unsigned slot=layout().records+i*0x44e0+0xac+(loop.tick&255)*24;
            // BD3F carries buttons and sticks. Keep the pressure bytes
            // that 17421C collected separately in the relay envelope.
            std::memcpy(loop.input[i],g_ram+slot+4,6);
            loop.view[i]=ld16(slot+12);
        }
    }
    std::memcpy(loop.rows,g_ram+layout().records,sizeof loop.rows);
    std::memcpy(loop.saved,g_ram+discAddr::session(),sizeof loop.saved);
    std::memcpy(g_ram+layout().records,loop.table,sizeof loop.table);
    std::memcpy(g_ram+discAddr::pads(),loop.oldPads,sizeof loop.oldPads);
    st32(layout().count,seats);
    // Presentation continues after 131D88 (particles, audio and HUD).
    // Resume from this machine's last confirmed simulation state.
    st32(discAddr::seed(),loop.simulationSeed);
    st32(discAddr::tick(),loop.tick);
    st32(discAddr::epoch(),loop.epoch);
    st32(regional(0x4027d4,0x4040d4u),loop.predictionStart);
    // 13B330 releases the previous actor before 13B540 clones its
    // replacement. 131D88 advances only the pending local input window.
    static const bool predict=os::env("RTA_DISC_PREDICT")!="0";
    loop.pending=predict && !loop.ending && session.sent-session.played==3 ? 3 : 0;
    st32(discAddr::actor(),loop.actor);
    if(loop.actor)st32(regional(0x44fdcc,0x4516ccu),loop.cursor);
    st32(regional(0x4027a4,0x4040a4u),loop.tick+1+loop.pending);
    for(unsigned k=1;k<=loop.pending;++k){
        unsigned at=layout().records+localSeat*0x44e0+0xac+((loop.tick+k)&255)*24;
        std::memset(g_ram+at,0,24);
        st32(at,loop.tick+k);
        std::memcpy(g_ram+at+4,loop.future[(session.played+k)&3],8);
        st32(at+12,int(short(loop.futureView[(session.played+k)&3])));
    }
    st8(layout().online,1);
    loop.active=0;
    for(unsigned i=0;i<seats;++i){
        unsigned row=layout().records+i*0x44e0;
        if(!ld8(row+0x44d5))loop.active|=1u<<i;
        unsigned slot=row+0xac+(loop.tick&255)*24;
        std::memset(g_ram+slot,0,24);
        st32(slot,loop.tick);
        std::memcpy(g_ram+slot+4,loop.input[i],8);
        st32(slot+12,int(short(loop.view[i])));
        auto tail=loop.tails[i];
        if(tail[1] && tail[2]==specializationChannel){
            // All seats passed validation above. Commit together, once,
            // before this tick's native actions can spend skill points.
            const unsigned hero=layout().record+i*0x4c30;
            commitSpecialization(hero,tail[5]);
            std::fprintf(stderr,"[room] specialization tick %u P%u slot %u\n",loop.tick,i+1,tail[5]);
            if(i==localSeat && !(extra.enabled && five::local>=4)){
                loop.queuedSpecialization=0;
                loop.specializationSent=false;
            }
            tail[1]=0;
        }
        if(tail[1]){
            for(unsigned offset=0;offset<tail[1];){
                auto record=tail+2+offset;
                unsigned type=record[1]?record[2]:256;
                if(isDiscChat(record[0])){
                    // All senders enter the same UI mailbox on confirmed input.
                    // Preserve the original receiver for ordinary four-seat rooms.
                    onlineChat.receive(i,record+5,type);
                    if(type==OnlineChat::limit && std::getenv("RTA_FIVE_REPLAY") && std::getenv("RTA_DISC_CHAT") &&
                       std::all_of(record+5,record+5+type,[&](unsigned ch){return ch=='A'+i;}))
                        std::fprintf(stderr,"[room] party chat delivered 121 P%u\n",i+1);
                }
                if(extra.enabled && i==3 && isDiscChat(record[0])){
                    const unsigned bytes=record[1]+2;
                    std::memmove(record,record+bytes,tail[1]-offset-bytes);
                    tail[1]-=bytes;
                    continue;
                }
                if(record[0]==3 && type==6)loop.departing|=1u<<i;
                if(record[0]==3 && type==4)loop.announced|=1u<<record[3];
                if(record[0]==ld32(discAddr::dialogChannel())){
                    // Localized speech can finish on different ticks. Only
                    // release the speaker after all seats have acknowledged.
                    trackDialogue(i,type);
                }
                std::fprintf(stderr,"[room] disc dispatch tick %u P%u channel %u type %u\n",
                             loop.tick,i+1,record[0],type);
                offset+=record[1]+2;
            }
            // Keep incoming records separate from the original producer's
            // outgoing cursor. The consumer reads this slot immediately.
            unsigned first=i==localSeat?(ld32(row+0x44ac)+4096)&8191:0;
            for(unsigned j=0;j<tail[1];++j)
                st8(row+0x24ac+((first+j)&8191),tail[j+2]);
            st32(slot+16,first);st32(slot+20,tail[1]);
            tail[1]=0;
        }
        // Append to the private 8 KiB consumer ring, never the bounded wire
        // packet. Only validated extra commands can carry a logical index.
        if(i==3 && extra.enabled){
            unsigned length=ld32(slot+20);
            unsigned first=length?ld32(slot+16):i==localSeat?(ld32(row+0x44ac)+4096)&8191:0;
            for(auto& x:extras)if(x.enabled && x.gatePending){
                x.gatePending=false;
                const unsigned char gate[]={3,2,3,static_cast<unsigned char>(x.index)};
                for(auto byte:gate)st8(row+0x24ac+((first+length++)&8191),byte);
                st32(slot+16,first);st32(slot+20,length);
                std::fprintf(stderr,"[room] native gate queued P%u tick=%u\n",x.index+1,loop.tick);
            }
        }
    }
    loop.latched=false;
    // Start simulation after the local title/menu sequence. PAL menus,
    // offline play and save data retain their native representation.
    if(areaKey)startSimulationClock();
    loop.presenting=false;loop.running=true;loop.consumed=loop.seen=0;
    if(hostAuthority){
        if(!authorityStep() || !transaction::start()){
            std::fprintf(stderr,"[room] authority rejected serial=%u tick=%u area=%08x P%u\n",authoritySerial,loop.tick,areaKey,participant());
            saveAccess.setRecovering(true);
            std::memcpy(g_ram+layout().records,loop.rows,sizeof loop.rows);
            std::memcpy(g_ram+discAddr::session(),loop.saved,sizeof loop.saved);
            st8(layout().online,0);
            loop.running=false;
            fail(problem?problem:inputProblem);
            return false;
        }
    }else stepCheckpointRevival();
    // 1DB914 exempts solo sessions from the automatic 240-tick exit.
    // Keep manual Exit Multiplayer available when the last guest crashed.
    if(!localSeat && crashedGuests && (activeSeats() & ~crashedGuests)==1){
        const auto solo=regional(0x4f85c5,0x4f9ec5u);
        loop.savedSolo=ld8(solo);
        st8(solo,1);
    }
    set32(cpu.r[4],1);set32(cpu.r[31],regional(0x32326c,0x324500u));
    return true;
}
// 13444C follows the scheduler with an online presentation pass.
// Resume at the same label if presentation yields. No speculative actor
// exists when all controller records have already been confirmed.
bool presentDiscFrame(Cpu &cpu){
    if(!loop.running || loop.presenting || loop.reset)return false;
    if(five::active && five::local>=4 && (loop.tick==375 || loop.tick==465 || loop.tick%300==0) &&
       os::env("RTA_FIVE_REPLAY")=="1"){
        const auto& x=nativeProbe::localExtra();
        const unsigned clone=ld32(discAddr::actor());
        if(x.enabled && x.actor && clone>=0x100000 && clone<=kRamSize-0x590){
            float owner[2],predicted[2];
            std::memcpy(owner,g_ram+x.actor+16,sizeof owner);
            std::memcpy(predicted,g_ram+clone+16,sizeof predicted);
            std::fprintf(stderr,"[room] native camera P%u tick=%u view=%u owner=%.3f,%.3f clone=%.3f,%.3f\n",
                         five::local+1,loop.tick,unsigned(x.localView),owner[0],owner[1],predicted[0],predicted[1]);
        }
    }
    if(ld32(discAddr::actor()) && (++loop.predictions<=3 || loop.predictions%300==0))
        std::fprintf(stderr,"[room] disc prediction P%u tick %u cursor %u horizon %u actor %x previous %x\n",
                     localSeat+1,loop.tick,ld32(regional(0x44fdcc,0x4516ccu)),ld32(regional(0x4027a4,0x4040a4u)),ld32(discAddr::actor()),loop.actor);
    // Validate outcomes against simulation seats before projecting the local camera.
    if(hostAuthority)fifthLocalView(false);
    if(hostAuthority && !commitHostStep()){
        saveAccess.setRecovering(true);
        loop.authorityFailure=true;
        return false;
    }
    // Keep camera effects out of the next confirmed simulation tick.
    loop.simulationSeed=ld32(discAddr::seed());
    loop.presenting=true;
    fifthLocalView(true);
    set32(cpu.r[4],0);set32(cpu.r[31],regional(0x32326c,0x324500u));
    return true;
}
// Exercise the loot success hook in the currently loaded level. Use exactly
// the same eligible warmace and RNG sequence on both discs and in both areas.
static void verifyAreaDrops(){
    constexpr unsigned sp=0x1fff000-1024,item=sp+800;
    nativeProbe::Preserve<1024> scratch(sp);
    nativeProbe::Preserve<4> rng(discAddr::seed());
    Cpu roll{};
    set32(roll.r[29],sp);st32(sp+592,item);st32(sp+760,regional(0x1017fc,0x101830));
    unsigned hits=0;
    for(unsigned seed=1;seed<=1000;++seed){
        std::memset(g_ram+item,0,72);
        auto def=regional(0x3f7650,0x3f8f50)+64*80;
        st32(item,def);st16(item+4,1);st64(item+8,ld64(def+40)&~(31ull<<11));
        for(unsigned j=36;j<68;j+=8)st16(item+j,65535);
        st32(discAddr::seed(),seed);
        rebornItemRoll(roll);
        if(auto v=namedWeapon(item);v && v->title=="Dawnstrike")++hits;
    }
    std::fprintf(stderr,"[room] gameplay area %.32s Dawnstrike %u/1000\n",
                 g_ram+regional(0x41b721,0x41d021),hits);
}

static unsigned testOffer(){
    for(unsigned i=0;i<64;++i){
        auto item=merchantItem(0,i);
        if(!item)break;
        if(auto v=namedWeapon(item);v && v->title=="Dawnstrike")return item;
    }
    return 0;
}

// The disposable guest issues ordinary commands. Observe the results on
// both peers before the existing drop/pickup test moves any inventory.
static void verifyTransactions(unsigned tick){
    unsigned hero=discAddr::party()+0x4c30,gold=hero+228,count=hero+0x130+4608;
    constexpr unsigned top=0x1fff000;
    nativeProbe::Preserve<4096> stack(top-4096);
    Cpu c{};c.budget=100000;
    set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],1);
    if(tick==55){
        st32(gold,500);
        std::fprintf(stderr,"[room] gameplay start gold %u items %u\n",ld32(gold),ld32(count));
        unsigned offer=testOffer();
        if(localSeat==1 && offer){
            set32(c.r[5],offer);
            call(c,regional(0x1c5f78,0x1c6c98),0);
        }
    }else if(tick==85){
        unsigned n=ld32(count);
        auto item=n?discItem(1,0,n-1):0;
        auto v=item?namedWeapon(item):nullptr;
        std::fprintf(stderr,"[room] gameplay purchase %s gold %u items %u\n",
                     v?v->title.c_str():"missing",ld32(gold),n);
        if(localSeat==1 && v && v->title=="Dawnstrike"){
            set32(c.r[5],n-1);set32(c.r[6],0);set32(c.r[7],8);
            set32(c.r[8],74);set32(c.r[9],1);set32(c.r[10],1);
            call(c,regional(0x1d1330,0x1d2080),0);
        }
    }else if(tick==115){
        std::fprintf(stderr,"[room] gameplay resale gold %u items %u\n",ld32(gold),ld32(count));
        for(unsigned i=0;i<64;++i){
            unsigned item=discItem(1,2,i);
            if(!item)break;
            if(auto v=namedWeapon(item);v && v->title=="Rose Tonic")
                std::fprintf(stderr,"[room] gameplay starting tonic count %u\n",ld16(item+4));
        }
        // The native quick-use command selects a healing tier by missing HP.
        st32(hero+172,0x3f800000);st32(hero+180,0);
        if(localSeat==1){
            set32(c.r[5],0);set32(c.r[8],~0u);
            call(c,regional(0x1c55e0,0x1c62d8),0);
        }
    }else if(tick==205){
        float hp;
        std::memcpy(&hp,g_ram+hero+172,4);
        for(unsigned i=0;i<64;++i){
            unsigned item=discItem(1,2,i);
            if(!item)break;
            if(auto v=namedWeapon(item);v && v->title=="Rose Tonic")
                std::fprintf(stderr,"[room] gameplay tonic %s count 2 -> %u hp 1 -> %.2f\n",
                             hp>1 && ld16(item+4)==1?"verified":"failed",ld16(item+4),hp);
        }
    }
}

// The native stat rebuild touches both player records. Restore the EE
// snapshot before resuming the scripted multiplayer run.
static void verifyEquipment(unsigned hero){
    constexpr unsigned top=0x1fff000, scratch=top+64;
    unsigned mace=testOffer();
    if(!mace)return;
    const std::vector<unsigned char> saved(g_ram,g_ram+0x2000000);
    auto invoke=[&](unsigned pc,unsigned a=0,unsigned b=0,unsigned d=0,unsigned e=0,unsigned f=0){
        Cpu c{};c.budget=2000000;
        set32(c.r[29],top);set32(c.r[31],0x100000);
        set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],d);set32(c.r[7],e);set32(c.r[8],f);
        call(c,pc,0);
        return c.pc==0x100000;
    };
    auto damage=[&](unsigned item){
        if(!invoke(regional(0x104100,0x104134),item,scratch+80,scratch+84,1))return std::array<unsigned,2>{};
        // The disc stores its rounded min/max as two integer words.
        return std::array<unsigned,2>{ld32(scratch+80),ld32(scratch+84)};
    };
    // Compare the same model with and without its rolled effects.
    std::memcpy(g_ram+scratch,g_ram+mace,72);
    std::memset(g_ram+scratch+36,255,32);
    auto plain=damage(scratch), enhanced=damage(mace);
    unsigned boots=hero+0x43f0+10*4, equipped=ld32(boots);
    st32(boots,0);
    bool stats=invoke(regional(0x1b6458,0x1b7180));
    auto stamina=ld32(hero+156),dex=ld32(hero+152);
    st32(boots,equipped);
    stats=stats && invoke(regional(0x1b6458,0x1b7180));
    std::fprintf(stderr,"[room] gameplay gear %s damage %u-%u -> %u-%u stamina %u -> %u dex %u -> %u\n",
        stats && plain[0]>0 && enhanced[0]>plain[0] && enhanced[1]>plain[1] && ld32(hero+156)==stamina+6 && ld32(hero+152)==dex+2?"verified":"failed",
        plain[0],plain[1],enhanced[0],enhanced[1],stamina,ld32(hero+156),dex,ld32(hero+152));
    std::memcpy(g_ram,saved.data(),saved.size());
}

// The disc streams ten equipment banks per physical seat. Replay its
// sizing pass for each distinct race sharing P4, keeping the running
// maxima on the guest stack. Allocate once with the original race tag.
bool nextEquipmentRace(Cpu& cpu){
    using namespace nativeProbe;
    if(!extra.enabled || !five::active || cpu.r[30].w[0]!=3 ||
       ld32(discAddr::players())!=4)return false;
    const unsigned sp=cpu.r[29].w[0];
    if(sp<0x100000 || sp>kRamSize-0x640)return false;
    const unsigned original=ld32(layout().record+3*0x4c30+84);
    const unsigned current=ld32(sp+0x5d4);
    if(original>=12 || current>=12)return false;
    unsigned seen=1u<<original;
    bool advance=current==original;
    for(unsigned i=4;i<five::capacity;++i){
        const unsigned race=extras[i-4].hero[84];
        if(race>=12 || (seen&(1u<<race)))continue;
        seen|=1u<<race;
        if(advance){
            st32(sp+0x5d4,race);
            std::fprintf(stderr,"[room] sizing shared equipment race=%u next=%u P%u\n",current,race,i+1);
            return true;
        }
        advance=race==current;
    }
    if(advance)st32(sp+0x5d4,original);
    return false;
}

// Extend only the resource pass, never the disc party count. Each loader
// uses SP+48 for the archive filename (at most 16 bytes), SP+208 for the
// appearance filename and SP+272 for its counter. A private prefix in the
// unused middle of this frame survives yields during asynchronous reads.
unsigned extraRaceAssets(Cpu &cpu,bool finish){
    using namespace nativeProbe;
    if(!extra.enabled || !five::active)return 0;
    const unsigned sp=cpu.r[29].w[0], scratch=sp+112;
    if(sp<0x100000 || sp>kRamSize-368 || ld32(sp+272)!=4 ||
       ld32(discAddr::players())!=4)return 0;
    // Carry the extra row index in this loader frame across asynchronous reads.
    auto index=finish?ld32(scratch+88):4u;
    if(index<4 || index>=five::capacity)return 0;
    if(finish){
        auto& x=extras[index-4];
        if(cpu.r[21].w[0]!=scratch+80)return 0;
        // Native lookup can replace absent hairstyle parts with -1.
        std::memcpy(x.hero+32,g_ram+scratch+32,4);
        x.raceReady=true;
        std::fprintf(stderr,"[room] five native assets P%u race=%u\n",
                     x.index+1,ld32(scratch+84));
        if(++index==five::capacity)return 3;
    }
    auto& x=extras[index-4];
    st32(scratch+88,index);
    x.raceReady=false;
    std::memcpy(g_ram+scratch,x.hero,88);
    const unsigned race=ld32(scratch+84);
    if(race>=12)return 0;
    set32(cpu.r[21],scratch+80);
    set32(cpu.r[23],scratch-layout().record);
    set32(cpu.r[3],sp+48);
    for(unsigned i=4;i<index;++i)if(extras[i-4].hero[84]==race)return 2;
    // Reuse a resident model, but still request this hero's skin and hair.
    for(unsigned i=0;i<4;++i)if(ld32(layout().record+i*0x4c30+84)==race)return 2;
    return 1;
}

static bool constructExtraActor(nativeProbe::ExtraActor& x){
    using namespace nativeProbe;
    const unsigned row=discAddr::party()+3*0x4c30, pad=discAddr::pads()+3*88;
    const unsigned allocate=regional(0x14fdb8,0x14fda8u);
    constexpr unsigned top=0x1fff000;
    Preserve<0x8000> stack(top-0x8000);
    Preserve<0x4c30> hero(row);
    Preserve<88> controller(pad);
    Preserve<2> view(regional(0x5d0bc6,0x5d35c6u));
    Preserve<4> seed(discAddr::seed());
    auto run=[&](unsigned entry,unsigned a,unsigned b=0,unsigned d=0,unsigned e=0){
        Cpu c{};c.budget=4000000;
        set32(c.r[29],top);set32(c.r[31],0x100000);
        set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],d);set32(c.r[7],e);
        call(c,entry,0);
        if(c.pc!=0x100000){
            std::fprintf(stderr,"[room] five guest %x stopped at %x\n",entry,c.pc);
            return 0u;
        }
        return entry==allocate?c.r[2].w[0]:1u;
    };
    auto fourth=ld32(row+0x43d8);
    if(fourth<0x100000 || fourth>kRamSize-0x590 || ld32(fourth+968)!=3)return false;
    five::Snapshot pos{};
    if(!authorityHeroes::spawnAnchor(fourth,pos))return false;
    unsigned fourthRace=ld32(row+84);
    five::BorrowMotion motion(g_ram,x.index);
    std::memcpy(g_ram+row,x.hero,sizeof x.hero);
    // Never let the constructor attempt a full select2.lmp allocation
    // after the area has consumed the remainder of the guest heap.
    bool resident=x.raceReady;
    for(unsigned i=0;i<3;++i)resident|=ld32(row+84)==ld32(discAddr::party()+i*0x4c30+84);
    resident|=ld32(row+84)==fourthRace;
    if(!resident){
        std::fprintf(stderr,"[room] five native missing race %u\n",ld32(row+84));
        return false;
    }
    if(!x.inventoryReady){
        if(!ld32(row+0xac))st32(row+0xac,ld32(row+0xb0));
        if(!run(regional(0x216ea8,0x217ad8u),3))return false;
        st8(row+0x4c24,0);
        if(!run(regional(0x1be1d8,0x1beef8u),3))return false;
        x.inventoryReady=true;
    }
    x.actor=run(allocate,0x590);
    if(x.actor<0x100000 || x.actor>kRamSize-0x590 || x.actor==fourth)return false;
    Preserve<16> spawn(top+64);
    if(x.gateReturn){
        float anchor[3];
        std::memcpy(anchor,x.hero+0x44,12);
        for(float coordinate:anchor)if(!(std::abs(coordinate)<1e6f))x.gateReturn=false;
    }
    if(x.gateReturn)std::memcpy(g_ram+top+64,x.hero+0x44,12);
    else std::memcpy(g_ram+top+64,&pos.x,12);
    if(!run(regional(0x1a1d28,0x1a2680u),x.actor,top+64,pos.heading,3))return false;
    std::memcpy(x.controller,g_ram+pad,88);
    std::fprintf(stderr,"[room] five constructed P%u actor=%x alongside=%x tick=%u\n",
                 x.index+1,x.actor,fourth,loop.tick);
    if(!x.gateReturn)projection::separateSpawn(x.actor,x.index,fourth);
    else if(gateReplay.phase==GateReplay::returning &&
            !std::memcmp(g_ram+x.actor+16,x.hero+0x44,12))++gateReplay.anchors;
    x.gateReturn=false;
    // A level's initial checkpoint can predate the first extra actor tick.
    // Use the actual connected spawn until the next checkpoint replaces it.
    x.checkpoint.capture(x.actor);
    std::memcpy(x.hero,g_ram+row,sizeof x.hero);
    five::scheduledActors[x.index-4]=x.actor;
    five::scheduledActor=five::scheduledActors[0];
    return ld32(row+0x43d8)==x.actor && ld32(x.actor+968)==3;
}

static bool updateExtraActor(nativeProbe::ExtraActor& x){
    if(!x.actor)return constructExtraActor(x);
    // A corpse can leave the active list. Its replacement can also enter
    // after this frame's traversal has already visited the old actor.
    if(x.stepping || x.thread || (x.pending!=1 &&
       !(x.pending==0 && (x.respawned || (extraDown(x) && (ld32(x.actor+12)&8))))))return false;
    x.respawned=false;
    x.pending=0;
    unsigned bound;
    std::memcpy(&bound,x.hero+0x43d8,sizeof bound);
    if(bound!=x.actor || ld32(x.actor+968)!=3)return false;
    ++x.updates;
    if(loop.tick%100==0 || loop.tick==375 || loop.tick==440 || loop.tick==465){
        float pos[3];std::memcpy(pos,g_ram+x.actor+16,12);
        std::fprintf(stderr,"[room] five native P%u tick=%u updates=%u actor=%x xy=%.3f,%.3f stick=%u,%u automatic=%u\n",
            x.index+1,loop.tick,x.updates,x.actor,pos[0],pos[1],x.pad[2],x.pad[3],x.automatic);
    }
    return true;
}
static void swapActorState(nativeProbe::ExtraActor& x){
    five::parkedMotion[x.index-4].exchange(g_ram);
    const unsigned row=discAddr::party()+3*0x4c30;
    std::swap_ranges(std::begin(x.hero),std::end(x.hero),g_ram+row);
    exchangeViewControls(x);
    std::swap(x.pickupPressed,nativeProbe::pickupPressed[3]);
    std::swap(x.requestedId,nativeProbe::requestedId[3]);
    x.stepping=!x.stepping;
}
static void switchExtraThread(int next){
    for(auto& x:nativeProbe::extras)if(x.stepping && x.thread!=next)swapActorState(x);
    if(next)for(auto& x:nativeProbe::extras)if(!x.stepping && x.thread==next)swapActorState(x);
}
static void endExtraTurn(nativeProbe::ExtraActor& x){
    switchExtraThread(0);
    x.thread=0;
    for(auto& other:nativeProbe::extras)if(other.thread)return;
    kernel::threadChanged=nullptr;
}
bool extraPlayerUpdate(Cpu &cpu,unsigned){
    using namespace nativeProbe;
    if(!extra.enabled || !cpu.r[4].w[0])return false;
    auto it=std::find_if(extras.begin(),extras.end(),[&](auto& a){return a.actor==cpu.r[4].w[0];});
    if(it==extras.end())return false;
    auto& x=*it;
    // Reviving before the end of traversal can dispatch the new actor
    // in the same frame as the corpse. Count the frame exactly once.
    if(x.respawned && !x.thread){x.pending=0;x.respawned=false;}
    if(x.thread || !kernel::current_thread() || x.pending){
        fail(inputProblem);cpu.pc=cpu.r[31].w[0];return true;
    }
    x.thread=kernel::current_thread();
    x.callerStack=cpu.r[29].w[0];
    x.actorView=x.view;
    kernel::threadChanged=switchExtraThread;
    switchExtraThread(x.thread);
    // Only the pad decoder is synchronous. Run the actor on the original
    // scheduler stack so waits during cutscenes resume at their real PC.
    constexpr unsigned top=0x1fff000;
    const unsigned pad=discAddr::pads()+3*88;
    Preserve<0x1040> scratch(top-0x1000);
    std::memcpy(g_ram+top+32,x.pad,8);
    std::memcpy(g_ram+top+48,x.buttons,8);
    st16(top+40,x.view);
    Cpu c{};c.budget=200000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],pad);set32(c.r[5],top+32);set32(c.r[6],top+48);
    call(c,regional(0x174410,0x1746f4u),0);
    if(c.pc!=0x100000){
        endExtraTurn(x);
        fail(inputProblem);cpu.pc=cpu.r[31].w[0];return true;
    }
    std::memcpy(x.buttons,g_ram+top+48,8);
    return false;
}
void extraPlayerReturn(Cpu &cpu){
    for(auto& x:nativeProbe::extras)if(x.stepping && cpu.r[29].w[0]+regional(3840,3856u)==x.callerStack){
        endExtraTurn(x);
        ++x.pending;
        return;
    }
}
// Disposable hub replay. Exercise the native placed/drop entry points,
// inventory limit checks and wallet with each possible fourth-row owner.
// Replace just the ground object's virtual destructor with its state setter
// so the synthetic object never enters or releases the disc's object pool.
static bool nativeLootReplay(){
    using namespace nativeProbe;
    constexpr unsigned top=0x1fff000,obj=top+32,item=obj+328;
    Preserve<0x8800> scratch(top-0x8000);
    auto field=[](unsigned i,unsigned offset){
        if(i<4)return ld32(discAddr::party()+i*0x4c30+offset);
        unsigned v;
        std::memcpy(&v,extras[i-4].hero+offset,4);
        return v;
    };
    auto gems=[&](unsigned i){
        constexpr unsigned bag=0x130+2*0x1208;
        unsigned count=field(i,bag+0x1200),n=0;
        for(unsigned j=0;j<count && j<64;++j)
            if(field(i,bag+j*72)==discAddr::testGem())n+=field(i,bag+j*72+4)&65535u;
        return n;
    };
    for(unsigned seat=3;seat<=five::capacity;++seat){
        bool shared=seat==five::capacity;
        const unsigned owner=shared?five::capacity-1:seat;
        unsigned before[8]{},gold[8]{};
        for(unsigned i=0;i<five::capacity;++i){
            before[i]=gems(i);
            gold[i]=field(i,228);
        }
        std::memset(g_ram+obj,0,0x400);
        st32(obj+72,obj+640);
        st32(obj+652,regional(0x155108,0x1550e8u));
        st32(item,discAddr::testGem());st16(item+4,1);st8(item+33,255);
        for(unsigned j=0;j<4;++j)st16(item+36+j*8,65535);
        if(shared)st8(item+12,128);
        auto run=[&](unsigned entry,unsigned a,unsigned b,unsigned amount){
            Cpu c{};c.budget=2000000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],amount);
            call(c,entry,0);
            return c.pc==0x100000;
        };
        if(owner>=4)swapActorState(extras[owner-4]);
        unsigned actor=ld32(nativeBattle::fourth()+0x43d8);
        bool ok=run(shared?regional(0x159b38,0x159b2cu):regional(0x155020,0x155000u),obj,3,0);
        if(!shared)ok&=run(regional(0x1dc268,0x1dd008u),3,actor+16,17+owner);
        if(owner>=4)swapActorState(extras[owner-4]);
        for(unsigned i=0;i<five::capacity;++i){
            if(gems(i)!=before[i]+(shared || i==owner) ||
               field(i,228)!=gold[i]+(!shared && i==owner?17+owner:0)){
                std::fprintf(stderr,"[room] native loot unexpected P%u gems=%u->%u gold=%u->%u\n",
                    i+1,before[i],gems(i),gold[i],field(i,228));
                ok=false;
            }
        }
        std::fprintf(stderr,"[room] native loot P%u shared=%u despawn=%u verified=%u\n",
            owner+1,unsigned(shared),ld8(obj+570),unsigned(ok && ld8(obj+570)==3));
        if(!ok || ld8(obj+570)!=3)return false;
    }
    return true;
}

// Use the same local producers as the equipment menu for both resident
// and extended seats. The caller must present this client's hero first.
static void replayEquipment(bool remove){
    if(auto item=discItem(localSeat,1,0)){
        constexpr unsigned top=0x1fff000;
        nativeProbe::Preserve<4096> scratch(top-4096);
        Cpu c{};c.budget=200000;
        set32(c.r[29],top);set32(c.r[31],0x100000);
        set32(c.r[4],localSeat);set32(c.r[5],item);set32(c.r[6],0);
        call(c,remove?regional(0x1c5840,0x1c6538u):regional(0x1c5800,0x1c64f8u),0);
        std::fprintf(stderr,"[room] five P%u equipment request tick=%u return=%x\n",five::local+1,loop.tick,c.pc);
    }
}

// Rotate the buyer while every other client optionally changes equipment
// on exactly the same inputs. Verify all results on every peer.
static void nativeShopReplay(bool concurrent){
    using namespace nativeProbe;
    constexpr unsigned bag=0x130+2*0x1208;
    const unsigned owner=(concurrent?0:3)+(loop.tick-1140)/50,phase=(loop.tick-1140)%50;
    if(owner>=five::capacity || (phase && phase!=20 && phase!=40))return;
    auto row=[](unsigned i)->unsigned char*{
        return i<4?g_ram+discAddr::party()+i*0x4c30:extras[i-4].hero;
    };
    auto field=[&](unsigned i,unsigned offset){
        unsigned value;
        std::memcpy(&value,row(i)+offset,4);
        return value;
    };
    auto worn=[&](unsigned i){
        unsigned mask=0;
        for(unsigned slot=0;slot<17;++slot)
            if(field(i,0x43f0+4*slot))mask|=1u<<slot;
        return mask;
    };
    static unsigned money[8],count[8],paid,equipment[8],changed;
    static bool bought,isolated;
    const unsigned stock=discAddr::stock()+2*0x1208;
    if(!phase){
        bought=false;isolated=true;changed=0;
        const unsigned budget=1500;
        std::memcpy(row(owner)+228,&budget,4);
        for(unsigned i=0;i<five::capacity;++i){
            money[i]=field(i,228);
            count[i]=field(i,bag+0x1200);
            equipment[i]=worn(i);
        }
        std::memset(g_ram+stock,0,72);
        st32(stock,discAddr::testGem());st16(stock+4,1);st8(stock+33,255);
        for(unsigned j=0;j<4;++j)st16(stock+36+j*8,65535);
        st32(stock+0x1200,1);
    }else{
        unsigned restored=0;
        for(unsigned i=0;i<five::capacity;++i)if(i!=owner){
            isolated&=money[i]==field(i,228) && count[i]==field(i,bag+0x1200);
            const unsigned now=worn(i),before=equipment[i];
            if(phase==20)changed+=now!=before && (now&before)==now;
            else restored+=now==before;
        }
        isolated&=worn(owner)==equipment[owner];
        if(phase==20){
            paid=field(owner,228);
            bought=paid<money[owner] && count[owner]<64 && field(owner,bag+0x1200)==count[owner]+1 &&
                   field(owner,bag+72*count[owner])==discAddr::testGem();
            if(!bought && !concurrent)return;
        }else{
            bool sold=bought && field(owner,228)>paid && field(owner,bag+0x1200)==count[owner];
            std::fprintf(stderr,"[room] native shop P%u buy=%u sale=%u isolated=%u gold=%u/%u/%u count=%u/%u\n",
                owner+1,unsigned(bought),unsigned(sold),unsigned(isolated),money[owner],paid,field(owner,228),
                count[owner],field(owner,bag+0x1200));
            if(concurrent)
                std::fprintf(stderr,"[room] native concurrent P%u changed=%u restored=%u\n",owner+1,changed,restored);
            return;
        }
    }
    if(five::local!=owner){
        if(concurrent){
            fifthLocalView(true);
            replayEquipment(!phase);
        }
        return;
    }
    if(phase && !bought)return;
    // A local sale looks up the item from its active player row.
    fifthLocalView(true);
    constexpr unsigned top=0x1fff000;
    Preserve<4096> scratch(top-4096);
    Cpu c{};c.budget=200000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],localSeat);set32(c.r[5],phase?count[owner]:stock);
    set32(c.r[6],phase?2:0);set32(c.r[7],phase?8:0);
    set32(c.r[8],74);set32(c.r[9],1);set32(c.r[10],phase?1:2);
    call(c,phase?regional(0x1d1330,0x1d2080u):regional(0x1c5f78,0x1c6c98u),0);
}

// Private read-only fixture. Apply the same lethal fall as the checkpoint
// test to every player once. Never set the HP, death flags or respawn state
// here: only the real player task and level loader may advance recovery.
static void nativeWipeReplay(){
    using namespace nativeProbe;
    auto& replay=wipeReplay;
    if(replay.phase==WipeReplay::recovered ||
       (replay.phase==WipeReplay::ready && loop.tick!=1600))return;
    unsigned actors[five::limit]{},up=0,down=0,dead=0;
    for(unsigned i=0;i<five::capacity;++i){
        const auto* row=i<4?g_ram+discAddr::party()+0x4c30*i:extras[i-4].hero;
        float hp;
        std::memcpy(&hp,row+0xac,4);
        std::memcpy(&actors[i],row+0x43d8,4);
        const unsigned actor=actors[i];
        if(!fifth::melee::valid(actor) || ld32(actor+968)!=std::min(i,3u) ||
           (i>=4 && actor!=extras[i-4].actor) ||
           std::find(actors,actors+i,actor)!=actors+i){
            replay.stable=0;
            if(loop.tick%100==0)
                std::fprintf(stderr,"[room] native wipe waiting for actor P%u tick=%u\n",i+1,loop.tick);
            return;
        }
        up+=hp>0 && !(ld32(actor+12)&8);
        down+=hp<=0;
        dead+=(ld32(actor+12)&8)!=0;
    }
    if(replay.phase==WipeReplay::ready){
        if(up!=five::capacity)return;
        for(unsigned i=0;i<five::capacity;++i){
            st32(actors[i]+732,0);
            st32(actors[i]+200,std::bit_cast<unsigned>(1000000.f));
        }
        replay.phase=WipeReplay::falling;
        std::fprintf(stderr,"[room] native wipe fall=%u tick=%u timer=%u revive=%u\n",up,loop.tick,
                     ld16(regional(0x4f7194,0x4f8a94u)),ld16(regional(0x4f84a8,0x4f9da8u)));
    }else if(replay.phase==WipeReplay::falling && down==five::capacity){
        replay.phase=WipeReplay::down;
        std::fprintf(stderr,"[room] native wipe down=%u tick=%u\n",down,loop.tick);
    }else if(replay.phase==WipeReplay::down && up==five::capacity){
        if(++replay.stable==300){
            replay.phase=WipeReplay::recovered;
            std::fprintf(stderr,"[room] native wipe recovered=%u stable=300 tick=%u\n",up,loop.tick);
        }
    }else{
        replay.stable=0;
        if(loop.tick%100==0)
            std::fprintf(stderr,"[room] native wipe pending tick=%u hpZero=%u dead=%u up=%u\n",loop.tick,down,dead,up);
    }
}

// Check the circular guest heap at confirmed frame boundaries during
// replays. A model or inventory overrun may only hang much later, at
// the next allocation. Never follow an unchecked guest pointer.
static void auditPartyHeap(){
    const unsigned head=ld32(regional(0x6dffc8,0x6e29c8u));
    auto header=[](unsigned p){return p>=0x100000 && p<=kRamSize-28 && !(p&3);};
    unsigned block=head;
    for(unsigned n=0;n<65536 && header(block) && ld16(block)==0xabcd;++n){
        const unsigned next=ld32(block+12);
        if(!header(next) || ld32(next+16)!=block)break;
        if(next==head){
            if(loop.tick%300==0)
                std::fprintf(stderr,"[room] heap verified P%u tick=%u blocks=%u\n",five::local+1,loop.tick,n+1);
            return;
        }
        if(next<=block || next-block!=28ull+ld32(block+4))break;
        block=next;
    }
    std::fprintf(stderr,"[room] heap invalid P%u tick=%u area=%08x block=%x caller=%x\n",
                 five::local+1,loop.tick,areaKey,block,header(block)?ld32(block+24):0);
}
void finishDiscFrame(){
    if(!loop.running)return;
    fifthLocalView(false);
    using namespace nativeProbe;
    if(loop.savedSolo>=0){
        st8(regional(0x4f85c5,0x4f9ec5u),loop.savedSolo);
        loop.savedSolo=-1;
    }
    // Some cutscene and transition ticks have no presentation pass.
    if(hostAuthority && !loop.presenting && !loop.authorityFailure && !commitHostStep()){
        loop.authorityFailure=true;
        saveAccess.setRecovering(true);
    }
    if(hostAuthority && !loop.authorityFailure && !transaction::confirmRoute()){
        loop.authorityFailure=true;
        saveAccess.setRecovering(true);
    }
    if(!loop.presenting)loop.simulationSeed=ld32(discAddr::seed());
    else st32(discAddr::seed(),loop.simulationSeed);
    // Replay four equipment requests through the real disc producer. Simulate
    // different allocator residue on the guest for only the last request.
    if(!loop.reset && seats==2 && loop.tick>=1300 && loop.tick<=1600 && loop.tick%100==0 &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_EQUIP")=="1"){
        const auto item=discItem(0,1,0);
        if(item && loop.tick==1300){
            Preserve<72> savedItem(item);
            unsigned char record[]={static_cast<unsigned char>(ld32(discAddr::inventoryChannel())),8,1,0,0,0,0,0,0,0};
            const auto token=equipmentToken(item,1,0);
            std::memcpy(record+6,&token,4);
            auto resolves=[&](){return discEquipment(0,record,false)==item;};
            bool ok=resolves() && !discEquipment(1,record,false);
            st8(item+68,ld8(item+68)^1);
            for(unsigned j=36;j<68;j+=8)
                if(ld16(item+j)==65535)st8(item+j+2,ld8(item+j+2)^1);
            ok=ok && resolves();
            for(unsigned j:{4u,8u,34u,36u}){
                const auto value=ld8(item+j);
                st8(item+j,value^1);
                ok=ok && !resolves();
                st8(item+j,value);
            }
            if(ok)std::fprintf(stderr,"[room] equipment identity verified\n");
        }
        if(item && localSeat==1 && loop.tick==1600){
            const auto token=equipmentToken(item,1,0);
            st8(item+6,ld8(item+6)^1);
            if(token && token==equipmentToken(item,1,0))
                std::fprintf(stderr,"[room] equipment padding ignored P2\n");
        }
        if(item && !localSeat){
            constexpr unsigned top=0x1fff000;
            Preserve<4096> scratch(top-4096);
            Cpu c{};c.budget=200000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],0);set32(c.r[5],item);set32(c.r[6],0);
            call(c,regional(0x1c5800,0x1c64f8u),0); // Eight-byte equip producer in both editions.
        }
    }
    if(!loop.reset && loop.tick==32 && os::env("RTA_FRAME_TEST")=="1" &&
       (os::env("RTA_TEST_WEAPONS")=="1" || os::env("RTA_TEST_AREA_DROPS")=="1"))verifyAreaDrops();
    if(!loop.reset && seats==2 && areaKey==0xe48d64ec &&
       (loop.tick==55 || loop.tick==85 || loop.tick==115 || loop.tick==205) &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_TEST_WEAPONS")=="1")verifyTransactions(loop.tick);
    if(!loop.reset && loop.tick==32 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1"){
        if(!itemCollection().empty() && os::env("RTA_TEST_WEAPONS")=="1"){
            for(unsigned bag=0;bag<3;++bag)for(unsigned i=0;i<64;++i){
                unsigned item=merchantItem(bag,i);
                if(!item)break;
                auto v=itemCollection().identify(weaponBase(item),g_ram+item);
                unsigned char packet[10]{};
                if(v && encodeMerchant(packet,item) && resolveMerchant(packet)==item)
                    std::fprintf(stderr,"[room] disc shop verified %s slot %u digest %x\n",
                                 v->title.c_str(),i,itemDigest(item));
            }
            // The disposable guest equips two set pieces on the imported card.
            auto guest=discAddr::party()+0x4c30;
            std::fprintf(stderr,"[room] disc guest equipment stamina %u -> %u dexterity %u -> %u\n",
                         ld32(guest+132),ld32(guest+156),ld32(guest+128),ld32(guest+152));
            verifyEquipment(guest);
            // Round-trip imported items on scratch memory. No player writes.
            constexpr unsigned top=0x1fff000;
            Preserve<16384> scratch(top-16384);
            Preserve<512> label(regional(0x564420,0x566e20));
            Preserve<4> rng(discAddr::seed());
            // Sample actual generator results in scratch storage. Replay both
            // caller contexts at the success hook without touching the party.
            unsigned hits[2]{}, generated=0, candidates=0;
            constexpr unsigned desc=top-128, sp=top-1024;
            st32(discAddr::seed(),12345);
            for(unsigned trial=0;trial<512;++trial){
                Cpu c{};c.budget=2000000;
                set32(c.r[29],sp); set32(c.r[31],0x100000);
                set32(c.r[4],desc); set32(c.r[5],500+(trial%16)*500); // item value budget, not level
                set32(c.r[6],0);set32(c.r[7],~0u);set32(c.r[8],2+trial%7);
                call(c,regional(0x104ca4,0x104cd4),0);
                if(c.pc!=0x100000 || c.r[2].w[0]!=1)continue;
                ++generated;
                unsigned base=weaponBase(desc);
                if(base==0 || base==11 || base==15 || base==18 || base==32 || base==33)++candidates;
                for(unsigned shop=0;shop<2;++shop){
                    Preserve<72> original(desc);
                    st32(sp+592,desc);
                    st32(sp+760,shop?regional(0x1c7dec,0x1c8b04):regional(0x1017fc,0x101830));
                    rebornItemRoll(c);
                    if(itemCollection().identify(weaponBase(desc),g_ram+desc))++hits[shop];
                }
            }
            std::fprintf(stderr,"[room] disc weapon rolls %s native %u eligible bases %u loot %u shop %u\n",
                         hits[0] && hits[1]?"verified":"failed",generated,candidates,hits[0],hits[1]);
            for(unsigned owner=0;owner<seats;++owner)for(unsigned bag=0;bag<3;++bag)for(unsigned slot=0;slot<64;++slot){
                auto item=discItem(owner,bag,slot);
                if(!item)break;
                auto v=itemCollection().identify(weaponBase(item),g_ram+item);
                if(!v)continue;
                unsigned char wire[72];
                bool valid=encodeItem(item,wire) && decodeItem(wire) &&
                    itemCollection().identify(weaponBase(item),wire)==v;
                Cpu c{};c.budget=1000000;
                set32(c.r[29],top);set32(c.r[31],0x100000);
                set32(c.r[4],item);set32(c.r[5],1);
                call(c,regional(0x101e48,0x101e7c),0);
                valid=valid && c.pc==0x100000 && c.r[2].w[0]==regional(0x564420,0x566e20);
                for(unsigned i=0;valid && i<=v->title.size();++i)
                    valid=ld16(c.r[2].w[0]+i*2)==unsigned(v->title[i]);
                std::fprintf(stderr,"[room] disc weapon P%u %s %s\n",owner+1,v->title.c_str(),valid?"verified":"failed");
            }
        }
        for(unsigned bag=0;bag<3;++bag){
            const unsigned item=discItem(localSeat,bag,0);
            if(!item)continue;
            unsigned char tail[54]={0,10,static_cast<unsigned char>(ld32(discAddr::inventoryChannel())),8,1,0,
                                    static_cast<unsigned char>(localSeat),0};
            std::memcpy(tail+8,&item,4);
            const unsigned token=discEquipment(localSeat,tail+2,true);
            std::memcpy(tail+8,&token,4);
            bool valid=token && validDiscCommand(localSeat,tail) &&
                       !validDiscCommand((localSeat+1)%seats,tail) &&
                       discEquipment(localSeat,tail+2,false)==item;
            tail[11]^=1;
            valid=valid && !validDiscCommand(localSeat,tail);
            unsigned char sale[54]={0,15,static_cast<unsigned char>(ld32(discAddr::merchantChannel())),13,1,
                                    static_cast<unsigned char>(localSeat)};
            sale[14]=bag; sale[16]=1;
            valid=valid && validDiscCommand(localSeat,sale);
            sale[6]=9;
            valid=valid && !validDiscCommand(localSeat,sale);
            sale[6]=0; sale[12]=75;
            valid=valid && !validDiscCommand(localSeat,sale);
            sale[12]=0; sale[15]=4;
            if(valid && !validDiscCommand(localSeat,sale))
                std::fprintf(stderr,"[room] disc inventory reference verified P%u\n",localSeat+1);
            break;
        }
        // Exercise the restored actor and timer layout without changing
        // the subsequent gameplay or opening either machine's card.
        const unsigned base=layout().record+localSeat*0x4c30, actor=ld32(base+0x43d8);
        if(actor>=0x100000 && actor<=0x01fffff0 && !(actor&3)){
            Preserve<4> flags(actor+12);
            Preserve<1> delay(base+0x4bc8);
            Preserve<12> timer(regional(0x5d0bc8,0x5d35c8u)+12*localSeat);
            unsigned char command[]={3,4,2,static_cast<unsigned char>(localSeat),0,0};
            st32(actor+12,ld32(actor+12)|0x00800000u);
            if(!applyDiscSaveExit((localSeat+1)%seats,command) && applyDiscSaveExit(localSeat,command))
                std::fprintf(stderr,"[room] disc save handler verified P%u\n",localSeat+1);
        }
    }
    // Let the disc enqueue its own inventory byte on each local row.
    // Reapply the current value so this test cannot grant an item.
    if(!loop.reset && loop.tick==30 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1"){
        constexpr unsigned top=0x1fff000;
        Preserve<1024> scratch(top-1024);
        Cpu inventory{};
        inventory.budget=10000;
        set32(inventory.r[29],top);set32(inventory.r[31],0x100000);
        for(unsigned repeat=0;repeat<2;++repeat){
            set32(inventory.r[31],0x100000);
            set32(inventory.r[4],localSeat);
            set32(inventory.r[5],ld8(layout().record+localSeat*0x4c30+0x58));
            call(inventory,regional(0x1c55a8,0x1c62a0u),0);
            if(inventory.pc!=0x100000){loop.reset=true;break;}
        }
    }
    if(loop.tick==100 && seats>1 && os::env("RTA_FRAME_TEST")=="1" && testDialogueOverlap())
        std::fprintf(stderr,"[room] verified overlapping dialogue input P%u\n",localSeat+1);
    const bool testChat=areaKey==0xe48d64ec && (loop.tick==94 || loop.tick==100) &&
                        os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_CHAT")=="1";
    if(!loop.reset && !loop.ending && !discBrowserActive && !(loop.departing & (1u<<localSeat)) &&
       seats>=1 && localSeat<seats && ld32(regional(0x8e8ed8,0x8eb8d8u))<16 && ld32(layout().table+4*ld32(regional(0x8e8ed8,0x8eb8d8u)))==regional(0x31d82c,0x31e9acu)){
        onlineChat.start(five::active?five::local:localSeat,lobbyState.heroNames);
        onlineChat.available=true;
        const unsigned top=0x1fff000, draft=regional(0x8e8a40,0x8eb440u), line=regional(0x8e8ac8,0x8eb4c8u);
        if(testChat && loop.tick==94 && localSeat==1){
            std::string sample;
            for(unsigned j=0;j<121;++j)sample+=char('A'+j%26);
            onlineChat.submit(sample);
        }
        if(extra.enabled && loop.tick==94 && os::env("RTA_FIVE_REPLAY")=="1" &&
           os::env("RTA_DISC_CHAT")=="1" && os::env("ROOM_LOOPBACK_ONLY")=="1")
            onlineChat.submit(std::string(OnlineChat::limit,'A'+five::local));
        // Extra seats send via collectDiscCommand when a full frame is free.
        if(auto message=extra.enabled && five::local>=4?std::string{}:onlineChat.take(); !message.empty()){
            // 31DA74 removes the cursor space and queues the normal disc command.
            const unsigned n=unsigned(message.size());
            Preserve<4096> scratch(top-4096);
            Cpu c{};c.budget=100000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            st8(draft,n+1);st8(draft+1,n);st8(draft+2,localSeat);
            for(unsigned j=0;j<n;++j)st8(draft+3+j,message[j]);
            st8(draft+3+n,32);st8(draft+4+n,0);
            call(c,regional(0x31da74,0x31ebf4u),0);
            if(c.pc!=0x100000)loop.reset=true;
        }
        if(testChat && loop.tick==100 && ld8(line)==121 && ld8(line+2)==1){
            bool intact=!ld8(line+124);
            for(unsigned j=0;j<121;++j)intact&=ld8(line+3+j)=='A'+j%26;
            if(intact)std::fprintf(stderr,"[room] disc chat delivered 121 P2\n");
        }
    }else onlineChat.disable(false); // transient disc chat interruption
    if(!loop.reset && loop.tick==120 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1" &&
       os::env("RTA_DISC_POTION")=="1"){
        constexpr unsigned top=0x1fff000;
        Preserve<4096> scratch(top-4096);
        Cpu c{};c.budget=100000;
        set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],localSeat);
        set32(c.r[5],localSeat&1);set32(c.r[8],~0u);
        call(c,regional(0x1c55e0,0x1c62d8u),0);
        if(c.pc!=0x100000)loop.reset=true;
    }
    // Exercise a guest selection through the actual delayed command stream.
    // Both peers must observe the lockout without changing the host's hero.
    if(!loop.reset && seats==2 && (loop.tick==35 || loop.tick==100) && areaKey==0xe48d64ec &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_SPEC")=="1"){
        const auto& book=skills::registry();
        const unsigned guest=layout().record+0x4c30;
        unsigned first=0,other=0;
        for(const auto& spec:book.specializations)if(spec.job==6){
            if(!first)first=spec.slot;
            else{other=spec.slot;break;}
        }
        if(first && other && loop.tick==35 && localSeat==1){
            if(chooseSpecialization(guest,first) && !chooseSpecialization(guest,other))
                std::fprintf(stderr,"[room] queued P2 specialization %u\n",first);
        }else if(first && other && loop.tick==100){
            unsigned char blocked[nativeProbe::tailBytes]={0,4,specializationChannel,2,1,
                                                          static_cast<unsigned char>(other)};
            if(book.choice(6,ld32(guest+skills::classOffset))==first &&
               !skills::isSpecialized(ld32(layout().record+skills::classOffset)) &&
               !chooseSpecialization(guest,other) && !discBatch(1,blocked,DiscStage::validate) &&
               !discBatch(0,blocked,DiscStage::validate))
                std::fprintf(stderr,"[room] verified P2 specialization and lockout\n");
        }
    }
    if(!loop.reset && loop.tick==36 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1"){
        // Relocate a temporary checkpoint between encode and dispatch.
        constexpr unsigned a=0x1ffda00,b=a+512,stack=0x1fff000,ring=stack+64;
        Preserve<1024> objects(a);
        Preserve<1152> scratch(stack-1024);
        std::memset(g_ram+a,0,1024);
        st32(a+72,regional(0x50dc78,0x50feb8u));st32(b+72,regional(0x50dc78,0x50feb8u));
        const auto saved=loop.checkpoints;
        loop.checkpoints={{a,checkpointKey(a),loop.tick}};
        unsigned char packet[54]={0,10,3,8,5,5,5,5};
        std::memcpy(packet+8,&a,4);
        bool valid=discBatch(localSeat,packet,DiscStage::send);
        loop.checkpoints.push_back({b,checkpointKey(b),loop.tick});
        valid=valid && !validDiscCommand(localSeat,packet);
        loop.checkpoints.erase(loop.checkpoints.begin());
        valid=valid && discBatch(localSeat,packet,DiscStage::validate) &&
                       discBatch(localSeat,packet,DiscStage::dispatch);
        loop.checkpoints=saved;
        if(valid && !std::memcmp(packet+8,&b,4)){
            std::memcpy(g_ram+ring,packet+2,10);
            Cpu c{};c.budget=10000;
            set32(c.r[29],stack);set32(c.r[31],0x100000);
            set32(c.r[17],0);set32(c.r[18],ring-0x24a0);
            set32(c.r[19],10);set32(c.r[20],stack+16);set32(c.r[21],layout().table);
            if(interpretRoomSlice(c,regional(0x13acc0,0x13acd0u),regional(0x13ad44,0x13ad54u),0x2d17eb26,layout().handler) &&
               !c.r[19].w[0] && ld32(b+0xcc)==1 && !ld32(a+0xcc))
                std::fprintf(stderr,"[room] disc checkpoint activation verified P%u\n",localSeat+1);
        }
    }
    if(!loop.reset && loop.tick==38 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1"){
        const auto stock=discAddr::stock();
        Preserve<72> stockItem(stock);
        Preserve<4> stockCount(stock+4608);
        st32(stock+4608,1);st32(stock,regional(0x3f7650,0x3f8f50));
        st16(stock+36,65535);
        unsigned char purchase[10]{};
        bool same=encodeMerchant(purchase,stock);
        st8(stock+6,ld8(stock+6)^1);st8(stock+40,ld8(stock+40)^1);
        same=same && resolveMerchant(purchase)==stock;
        st8(stock+8,ld8(stock+8)^1);
        if(same && !resolveMerchant(purchase))
            std::fprintf(stderr,"[room] stable stock identity verified P%u\n",localSeat+1);
        const unsigned bag=layout().record+localSeat*0x4c30+0x130;
        constexpr unsigned def=0x1ffdf00;
        Preserve<128> defs(def);
        Preserve<144> items(bag);
        Preserve<4> count(bag+0x1200);
        std::memset(g_ram+def,0,128);
        std::memset(g_ram+bag,0,144);
        st32(bag+0x1200,2);
        st32(bag,def);st32(bag+72,def+64);
        st32(def,ld32(regional(0x4f42a8,0x4f5ba8u)));st8(bag+72+0x22,1);st8(bag+72+0x21,255);
        const unsigned target=bag+72,effect=ld32(regional(0x4f42ac,0x4f5bacu));
        const auto channel=static_cast<unsigned char>(ld32(discAddr::inventoryChannel()));
        unsigned char pair[54]={0,33,channel,16,8,static_cast<unsigned char>(localSeat)};
        std::memcpy(pair+12,&effect,4);std::memcpy(pair+16,&target,4);
        pair[20]=channel;pair[21]=13;pair[23]=localSeat;pair[34]=2;
        unsigned char copy[54];
        std::memcpy(copy,pair,sizeof pair);
        bool ok=!discUpgrade(localSeat,pair+2,18,DiscStage::send) &&
                discBatch(localSeat,pair,DiscStage::send) &&
                discBatch(localSeat,pair,DiscStage::validate);
        // Unused payload must not invalidate a gem placement. A different
        // active effect must still be rejected before either half runs.
        st8(target+6,23);st8(target+68,42);
        ok=ok && discUpgrade(localSeat,pair+2,33,DiscStage::validate);
        st8(target+36,1);
        ok=ok && !discUpgrade(localSeat,pair+2,33,DiscStage::validate);
        st8(target+36,0);
        pair[12]=255;
        ok=ok && !discUpgrade(localSeat,pair+2,33,DiscStage::validate);
        pair[12]=0;
        if(ok && discBatch(localSeat,pair,DiscStage::dispatch) && !std::memcmp(copy,pair,sizeof pair))
            std::fprintf(stderr,"[room] disc upgrade references verified P%u\n",localSeat+1);
    }
    if(!loop.reset && loop.tick==40 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1"){
        unsigned char skill[54]={0,10,static_cast<unsigned char>(ld32(discAddr::inventoryChannel())),8,7,
                                 static_cast<unsigned char>(localSeat),1,0,1};
        bool valid=validDiscCommand(localSeat,skill) && !validDiscCommand((localSeat+1)%seats,skill);
        skill[8]=skills::skillEnd;
        valid=valid && !validDiscCommand(localSeat,skill);
        skill[8]=0;
        valid=valid && !validDiscCommand(localSeat,skill);
        const unsigned cls=ld32(layout().record+localSeat*0x4c30+0x50);
        const unsigned id=cls<8?ld32(regional(0x4ef538,0x4f0e38u)+cls*0xa88):0;
        skill[6]=0;
        std::memcpy(skill+8,&id,4);
        if(valid && validDiscCommand(localSeat,skill)){
            if(os::env("RTA_DISC_SKILLS")=="1")
                for(unsigned i=0;i<seats;++i)st32(layout().record+i*0x4c30+0xe8,1);
            constexpr unsigned top=0x1fff000;
            Preserve<1024> scratch(top-1024);
            Cpu c{};
            c.budget=10000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],localSeat);set32(c.r[5],0);set32(c.r[6],id);
            call(c,regional(0x1c57b8,0x1c64b0u),0);
            if(c.pc==0x100000)std::fprintf(stderr,"[room] disc skill producer verified P%u\n",localSeat+1);
        }
    }
    if(loop.tick==50 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_SKILLS")=="1"){
        for(unsigned i=0;i<seats;++i){
            unsigned row=layout().record+i*0x4c30;
            std::fprintf(stderr,"[room] disc skill P%u remaining %u rank %u\n",i+1,ld32(row+0xe8),ld8(row+0xef));
        }
    }
    if(!loop.reset && loop.tick==54 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1" &&
       os::env("RTA_DISC_SKILLS")=="1"){
        constexpr unsigned top=0x1fff000;
        Preserve<1024> scratch(top-1024);
        Cpu c{};
        c.budget=10000;
        const unsigned cls=ld32(layout().record+localSeat*0x4c30+0x50);
        set32(c.r[29],top);set32(c.r[31],0x100000);
        set32(c.r[4],localSeat);set32(c.r[5],7);set32(c.r[6],0);
        set32(c.r[7],cls<8?ld32(regional(0x4ef538,0x4f0e38u)+cls*0xa88):0);
        call(c,regional(0x1de3ec,0x1df194u),0);
    }
    // Exercise real allocation and hotbar messages only in disposable frame tests.
    if(!loop.reset && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1" &&
       os::env("RTA_DISC_NOVA")=="1" && skills::registry().find(102)){
        if(loop.tick==65 || loop.tick==78 || loop.tick==90){
            bool buy=loop.tick==65;
            if(buy)for(unsigned i=0;i<seats;i++){
                auto hero=layout().record+i*0x4c30;
                st32(hero+80,4);
                st32(hero+232,1);
            }
            constexpr unsigned top=0x1fff000;
            Preserve<1024> scratch(top-1024);
            Cpu c{};
            c.budget=10000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],localSeat);set32(c.r[5],buy?1:7);
            set32(c.r[6],buy?102:1);set32(c.r[7],102);
            if(loop.tick==90){
                set32(c.r[5],0);set32(c.r[6],7);
                call(c,layout().producer,0);
            }else call(c,buy?regional(0x1c57b8,0x1c64b0u):regional(0x1de3ec,0x1df194u),0);
        }
        if(loop.tick==100)for(unsigned i=0;i<seats;i++){
            auto hero=layout().record+i*0x4c30;
            for(unsigned j=0;j<48;j++){
                unsigned a=hero+0x4b08+j*4;
                if(ld16(a)==65535)break;
                if(ld16(a)==102 && ld16(a+2)==1 && !ld32(hero+232) && ld16(hero+0x4460+7*104)==102)
                    std::fprintf(stderr,"[room] Flame Nova learned and assigned P%u\n",i+1);
            }
        }
    }
    // The retired lobby normally drives gameMiscSync. Run its original
    // reply, cadence and election block while the room owns the roster.
    static const bool checkTest=os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_SUMS")=="1";
    const bool reply=(loop.checkReplies & (1u<<localSeat)) && ld32(regional(0x4f7138,0x4f8a38u));
    const bool service=!parkedGuests && !(loop.departing & ~retiredGuests) && !loop.checkReplies && !ld32(regional(0x4f7134,0x4f8a34u)) && !ld32(regional(0x4f7138,0x4f8a38u));
    bool checkFailed=false;
    if(((loop.tick==1900 && areaKey==0xe48d64ec) || (loop.tick==3010 && areaKey==0xc4baac02)) &&
       os::env("RTA_FRAME_TEST")=="1" &&
       os::env("RTA_DISC_EXIT")=="1" && localSeat==(os::env("RTA_DISC_HOST_EXIT")=="1"?0u:1u))
        st16(regional(0x4f6948,0x4f8248u),30); // 18D110 after confirming Exit Multiplayer
    if(!loop.reset && (reply || service)){
        constexpr unsigned top=0x1fff000;
        Preserve<8192> scratch(top-8192);
        Cpu c{}; c.budget=1000000;
        set32(c.r[29],top);set32(c.r[31],0x100000);
        // The original session mode selects the 4F7134 flag consumed
        // by 1EC5D8. Keep temporary lobby state scoped like the roster.
        Preserve<4> connected(regional(0x4f7134,0x4f8a34u));
        Preserve<1> config(regional(0x402a38,0x404338u));
        // Positive gate fixture only. Normal gameplay uses the character
        // fields verbatim. Keep the fixture outside combat and card I/O.
        Preserve<1> p0(regional(0x4dd70c,0x4df00cu)),p1(regional(0x4e233c,0x4e3c3cu)),p2(regional(0x4e6f6c,0x4e886cu)),p3(regional(0x4ebb9c,0x4ed49cu));
        Preserve<4> mode(regional(0x506160,0x508338u));
        if(checkTest && areaKey==0xe48d64ec && loop.tick<=1050){
            st32(regional(0x506160,0x508338u),1);
            for(unsigned i=0;i<seats;++i)st8(regional(0x4dd70c,0x4df00cu)+i*0x4c30,2);
        }
        set32(c.r[16],regional(0x506160,0x508338u));
        // The PAL store at 1E3020 uses a negative displacement.
        set32(c.r[17],regional(0x4f0000u,0x500000u));
        checkFailed=!interpretRoomSlice(c,regional(0x1e2244,0x1e300cu),regional(0x1e2260,0x1e3028u),regional(0xa4dcc6d6,0x75b23707u),0) ||
                    !interpretRoomCharacterChecks(c);
        if(loop.tick==60 || (loop.tick%240==60 && ld32(discAddr::browser())==3))
            std::fprintf(stderr,"[room] disc check gate %u mode %x flags %x/%x state %x/%x\n",
                loop.tick,ld32(discAddr::browser()),ld32(regional(0x41b510,0x41ce10u)),ld8(regional(0x4f85c5,0x4f9ec5u)),
                ld8(regional(0x4dd70c,0x4df00cu))&31,ld8(regional(0x4e233c,0x4e3c3cu))&31);
    }
    if(checkTest && loop.tick<=1050 && !loop.checkReplies && ld8(regional(0x86aaa8,0x86d4a8u))==seats && loop.tick%240==90)
        std::fprintf(stderr,"[room] disc sums %u received %u error %u\n",
                     loop.tick,seats,ld32(regional(0x4f7144,0x4f8a44u)));
    // A disposable CON world-picker trial can start outside the opening hub.
    static const bool worldProbe=os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_TEST_WORLD_PROBE")=="1";
    const bool probeArea=areaKey==0xe48d64ec || (lobbyState.con && worldProbe);
    if(!loop.reset && seats==2 && probeArea && loop.tick>=1300 && loop.tick<=1700 &&
       loop.tick%10==0 && os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_DROP")=="1"){
        const unsigned top=0x1fff000,stock=discAddr::stock()+2*0x1208;
        Preserve<4096> scratch(top-4096);
        Cpu c{}; c.budget=100000;
        set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],1);
        unsigned n=ld32(layout().record+0x4c30+0x130+2*0x1208+0x1200);
        if(loop.tick==1300){
            std::memset(g_ram+stock,0,72);
            st16(stock+4,1);st32(stock,discAddr::testGem());st8(stock+33,255);
            for(unsigned i=0;i<4;++i)st16(stock+36+8*i,65535);
            st32(stock+0x1200,1);
            set32(c.r[5],stock);
            if(localSeat==1)call(c,regional(0x1c5f78,0x1c6c98u),0);
        }
        if(loop.tick==1320 && localSeat==1 && n && discItem(1,2,n-1) && ld32(discItem(1,2,n-1))==discAddr::testGem()){
            set32(c.r[5],n-1);set32(c.r[6],2);set32(c.r[7],8);set32(c.r[8],74);set32(c.r[9],1);
            call(c,regional(0x1c59d0,0x1c66c8u),0);
        }
        if(loop.tick==1310 || loop.tick==1330 || loop.tick==1700)for(unsigned i=0;i<2;++i){
            unsigned player=layout().record+i*0x4c30;
            unsigned count=ld32(player+0x130+2*0x1208+0x1200);
            unsigned item=count?discItem(i,2,count-1):0;
            std::fprintf(stderr,"[room] disc drop %u P%u count %u last %x pickups %u\n",
                loop.tick,i+1,count,item?ld32(item):0,trace.pickups);
        }
    }
    // Drop the second imported weapon using the guest's own inventory command.
    // The host must pick it up through ordinary synchronized controller inputs.
    if(!loop.reset && seats==2 && areaKey==0xe48d64ec && (loop.tick==1320 || loop.tick==1700) &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_TEST_WEAPONS")=="1"){
        if(loop.tick==1320 && localSeat==1){
            const auto item=discItem(1,0,1);
            if(item && itemCollection().identify(weaponBase(item),g_ram+item)){
                constexpr unsigned top=0x1fff000;
                Preserve<4096> stack(top-4096);
                Cpu c{};c.budget=100000;
                set32(c.r[29],top);set32(c.r[31],0x100000);
                set32(c.r[4],1);set32(c.r[5],1);set32(c.r[6],0);
                set32(c.r[7],8);set32(c.r[8],74);set32(c.r[9],1);
                call(c,regional(0x1c59d0,0x1c66c8u),0);
            }
        }
        if(loop.tick==1700)for(unsigned owner=0;owner<2;++owner){
            for(unsigned slot=0;slot<64;++slot){
                auto item=discItem(owner,0,slot);
                if(!item)break;
                if(auto v=itemCollection().identify(weaponBase(item),g_ram+item))
                    std::fprintf(stderr,"[room] disc weapon after pickup P%u %s\n",owner+1,v->title.c_str());
            }
        }
    }
    // Stock one real Flawed Soul Gem for the isolated P2 shop route.
    // Only the game changes the character's inventory and balance.
    if(!loop.reset && areaKey==0xe48d64ec && (loop.tick==55 || loop.tick==65 || loop.tick==75 || loop.tick==85 || loop.tick==95) &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_UPGRADE")=="1"){
        const unsigned player=layout().record+0x4c30, bagBase=player+0x130+2*0x1208;
        const unsigned count=ld32(bagBase+0x1200), target=discItem(1,0,0);
        const unsigned top=0x1fff000,stock=discAddr::stock()+2*0x1208;
        Preserve<1024> scratch(top-1024);
        auto send=[](unsigned pc,unsigned a,unsigned b,unsigned d,unsigned e){
            Cpu c{};c.budget=100000;
            set32(c.r[29],0x1fff000);set32(c.r[31],0x100000);
            set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],d);set32(c.r[7],e);
            set32(c.r[8],74);set32(c.r[9],1);set32(c.r[10],pc==regional(0x1d1330,0x1d2080u)?1:2);
            call(c,pc,0);
        };
        if(target)std::fprintf(stderr,"[room] disc shop P2 tick %u gold %u count %u effects %x %x %x %x digest %x\n",
            loop.tick,ld32(player+0xe4),count,ld16(target+36),ld16(target+44),ld16(target+52),ld16(target+60),itemDigest(target));
        if(loop.tick==55 || loop.tick==75){
            if(loop.tick==55)st32(player+0xe4,1500);
            std::memset(g_ram+stock,0,72);
            st16(stock+4,1);
            st32(stock,discAddr::testGem());st8(stock+33,255);
            for(unsigned i=0;i<4;++i)st16(stock+36+8*i,65535);
            st32(stock+0x1200,1);
            if(localSeat==1)send(regional(0x1c5f78,0x1c6c98u),1,stock,0,0);
        }
        unsigned gem=count?discItem(1,2,count-1):0;
        if(loop.tick==85 && localSeat==1 && gem && ld32(gem)==discAddr::testGem())
            send(regional(0x1d1330,0x1d2080u),1,count-1,2,8);
        if(loop.tick==65 && localSeat==1 && target && gem && ld32(gem)==discAddr::testGem()){
            send(regional(0x1c5738,0x1c6430u),1,0,ld32(regional(0x4f42ac,0x4f5bacu)+12*30),target);
            send(regional(0x1c59d0,0x1c66c8u),1,count-1,2,8);
        }
    }
    auto openSaveBrowser=[&](unsigned owner){
        constexpr unsigned top=0x1fff000;
        Preserve<4096> scratch(top-4096);
        Cpu c{};c.budget=200000;
        set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],owner);
        call(c,regional(0x2175b4,0x2181e4u),0);
    };
    // finishDiscFrame follows presentation, with the confirmed input
    // already consumed. Opening the local browser here cannot replay it.
    // Disposable small-room replay: create a private slot, then overwrite
    // it after the test relay removes a guest. Only the host initiates.
    if((loop.tick==720 || loop.tick==2400) && !loop.reset && !loop.ending && !five::active &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_SMALL_SAVE_REPLAY")=="1" &&
       os::env("ROOM_LOOPBACK_ONLY")=="1" && os::env("RTA_READONLY")=="0"){
        if(!localSeat)openSaveBrowser(localSeat);
        std::fprintf(stderr,"[room] small save P%u tick=%u mode=%d checks=%u recovering=%u\n",
                     localSeat+1,loop.tick,int(ld32(discAddr::browser())),saveAccess.survivorChecks,
                     unsigned(saveAccess.recovering));
    }
    if(loop.guestOffer){
        if(loop.reset || loop.ending || (loop.departing & ~retiredGuests) || loop.tick-loop.guestOffer>1800){
            loop.guestOffer=0;
            roomNotice.store("Checkpoint missed - ask the host to save again");
        }
        else if(!discBrowserActive && ld32(discAddr::browser())==0xffffffffu &&
                privateSave.owner==4 && importSignal.owner==4 &&
                ld32(regional(0x4f4074,0x4f5974u))==0xffffffffu &&
                ld32(regional(0x4f40e8,0x4f59e8u))==0xffffffffu){
            loop.guestOffer=0;
            loop.guestSaving=true;
            openSaveBrowser(localSeat);
            if(ld32(discAddr::browser())!=3){
                loop.guestSaving=false;
                roomNotice.store("Checkpoint save failed - ask the host to retry");
            }else std::fprintf(stderr,"[room] guest checkpoint started P%u\n",participant());
        }
    }
    if(!loop.reset && probeArea && loop.tick>=1100 && loop.tick<=1700 &&
       loop.tick%50==0 && os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_BROWSER")=="1"){
        if(loop.tick==(os::env("RTA_DISC_MENU")=="1"?1300u:1100u) && !localSeat)openSaveBrowser(0);
        std::fprintf(stderr,"[room] disc browser tick %u mode %d owner %u stage %u online %u\n",
                     loop.tick,int(ld32(discAddr::browser())),ld8(regional(0x4f923c,0x4fab3cu)),privateSave.stage,ld8(layout().online));
    }
    if(!loop.reset && areaKey==0xe48d64ec && loop.tick==1600 &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_PANE")=="1"){
        unsigned char pane[]={0,6,static_cast<unsigned char>(ld32(discAddr::inventoryChannel())),4,4,0,1,0};
        if(validDiscCommand(1,pane) && !validDiscCommand(0,pane)){
            pane[5]=2;
            if(!validDiscCommand(1,pane))
                std::fprintf(stderr,"[room] disc pane bounds verified\n");
        }
        if(localSeat==1){
            constexpr unsigned top=0x1fff000;
            Preserve<4096> scratch(top-4096);
            // Submit the original four-byte command for pane 0 on P2.
            Cpu c{};c.budget=200000;
            set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],0);
            set32(c.r[5],localSeat);set32(c.r[6],0);
            call(c,regional(0x1c5628,0x1c6320u),0);
        }
    }
    if(!loop.reset && areaKey==0xe48d64ec && (loop.tick==1601 || loop.tick==1610) &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_PANE")=="1")
        std::fprintf(stderr,"[room] disc pane %u owner %d state %d\n",loop.tick,
                     int(ld32(regional(0x4f4074,0x4f5974u))),int(ld32(regional(0x4f408c,0x4f598cu))));
    if(!loop.reset && areaKey==0xe48d64ec && loop.tick>=1150 && loop.tick<=1700 &&
       loop.tick%50==0 && os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_MENU")=="1")
        std::fprintf(stderr,"[room] disc menu %u owners %d %d active %u pause %u\n",loop.tick,
                     int(ld32(regional(0x4f4074,0x4f5974u))),int(ld32(regional(0x4f40e8,0x4f59e8u))),ld32(regional(0x4f3f48,0x4f5848u)),ld32(regional(0x41b4f4,0x41cdf4u)));
    if(loop.tick==1190 && os::env("ROOM_LOOPBACK_ONLY")=="1" &&
       os::env("RTA_NATIVE_MENU_REPLAY")=="all" && os::env("RTA_TEST_LEVEL_MENU")=="1"){
        for(unsigned i=0;i<2;++i){
            auto row=discAddr::party()+i*0x4c30;
            st8(row+88,3);
            st8(row+89,4);
        }
        std::fprintf(stderr,"[room] pending level 4 menu fixture\n");
    }
    if(loop.tick>=1170 && loop.tick<=1770 && loop.tick%60==30 &&
       ((extra.enabled && os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_NATIVE_MENU_REPLAY")=="1") ||
        (os::env("ROOM_LOOPBACK_ONLY")=="1" && os::env("RTA_NATIVE_MENU_REPLAY")=="all"))){
        const unsigned panel=regional(0x4f4040,0x4f5940u);
        std::fprintf(stderr,"[room] native menu P%u tick=%u owner=%d other=%d active=%u page=%d\n",
            (five::active?five::local:localSeat)+1,loop.tick,int(ld32(panel+52)),int(ld32(panel+0x74+52)),
            ld32(regional(0x4f3f48,0x4f5848u)),int(ld32(panel+80)));
    }
    // Ask the disc to activate the real hub checkpoint from P2.
    if(!loop.reset && loop.tick==80 && localSeat==1 && areaKey==0xe48d64ec &&
       os::env("RTA_FRAME_TEST")=="1" && os::env("RTA_DISC_CHECKPOINT")=="1"){
        for(const auto &entry:loop.checkpoints){
            if(!resolveCheckpoint(entry.object,true))continue;
            constexpr unsigned top=0x1fff000;
            Preserve<1024> scratch(top-1024);
            Cpu c{};
            c.budget=10000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],entry.object);
            call(c,regional(0x1de1a0,0x1def48u),0);
            break;
        }
    }
    if(loop.tick==84 && areaKey==0xe48d64ec && os::env("RTA_FRAME_TEST")=="1" &&
       os::env("RTA_DISC_CHECKPOINT")=="1"){
        for(const auto &entry:loop.checkpoints)
            if(resolveCheckpoint(entry.object,true))
                std::fprintf(stderr,"[room] disc checkpoint state %08x %u\n",entry.key,ld32(entry.object+0xcc));
    }
    for(auto& extra:extras)if(extra.enabled && loop.tick && !loop.reset && !loop.ending &&
       (!updateExtraActor(extra) ||
        extra.updates!=loop.tick-1 || extra.automatic)){
        std::fprintf(stderr,"[room] five native stopped tick=%u updates=%u automatic=%u actor=%x\n",
                     loop.tick,extra.updates,extra.automatic,extra.actor);
        fail(inputProblem);return;
    }
    // Use the normal command producer on the final client. The other
    // clients must receive both scrolls through the live room.
    if(extra.enabled && !loop.reset && !loop.ending &&
       (loop.tick==2200 || loop.tick==400 || loop.tick==100) &&
       os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_NATIVE_GATE_REPLAY")=="1" &&
       os::env("RTA_READONLY")=="1"){
        bool outbound=gateReplay.phase==GateReplay::ready && areaKey==0xc4baac02 && loop.tick==2200;
        bool returning=gateReplay.phase==GateReplay::outbound && areaKey==0xe48d64ec && loop.tick==400;
        if(outbound || returning){
            gateReplay.phase=outbound?GateReplay::outbound:GateReplay::returning;
            if(five::local+1==five::capacity){
                constexpr unsigned top=0x1fff000;
                Preserve<4096> scratch(top-4096);
                Cpu c{};c.budget=100000;
                set32(c.r[4],3);set32(c.r[29],top);set32(c.r[31],0x100000);
                call(c,regional(0x1de138,0x1deee0u),0);
                if(c.pc!=0x100000){fail(inputProblem);return;}
            }
            std::fprintf(stderr,"[room] native gate replay P%u %s tick=%u\n",
                         five::capacity,outbound?"outbound":"return",loop.tick);
        }else if(gateReplay.phase==GateReplay::returning && areaKey==0xc4baac02 && loop.tick==100){
            std::fprintf(stderr,"[room] native gate replay P%u arrived tick=100 anchors=%u\n",
                         five::capacity,gateReplay.anchors);
            gateReplay.phase=GateReplay::finished;
        }
    }
    static const bool testWipe=os::env("RTA_NATIVE_WIPE_REPLAY")=="1" &&
        os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_READONLY")=="1" &&
        os::env("ROOM_LOOPBACK_ONLY")=="1";
    if(testWipe && extra.enabled && loop.tick && !loop.reset && !loop.ending && !loadingArea)
        nativeWipeReplay();
    // Private post-travel fixture. Feed the stock lethal fall damage into
    // P5 or the last actor, then move a rescuer to a real checkpoint.
    if(extra.enabled && !loop.reset && !loop.ending && areaKey==0xc4baac02 &&
       five::capacity>=5 && (loop.tick==650 || loop.tick==850 || loop.tick==1000 || loop.tick==1250) &&
       os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_NATIVE_REVIVE_REPLAY")=="1" &&
       os::env("RTA_READONLY")=="1"){
        const bool early=os::env("RTA_REVIVE_P5")=="1";
        auto& victim=extras[early?0:five::capacity-5];
        if(loop.tick==650){
            st32(victim.actor+732,0);
            st32(victim.actor+200,std::bit_cast<unsigned>(1000000.f));
        }
        if(loop.tick==(early?850:1000)){
            unsigned rescuer=!early && five::capacity>=7?extras[1].actor:ld32(layout().record+0x43d8);
            for(auto& point:loop.checkpoints)if(resolveCheckpoint(point.object,true)){
                if(fifth::melee::valid(rescuer)){
                    std::memcpy(g_ram+rescuer+16,g_ram+point.object+16,12);
                    std::fprintf(stderr,"[room] native rescue point=%x actor=%x\n",point.key,rescuer);
                }
                break;
            }
        }
        std::fprintf(stderr,"[room] native revive replay P%u tick=%u down=%u delay=%u actor=%x\n",
                     victim.index+1,loop.tick,unsigned(extraDown(victim)),victim.reviveDelay,victim.actor);
    }
    // Private encounter fixture. Move only the fifth native actor after the cutscene.
    if(loop.tick==250 && areaKey==0xc4baac02 && five::active && extra.enabled &&
       os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_FIVE_DUEL")=="1"){
        unsigned actor=extra.actor;
        if(actor>=0x100000 && actor<=kRamSize-0x590 && ld32(actor+968)==3 && five::remote.valid()){
            float pos[]={2927.1f,-3648.f,19.f};
            std::memcpy(g_ram+actor+16,pos,sizeof pos);
            std::fprintf(stderr,"[room] five duel start %.1f %.1f\n",pos[0],pos[1]);
        }
    }
    if(extra.enabled && loop.tick==1030 && !loop.reset && !loop.ending &&
       os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_NATIVE_LOOT_REPLAY")=="1" &&
       os::env("RTA_READONLY")=="1" && !nativeLootReplay()){
        fail(inputProblem);return;
    }
    if(extra.enabled && areaKey==0xe48d64ec && loop.tick==1100 && os::env("RTA_FIVE_REPLAY")=="1"){
        unsigned point=1;
        for(auto& actor:extras)if(actor.enabled)std::memcpy(actor.hero+0xe8,&point,4);
    }
    if(extra.enabled && areaKey==0xe48d64ec && loop.tick>=1140 && loop.tick<=1530 &&
       !loop.reset && !loop.ending && !loadingArea && os::env("RTA_FIVE_REPLAY")=="1" &&
       os::env("RTA_READONLY")=="1"){
        const bool concurrent=os::env("RTA_NATIVE_INTERACTION_REPLAY")=="1";
        if(concurrent || os::env("RTA_NATIVE_SHOP_REPLAY")=="1")nativeShopReplay(concurrent);
    }
    if(!loop.reset && !loop.ending && !loadingArea)fifthLocalView(true);
    if(extra.enabled && localExtra().localView && areaKey==0xe48d64ec && loop.tick==1100 &&
       os::env("RTA_FIVE_REPLAY")=="1"){
        auto cls=ld32(layout().record+3*0x4c30+0x50);
        if(cls<8){
            constexpr unsigned top=0x1fff000;
            Preserve<4096> scratch(top-4096);
            Cpu c{};c.budget=10000;
            set32(c.r[29],top);set32(c.r[31],0x100000);
            set32(c.r[4],3);set32(c.r[5],0);set32(c.r[6],ld32(regional(0x4ef538,0x4f0e38u)+cls*0xa88));
            call(c,regional(0x1c57b8,0x1c64b0u),0);
        }
    }
    // Exercise the actual destination producer independently of the menu.
    // Use the same native inventory command as the two-player replay.
    if(five::active && five::local>=4 && areaKey==0xe48d64ec &&
       (loop.tick==700 || loop.tick==970) && os::env("RTA_FIVE_REPLAY")=="1"){
        replayEquipment(loop.tick==700);
    }
    // A separate disposable library per simulated PC, one host request.
    if(!localSeat && extra.enabled && loop.tick==1250 && !loop.reset && !loop.ending &&
       os::env("RTA_FIVE_REPLAY")=="1" && os::env("RTA_NATIVE_SAVE_REPLAY")=="1" &&
       os::env("RTA_NATIVE_PARTY_SAVES")=="1" && os::env("RTA_READONLY")=="0")
        openSaveBrowser(localSeat);
    if(extra.enabled && loop.tick>=1250 && loop.tick<=2000 && loop.tick%50==0 &&
       os::env("RTA_NATIVE_SAVE_REPLAY")=="1")
        std::fprintf(stderr,"[room] save replay P%u tick=%u mode=%d owner=%u stage=%u bound=%d active=%d online=%u\n",
            five::local+1,loop.tick,int(ld32(discAddr::browser())),privateSave.owner,
            unsigned(privateSave.stage),int(saveAccess.nativeBound),int(discBrowserActive),ld8(layout().online));
    // Only in an isolated test after the party entered the hub.
    if(!localSeat && areaKey==0xe48d64ec && gateReplay.phase==GateReplay::ready && os::env("RTA_DISC_TRAVEL")=="1" &&
       ((loop.tick==180 && os::env("RTA_FRAME_TEST")=="1") ||
        (loop.tick==1450 && five::active && os::env("RTA_FIVE_REPLAY")=="1"))){
        const unsigned char level[]="blood1", faydark[]="fay1";
        const bool conSkip=lobbyState.con && os::env("RTA_FRAME_TEST")=="1" &&
                           os::env("RTA_CON_SKIP_REPLAY")=="1" && os::env("ROOM_LOOPBACK_ONLY")=="1";
        unsigned name=conSkip?catalogLevel(faydark,sizeof faydark):catalogLevel(level,sizeof level);
        if(name){
            constexpr unsigned top=0x1fff000;
            Preserve<512> scratch(top-512);
            Cpu travel{};travel.budget=100000;
            set32(travel.r[4],name);set32(travel.r[29],top);set32(travel.r[31],0x100000);
            call(travel,regional(0x1d9250,0x1d9f60u),0);
            std::fprintf(stderr,"[room] disc travel producer returned %x\n",travel.pc);
        }
    }
    unsigned after=ld32(discAddr::tick());
    unsigned ring=layout().records+localSeat*0x44e0+6316+12*(after&255);
    const bool invalid=!loop.reset && (checkFailed || loop.seen!=loop.active || loop.consumed!=unsigned(std::popcount(loop.active)) ||
                       after!=loop.tick+1 || ld32(ring)!=after);
    if(invalid)
        std::fprintf(stderr,"[room] disc scheduler invalid tick %u after %u ring %u mask %x pads %u\n",
                     loop.tick,after,ld32(ring),loop.seen,loop.consumed);
    if(++loop.completed<=4 || loop.completed%300==0 || after!=loop.tick+1)
        std::fprintf(stderr,"[room] disc scheduler return %u tick %u -> %u pads %u commands %u seed %08x checksum %08x\n",
                     loop.completed,loop.tick,after,loop.consumed,loop.commands,ld32(discAddr::seed()),ld32(ring+8));
    if(loop.completed%300==0)trace.print(loop.completed);
    static const bool auditHeap=os::env("RTA_FIVE_REPLAY")=="1";
    if(auditHeap && extra.enabled && loop.tick && !loop.reset && !loop.ending)
        auditPartyHeap();
    loop.actor=ld32(discAddr::actor());
    loop.cursor=ld32(regional(0x44fdcc,0x4516ccu));
    loop.tick=after;
    std::memcpy(loop.table,g_ram+layout().records,sizeof loop.table);
    std::memcpy(g_ram+layout().records,loop.rows,sizeof loop.rows);
    std::memcpy(g_ram+discAddr::session(),loop.saved,sizeof loop.saved);
    loop.running=false;
    if(!invalid && !loop.reset && (seats>=3 || crashedGuests) && !five::active){
        // After the host acknowledges our exit the surviving peers can
        // advance independently. Finish our title countdown without
        // requiring their next input to still be in the relay history.
        if(localSeat && (loop.departing & loop.announced & (1u<<localSeat)) &&
           ld16(regional(0x4f6948,0x4f8248u)))loop.ending=true;
        const unsigned gone=loop.departing & loop.announced & ~loop.active &
                            activeSeats() & ~(1u|(1u<<localSeat));
        if(gone){
            retiredGuests|=gone;
            loop.checkReplies&=~gone;
            loop.closingSeats&=~gone;
            if(!loop.closingSeats || (gone&(1u<<loop.speaker))){
                loop.speaker=five::limit;
                loop.closingSeats=0;
            }
            std::fprintf(stderr,"[room] P%u retired guests %x at tick %u\n",localSeat+1,gone,after);
        }
    }
    // 13DE68 retires the remote rows before the last player's longer
    // 1DBE14 countdown expires. Both 1DE16C announcements must have
    // passed the disc dispatcher before the pair stops waiting on BD3F.
    if(!invalid && !loop.reset && !loop.ending && seats==2 && loop.departing==3 &&
       loop.announced==3 && loop.active==(1u<<localSeat) && ld16(regional(0x4f6948,0x4f8248u))){
        loop.ending=true;
        std::fprintf(stderr,"[room] disc last peer retired P%u countdown %u tick %u\n",
                     localSeat+1,ld16(regional(0x4f6948,0x4f8248u)),after);
    }
    if(loop.authorityFailure){
        std::fprintf(stderr,"[room] host outcome rejected tick=%u P%u\n",after,participant());
        fail(inputProblem);
    }else if(loop.reset)resetDiscLoop();
    else if(invalid)fail("World sync failed - rejoin from title"); // Restore the borrowed game globals before disconnecting.
}

bool dispatchHostEvents(Cpu &cpu){
    observeDiscPad(cpu);
    if(finishHostEvent(cpu))return false;
    using namespace nativeProbe;
    if(!hostEvents || !sequence || drained==sequence || !managed ||
       state!=playing || loadingArea || privateSave.owner!=4 || importSignal.owner!=4 ||
       ld8(layout().online))return false;
    drained=sequence;
    for(unsigned i=0;localSeat && i<16;++i){
        unsigned char packet[55]{};
        // Preserve pickup order, but let subsequent spawn and combat
        // events run while an object is waiting for its first update.
        if(!awards.empty() && (resolvePickup(awards.front().bytes) ||
                                sequence-awards.front().since>=60)){
            std::memcpy(packet,awards.front().bytes,sizeof packet);
            awards.erase(awards.begin());
            if(!resolvePickup(packet)){
                unsigned key;
                std::memcpy(&key,packet+4,4);
                unsigned id=0;
                if(packet[1]==22)std::memcpy(&id,packet+20,4);
                std::fprintf(stderr,"[room] unmatched pickup input %u P%u key %08x id %u tracked %zu\n",
                             sequence,packet[3]+1,key,id,ground.size());
                nativeEvents.fetch_or(16);
                continue;
            }
        }else{
            if(!readEvent(packet)){fail();return false;}
            if(hostCategory(packet)==itemEvent && (!awards.empty() || !resolvePickup(packet))){
                if(awards.size()>=64){fail();return false;}
                Award award{sequence,{}};
                std::memcpy(award.bytes,packet,sizeof packet);
                awards.push_back(award);
                continue;
            }
        }
        if(!packet[1])break;
        if(nativeProbe::intent && packet[0]==goldChannel && packet[2]==containerCmd){
            if(packet[1]==sizeof(ContainerGold)+2 && !packet[3]){
                ContainerGold g;
                std::memcpy(&g,packet+4,sizeof g);
                cacheContainer(g);
            }
            continue;
        }
        if(packet[0]==goldChannel && (packet[2]==battle::enemyCmd || packet[2]==battle::healthCmd || packet[2]==battle::hurtCmd || packet[2]==battle::motionCmd)){
            if(!battle::receive(packet)){
                nativeEvents.fetch_or(16);
                std::fprintf(stderr,"[room] invalid combat event input %u\n",sequence);
            }
            continue;
        }
        if(packet[0]==goldChannel && (packet[2]==spawnCommand || packet[2]==placedCommand) && !packet[3]){
            if(!spawnFragment(packet))nativeEvents.fetch_or(16);
            continue;
        }
        if(!applyHostEvent(cpu,packet)){
            nativeEvents.fetch_or(16);
            std::fprintf(stderr,"[room] rejected host event channel %u command %u\n",packet[0],packet[2]);
        }
        else if(cpu.pc!=padEntry || !finishHostEvent(cpu))return true;
        if(loadingArea || state!=playing)return false;
    }
    // Give normal travel and queued host commands priority. Use the same
    // original handler and continuation when the local trigger is missing.
    if(sequence%4 || ld8(destinationAddress))return false;
    unsigned char packet[55]{};
    if(!callLauncher(9,3,0,packet)){fail();return false;}
    unsigned key=0;
    std::memcpy(&key,packet,4);
    if(!key)return false;
    std::memset(packet,0,sizeof(packet));
    if(!travelRecord(key,packet) || !applyHostEvent(cpu,packet)){
        std::fprintf(stderr,"[room] rejected area recovery %08x at input %u\n",key,sequence);
        return false;
    }
    std::fprintf(stderr,"[room] area recovery %08x via native travel at input %u\n",key,sequence);
    return cpu.pc!=padEntry || !finishHostEvent(cpu);
}

bool nativeCommand(unsigned channel,unsigned address,unsigned length,unsigned caller){
    if(caller==regional(0x1c181c,0x1c252cu) && loop.tick>=1190 && loop.tick<1230 &&
       os::env("ROOM_LOOPBACK_ONLY")=="1" && os::env("RTA_NATIVE_MENU_REPLAY")=="all" &&
       os::env("RTA_TEST_LEVEL_MENU")=="1"){
        // Consume the completed frame's notification just before WaitSema.
        Cpu probe{};
        set32(probe.r[3],0x45);
        set32(probe.r[4],ld32(regional(0x6e4060,0x6e6a60u)));
        kernel::handle_syscall(probe,caller);
        std::fprintf(stderr,"[room] level menu poll=%d\n",int(probe.r[2].w[0]));
    }
    if(loop.running && ++loop.commands<=8)std::fprintf(stderr,"[room] disc command %u channel %u length %u caller %x\n",sequence,channel,length,caller);
    using namespace nativeProbe;
    if(discMode || !gameplay || !managed || state!=playing || loadingArea || ld8(layout().online) ||
       channel>=16 || !length || length>53 || address<0x100000 || address>0x02000000-64 ||
       privateSave.owner!=4 || importSignal.owner!=4)return false;
    const unsigned handler=ld32(layout().table+4*channel);
    const unsigned type=ld8(address);
    unsigned category=0;
    bool localReference=false;
    if(extended && handler==discAddr::inventoryHandler() && channel==ld32(discAddr::inventoryChannel())){
        // Each entry is a verified return PC, subtype and record length.
        struct Inventory {unsigned pc,type,size;};
        const Inventory producers[]={
            {regional(0x1c0480,0x1c1198u),9,3},{regional(0x1c181c,0x1c252cu),9,3},{regional(0x1c33b8,0x1c40d0u),1,8},
            {regional(0x1c559c,0x1c6294u),5,3},{regional(0x1c55d4,0x1c62ccu),9,3},{regional(0x1c5618,0x1c6310u),10,10},
            {regional(0x1c5658,0x1c6350u),4,4},{regional(0x1c5770,0x1c6468u),8,16},{regional(0x1c57ac,0x1c64a4u),6,4},
            {regional(0x1c57f4,0x1c64ecu),7,8},{regional(0x1c5830,0x1c6528u),1,8},{regional(0x1c5870,0x1c6568u),2,8},{regional(0x1c5a0c,0x1c6704u),0,13}
        };
        for(auto entry:producers)
            if(caller==entry.pc && type==entry.type && length==entry.size)category=64;
        if(caller==regional(0x1c5294,0x1c5f8cu) && type==9 && length==3)category=64;
        localReference=type==0 || type==1 || type==2 || type==7;
    }else if(extended && handler==regional(0x1c5d28,0x1c6a20u) && channel==ld32(discAddr::merchantChannel())){
        if((type==0 && length==8 && caller==regional(0x1c603c,0x1c6d5cu)) ||
           (type==1 && length==13 && (caller==regional(0x1ce528,0x1cf260u) || caller==regional(0x1d1370,0x1d20c0u)))){
            category=128;
            localReference=type==0;
        }
    }else if(extended && handler==layout().handler && channel==ld32(layout().selector) &&
             ((caller==regional(0x1de098,0x1dee40u) && type==0 && length==4) ||
              (caller==regional(0x1de0d0,0x1dee78u) && type==13 && length==3) ||
              (caller==regional(0x1de160,0x1def08u) && type==3 && length==2) ||
              (caller==regional(0x1de194,0x1def3cu) && type==4 && length==2) ||
              (caller==regional(0x1de248,0x1deff0u) && type==6 && length==2) ||
              (caller==regional(0x1de280,0x1df028u) && type==8 && length==1) ||
              (caller==regional(0x1de460,0x1df208u) && type==9 && length==1) ||
              (caller==regional(0x1de610,0x1df3b8u) && type==12 && length==1))){
        category=256;
    }else if(handler==regional(0x22ee2c,0x230104u) && channel==ld32(discAddr::dialogChannel())){
        if(caller==regional(0x22fb9c,0x230e74u) && type==0)category=2;
        else if((caller==regional(0x2303f8,0x2316d0u) && type==1 && length==1) ||
                ((caller==regional(0x230398,0x231670u) || caller==regional(0x2303cc,0x2316a4u)) && type==2 && length==2 &&
                 (ld8(address+1)==1 || ld8(address+1)==255)) ||
                ((caller==regional(0x230090,0x231368u) || caller==regional(0x230304,0x2315dcu)) && (type==3 || type==4) && length==1))
            category=4;
    }else if(handler==layout().handler && channel==ld32(layout().selector) &&
             caller==regional(0x1de5dc,0x1df384u) && type==11 && length==4){
        // The local producer counts only its four-byte header. Include the
        // trailing destination through its terminator for comparison.
        while(length<53 && ld8(address+length))++length;
        if(length==53 || length==4)return false;
        // The online producer at 1D9250 uses subtype 7 and one header
        // byte instead of four. Only a local destination can authorize it.
        if(ld32(layout().cases+7*4)!=regional(0x1d9004,0x1d9d14u))return false;
        length-=2;
        category=8;
    }
    if(!category){
        traceLocalProducer(caller,handler,type,length);
        return false;
    }
    unsigned char packet[55]={static_cast<unsigned char>(channel),static_cast<unsigned char>(length)};
    const unsigned wireType=category==8?7:type;
    packet[2]=static_cast<unsigned char>(wireType);
    const unsigned tail=address+(category==8?4:1);
    std::memcpy(packet+3,g_ram+tail,length-1);
    // Never transmit the local object word. Restore it before comparison
    // so the guest can only dispatch the object its game already selected.
    if(localReference)std::memset(packet+6,0,4);
    // The first (neutral) exchange is reserved for negotiation and fixtures.
    // Suppress the matching guest producer even if its timing differs from
    // the host. The ordered receiver is the only dispatch site on the guest.
    if(sequence && hostEvents && category==128 && type==0 && ld16(address+2)==0 &&
       encodeMerchant(packet,ld32(address+4)) && hostCategory(packet)==128){
        if(localSeat)return true;
        if(!hostRecord(true,packet))nativeEvents.fetch_or(16);
        else nativeEvents.fetch_or(128);
        // The original local record already contains the correct reference.
        return false;
    }
    bool publish=sequence && hostEvents && category!=128 && hostCategory(packet)==category;
    if(publish && localSeat)return true;
    if(sequence && !publish)traceLocalProducer(caller,handler,type,length);
    if(!(publish?hostRecord(true,packet):callLauncher(9,0,0,packet)) || packet[0]!=channel || packet[1]!=length || packet[2]!=wireType){
        nativeEvents.fetch_or(16);return false;
    }
    if(localReference)std::memcpy(packet+6,g_ram+address+4,4);
    // Only a dialogue direction can be corrected. The other records must
    // match the local producer exactly, including the local destination.
    const bool direction=category==4 && type==2;
    if(direction ? (packet[3]!=1 && packet[3]!=255) : std::memcmp(packet+3,g_ram+tail,length-1)!=0){
        nativeEvents.fetch_or(16);return false;
    }
    // Unpack using the original online ring reader, stopping just before
    // jalr. The original call site below the hook dispatches exactly once.
    constexpr unsigned ring=0x01ffe000, data=ring+64;
    Preserve<128> scratch(ring);
    std::memcpy(g_ram+ring,packet,length+2);
    Cpu cpu{};
    set32(cpu.r[18],ring-0x24a0);
    set32(cpu.r[19],length+2);
    set32(cpu.r[20],data);
    set32(cpu.r[21],layout().table);
    if(!interpretRoomSlice(cpu,regional(0x13acc0,0x13acd0u),regional(0x13ad24,0x13ad34u),0x20bf3a9d,0) ||
       cpu.r[3].w[0]!=handler || cpu.r[16].w[0]!=length ||
       std::memcmp(g_ram+data,packet+2,length)){
        nativeEvents.fetch_or(16);return false;
    }
    std::memcpy(g_ram+address,g_ram+data,length);
    // Local 18CB80 also clears this byte. The online handler at 1D9004
    // shares the other transition writes and reads a terminated string.
    if(category==8)st8(regional(0x44f208,0x450b08u),0);
    nativeEvents.fetch_or(category);
    std::fprintf(stderr,"[room] native gameplay input %u channel %u command %u\n",sequence,channel,wireType);
    return false;
}

// Apply the validated handler result only after restoring the pre-browser
// checkpoint. All pointers come from this machine, never from the sender.
void finishNativeSave(){
    using namespace nativeProbe;
    const unsigned player=privateSave.owner;
    if(!nativeProbe::live)return;
    nativeStatus=NativeStatus::skipped;
    if(discMode){
        if(applyDiscSaveExit(player,privateSave.command)){
            nativeStatus=NativeStatus::applied;
            std::fprintf(stderr,"[room] disc save exit applied P%u\n",player+1);
        }else std::fprintf(stderr,"[room] disc save exit rejected P%u\n",player+1);
        return;
    }
    if(player>=seats || !privateSave.command[0] || ld8(layout().online))return;
    const unsigned record=layout().record+player*0x4c30;
    const unsigned actor=ld32(record+0x43d8);
    if(actor<0x100000 || actor>0x01fffff0 || (actor&3))return;
    ExitResult result{ld32(actor+12),0};
    if(!run(privateSave.command,true,player,true,&result)){
        std::fprintf(stderr,"[room] native save exit skipped, using fallback\n");
        return;
    }
    st32(actor+12,result.flags);
    st8(record+0x4bc8,result.delay);
    nativeStatus=NativeStatus::applied;
    std::fprintf(stderr,"[room] native save exit applied P%u\n",player+1);
}

static int previousReload=-1;
static void endReload(){
    if(previousReload>=0)st8(regional(0x4f8f28,0x4fa828u),previousReload);
    previousReload=-1;
}
void close() {
    if(loop.campaignStarted)ps2::reset_active_world();
    hostAuthority=false;
    endReload();
    retiredGuests=crashedGuests=parkedGuests=0;
    returningGuest=false;
    campaign.clear();
    worldDefeats.clear();

    lobbyState={};
    fifthLocalView(false);
    if(kernel::threadChanged==switchExtraThread){
        switchExtraThread(0);kernel::threadChanged=nullptr;
    }
    five::reset();
    nativeProbe::extras={};
    nativeProbe::gateReplay={};
    nativeProbe::wipeReplay={};
    fifth::needPartyFloor.store(false);
    survivor=4;
    useUsSimulation=champions::room::usTiming=false;
    nativeProbe::discMode=false;
    loop.seeded=loop.campaignStarted=false;
    areaKey=0;
    resetDiscLoop();
    resetLoot();
    battle::clear();
    nativeProbe::intent=nativeProbe::items=nativeProbe::worldLoot=nativeProbe::drops=nativeProbe::combat=nativeProbe::loot=nativeProbe::gold=nativeProbe::controllers=nativeProbe::datagrams=nativeProbe::hostEvents=nativeProbe::live=nativeProbe::gameplay=nativeProbe::extended=false;
    nativeEvents=0;
    nativeStatus=NativeStatus::off;
    privateSave.clear();
    saveAccess.resetBrowser();
    if(managed && bridge!=INVALID_HANDLE_VALUE)callLauncher(5);
    loadingArea=false;
    checkpointDue=false;
    for(auto& peerData:siblings)peerData.clear();
    managed=false;seats=2;occupied=invitation=localSeat=0;
    enteringCode=false;codeKeys.clear();
    enteringAddress = false;
    pastedIP = 0;
    release(peer);
    release(listener);
    state = idle;
    endpoint.clear();
}
void host() {
    close();
    hosting = true;
    if (!startup())
        return fail();
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
#ifdef _WIN32
    BOOL exclusive = TRUE;
    if (listener == INVALID_SOCKET ||
        setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&exclusive, sizeof(exclusive)) ||
#else
    if (listener == INVALID_SOCKET ||
#endif
        !nonblocking(listener, true) || bind(listener, (sockaddr *)&a, sizeof(a)) || listen(listener, 1))
        return fail();
    state = waiting;
    char name[256]{};
    addrinfo hints{}, *list = nullptr;
    hints.ai_family = AF_INET;
    if (!gethostname(name, sizeof(name)) && !getaddrinfo(name, nullptr, &hints, &list)) {
        for (auto *i = list; i; i = i->ai_next) {
            auto ip = ((sockaddr_in *)i->ai_addr)->sin_addr;
            unsigned v = ntohl(ip.s_addr);
            if ((v >> 24) == 10 || (v >> 16) == 0xc0a8 || (v >> 20) == 0xac1) {
                endpoint = inet_ntoa(ip);
                break;
            }
        }
        freeaddrinfo(list);
    }
    std::fprintf(stderr, "[room] waiting on TCP %u\n", port);
}
// Start exchanging neutral pad samples at the same vblank phase on each PC.
void align(unsigned long long frame) {
    if (state == aligning && frame % 16 == 0) {
        importSignal={};
        const bool expanded=five::active && !os::env("RTA_NATIVE_PARTY").empty();
        saveAccess.enter(localSeat,seats,expanded?five::local+1:0);
        state = playing;
        std::fprintf(stderr,"[room] barrier at frame %llu\n",frame);
    }
}
void join(const std::string &ip) {
    close();
    hosting = false;
    localSeat = 1;
    if (!startup())
        return fail();
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1 || !privateAddress(a.sin_addr))
        return fail();
    peer = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (peer == INVALID_SOCKET || !nonblocking(peer, true))
        return fail();
    if (connect(peer, (sockaddr *)&a, sizeof(a)) &&
#ifdef _WIN32
        WSAGetLastError() != WSAEWOULDBLOCK)
#else
        errno != EINPROGRESS)
#endif
        return fail();
    state = connecting;
    deadline = GetTickCount64() + 30000;
}
// The server freezes membership before it gives the peers encryption keys.
// Keep controller negotiation stopped until everyone commits a character.
bool Lobby::ready() const {
    if(!occupied || occupied>((relayCapacity==five::capacity || lobbyWidth==8) && (!con || !os::env("RTA_NATIVE_PARTY").empty()) && mode<=1?five::capacity:4u) || character.empty())return false;
    if(con){
        if(mode>1 || con!=conProtocol())return false;
        for(unsigned i=0;i<occupied;++i)if(cards[i][6]!=con)return false;
    }
    if(occupied==1 && (!hosting || localSeat || mode>=3))return false;
    for(unsigned i=0;i<occupied;++i)if(!cards[i][0])return false;
    return true;
}
void startingItem(unsigned variant,unsigned base,unsigned item){
    if(item && variant)itemCollection().applyStartingItem(variant,base,g_ram+item);
}

static bool validHero(const std::string &s){
    if(s.size()!=0x4c30)return false;
    auto n=s.find(char(0));
    unsigned job,race;
    std::memcpy(&job,s.data()+0x50,4);
    std::memcpy(&race,s.data()+0x54,4);
    return n && n<32 && s.find('%')>=n && job<7 && race<12 && s[0x58]!=0 &&
           validCharacter(reinterpret_cast<const unsigned char*>(s.data()),false);
}
// The service relays seven bytes per card. Leave the compatibility
// class in byte 0 and use the reserved byte 5 for the class slot.
static unsigned lobbyClass(const std::string &row){
    if(row.size()!=0x4c30)return 0;
    unsigned tag;
    std::memcpy(&tag,row.data()+skills::classOffset,sizeof tag);
    auto id=skills::registry().identity((unsigned char)row[80],tag);
    return id>=8?id:0;
}
bool Lobby::select(std::string row){
    if(!validHero(row))return false;
    auto check=row;
    if(!discCharacter(check,true) || !discCharacter(check,false) || check!=row)return false;
    character=std::move(row);
    std::fprintf(stderr,"[room] lobby character selected class %u level %u\n",unsigned(character[0x50]),unsigned((unsigned char)character[0x58]));
    return true;
}
static bool menuCall(unsigned pc,unsigned arg=0,unsigned *result=nullptr){
    constexpr unsigned top=0x1fff000;
    nativeProbe::Preserve<0x8000> stack(top-0x8000);
    Cpu c{};c.budget=4000000;
    set32(c.r[29],top);set32(c.r[31],0x100000);set32(c.r[4],arg);
    call(c,pc,0);
    if(result)*result=c.r[2].w[0];
    return c.pc==0x100000;
}
unsigned Lobby::unlocked() const{
    // Original difficulty check at 1E1A88. The online campaign config
    // and card validator currently support through Champion.
    unsigned limit=0;
    return menuCall(regional(0x1ec448,0x1ed1c0u),0,&limit)?std::min(limit,3u):0;
}
bool Lobby::campaignReady() const{
    // Keep both peers on the same confirmed tick through pad discovery
    // (174A10 polls every 60 frames). Launching as soon as the clock is
    // seeded can open Pause on entry. Three polls passed both campaign tests.
    constexpr unsigned startupTicks=3*60;
    return committed && mode<=1 && state==playing && loop.seeded &&
           nativeProbe::session.played>startupTicks;
}
bool Lobby::openImport(){
    if(!active || locked || creating || importing || state==playing ||
       ld32(discAddr::browser())!=0xffffffffu || ld32(regional(0x88d3c8,0x88fdc8u)) || ld32(regional(0x88d3c0,0x88fdc0u)))return false;
    // Same entry as the character creator at 2261E0, using the local pad.
    st32(discAddr::versus(),0);st32(discAddr::arena(),0);st32(discAddr::arenaState(),0);
    importing=menuCall(regional(0x2180b4,0x218ce0u)) && ld32(discAddr::browser())==9;
    return importing;
}
bool Lobby::create(){
    if(!active || locked || creating || state==playing)return false;
    st32(discAddr::players(),1);st32(discAddr::versus(),0);st32(discAddr::arena(),0);st32(discAddr::arenaState(),0);
    st32(discAddr::difficulty(),1);
    creating=true;
    stage(false);
    if(state==failed)return false;
    if(!menuCall(regional(0x1e3ba0,0x1e4964u))){creating=false;return false;}
    return true;
}
bool Lobby::finishCreation(bool cancelled){
    creating=false;
    if(!cancelled){
        // The local game normally materializes new characters at 321024.
        // Do that now and use the card writer to remove live pointers.
        bool ok=menuCall(regional(0x2247ec,0x225998u)) && menuCall(regional(0x216c80,0x2178b0u)) &&
            select(std::string(reinterpret_cast<char*>(g_ram+regional(0x879ec0,0x87c8c0u)),0x4c30));
        std::fprintf(stderr,"[room] lobby creation %s\n",ok?"ready":"rejected");
    }
    st32(regional(0x4f6b78,0x4f8478u),1);st32(regional(0x4f6b7c,0x4f847cu),regional(0x4f6bf8,0x4f84f8u));
    st8(regional(0x4fdc70,0x4ff570u),0);
    return true;
}
bool Lobby::launch(){
    // The title validates against each console's local unlocks. The room
    // uses the host's checked choice, even on a guest with a fresh card.
    if(mode<=1)st32(discAddr::difficulty(),mode==1?(unsigned char)campaign[0x6c]:newDifficulty);
    committed=false;
    if(!active || !nativeProbe::discMode || seats<1 || seats>4){fail();return false;}
    // A guest never inherits the host's local run identifier.
    if(localSeat || mode!=1)ps2::reset_active_world();
    std::string rows[five::limit];
    const unsigned count=five::active?five::capacity:seats;
    for(unsigned i=0;i<count;++i){
        rows[i]=i==(five::active?five::local:localSeat)?character:std::string(0x4c30,0);
        if(!exchangeCharacter(i,rows[i]))return false;
        if(!validHero(rows[i]) ||
           rows[i][0x50]+1!=cards[i][0] || (unsigned char)rows[i][0x58]!=cards[i][1] ||
           rows[i][0x54]!=cards[i][2] || lobbyClass(rows[i])!=cards[i][5]){fail();return false;}
    }
    if(five::active){
        for(unsigned k=0;k<count-4;++k)five::install(rows[five::omitted(k)],k);
        if(five::local<3)five::install(rows[3],4);
        for(auto& bank:five::parkedMotion)std::memset(bank.bytes,0,sizeof bank.bytes);
        nativeProbe::extras={};
        const bool expanded=!os::env("RTA_NATIVE_PARTY").empty() && lobbyWidth==8;
        const bool writable=os::env("RTA_NATIVE_PARTY_SAVES")=="1" && os::env("RTA_READONLY")=="0";
        if(!expanded || !nativeProbe::profile() || (!writable && os::env("RTA_READONLY")!="1")){
            std::fprintf(stderr,"[room] Unsupported native party configuration\n");
            fail();return false;
        }
        for(unsigned i=4;i<count;++i){
            auto& actor=nativeProbe::extras[i-4];
            actor.index=i;
            std::memcpy(actor.hero,rows[i].data(),sizeof actor.hero);
            actor.enabled=true;
        }
        std::fprintf(stderr,"[room] five seats P%u native=%u remote=P%u\n",five::local+1,localSeat+1,five::remoteIndex()+1);
    }
    st32(discAddr::players(),seats);
    for(unsigned i=0;i<seats;++i){
        unsigned base=discAddr::party()+i*0x4c30;
        std::memcpy(g_ram+base,rows[i].data(),0x4c30);
        if(ld32(base+0xac)==0)st32(base+0xac,ld32(base+0xb0));
        if(!menuCall(regional(0x216ea8,0x217ad8u),i)){fail();return false;}
        st8(base+0x4c24,mode==3?i:0);
        if(!menuCall(regional(0x1be1d8,0x1beef8u),i)){fail();return false;}
    }
    // Continue at the original successful end of character selection.
    st8(regional(0x8e2c01,0x8e5601u),0);st32(regional(0x4fbbd8,0x4fd4d8u),0);
    std::fprintf(stderr,"[room] lobby installed %u characters mode %u\n",count,mode);
    return true;
}
void stage(bool start){
    if(state!=staging && state!=waiting && state!=approve)return;
    auto &s=lobbyState;
    unsigned char message[32+7*4]{};
    if(start && s.ready())std::fprintf(stderr,"[room] lobby start seats %u ready %d host %d mode %u\n",occupied,int(s.ready()),int(hosting),s.mode);
    message[0]=s.mode;
    // Advertise only a locally prepared campaign matching the host's current selection.
    message[7]=hosting || (s.mode<=1 && s.con==s.conProtocol()) ? s.con : 0;
    message[4]=s.creating;
    if(hosting && s.mode==0)message[5]=1+s.newDifficulty;
    if(hosting && s.mode==1 && campaign.size()==0x4bc78)
        message[5]=1+(unsigned char)campaign[0x6c];
    if(!s.character.empty()){
        message[1]=s.character[0x50]+1;message[2]=s.character[0x58];message[3]=s.character[0x54];
        message[6]=lobbyClass(s.character);
    }

    const unsigned action=start && hosting && s.ready()?(s.soloStart==2 && occupied==1?2:1):0;
    if(!callLauncher(14,action,0,message) ||
       message[1]>3 || message[0]>3){
        const bool party=s.con!=0;
        fail();
        if(party)lobbyState.conStatus=12;
        return;
    }
    s.nameBridge=message[31]==1;
    if(message[0]==3)return;
    if(action==2 && message[0]==2)std::fprintf(stderr,"[room] local solo start confirmed\n");
    s.soloStart=hosting && occupied==1 && message[0]==0?message[30]:0;
    if(!hosting){
        s.mode=message[1];
        s.con=message[8];
    }
    if(message[30]>=10){
        s.conStatus=message[30];
        s.locked=true;
        if(s.conStatus!=10){fail();lobbyState.conStatus=message[30];}
        return;
    }
    if(message[0]==2 && s.mode!=message[1]){fail();return;}
    s.locked=message[0]!=0;
    std::memcpy(s.cards,message+2,28);
    std::memcpy(s.cards[4],message+32,7*(s.lobbyWidth-4));
    if(message[0]!=2 || state!=staging)return;
    if(s.con)std::fprintf(stderr,"[room] native CON commit %u P%u ready %u cards %u/%u difficulty %u seats %u\n",
        s.con,localSeat+1,unsigned(s.ready()),s.cards[0][6],s.cards[1][6],s.cards[0][4],occupied);
    if(!s.ready() || (s.mode==1 && hosting && !validCampaign(campaign))){fail();return;}
    const unsigned value=s.cards[0][4];
    if(s.mode==0){
        if(value<2 || value>4 || (hosting && (value!=1+s.newDifficulty || s.newDifficulty>s.unlocked()))){
            fail();return;
        }
        s.newDifficulty=value-1;
    }else if(s.mode==1 && (!value || value>4)){
        fail();return;
    }
    s.committed=true;
    if(s.mode==1)state=needTrust;
    else state=aligning;
}
void poll() {
    if(managed){
        if(state==transferring){
            if(!callLauncher(13,0,0,reinterpret_cast<unsigned char*>(campaign.data())))fail();
            return;
        }
        if(state==aligning || state==playing || state==staging)return;
        if(state==needTrust && lobbyState.active){
            if(campaign.empty())return;
            state=aligning;
        }else if(!callLauncher(2)){fail();return;}
        if(state==aligning && !campaign.empty()){
            if(!managed || !supportsCampaign() || campaign.size()!=0x4bc78 ||
               (!localSeat && !validCampaign(campaign))){fail();return;}
            if(!localSeat){
                clearCampaignParty(campaign);
                if(!ps2::campaign::transferDefeats(campaign,worldDefeats,true)){fail();return;}
            }
            if(!callLauncher(12,0,0,reinterpret_cast<unsigned char*>(campaign.data()))){fail();return;}
            transferPercent=0;
            state=transferring;
        }
        return;
    }
    if (state == waiting) {
        sockaddr_in a{};
#ifdef _WIN32
        int len = sizeof(a);
#else
        socklen_t len = sizeof(a);
#endif
        peer = accept(listener, (sockaddr *)&a, &len);
        if (peer == INVALID_SOCKET) {
            if (WSAGetLastError() != WSAEWOULDBLOCK)
                fail();
            return;
        }
        if (!privateAddress(a.sin_addr)) {
            release(peer);
            return;
        }
        endpoint = inet_ntoa(a.sin_addr);
        state = approve;
        deadline = GetTickCount64() + 30000;
        std::fprintf(stderr, "[room] approval requested\n");
    }
    if (state != connecting && state != approve)
        return;
    if (GetTickCount64() > deadline)
        return fail(timeoutProblem);
#ifdef _WIN32
    WSAPOLLFD p{peer, POLLRDNORM, 0};
    int ready=WSAPoll(&p,1,0);
#else
    pollfd p{peer,POLLRDNORM,0};
    int ready=::poll(&p,1,0);
#endif
    if (ready < 0 || (p.revents & (POLLERR | POLLHUP | POLLNVAL)))
        return fail();
    if (!(p.revents & POLLRDNORM))
        return;
    char greeting[4];
    int n = recv(peer, greeting, 4, MSG_PEEK);
    if (n <= 0 || state == approve)
        return fail();
    if (n < 4)
        return;
    if (std::memcmp(greeting, "CR02", 4) || recv(peer, greeting, 4, 0) != 4)
        return fail();
    start();
}
void acceptGuest() {
    if (state != approve)
        return;
    if(managed){
        if(!callLauncher(3))fail();
        return;
    }
    if (send(peer, "CR02", 4, sendFlags) != 4)
        return fail();
    start();
}
bool exchange(unsigned char *local, unsigned char *remote) {
    unsigned char tx[12], rx[12];
    std::memcpy(tx, &sequence, 4);
    std::memcpy(tx + 4, local, 8);
    auto until = GetTickCount64() + 3000;
    for (int i = 0; i < 12;) {
        int n = send(peer, (char *)tx + i, 12 - i, sendFlags);
        if (n <= 0 || GetTickCount64() > until)
            return false;
        i += n;
    }
    for (int i = 0; i < 12;) {
        int n = recv(peer, (char *)rx + i, 12 - i, 0);
        if (n <= 0 || GetTickCount64() > until)
            return false;
        i += n;
    }
    if (std::memcmp(rx, tx, 4))
        return false;
    std::memcpy(remote, rx + 4, 8);
    if (++sequence % 300 == 0)
        std::fprintf(stderr, "[room] exchanged %u inputs\n", sequence);
    return true;
}
static bool loadDiscCampaign(unsigned sp){
    const unsigned image=regional(0x895580,0x897f80u);
    if(!validCampaign(campaign) || !disc::restore_defeats(worldDefeats))return false;
    auto invoke=[&](unsigned entry,unsigned arg){
        Cpu c{};c.budget=4000000;
        set32(c.r[29],sp);set32(c.r[31],0x100000);set32(c.r[4],arg);
        call(c,entry,0);
        return c.pc==0x100000;
    };
    // Use the card writer's pointer fixups on each newly selected character.
    for(unsigned i=0;i<seats;++i){
        if(!invoke(regional(0x216c80,0x2178b0u),i))return false;
        auto row=campaign.data()+firstPlayer+i*playerStride;
        if(i>=unsigned((unsigned char)campaign[0x6a]))std::memcpy(row,campaign.data()+firstPlayer,14);
        std::memcpy(row+14,g_ram+regional(0x879ec0,0x87c8c0u)+i*0x4c30,0x4c30);
    }
    // Discard any unused rows even if a sender left stale records there.
    std::memset(campaign.data()+firstPlayer+seats*playerStride,0,(4-seats)*playerStride);
    std::memcpy(g_ram+image,campaign.data(),campaign.size());
    st16(image+0x6a,seats);st32(image+0x31c,seats);
    // Follow the reload branch of 2195A8 without mounting a guest card.
    previousReload=ld8(regional(0x4f8f28,0x4fa828u));
    st8(regional(0x4f8f28,0x4fa828u),1);
    st32(regional(0x41b4f8,0x41cdf8u),0);st8(regional(0x4d8a08,0x4da308u),1);st8(regional(0x4039c0,0x4052c0u),1);
    if(!invoke(regional(0x221d60,0x222edcu),0) || ld32(discAddr::players())!=seats ||
       // The disc reads difficulty at +0x6c and a separate signed halfword at +0x6e.
       ld32(discAddr::difficulty())!=ld8(image+0x6c) ||
       std::strncmp(reinterpret_cast<const char*>(g_ram+destinationAddress),campaign.c_str(),9))return false;
    std::fprintf(stderr,"[room] disc restored campaign %s difficulty %u players %u\n",
                 campaign.c_str(),ld32(discAddr::difficulty()),seats);
    campaign.clear();
    return true;
}
// saveEndConfig has just ORed the earned flag into this console's config.
// The normal automatic card write remains private, just like any other
// unconfirmed write. Never accept an unlock from a packet or a loaded world.
void campaignComplete(){
    unsigned earned=ld32(discAddr::difficulty());
    if(!campaign::kelethin.selected && earned>=1 && earned<=3 &&
       !ld32(discAddr::arena()) && !ld32(discAddr::versus()) &&
       (ld32(regional(0x4f8f38,0x4fa838u))&(4u<<earned)))
        comfort::playClock.completed=earned;
    if(state!=playing || !nativeProbe::discMode || !loop.campaignStarted ||
       !saveAccess.network || localSeat>=seats || seats<1 || seats>4 ||
       ld32(discAddr::versus()) || ld32(discAddr::arena()) || ld32(discAddr::arenaState()))return;
    unsigned difficulty=ld32(discAddr::difficulty());
    if(difficulty<1 || difficulty>3)return;
    unsigned bit=4u<<difficulty;
    if(!(ld32(regional(0x4f8f38,0x4fa838u))&bit))return;
    if(iop::sio2::record_completion(bit,g_ram+regional(0x4f8f38,0x4fa838u)))
        std::fprintf(stderr,"[room] P%u campaign difficulty %u completion queued for local save\n",localSeat+1,difficulty);
}
// 1E18EC selects Play Missions, Arena Co-op or Arena Versus. The
// scramble menu forces one player at 1E1990. It is not a room launch.
static bool startDiscCampaign(){
    using namespace nativeProbe;
    if(!loopExperiment() || loop.campaignStarted || !loop.seeded)return campaign.empty();
    loop.campaignStarted=true;
    const unsigned versus=ld32(discAddr::versus()), arena=ld32(discAddr::arena());
    if(ld32(discAddr::players())!=seats || ld32(discAddr::arenaState()) || versus>arena || arena>1 || (arena && !campaign.empty()))return campaign.empty();
    auto hub=[](){return !std::memcmp(g_ram+destinationAddress,"hub",4) ||
                         !std::memcmp(g_ram+destinationAddress,"hub2",5);};
    if(!arena && !hub())return campaign.empty();
    const unsigned difficulty=ld32(discAddr::difficulty());
    if(difficulty>3)return false;
    const unsigned top=0x1fff000, config=discAddr::config(), launch=regional(0x402b90,0x404490u);
    Preserve<4096> stack(top-4096);
    Preserve<8> settings(config);
    Preserve<4> header(launch+0xa0), selection(launch+0xf4);
    Preserve<1> online(layout().online);
    st8(layout().online,1);
    st8(config+2,difficulty);st8(config+5,ld8(regional(0x4f8408,0x4f9d08u)));st8(config+7,seats);
    auto run=[&](unsigned mode){
        // The menu has already selected the progress index via 1E204C.
        // Reuse it instead of querying the local card a second time.
        unsigned index=ld32(regional(0x4f7110,0x4f8a10u));
        if((mode==2 && index>=10) || (mode==1 && !ld16(regional(0x503886,0x505186u))))return false;
        st32(launch+0xf4,index);
        st8(config+3,mode);
        Cpu c{};c.budget=100000;
        set32(c.r[29],top);set32(c.r[5],config);set32(c.r[16],launch);
        if(!interpretRoomSlice(c,regional(0x135408,0x135418u),regional(0x135424,0x135434u),0x8fad4b72,0) ||
           !interpretRoomSlice(c,regional(0x137464,0x137474u),regional(0x1375a4,0x1375b4u),regional(0xe678207b,0x2e19aec5u),0) ||
           ld32(discAddr::difficulty())!=difficulty || ld32(discAddr::versus())!=(mode==2) ||
           ld32(discAddr::arena())!=(mode!=0) || ld32(discAddr::arenaState()))return false;
        if(!mode)return hub();
        // 304BC8 uses seven co-op maps or ten progress-selected maps.
        for(unsigned i=0;i<(mode==1?7u:10u);++i){
            unsigned name=ld32((mode==1?regional(0x503798,0x505098u):regional(0x5037b8,0x5050b8u))+4*i);
            if(name>=regional(0x551c60,0x5541d0u) && name<=regional(0x551cd0,0x554240u) &&
               !std::strncmp(reinterpret_cast<const char*>(g_ram+destinationAddress),
                             reinterpret_cast<const char*>(g_ram+name),16))return true;
        }
        return false;
    };
    if(!run(arena+versus))return false;
    if(!arena){
        // NetLaunch continues after the destination store. 21F144(1)
        // initializes the transient level image, leaving the already installed
        // player records alone. The next block installs the network roster,
        // which the room has already done at session startup.
        constexpr unsigned sp=top-0x2000;
        Preserve<0x8400> launchFrame(top-0x8400);
        Cpu init{};init.budget=2000000;
        set32(init.r[29],sp);set32(init.r[2],seats);
        if(!interpretRoomSlice(init,regional(0x1375a4,0x1375b4u),regional(0x1375e0,0x1375f0u),regional(0x64a15b2d,0xa068f487u),0))return false;
        if(!campaign.empty())return loadDiscCampaign(sp);
        auto reportProgress=[&](){
            // Query the disc's own Available, Complete and alignment predicates.
            // No inferred unlocks and no copying leader progress into guests.
            auto query=[&](unsigned address,unsigned mission=0){
                Cpu q{};q.budget=10000;
                set32(q.r[29],sp);set32(q.r[31],0x100000);
                set32(q.r[4],difficulty);set32(q.r[5],mission);
                call(q,address,0);
                return q.pc==0x100000?q.r[2].w[0]:~0u;
            };
            unsigned available=0,complete=0;
            for(unsigned i=0;i<13;++i){
                unsigned a=query(regional(0x1bf698,0x1c03b0u),i),b=query(regional(0x1bf730,0x1c0448u),i);
                if(a>1 || b>1)return false;
                available|=a<<i;complete|=b<<i;
            }
            unsigned chosen=query(regional(0x1bf960,0x1c0678u)),evil=query(regional(0x1bf8d8,0x1c05f0u));
            if(chosen==~0u || evil==~0u)return false;
            std::fprintf(stderr,"[room] disc leader difficulty %u alignment %s available %04x complete %04x\n",
                difficulty,!chosen?"neither":evil?"evil":"good",available,complete);
            return true;
        };
        // A diagnostic read must never prevent a valid campaign from starting.
        if(!reportProgress())std::fprintf(stderr,"[room] disc leader progress unavailable\n");
    }
    if(os::env("RTA_FRAME_TEST")=="1" && !arena){
        Preserve<0x51> destination(destinationAddress);
        Preserve<0x18> modes(regional(0x4f7110,0x4f8a10u));
        if(!run(1))return false;
        for(unsigned i=0;i<10;++i){
            st32(regional(0x4f7110,0x4f8a10u),i);
            if(!run(2) || std::strcmp(reinterpret_cast<const char*>(g_ram+destinationAddress),
                                      reinterpret_cast<const char*>(g_ram+ld32(regional(0x5037b8,0x5050b8u)+4*i))))return false;
        }
        std::fprintf(stderr,"[room] disc arena co-op and 10 versus launches verified\n");
        // Exercise the original mission script handlers on temporary
        // progress only. The script sets availability and completion separately.
        auto missionTest=[&](){
            const unsigned first=regional(0x4dd6af,0x4defafu)+13*difficulty;
            Preserve<13> p1(first),p2(first+0x4c30),p3(first+2*0x4c30),p4(first+3*0x4c30);
            constexpr unsigned args=top-512;
            auto script=[&](unsigned address,unsigned value=0,unsigned mission=1){
                Cpu probe{};probe.budget=10000;
                st32(args+4,mission);st32(args+8,value);
                set32(probe.r[5],args);set32(probe.r[29],args);set32(probe.r[31],0x100000);
                call(probe,address,0);
                return probe.pc==0x100000?probe.r[2].w[0]:~0u;
            };
            auto gateway=[&](unsigned address,unsigned index){
                Cpu probe{};probe.budget=10000;
                set32(probe.r[4],index);set32(probe.r[29],args);set32(probe.r[31],0x100000);
                call(probe,address,0);
                return probe.pc==0x100000?probe.r[2].w[0]:~0u;
            };
            // Gateway indices start at zero, while the script uses mission 1.
            // Give P2 a different unlock to check the gateway follows P1.
            for(unsigned j=0;j<4;++j)std::memset(g_ram+first+j*0x4c30,0,13);
            st8(first+0x4c30+2,1);
            if(script(regional(0x1420d0,0x1420e4u),1) || script(regional(0x1420fc,0x142110u))!=1 || script(regional(0x142084,0x142098u))!=0 ||
               script(regional(0x1420a4,0x1420b8u)) || script(regional(0x142084,0x142098u))!=1 || script(regional(0x1420fc,0x142110u))!=1)return false;
            for(unsigned j=0;j<seats;++j)if(ld8(first+1+j*0x4c30)!=3)return false;
            if(gateway(regional(0x2310d4,0x2323acu),1)!=0 || gateway(regional(0x2314c8,0x2327a0u),0)!=0)return false;
            if(script(regional(0x1420d0,0x1420e4u),1,2) || script(regional(0x142084,0x142098u),0,2)!=0)return false;
            return gateway(regional(0x2310d4,0x2323acu),1)==1 && gateway(regional(0x231078,0x232350u),1)==1 &&
                   gateway(regional(0x2310a8,0x232380u),1)==1 && gateway(regional(0x2314c8,0x2327a0u),0)==1;
        };
        if(!missionTest())return false;
        std::fprintf(stderr,"[room] disc mission availability and completion verified\n");
        // Exercise both routes with temporary leader progress. No save
        // game is required and the actual load destination is unchanged.
        Preserve<2> flags(regional(0x4dd70a,0x4df00au));
        Preserve<1> mission(regional(0x4dd6b0,0x4defb0u)+13*difficulty);
        for(unsigned side=0;side<2;++side)for(unsigned route=0;route<2;++route){
            st8(regional(0x4dd70b,0x4df00bu),1u<<difficulty);st8(regional(0x4dd70a,0x4df00au),side<<difficulty);
            st8(regional(0x4dd6b0,0x4defb0u)+13*difficulty,route<<1);
            Cpu probe{};probe.budget=10000;
            set32(probe.r[29],top);set32(probe.r[31],0x100000);
            call(probe,regional(0x1ec300,0x1ed078u),0);
            // CON routes both alignments to Kelethin in the first hub slot.
            const bool secondHub=!lobbyState.con && side && route;
            if(probe.pc!=0x100000 || probe.r[2].w[0]!=discAddr::levels()+8*secondHub)return false;
        }
        std::fprintf(stderr,lobbyState.con?"[room] CON shared hub verified\n":"[room] disc campaign hub and hub2 verified\n");
    }
    std::fprintf(stderr,"[room] disc campaign launch %s difficulty %u players %u\n",
                 reinterpret_cast<const char*>(g_ram+destinationAddress),difficulty,seats);
    return true;
}
void beginArea() {

    if(!managed || state!=playing || loadingArea || !destinationAddress || !ld8(destinationAddress))return;
    fifthLocalView(false);
    onlineChat.disable(false); // travel can resume the same session
    // Exit Multiplayer counts down in 1DBE14, then 1DBE80 returns
    // only this console to the title. Never hold it at a party barrier.
    if(nativeProbe::discMode && (loop.departing & (1u<<localSeat)) &&
       !std::memcmp(g_ram+destinationAddress,"intro",6)){
        std::fprintf(stderr,"[room] disc exit P%u returning to intro\n",localSeat+1);
        close();
        return;
    }
    if(!startDiscCampaign()){
        std::fprintf(stderr,"[room] disc campaign launch failed\n");
        fail(areaProblem);return;
    }
    // Compare the locally resolved destination before committing travel.
    areaKey=2166136261u;
    for(unsigned i=0;i<64;++i){
        unsigned b=ld8(destinationAddress+i);
        if(!b)break;
        areaKey=(areaKey^b)*16777619u;
    }
    std::fprintf(stderr,"[room] input %u requesting area %08x\n",sequence,areaKey);
    if(!callLauncher(6,0,areaKey)){fail(areaProblem);return;}
    resetLoot();
    battle::clear();
    lifecycle::reset();
    loadingArea=true;
}
void finishArea() {

    endReload();
    if(!loadingArea)return;
    // The outgoing area's scheduler owns its actors. Keep the omitted
    // hero's inventory and progression, never its old actor or pad state.
    for(auto& x:nativeProbe::extras)if(x.enabled){
        restoreDefeatedExtra(x);
        nativeProbe::ExtraActor next{};
        next.index=x.index;
        five::scheduledActors[x.index-4]=0;
        next.enabled=true;
        next.inventoryReady=x.inventoryReady;
        next.raceReady=x.raceReady;
        next.gateReturn=x.gateReturn;
        std::memcpy(next.hero,x.hero,sizeof next.hero);
        std::memset(next.hero+0x43d8,0,4);
        x=next;
        five::scheduledActor=0;
    }
    loadingArea=false;
    resetDiscLoop();
    std::fprintf(stderr,"[room] input %u ready for area %08x\n",sequence,areaKey);
    areaSamples=0;
    if(!callLauncher(7,0,areaKey) || (nativeProbe::controllers && !nativeProbe::session.begin())){fail(areaProblem);return;}
    localTick=0;
    std::fprintf(stderr,"[room] input %u resumed area %08x\n",sequence,areaKey);
}
// 1DE46C uses 1BDC98 on the active and saved player records. Only the
// active party is shared. Never compute or send a digest of local saves.
// The original online loop stores the random state plus a running
// accumulator and integer player coordinates in the per-frame ring.
// Run only its arithmetic, never the peer error or disconnect paths.
static bool worldCheck(unsigned &digest){
    constexpr unsigned scratch=0x1ffdf00;
    unsigned count=ld32(discAddr::players());
    if(count!=seats || count<1 || count>4)return false;
    for(unsigned i=0;i<count;++i){
        unsigned actor=ld32(nativeProbe::layout().record+0x4c30*i+17368);
        if(actor && (actor<0x100000 || actor>0x2000000-28 || (actor&3)))return false;
    }
    nativeProbe::Preserve<12> temp(scratch);
    nativeProbe::Preserve<4> counter(discAddr::tick());
    Cpu c{};
    if(!interpretRoomSlice(c,regional(0x13af44,0x13af54u),regional(0x13af74,0x13af84u),regional(0x6344ecb8,0xe6ac59b8u),0))return false;
    st32(scratch+8,c.r[7].w[0]);
    set32(c.r[16],scratch);set32(c.r[21],0x4e0000);
    if(!interpretRoomSlice(c,regional(0x13afa8,0x13afb8u),regional(0x13b020,0x13b030u),regional(0xb196e250,0xefdec750u),0))return false;
    digest=ld32(scratch+8);
    return true;
}

void checkCharacters(){
    unsigned digest;
    if(nativeProbe::intent && worldCheck(digest))
        std::fprintf(stderr,"[room] native world check input %u seed %08x digest %08x\n",
                     sequence,ld32(discAddr::seed()),digest);
    unsigned char hashes[32]{};
    auto& x=nativeProbe::localExtra();
    const bool native=x.enabled && x.actor && !x.stepping;
    for(unsigned i=0;i<(native?five::capacity:seats);++i){
        const unsigned slot=std::min(i,3u);
        const auto row=nativeProbe::layout().record+0x4c30*slot;
        const bool stored=native && (i>=4 ? !(x.localView && i==five::local) : i==3 && x.localView);
        nativeProbe::Preserve<0x4c30> original(row);
        if(stored)std::memcpy(g_ram+row,i==3?x.hero:nativeProbe::extras[i-4].hero,sizeof x.hero);
        Cpu cpu{};
        cpu.budget=100000;
        set32(cpu.r[4],slot);
        set32(cpu.r[5],row);
        set32(cpu.r[31],0x100000);
        call(cpu,regional(0x1bdc98,0x1be9b8u),0);
        if(cpu.pc!=0x100000)return;
        std::memcpy(hashes+4*i,&cpu.r[2].w[0],4);
    }
    if(seats>1 && callLauncher(10,0,0,hashes)){
        if(!(crashedGuests&~retiredGuests) && saveAccess.survivorCheck(hashes[0]==1 && !hashes[1]))
            std::fprintf(stderr,"[room] survivor saves verified P%u input=%u area=%08x absent=%x\n",
                         participant(),sequence,areaKey,parkedGuests|retiredGuests);
        if(!hashes[0])return;
        if(hashes[0]>1 || hashes[1]){
            std::fprintf(stderr,"[room] divergent character mask %u tick %u area %08x input %u\n",unsigned(hashes[1]),loop.tick,areaKey,sequence);
            if(saveAccess.stagedSave() && saveAccess.permitted)saveAccess.interrupted=true;
            nativeEvents.fetch_or(512);
        }
        else nativeEvents.fetch_and(~512u);
        std::fprintf(stderr,"[room] character check mismatch mask %u\n",unsigned(hashes[1]));
    }
}
static bool testWorldCheck(unsigned obj){
    const unsigned first=nativeProbe::layout().record+17368;
    nativeProbe::Preserve<4> count(discAddr::players()),a(first),b(first+0x4c30),
        c(first+2*0x4c30),d(first+3*0x4c30);
    nativeProbe::Preserve<12> xyz(obj+16);
    st32(discAddr::players(),seats);
    st32(obj+16,0x40a00000);st32(obj+20,0xc0000000);st32(obj+24,0x40400000);
    for(unsigned i=0;i<seats;++i)st32(first+0x4c30*i,obj);
    unsigned before=ld32(discAddr::tick()),digest=0;
    bool ok=worldCheck(digest) && ld32(discAddr::tick())==before &&
        digest==ld32(discAddr::seed())+ld32(regional(0x4027c0,0x4040c0u))+6*seats;
    std::fprintf(stderr,"[room] native world arithmetic %u mask %x digest %08x expected %08x\n",
        unsigned(ok),nativeProbe::session.localMask,digest,ld32(discAddr::seed())+ld32(regional(0x4027c0,0x4040c0u))+6*seats);
    return ok;
}

static bool testNativeRoll(unsigned obj,const unsigned char *a,const unsigned char *b){
    constexpr unsigned sp=0x1ff9000,parent=sp+752;
    nativeProbe::Preserve<1200> stack(sp);
    Cpu c{};
    st32(sp+696,padEntry);st32(parent+64,frameTag);st32(parent+68,parent+eventFrame);
    st32(parent+72,rollEvent);st8(parent+77,worldCommand);
    set32(c.r[29],sp);
    auto queue=[&](){
        std::memcpy(preview.emplace_back().bytes,a,55);
        std::memcpy(preview.emplace_back().bytes,b,55);
    };
    bool ok=true;
    for(unsigned site:{0x101198u,0x10135cu,0x1014ccu,0x10180cu}){
        set32(c.r[31],site);set32(c.r[4],584);
        unsigned desc=rollDescriptor(c,site);
        if(!desc)return false;
        std::memcpy(g_ram+desc,g_ram+obj+328,72);
        st16(desc+4,7);st8(desc+32,3);st16(desc+36,16);st32(desc+40,123);
        queue();
        unsigned char first[55]{},last[55]{};
        st32(desc+40,124); // same pickup key, different modifier payload
        ok=ok && itemAllocate(c) && preview.size()==2 && readEvent(first) && readEvent(last) &&
            !std::memcmp(first,a,55) && !std::memcmp(last,b,55);
        if(!ok)break;
        queue();
        st32(desc+40,123);
        ok=!itemAllocate(c);
        set32(c.r[31],site==0x101198?0x101238:site==0x10135c?0x1013fc:site==0x1014cc?0x101568:0x1018b0);
        set32(c.r[4],obj);set32(c.r[5],sp+600);set32(c.r[10],1089);set32(c.r[11],desc);
        itemConstruct(c);
        ok=ok && preview.empty() && ground.size()==1 && ground.front().id==1 && serial==1 &&
            !std::memcmp(g_ram+sp+600,b+36,12);
        resetLoot();
        if(!ok)break;
    }
    resetLoot();
    return ok;
}

// Both discs wait for the preceding draw list in the main presentation
// pass. A lost notification here holds the same confirmed input forever.
// Leave all simulation, loading, and other semaphore waits alone.
static void checkDrawWait(){
    const unsigned sema=ld32(regional(0x6e4060,0x6e6a60u));
    auto waiter=[&](bool wake){
        return kernel::sole_sema_waiter(sema,regional(0x16c8f8,0x16c9e0u),regional(0x19dadc,0x19e3ecu),wake);
    };
    if(!waiter(false))return;
    const auto flags=regional(0x41b4d8,0x41cdd8u);
    const unsigned pending=ld32(flags+4),stage=ld8(regional(0x6f4130,0x6f6b30u));
    // The disc's VIF0/VIF1/GIF handlers own list advancement. Never
    // acknowledge a transfer that can still produce its own interrupt.
    for(unsigned ch=0;ch<3;++ch)
        if(dmac::read(0x10008000+ch*0x1000)&0x100)return;
    if(scheduled_at(hw::kEventGsFinish)!=UINT64_MAX || (gs::read_privileged(0x12001000)&2) ||
       (hw::intc_stat_raw()&1) || (hw::dmac_stat_raw()&7))return;
    if(!ld8(flags) && ld8(flags+12)==1 && !pending && stage==8){
        // 16C43C / 16C524 already published completion. Restore just the
        // missing signal to this waiter, never a credit for a future list.
        if(!waiter(true))return;
        std::fprintf(stderr,"[room] restored draw notification tick=%u\n",loop.tick);
    }else if(ld8(flags)==1 && !ld8(flags+12) && stage<=8 && pending && !(pending&~7u)){
        for(unsigned ch=0;ch<3;++ch)if((pending&(1u<<ch)) && (hw::dmac_stat_raw()&(0x10000u<<ch))){
            hw::dmac_raise(ch);
            std::fprintf(stderr,"[room] redelivered draw DMA tick=%u channel=%u\n",loop.tick,ch);
            break;
        }
    }
}

bool sync(unsigned char (&pads)[4][8]) {
    if(!loopExperiment() || !loop.tick || !(loop.latched || loop.running))loop.watch={};
    auto one=pads[0],two=pads[1];
    if (state != playing)
        return false;
    if(loop.guestSaving && ld32(discAddr::browser())!=3)loop.guestSaving=false;
    if(saveAccess.browser && ld32(saveAccess.browser)==0xffffffffu)
        saveAccess.resetBrowser();
    if(loadingArea){
        // Load duration and the number of loading-screen vblanks are local.
        const unsigned char neutral[]={0,0,128,128,128,128,255,255};
        for(auto &pad:pads)std::memcpy(pad,neutral,8);
        return true;
    }
    if (sequence < 30) {
        const unsigned char neutral[] = {0,0,128,128,128,128,255,255};
        std::memcpy(one,neutral,8);
    }
    if(managed){
        // Vblank may run repeatedly while one confirmed EE frame is
        // yielding. Keep its input and command tail until the dispatcher
        // consumes it. A display refresh must not advance the relay.
        if(loopExperiment() && loop.tick && (loop.latched || loop.running)){
            auto& watch=loop.watch;
            const auto now=GetTickCount64();
            const bool stuck=watch.observe({sequence,loop.tick,g_cpu.pc,g_cpu.r[31].w[0],
                                            g_cpu.r[29].w[0],kernel::current_thread()},now);
            if(loop.presenting && !loop.running && watch.same==12 && watch.site.thread==0)
                checkDrawWait();
            if(stuck || watch.held==60 || watch.held%300==0){
                const auto& site=watch.site;
                if(site.ra==regional(0x16c8f8,0x16c9e0u)){
                    auto flags=regional(0x41b4d8,0x41cdd8u);
                    std::fprintf(stderr,"[room] render wait busy=%u dma=%x phase=%x done=%u finish=%u/%u list=%u\n",
                        ld8(flags),ld32(flags+4),ld32(flags+8),ld8(flags+12),ld8(flags+13),ld8(flags+14),
                        ld8(regional(0x6f4130,0x6f6b30u)));
                }
                std::fprintf(stderr,"[room] native wait P%u input=%u tick=%u held=%u running=%d presenting=%d collecting=%d pc=%x ra=%x sp=%x thread=%d same=%u ms=%llu seats=%u area=%08x action=%s\n",
                    participant(),sequence,loop.tick,watch.held,int(loop.running),int(loop.presenting),int(loop.collecting),
                    site.pc,site.ra,site.sp,site.thread,watch.same,now-watch.since,partySize(),areaKey,stuck?"disconnect":"observe");
            }
            if(stuck){
                // Never skip a guest instruction or unwind a half-applied tick.
                // Closing the pipe lets the relay order the loss before timeout.
                saveAccess.permitted=false;
                if(bridge!=INVALID_HANDLE_VALUE){
#ifdef _WIN32
                    CloseHandle(bridge);
#else
                    ::close(bridge);
#endif
                    bridge=INVALID_HANDLE_VALUE;
                }
                halt("Multiplayer simulation stalled - rejoin from title");
            }
            std::memcpy(pads,loop.held,sizeof loop.held);
            return true;
        }
        if(loop.ending && loopExperiment()){
            // No more peer input is required. Keep the original online
            // scheduler and exit callbacks alive through 1DBE80. Never
            // replay the last incoming command or enter offline co-op.
            std::memset(loop.tails,0,sizeof loop.tails);
            if(localSeat)std::memcpy(pads[localSeat],one,8);
            const unsigned char neutral[]={0,0,128,128,128,128,255,255};
            for(unsigned i=0;i<4;++i)if(i!=localSeat)std::memcpy(pads[i],neutral,8);
            std::memcpy(loop.held,pads,sizeof loop.held);
            loop.latched=true;
            return true;
        }
        if(nativeProbe::discMode && loopExperiment()){
            auto sample=loop.future[(nativeProbe::session.sent+1)&3];
            std::memcpy(sample,one,8);
            if(!nativeProbe::packPad(sample)){fail(inputProblem);return false;}
            if(five::active && five::local>=4 && nativeProbe::localExtra().enabled){
                // Match the right-stick path in 174410, including the disc's
                // radial dead zone. Sample before assigning P4 to the scheduler.
                constexpr unsigned dst=0x1ffdf00;
                nativeProbe::Preserve<8> scratch(dst);
                Cpu stick{};stick.budget=256;
                set32(stick.r[4],sample[4]);set32(stick.r[5],sample[5]);
                set32(stick.r[6],dst);set32(stick.r[7],dst+4);set32(stick.r[31],0x100000);
                call(stick,regional(0x174ce0,0x174fc4u),0);
                loop.cameraStickValid=stick.pc==0x100000;
                if(loop.cameraStickValid)std::memcpy(loop.cameraStick,g_ram+dst,8);
            }
        }
        importSignal.send(one,localSeat);
        privateSave.send(one,localSeat);
        nativeProbe::encode(one);
        // The first input is always neutral and negotiates the codec.
        // Keep control markers reversible, including private save and import.
        if(nativeProbe::extended){
            if(nativeProbe::packPad(one))nativeEvents.fetch_or(32);
            else {nativeProbe::swapPadOrder(one);nativeEvents.fetch_or(16);}
        }
        if(nativeProbe::controllers && sequence){
            unsigned char frames[144]{};
            auto& stream=nativeProbe::session;
            auto tails=nativeProbe::discMode?loop.tails:nullptr;
            bool encoded=(!tails || (collectDiscCommand() && stream.captureCamera())) && stream.process(frames,one,true,tails);
            // Byte 35 is outside the disc codec. 1 is reserved for a
            // loading peer. Delay the prompt marker with its own input.
            if(nativeProbe::intent && nativeProbe::itemPromptTick &&
               sequence-nativeProbe::itemPromptTick<=3 && privateSave.owner==4 &&
               importSignal.owner==4)frames[35]=2+(nativeProbe::promptId<=253?nativeProbe::promptId:0);
            if(encoded && !(nativeProbe::discMode?discExchange(frames):callLauncher(11,0,0,frames))){fail(inputProblem);return false;}
            if(nativeProbe::intent)for(unsigned i=0;i<seats;++i){
                auto &flag=frames[36*i+35];
                nativeProbe::pickupPressed[i]=flag>=2;
                nativeProbe::requestedId[i]=flag>=3?flag-2:0;
                if(flag>=2)flag=0;
            }
            if(!encoded || !stream.process(frames,&pads[0][0],false,tails)){
                std::fprintf(stderr,"[room] native controller error sent %u played %u\n",stream.sent,stream.played);
                fail(inputProblem);return false;
            }
            if(tails)std::memcpy(loop.view,stream.rawView,sizeof loop.view);
            if(stream.played && stream.played%300==0)
                std::fprintf(stderr,"[room] native frame %u ready for %u seats\n",stream.played,partySize());
        }else if(!callLauncher(4,0,0,&pads[0][0])){fail();return false;}
        if(!nativeProbe::discMode)battle::refresh();
        // Exercise delivery through the actual pad hook after negotiation,
        // without a guest producer. Send the current byte so this is idempotent.
        if(sequence==32 && nativeProbe::hostEvents && !localSeat &&
           os::env("RTA_EVENT_FIXTURE")=="1"){
            constexpr unsigned temp=0x1ffdf00;
            nativeProbe::Preserve<4> keep(temp);
            st8(temp,9);st8(temp+1,0);st8(temp+2,ld8(0x4d8b48));
            nativeCommand(ld32(0x866d18),temp,3,0x1c55d4);
        }
        if((sequence==64 || sequence==72) && nativeProbe::gold && os::env("RTA_EVENT_FIXTURE")=="1"){
            // Test both a full animation pool (immediate credit) and a queued
            // award to P2, with conflicting local rolls and isolated wallets.
            const bool queued=sequence==72;
            constexpr unsigned pool=0x86a900, wallet=0x4d8bd4, other=wallet+0x4c30;
            constexpr unsigned stack=0x1fff000, xyz=0x1ffdf00;
            nativeProbe::Preserve<288> piles(pool);
            nativeProbe::Preserve<4> first(wallet), second(other);
            nativeProbe::Preserve<2048> stackCopy(stack-2048);
            nativeProbe::Preserve<12> position(xyz);
            constexpr unsigned pending=0x86ace8;
            nativeProbe::Preserve<16> pendingCopy(pending);
            std::memset(g_ram+pending,0,16);
            for(unsigned i=0;i<8;i++)st32(pool+36*i+28,queued?0:1);
            std::memset(g_ram+xyz,0,12);
            st32(wallet,500);st32(other,777);
            Cpu fixture{};
            fixture.budget=100000;
            set32(fixture.r[29],stack);set32(fixture.r[31],0x157b38);
            set32(fixture.r[4],queued?1:0);
            set32(fixture.r[5],xyz);set32(fixture.r[6],localSeat?11:12);
            call(fixture,0x1dc268,0);
            for(unsigned attempt=0;localSeat && attempt<200 && (queued?!ld32(pool+28):ld32(wallet)==500);++attempt){
                nativeProbe::drained=0;
                if(dispatchHostEvents(fixture))break;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if(queued){
                std::fprintf(stderr,"[room] queued P%u gold %u\n",ld8(pool+32)+1,ld32(pool+28));
                set32(fixture.r[31],0x100000);
                call(fixture,0x1dc5f4,0); // Original pending-award flush
            }
            std::fprintf(stderr,"[room] pickup wallets %u %u\n",ld32(wallet),ld32(other));
        }
        if(sequence==80 && nativeProbe::loot && (os::env("RTA_EVENT_FIXTURE")=="1" || os::env("RTA_FRAME_TEST")=="1")){
            // Use different local object addresses and seeds. Stop before the
            // disc destructor since this stand-in isn't allocated by the game.
            unsigned obj=localSeat?0x1ffbd00:0x1ffba00;
            nativeProbe::Preserve<600> objectCopy(obj);
            nativeProbe::Preserve<4> rng(dropSeed);
            std::memset(g_ram+obj,0,600);
            st32(obj+72,0x511ba8);st32(obj+328,0x3f7650);st16(obj+332,1);
            Cpu fixture{};
            set32(fixture.r[31],0x10f408);set32(fixture.r[4],obj+16);
            st32(dropSeed,localSeat?987:123);
            bool ok=true;
            if(!nativeProbe::worldLoot){
                lootRoll(fixture);
                ok=ld32(dropSeed)==123;
            }
            auto take=[&](unsigned char *p){
                for(unsigned attempt=0;attempt<200;++attempt){
                    if(!hostRecord(false,p))return false;
                    if(p[1])return true;
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                return false;
            };
            if(nativeProbe::worldLoot){
                constexpr unsigned sites[]={0x110718,0x10f4ec,0x23c168,0x23f580,0x293128,0x2c05ac,0x2c1b4c};
                for(unsigned j=0;j<7;++j){
                    set32(fixture.r[31],sites[j]);
                    set32(fixture.r[4],obj+16);
                    set32(fixture.r[5],0xfffffedcu);
                    set32(fixture.r[6],j?0:ingredients[1]);
                    set32(fixture.r[7],j==1);
                    unsigned args[]={0x42100000,0x40000000,0,0,0x40a00000,j==1?0x40000000u:0x3f000000u+j};
                    std::memcpy(fixture.f+12,args,24);
                    if(!localSeat){
                        st32(dropSeed,1234+j);
                        ok=!lootRoll(fixture) && ok;
                    }else{
                        unsigned char p[55]{};
                        if(!take(p) || hostCategory(p)!=rollEvent || p[2]!=worldCommand){ok=false;break;}
                        std::memset(fixture.f+12,0,24);
                        prepareRoll(fixture,p,obj+400);
                        ok=ok && ld32(dropSeed)==1234+j && fixture.r[5].w[0]==0xfffffedcu &&
                            fixture.r[6].w[0]==(j?0:ingredients[1]) && fixture.r[7].w[0]==(j==1) &&
                            !std::memcmp(fixture.f+12,args,24);
                        ok=lootRoll(fixture) && ok;
                        p[22]=255;
                        ok=ok && !hostCategory(p);
                        p[22]=0;p[47]=0x7f;
                        ok=ok && !hostCategory(p);
                    }
                }
                set32(fixture.r[31],0x26d650);set32(fixture.r[4],obj+16);set32(fixture.r[5],0x5469a8);
                ok=namedDrop(fixture)==bool(localSeat) && ok;
                if(localSeat && !nativeProbe::items){
                    unsigned char p[55]{};
                    if(take(p) && hostCategory(p)==rollEvent && p[2]==namedCommand){
                        prepareRoll(fixture,p,obj+400);
                        ok=ok && fixture.r[5].w[0]==catalogName(10);
                        p[21]=255;
                        ok=ok && !hostCategory(p);
                    }else ok=false;
                }
                if(!nativeProbe::items)for(unsigned site:{0x23bf88u,0x292f74u,0x28ea0cu}){
                    set32(fixture.r[31],site);
                    set32(fixture.r[20],obj);set32(fixture.r[19],obj);set32(fixture.r[16],obj);
                    set32(fixture.r[4],obj+328);
                    set32(fixture.r[5],localSeat?4:12);
                    set32(fixture.r[6],localSeat?1:2);
                    st32(dropSeed,localSeat?999:site);
                    ok=!directLoot(fixture) && ok && ld32(dropSeed)==site &&
                        fixture.r[4].w[0]==obj+328 && fixture.r[5].w[0]==12 && fixture.r[6].w[0]==2;
                }
                if(nativeProbe::items){
                    // Different local addresses and rolls, including a scripted
                    // inline item. Never put a test object on the live heap.
                    st32(obj+72,0x50d6d8);
                    st32(obj+80,0x3f7650);
                    st16(obj+84,localSeat?2:40);
                    set32(fixture.r[17],obj+80);
                    embeddedLoot(fixture);
                    ok=ok && ld16(obj+84)==40;
                    st32(obj+72,0x511ba8);
                    for(unsigned ra:placedReturns){
                        set32(fixture.r[31],ra);
                        set32(fixture.r[4],400);
                        ok=itemAllocate(fixture)==bool(localSeat) && ok;
                    }
                    for(unsigned ra:dropReturns){
                        set32(fixture.r[31],ra);
                        set32(fixture.r[4],584);
                        ok=itemAllocate(fixture)==bool(localSeat) && ok;
                    }
                    set32(fixture.r[31],0x100d34);
                    set32(fixture.r[4],obj);
                    set32(fixture.r[5],obj+16);
                    set32(fixture.r[10],1089);
                    set32(fixture.r[11],obj+328);
                    if(!localSeat){
                        st16(obj+332,7);st8(obj+360,3);st16(obj+364,16);
                        st32(obj+368,123);
                        itemConstruct(fixture);
                    }else{
                        unsigned char a[55]{},b[55]{};
                        bool got=take(a) && take(b);
                        if(nativeProbe::intent && got)ok=testNativeRoll(obj,a,b) && ok;
                        ok=got && a[2]==spawnCommand && b[2]==spawnCommand &&
                           !spawnFragment(b) && spawnFragment(a) && spawnFragment(b) &&
                           !spawnFragment(a) && ok;
                        auto invalid=incoming;
                        std::memset(invalid.descriptor,255,4);
                        ok=ok && !decodeItem(invalid.descriptor);
                        constexpr unsigned sp=0x1ffb000;
                        nativeProbe::Preserve<640> stack(sp);
                        st32(sp+232,padEntry);st32(sp+304,frameTag);
                        st32(sp+308,sp+240+eventFrame);st32(sp+312,spawnEvent);
                        std::memcpy(g_ram+sp+496,&incoming,sizeof incoming);
                        set32(fixture.r[29],sp);set32(fixture.r[20],obj);
                        ok=itemReplay(fixture) && ok;
                        std::memcpy(g_ram+obj+328,g_ram+sp+16,72);
                        itemResult(fixture);
                        st32(obj+16,0x43000000); // outside old proximity window
                        ok=ok && ld16(obj+332)==7 && ld8(obj+360)==3 && ld16(obj+364)==16 &&
                            ld32(obj+368)==123 && serial==1;
                        set32(fixture.r[29],0);
                    }
                }
                if(ok)std::fprintf(stderr,"[room] world rolls and named item verified\n");
            }else if(nativeProbe::drops){
                // The guest never opens the source. Verify all three host
                // events up to the allocator boundary, then suppress a late
                // local roll. No synthetic item enters a real inventory.
                for(unsigned j=0;j<3;++j){
                    set32(fixture.r[31],rollSites[j]);
                    set32(fixture.r[4],obj+16);
                    set32(fixture.r[5],0xfffffedcu);
                    if(!localSeat){
                        st32(dropSeed,1234+j);
                        ok=!lootRoll(fixture) && ok;
                    }else{
                        unsigned char p[55]{};
                        if(!take(p) || hostCategory(p)!=rollEvent || p[3]!=j){ok=false;break;}
                        prepareRoll(fixture,p,obj+400);
                        ok=ok && ld32(dropSeed)==1234+j && fixture.r[5].w[0]==0xfffffedcu &&
                            !ld32(obj+400) && !fixture.r[6].w[0] && !fixture.r[7].w[0];
                        ok=lootRoll(fixture) && ok;
                        p[3]=3;
                        ok=ok && !hostCategory(p);
                    }
                }
            }
            if(nativeProbe::items){
                set32(fixture.r[4],obj+640);set32(fixture.r[5],obj+16);set32(fixture.r[6],obj+328);
                set32(fixture.r[31],0x1c47fc);set32(fixture.r[20],9);
                if(!localSeat){
                    placedConstruct(fixture);
                    ok=ok && ground.size()==2 && ground.back().id==2;
                    if(ground.size()==2)ground.pop_back();
                }
                else{
                    unsigned char a[55]{},b[55]{};
                    ok=take(a) && take(b) && a[2]==placedCommand && b[2]==placedCommand &&
                       spawnFragment(a) && spawnFragment(b) && incoming.descriptor[4]==9 && serial==2 && ok;
                }
            }
            nativeProbe::Preserve<400> landingCopy(obj+640);
            if(nativeProbe::items){
                set32(fixture.r[4],obj+640);set32(fixture.r[6],obj+328);
                set32(fixture.r[31],0x156c54);
                itemLanded(fixture);
                std::memcpy(g_ram+obj+640,g_ram+obj,400);
                st32(obj+640+72,0x511c38);
                ok=ok && ground.size()==1 && ground[0].object==obj+640 && ground[0].id==1;
                // Continue the existing award fixture at the new address.
                obj+=640;
            }
            set32(fixture.r[4],obj);set32(fixture.r[5],localSeat?0:1);
            trackItem(obj);
            if(nativeProbe::intent && !ground.empty()){
                // The reported pickup happened 548 inputs after creation.
                // A sleeping object gets no refresh while other drops land.
                ground.front().seen=sequence-548u;
                remember({obj-640,sequence,3,itemKey(obj-640)});
                forgetItem(obj-640);
                ok=ok && ground.front().object==obj && ground.front().id==1;
                constexpr unsigned actor=0x1ffa000;
                nativeProbe::Preserve<4> owner(actor+968);
                ok=testWorldCheck(obj) && ok;
                set32(fixture.r[21],actor);
                for(unsigned i=0;i<seats;++i){
                    st32(actor+968,i);set32(fixture.r[2],2);
                    localPrompt(fixture);
                    ok=ok && fixture.r[2].w[0]==unsigned(i==localSeat);
                }
                st32(actor+968,seats);
                set32(fixture.r[2],2);
                localPrompt(fixture);
                ok=ok && fixture.r[2].w[0]==2;
                if(ok)std::fprintf(stderr,"[room] native loot and prompt ownership verified\n");
                st32(actor+968,localSeat);
                set32(fixture.r[17],actor);set32(fixture.r[18],obj);
                set32(fixture.r[8],localSeat);
                set32(fixture.r[23],1);
                interactionPrompt(fixture);
                ok=ok && nativeProbe::itemPromptTick==sequence && nativeProbe::promptId==1;
                if(!localSeat){
                    nativeProbe::Preserve<12> candidates(actor+64);
                    nativeProbe::Preserve<4> flags(obj+12);
                    st32(actor+64,obj+128);st32(actor+68,obj);st32(actor+72,0);
                    st32(obj+12,0x100000);
                    Cpu pick{};
                    set32(pick.r[17],actor);set32(pick.r[16],actor+64);set32(pick.r[29],actor);
                    nativeProbe::requestedId[0]=2;
                    interactionTarget(pick);
                    ok=ok && !pick.r[9].w[0];
                    nativeProbe::requestedId[0]=1;
                    interactionTarget(pick);
                    ok=ok && !pick.r[9].w[0]; // local selection is the disc's
                    nativeProbe::requestedId[0]=0;
                    st32(actor+968,1);
                    nativeProbe::requestedId[1]=1;
                    interactionTarget(pick);
                    ok=ok && pick.r[9].w[0]==1;
                    nativeProbe::requestedId[1]=0;
                    st32(actor+968,localSeat);
                }
                nativeProbe::pickupPressed[localSeat]=true;
                ok=ok && !blockInteraction(fixture);
                set32(fixture.r[18],obj+128); // non-item under the same button
                st32(obj+128+72,0);
                ok=ok && blockInteraction(fixture);
                nativeProbe::pickupPressed[localSeat]=false;
                interactionPrompt(fixture);
                ok=ok && !nativeProbe::itemPromptTick && !blockInteraction(fixture);
            }
            ok=ok && itemPickup(fixture)==bool(localSeat);
            if(!localSeat){
                set32(fixture.r[17],obj+328);
                pickupGranted(fixture);
                pickupGranted(fixture);
                ok=ok && !attemptedObject;
                st16(obj+332,2);
                ok=!itemPickup(fixture) && ok;
                pickupGranted(fixture);
            }
            if(localSeat){
                unsigned char packet[55]{};
                ok=take(packet) && ok;
                ok=ok && hostCategory(packet)==itemEvent && packet[3]==1 && resolvePickup(packet)==obj;
                if(nativeProbe::items){
                    ok=ok && packet[1]==22;
                    packet[20]^=2;
                    ok=ok && !resolvePickup(packet);
                    packet[20]^=2;
                    forgetItem(obj);
                    ok=ok && !resolvePickup(packet);
                    remember({obj,sequence,1,itemKey(obj)});
                    st32(obj+16,0);
                }
                st16(obj+332,2);
                ok=ok && !resolvePickup(packet);
                packet[3]=seats;
                ok=ok && !hostCategory(packet);
                // Second pickup must be the changed item. A repeated
                // grant of the first one would fail the key check.
                ground.clear();
                for(unsigned n=0;n<200 && awards.empty();++n){
                    nativeProbe::drained=0;
                    dispatchHostEvents(fixture);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                ok=ok && awards.size()==1 && !resolvePickup(awards.front().bytes);
                trackItem(obj);
                ok=ok && resolvePickup(awards.front().bytes)==obj;
            }
            resetLoot();
            if(ok && nativeProbe::intent)std::fprintf(stderr,"[room] resting item and pickup intent verified\n");
            if(ok && nativeProbe::items)std::fprintf(stderr,"[room] descriptor and pickup ID verified\n");
            if(ok && nativeProbe::drops)std::fprintf(stderr,"[room] host roll replay verified\n");
            if(ok)std::fprintf(stderr,"[room] item roll and pickup verified\n");
        }
        if(sequence==88 && nativeProbe::intent && os::env("RTA_FRAME_TEST")=="1"){
            constexpr unsigned obj=0x1ff9000;
            nativeProbe::Preserve<256> saved(obj);
            Cpu test{};
            set32(test.r[29],0x1fff000);
            bool ok=true;
            containers.clear();
            for(unsigned table:{0x513168u,0x5118d8u}){
                unsigned field=obj+(table==0x513168?220:76);
                std::memset(g_ram+obj,0,256);
                st32(obj+72,table);
                st16(field,localSeat?167:124);
                if(localSeat)for(unsigned n=0;n<200 && containers.size()<unsigned(table==0x513168?1:2);++n){
                    nativeProbe::drained=0;
                    dispatchHostEvents(test);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                containerPrompt(obj);
                ok=ok && ld16(field)==124;
                st32(obj+(table==0x513168?216:132),1);
                st16(field,0);
                if(localSeat)containerPrompt(obj);
                ok=ok && !ld16(field);
            }
            containers.clear();
            std::fprintf(stderr,"[room] container gold 124 verified %u\n",unsigned(ok));
        }
        if(sequence==96 && nativeProbe::combat && os::env("RTA_FRAME_TEST")=="1"){
            // Local relay test with two different heap layouts. Run the
            // generated damage routine. Stop before world/animation effects.
            const unsigned obj=localSeat?0x1ff9000:0x1ffa000, player=obj+1024;
            const unsigned last=seats-1, record=battle::playerRecord(last), stack=0x1fff000;
            nativeProbe::Preserve<2048> objectCopy(obj), stackCopy(stack-2048);
            nativeProbe::Preserve<8> hpCopy(record+172);
            nativeProbe::Preserve<4> actorCopy(record+0x43d8);
            std::memset(g_ram+obj,0,2048);
            st32(obj+12,32);st32(obj+72,0x50f6d8);st8(obj+560,42);
            st32(obj+552,0x42c80000);st32(obj+556,0x42c80000); // 100
            st32(obj+16,localSeat?0x41200000:0);
            st32(record+0x43d8,player);st32(player+968,last);
            st32(player+16,localSeat?0x42000000:0x41200000);
            st32(record+172,localSeat?0x42000000:0x42480000);
            st32(record+176,0x42c80000);
            Cpu test{};
            test.budget=100000;
            set32(test.r[4],obj);set32(test.r[29],stack);set32(test.r[31],0x100000);
            call(test,0x110d30,0);
            bool ok=test.pc==0x100000 && battle::actors[42].object==obj;
            if(nativeProbe::intent){
                auto sample=battle::actors[42];
                sample.targetTick=sequence;sample.remaining=6;sample.adjustment[0]=2;
                unsigned before=ld32(obj+16);
                battle::adjust(sample);battle::adjust(sample);
                ok=ok && sample.remaining==5 && ld32(obj+16)==(localSeat?0x41400000u:0x40000000u);
                st32(obj+16,before);
            }
            auto hit=[&](unsigned damage){
                set32(test.r[4],obj);set32(test.r[5],0);set32(test.r[6],1);
                set32(test.r[31],0x100000);test.f[12]=damage;
                call(test,0x116638,0);
                return test.pc==0x100000;
            };
            ok=hit(localSeat?0x42a00000:0x41c80000) && ok; // 80 vs 25
            set32(test.r[4],obj);set32(test.r[30],player);
            if(!localSeat){
                st32(obj+740,obj+960);st32(obj+564,obj+960);st32(obj+972,player);
                enemyUpdate(test);
                set32(test.r[4],player);set32(test.r[31],0x1a5b98);
                st32(player+200,0x41200000); // 10 from host
                playerDamage(test);
                playerHealth(test);
            }else{
                ok=ok && ld32(obj+552)==0x42c80000 && !ld32(obj+200);
                for(unsigned attempt=0;attempt<200 && !battle::healthSeen[last];++attempt){
                    nativeProbe::drained=0;
                    dispatchHostEvents(test);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                st32(obj+948,0x42000000); // same ID, wrong spawn
                enemyUpdate(test);
                ok=ok && ld32(obj+552)==0x42c80000;
                st32(obj+948,0);
                enemyUpdate(test);
                playerHealth(test);
                set32(test.r[4],player);set32(test.r[31],0x1a5b98);
                st32(player+200,0x42c80000); // guest lethal replaced
                playerDamage(test);
                ok=ok && ld32(player+200)==0x41200000 && ld32(record+172)==0x42480000;
                st32(player+200,0x42c80000);
                playerDamage(test);
                ok=ok && !ld32(player+200);
                st32(record+172,0x42000000);
                playerHealth(test);
                set32(test.r[4],obj);
                ok=ok && ld32(player+16)==0x41200000 && battle::moves==1;
                // A correction for input 94 arrives after local movement.
                // A future sample and an old area must not displace it.
                auto &trail=battle::trails[last];
                trail={};
                trail.frames[94%32]={areaKey,94,{8,0,0}};
                auto offerMotion=[&](unsigned area,unsigned tick,float x){
                    battle::Motion m{area,tick,{x,0,0}};
                    unsigned char bytes[55]{goldChannel,sizeof m+2,battle::motionCmd,
                                            static_cast<unsigned char>(last)};
                    std::memcpy(bytes+4,&m,sizeof m);
                    return battle::receive(bytes);
                };
                ok=ok && offerMotion(areaKey,94,12) && offerMotion(areaKey,98,80) &&
                    offerMotion(areaKey^1,96,90);
                battle::motion(last,player);
                battle::motion(last,player);
                ok=ok && ld32(player+16)==0x41600000 && battle::moves==2; // 10 + (12-8)
                set32(test.r[18],obj);set32(test.r[19],0);
                enemyCredit(test);
                ok=ok && test.r[19].w[0]==last && battle::pending.empty();
                set32(test.r[19],0);
                enemyTarget(test);
                ok=ok && test.r[19].w[0]==player;
                st32(player+12,8);
                set32(test.r[19],0);
                enemyTarget(test);
                ok=ok && !test.r[19].w[0];
            }
            ok=ok && ld32(obj+552)==0x42960000 && ld32(obj+200)==0x41c80000 &&
                !ld32(obj+16) && ld32(record+172)==0x42480000;
            set32(test.r[4],obj);
            st32(obj+200,0);
            if(localSeat)ok=hit(0x42c80000) && ok && ld32(obj+552)==0x42960000 && !ld32(obj+200);
            std::fprintf(stderr,"[room] combat fixture hp %08x player %08x verified %u\n",
                         ld32(obj+552),ld32(record+172),unsigned(ok));
            battle::clear();
        }
        if(sequence==112 && nativeProbe::combat && os::env("RTA_FRAME_TEST")=="1"){
            const unsigned p1=battle::playerRecord(0), p2=battle::playerRecord(1), stack=0x1fff000;
            nativeProbe::Preserve<8> first(p1+88), second(p2+88);
            nativeProbe::Preserve<2048> stackCopy(stack-2048);
            st8(p1+89,1);st8(p2+89,1);st32(p1+92,100);st32(p2+92,200);
            Cpu test{};test.budget=100000;
            set32(test.r[29],stack);
            auto grant=[&](unsigned ret,unsigned id,unsigned amount){
                set32(test.r[31],ret);set32(test.r[4],id);set32(test.r[5],amount);
                call(test,0x1d3150,0);
            };
            grant(0x1120ec,0,localSeat?55:22);
            grant(0x1121f0,1,localSeat?50:25);
            if(localSeat){
                for(unsigned attempt=0;attempt<200 && ld32(p2+92)==200;++attempt){
                    nativeProbe::drained=0;
                    dispatchHostEvents(test);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
            }
            grant(0x1462b0,1,10); // grant outside combat still runs once
            std::fprintf(stderr,"[room] combat XP %u %u\n",ld32(p1+92),ld32(p2+92));
        }
        if(sequence==128 && nativeProbe::combat && os::env("RTA_FRAME_TEST")=="1"){
            // Deliver a lethal hit before the guest has observed the actor.
            // The guest has no local hit. Never invoke a real death script
            // with a synthetic actor.
            const unsigned obj=0x1ff8000+localSeat*1024;
            nativeProbe::Preserve<1024> saved(obj);
            std::memset(g_ram+obj,0,1024);
            st32(obj+12,32);st32(obj+72,0x50f6d8);st8(obj+560,localSeat?119:255);
            st32(obj+556,localSeat?0x42f00000:0x42c80000);
            st32(obj+552,localSeat?0x42c80000:0xc1200000); // 100 to -10
            Cpu test{};
            set32(test.r[4],obj);
            if(!localSeat){
                st32(obj+200,0x42dc0000);
                enemyUpdate(test);
            }else{
                for(unsigned attempt=0;attempt<200 && battle::pending.empty();++attempt){
                    nativeProbe::drained=0;
                    dispatchHostEvents(test);
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                enemyUpdate(test);
            }
            bool ok=ld32(obj+556)==0x42c80000 && (!localSeat || battle::remaps==1) &&
                ld32(obj+552)==0xc1200000 && ld32(obj+200)==0x42dc0000;
            st32(obj+200,0);
            enemyUpdate(test);
            ok=ok && !ld32(obj+200) && battle::pending.empty();
            unsigned char invalid[55]{goldChannel,50,battle::enemyCmd,255};
            auto bad=battle::actors[localSeat?119:255].state;
            if(localSeat){
                auto &one=battle::actors[119];
                one.bound=256;
                battle::actors[120]=one;
                battle::actors[120].object=obj+1024;
                battle::Pending ambiguous{255,sequence,bad};
                ok=ok && !battle::matches(119,ambiguous) && !battle::matches(120,ambiguous);
            }
            bad.credit=seats;
            std::memcpy(invalid+4,&bad,sizeof bad);
            ok=ok && !battle::receive(invalid);
            std::fprintf(stderr,"[room] lethal host hit verified %u\n",unsigned(ok));
            battle::clear();
        }
        // Isolated RoomTests fixture. Exercise the pipe and original ring
        // decoder without dispatching a fictitious interaction into gameplay.
        if(!sequence && nativeProbe::gameplay && os::env("RTA_EVENT_FIXTURE")=="1"){
            constexpr unsigned at=0x01ffdf00;
            nativeProbe::Preserve<64> saved(at);
            auto previous=nativeEvents.load();
            const unsigned dialog=ld32(0x8e2e94);
            std::memset(g_ram+at,0,64);
            nativeCommand(dialog,at,32,0x22fb9c);
            st8(at,2);st8(at+1,localSeat?255:1);
            // Exercise the actual generated send hook and registered choice
            // handler with a disposable three-option dialogue.
            constexpr unsigned stack=0x01fff000, menu=0x8e2ca8;
            nativeProbe::Preserve<2048> stackCopy(stack-2048);
            nativeProbe::Preserve<176> dialogCopy(menu);
            st32(menu,1);st32(menu+4,0);st32(menu+16,1);st32(menu+20,1);
            st32(0x8e2d18,3);
            Cpu fixture{};
            fixture.budget=100000;
            const unsigned ret=localSeat?0x230398:0x2303cc;
            set32(fixture.r[29],stack);set32(fixture.r[31],ret);
            set32(fixture.r[4],dialog);set32(fixture.r[5],at);set32(fixture.r[6],2);
            if(dialog<16 && ld32(nativeProbe::usa.table+4*dialog)==0x22ee2c)
                call(fixture,0x13db38,0);
            const bool direction=fixture.pc==ret && ld8(at+1)==1 && ld32(menu+20)==2;
            std::memset(g_ram+at,0,64);
            st8(at,11);
            std::memcpy(g_ram+at+4,"gateway",8);
            nativeProbe::Preserve<1> transitionFlag(0x44f208);
            nativeCommand(ld32(nativeProbe::usa.selector),at,4,0x1de5dc);
            const bool travel=ld8(at)==7 && !std::memcmp(g_ram+at+1,"gateway",8);
            std::fprintf(stderr,"[room] event fixture mask %u direction %u dialog %u\n",
                         nativeEvents.load(),unsigned(direction && travel),dialog);
            if(nativeProbe::extended){
                std::memset(g_ram+at,0,64);
                st8(at,5);
                nativeCommand(ld32(0x866d18),at,3,0x1c559c);
                st8(at,0);
                st32(at+4,0x100000+localSeat);
                nativeCommand(ld32(0x86a6a0),at,8,0x1c603c);
                const bool own=ld32(at+4)==0x100000+localSeat;
                st8(at,3);
                nativeCommand(ld32(nativeProbe::usa.selector),at,2,0x1de160);
                std::fprintf(stderr,"[room] extended fixture mask %u local reference %u\n",
                             nativeEvents.load(),unsigned(own));
            }
            if(nativeProbe::hostEvents){
                {
                    constexpr unsigned list=0x866e78;
                    nativeProbe::Preserve<72> entry(list);
                    nativeProbe::Preserve<4> count(list+4608);
                    st32(list+4608,1);st32(list,0x110000);
                    unsigned char item[55]={static_cast<unsigned char>(ld32(0x86a6a0)),8,0};
                    bool ok=encodeMerchant(item,list) && resolveMerchant(item)==list && hostCategory(item)==128;
                    st8(list+8,ld8(list+8)^1);
                    ok=ok && !resolveMerchant(item) && !hostCategory(item);
                    item[4]=3;
                    ok=ok && !resolveMerchant(item);
                    std::fprintf(stderr,"[room] merchant bounds and identity %u\n",unsigned(ok));
                }
                unsigned char recovery[55]{};
                bool recovered=travelRecord(0xc4baac02u,recovery) && hostCategory(recovery)==8 &&
                    recovery[1]==8 && !std::memcmp(recovery+3,"blood1",7) && !travelRecord(0xffffffffu,recovery);
                std::fprintf(stderr,"[room] travel recovery catalog %u\n",unsigned(recovered));
                unsigned char choice[55]={static_cast<unsigned char>(dialog),2,2,1};
                st32(menu,1);st32(menu+4,0);st32(menu+16,1);st32(menu+20,1);
                st32(0x8e2d18,3);
                set32(fixture.r[29],stack);
                if(!localSeat)hostRecord(true,choice);
                else {
                    // No matching guest producer. Exercise the actual receiver.
                    sequence=1;
                    fixture.budget=100000;
                    // The host can still be completing its own fixture.
                    for(unsigned attempt=0;attempt<200;++attempt){
                        nativeProbe::drained=0;
                        if(dispatchHostEvents(fixture) || ld32(menu+20)!=1)break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                    sequence=0;
                    nativeProbe::drained=0;
                    std::fprintf(stderr,"[room] unsolicited choice result %u\n",ld32(menu+20));
                }
            }
            nativeEvents=previous;
        }
        for(unsigned i=0;i<seats;++i){
            // Feed the virtual pad path, retaining its polling cadence.
            // The game runs 174410 on the resulting record for each seat.
            if(nativeProbe::extended)nativeProbe::swapPadOrder(pads[i]);
            importSignal.receive(pads[i],i);
            nativeProbe::decode(pads[i],i);
            privateSave.receive(pads[i],i);
        }
        loop.latched=loopExperiment() && nativeProbe::session.played;
        if(loop.latched)std::memcpy(loop.held,pads,sizeof loop.held);
        // Trace at the common input index, independent of local boot time.
        static unsigned digest, lastPause;
        static bool paused, pending;
        if(!sequence){digest=2166136261u;lastPause=0;paused=pending=false;}
        for(unsigned i=0;i<seats;++i)
            for(auto b:pads[i])digest=(digest^b)*16777619u;
        ++sequence;
        if(nativeProbe::extended && ++areaSamples%300==0 && privateSave.owner==4 && importSignal.owner==4)
            checkCharacters();
        localSample();
        if(drewPause)lastPause=sequence;
        drewPause=false;
        bool menu=lastPause && sequence-lastPause<5;
        if(menu!=paused){
            paused=menu;
            std::fprintf(stderr,"[room] input %u pause %s pads=%08x\n",sequence,menu?"visible":"inactive",digest);
        }
        // Profile-specific pending destination.
        char target[32]{};
        for(unsigned i=0;i<sizeof(target)-1;++i){
            auto c=ld8(destinationAddress+i);
            if(c<33 || c>126)break;
            target[i]=char(c);
        }
        if(pending!=bool(target[0])){
            pending=target[0]!=0;
            std::fprintf(stderr,"[room] input %u destination %s pads=%08x\n",sequence,pending?target:"cleared",digest);
        }
        if(sequence%300==0)std::fprintf(stderr,"[room] synchronized %u inputs, %u players pads=%08x pause=%d\n",sequence,partySize(),digest,int(paused));
        return true;
    }
    privateSave.send(one,localSeat);
    if (!exchange(one, two)) {
        fail();
        return false;
    }
    if (!hosting)
        for (int i = 0; i < 8; i++)
            std::swap(one[i], two[i]);
    for(unsigned i=0;i<2;++i)privateSave.receive(pads[i],i);
    return true;
}
} // namespace ps2::room
