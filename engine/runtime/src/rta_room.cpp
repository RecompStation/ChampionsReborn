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
#include "ps2/system.hpp"
#include "ps2/generated.hpp"
namespace ps2 { bool roomDatagram(Cpu&,bool); bool interpretRoomSlice(Cpu&, unsigned, unsigned, unsigned, unsigned); }
#include "ps2/os.hpp"
#include <chrono>
#include <thread>
#include <fstream>
#include <filesystem>
#include <vector>
#include "ps2/memory.hpp"
#include <cstdio>
#include <cstring>
#include <cstdint>

#include <cstdlib>
// LAN uses TCP. Internet rooms use a same-user pipe to the launcher.
namespace ps2::room {
namespace {
constexpr unsigned port = 20973;
#ifdef _WIN32
constexpr int sendFlags=0;
#else
constexpr int sendFlags=MSG_NOSIGNAL;
#endif
SOCKET listener = INVALID_SOCKET, peer = INVALID_SOCKET;
Phase state = idle;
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
unsigned areaKey=0;
unsigned seats=2, occupied=0, localSeat=0, invitation=0;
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
// Opt-in diagnostic only. Execute the verified game's queue writer and one
// registered player command on the emulation thread, never a peer-supplied
// address. Restore every touched region before returning to the game or IPC.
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
struct Predictor {
    unsigned char bytes[76]{};
    unsigned axis(unsigned k) const {return bytes[16*((k+2)%4)+4];}
    void center(){
        *this={};
        for(unsigned k=0;k<4;++k){
            bytes[16*k+4]=128;
            bytes[16*k+11]=0x43; // 128.0f
        }
    }
};
struct Session {
    Predictor outgoing, incoming[4];
    unsigned sent=0,played=0;
    unsigned char roster[4][8]{};
    bool begin(){
        *this={};
        if(seats<2 || seats>4 || localSeat>=seats)return false;
        outgoing.center();
        constexpr unsigned config=0x402a30;
        Preserve<0x13c> cfg(config);
        Preserve<4> count(usa.count);
        Preserve<4*0x44e0> rows(usa.records);
        std::memset(g_ram+usa.records,0,sizeof rows.bytes);
        st8(config+7,seats);st8(config+9,localSeat);
        for(unsigned i=0;i<seats;++i){
            incoming[i].center();
            for(unsigned j=0;j<4;++j)st8(config+0x10b+i*4+j,j==3?i+1:0);
            st32(config+0x12c+i*4,0x100+i);
        }
        Cpu cpu{};
        set32(cpu.r[3],0x400000);
        if(!interpretRoomSlice(cpu,0x1375e0,0x13767c,0x6478e913,0) || ld32(usa.count)!=seats)return false;
        for(unsigned i=0;i<seats;++i){
            unsigned row=usa.records+i*0x44e0;
            if(ld32(row)!=i+1 || ld32(row+4)!=0x100+i || ld8(row+0x44d4)!=(i==localSeat))return false;
            std::memcpy(roster[i],g_ram+row,8);
        }
        return true;
    }
    // Called only with temporary rows installed. The original update loop
    // scans the 256-frame ring and advances the window only for a full party.
    bool ready(unsigned frame){
        constexpr unsigned sp=0x1ffc000;
        Preserve<9320> stack(sp);
        st32(0x4027ac,frame);st32(sp+5072,0);
        Cpu c{};
        set32(c.r[30],sp);set32(c.r[10],0x400000);set32(c.r[12],usa.count);
        set32(c.r[13],seats);set32(c.r[14],1);set32(c.r[18],usa.records);
        return interpretRoomSlice(c,0x1342e0,0x134380,0xfad68d4c,0) && ld32(sp+5072)==1;
    }
    bool sample(unsigned id,unsigned frame,Predictor& history,unsigned char *wire,unsigned char *pad,bool send){
        constexpr unsigned stack=0x1fff000,data=stack+32;
        Preserve<0x2100> scratch(stack-8192);
        std::memset(g_ram+stack-8192,0,0x2100);
        unsigned row=usa.records+id*0x44e0,peer=id?0:1;
        unsigned slot=row+0xac+(frame&255)*24;
        auto prepare=[&](bool build){
            st32(0x4027ac,frame-1);st32(0x4027cc,frame-1);
            for(unsigned i=0;i<seats;++i){
                unsigned base=usa.records+i*0x44e0;
                st8(base+0x44d4,i==(build?id:peer));
                st32(base+92,frame);st32(base+0x44bc,frame-1);
            }
            std::memcpy(g_ram+row+16,history.bytes,76);
        };
        prepare(true);
        // A two-bit direction per axis lets us rebuild a canonical packet
        // before decoding. Never run the parser on arbitrary network bytes.
        if(send)wire[34]=0;
        for(unsigned k=0;k<4;++k){
            unsigned prior=history.axis(k);
            unsigned index=history.bytes[16*((k+2)%4)];
            if(index>8)return false;
            unsigned step=ld16(0x402860+index*2);
            if(!step)return false;
            if(send)wire[34]|=(pad[k+2]+step<=prior?1:pad[k+2]>=prior+step?2:0)<<(k*2);
            unsigned dir=(wire[34]>>(k*2))&3;
            if(dir==3)return false;
            st8(slot+6+k,send?pad[k+2]:dir==1?0:dir==2?255:prior);
        }
        std::memcpy(g_ram+slot+4,send?pad:wire+12,2);
        Cpu cpu{};
        set32(cpu.r[29],stack);set32(cpu.r[31],0x100000);
        set32(cpu.r[4],peer);set32(cpu.r[5],frame);set32(cpu.r[6],frame);
        set32(cpu.r[7],0xbd3f);set32(cpu.r[8],id);set32(cpu.r[9],row+16);
        if(!roomDatagram(cpu,true) || cpu.r[8].w[0]!=28)return false;
        unsigned out=cpu.r[7].w[0];
        if(out<stack-8192 || out>stack-28 || ld32(out)!=0xbd3f || ld32(out+4)!=frame ||
           ld8(out+8)!=(((1u<<seats)-1)<<4|id) || ld32(out+24)!=0xffffffffu)return false;
        if(send)std::memcpy(wire,g_ram+out,28);
        else if(std::memcmp(wire,g_ram+out,28))return false;
        std::memcpy(g_ram+data,g_ram+out,28);
        prepare(false);
        std::memset(g_ram+slot,0,24);
        Cpu parser{};
        set32(parser.r[29],stack);set32(parser.r[31],0x100000);
        set32(parser.r[4],data);set32(parser.r[5],28);
        if(!roomDatagram(parser,false) || ld32(slot)!=frame || ld32(row+0x44bc)!=frame ||
           ld32(row+0x44ac)!=0 || ld16(slot+4)!=ld16(data+12))return false;
        std::memcpy(history.bytes,g_ram+row+16,76);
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
    bool process(unsigned char *wire,unsigned char *pads,bool send){
        Preserve<4*0x44e0> rows(usa.records);
        Preserve<4> endpoint(usa.table-4);
        Preserve<1> online(usa.online);
        Preserve<0x24> counters(0x4027ac);
        std::memset(g_ram+usa.records,0,sizeof rows.bytes);
        st8(usa.online,1);st32(usa.count,seats);
        for(unsigned i=0;i<seats;++i)std::memcpy(g_ram+usa.records+i*0x44e0,roster[i],8);
        if(send)return sample(localSeat,++sent,outgoing,wire,pads,true);
        const unsigned char neutral[]={0,0,128,128,128,128,255,255};
        if(sent<=3){
            for(unsigned i=0;i<seats;++i)std::memcpy(pads+8*i,neutral,8);
            return true;
        }
        ++played;
        for(unsigned i=0;i<seats;++i){
            unsigned char *packet=wire+36*i;
            if(packet[35]==1){
                // A peer already entered the loader. Its predictor is retired
                // until the next committed area, just like its pad stream.
                st32(usa.records+i*0x44e0+0xac+(played&255)*24,played);
                std::memcpy(pads+8*i,neutral,8);
            }else if(packet[35] || !sample(i,played,incoming[i],packet,pads+8*i,false))return false;
        }
        for(unsigned i=0;i<seats;++i)st8(usa.records+i*0x44e0+0x44d4,i==localSeat);
        return ready(played);
    }
} session;
bool controllers=false, gold=false, loot=false, combat=false, drops=false, worldLoot=false;

bool controllerReady(){
    if(!session.begin())return false;
    unsigned char packet[36]{},sample[8]{},decoded[8]{};
    Preserve<4*0x44e0> rows(usa.records);
    Preserve<4> endpoint(usa.table-4);
    Preserve<1> online(usa.online);
    Preserve<0x24> counters(0x4027ac);
    std::memset(g_ram+usa.records,0,sizeof rows.bytes);
    st8(usa.online,1);st32(usa.count,seats);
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
            if(!session.sample(id,frame,enc,packet,sample,true) ||
               !session.sample(id,frame,dec,packet,decoded,false) ||
               std::memcmp(sample,decoded,8)){
                std::fprintf(stderr,"[room] controller self-test failed seat %u frame %u\n",id,frame);
                return false;
            }
        }
    }
    if(!session.ready(samples))return false;
    st32(usa.records+(seats-1)*0x44e0+0xac+(samples&255)*24,samples-1);
    return !session.ready(samples);
}

// Each event has its own one-frame command ring. The party layer supplies
// ordering, area and tick. The separate pad stream owns analog history.
bool codec(unsigned char *wire,unsigned char *record,bool build){
    constexpr unsigned row=usa.records, stack=0x1fff000, data=stack+32;
    constexpr unsigned char header[]={0x3f,0xbd,0,0,1,0,0,0,0x30,1,1,0xff,0,0,
        0x42,8,0x84,0x10,0x5a,0x1a,0,0x50,0,0x50,255,255,255,255,0};
    unsigned n=build?record[1]+2:wire[29];
    if(n<3 || n>52 || (!build && (std::memcmp(wire,header,29) || wire[31]+2!=n || wire[30]>=16)))return false;
    Preserve<0x2100> scratch(stack-8192);
    Preserve<2*0x44e0> rows(row);
    Preserve<4> endpoint(usa.table-4);
    Preserve<1> online(usa.online);
    Preserve<0x24> counters(0x4027ac);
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
    st8(usa.online,1);st32(usa.count,2);st32(0x4027ac,0);st32(0x4027cc,0);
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
    constexpr unsigned raw=0x7cbc00, output=0x1ffdf00;
    Preserve<18> report(raw);
    Preserve<8> encoded(output);
    st8(raw+2,~pad[0]);st8(raw+3,~pad[1]);
    std::memcpy(g_ram+raw+4,pad+2,4);
    std::memcpy(g_ram+raw+16,pad+6,2);
    Cpu cpu{};
    set32(cpu.r[17],output);
    if(!interpretRoomSlice(cpu,0x174374,0x1743ec,0x10c493aa,0))return false;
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
    if(seats<2 || seats>4 || localSeat>=seats)return false;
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
        // Local player 0, cursor near the end to exercise ring wraparound.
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
        ld32(timer)==60 && ld32(timer+4)==240 && ld32(timer+8)==0;
    if(cleared && result)*result={flags,ld8(record+0x4bc8)};
    if(cleared)std::fprintf(stderr,"[room] native save exit verified\n");
    return cleared;
}
bool ready(){
    if(os::env("RTA_NATIVE_LIVE")!="1" || profile()!=&usa || ld8(usa.online))return false;
    unsigned char test[6]{};
    return run(test,false,localSeat,true) && run(test,true,localSeat,true);
}

// The outcome is private-save control data. The other six bytes are the
// game's complete subtype 2 record. Keep the normal envelope on failure.
void encode(unsigned char* sample){
    if(!live || std::memcmp(sample,"RTASAV",6) || sample[6]!=localSeat)return;
    unsigned char record[6]{};
    if(!ld8(usa.online) && run(record,false,localSeat,true)){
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
    std::memcpy(request+4,&code,4);
    if(op==4 && pads)std::memcpy(request+8,pads,8);
    const bool first=op==4 && !sequence;
    const bool candidate=first && nativeProbe::ready();
    if(candidate){
        request[1]=0xd4;
        request[2]=os::env("RTA_NATIVE_GAMEPLAY")=="1";
        request[3]=request[2] && os::env("RTA_NATIVE_EXTENDED")=="1" && nativeProbe::padReady();
        request[4]=request[3] && os::env("RTA_HOST_EVENTS")=="1";
        request[5]=request[4] && os::env("RTA_DATAGRAMS")=="1" && nativeProbe::datagramReady();
        request[6]=request[5] && os::env("RTA_FRAME_SYNC")=="1" && nativeProbe::controllerReady();
        request[7]=request[6]?6:0; // v6 adds general and named world drops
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
#ifdef _WIN32
    auto transfer=[](bool write,unsigned char *bytes,DWORD size){
        while(size){
            OVERLAPPED io{};
            DWORD done=0;
            BOOL ok=write?WriteFile(bridge,bytes,size,&done,&io):ReadFile(bridge,bytes,size,&done,&io);
            if(!ok && GetLastError()==ERROR_IO_PENDING){
                if(WaitForSingleObject(bridge,32000)!=WAIT_OBJECT_0){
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
    auto transfer=[](bool write,unsigned char *bytes,size_t size){
        while(size){
            auto n=write?send(bridge,bytes,size,MSG_NOSIGNAL):recv(bridge,bytes,size,0);
            if(n<0 && errno==EINTR)continue;
            if(n<=0)return false;
            bytes+=n;size-=n;
        }
        return true;
    };
#endif
    if(!transfer(true,request,sizeof(request)) ||
       (op==11 && !transfer(true,pads,36)) ||
       (op==10 && !transfer(true,pads,16)) ||
       (op==9 && !transfer(true,pads,n==4 || n==5?82:55)) ||
       (op==8 && !transfer(true,pads,0x4c30)) ||
       !transfer(false,reply,sizeof(reply)) ||
       (op==11 && !reply[32] && !transfer(false,pads,144)) ||
       (op==9 && !reply[32] && !transfer(false,pads,n==4 || n==5?82:55)) ||
       (op==8 && !reply[32] && !transfer(false,pads,0x4c30))){
#ifdef _WIN32
        CloseHandle(bridge);
#else
        ::close(bridge);
#endif
        bridge=INVALID_HANDLE_VALUE;
        return false;
    }
    if(reply[32])return false;
    if(op==11)return true;
    if(op==10){pads[0]=reply[0];return true;}
    if(first){
        nativeProbe::observedCount=0;
        nativeProbe::worldLoot=candidate && request[7]==6 && reply[0]==0xde;
        nativeProbe::drops=nativeProbe::worldLoot || (candidate && request[7]>=5 && reply[0]==0xdd);
        if(nativeProbe::worldLoot)std::fprintf(stderr,"[room] host world loot v6 enabled\n");
        else if(nativeProbe::drops)std::fprintf(stderr,"[room] host loot rolls v5 enabled\n");
        nativeProbe::combat=nativeProbe::drops || (candidate && request[7]>=4 && reply[0]==0xdc);
        if(nativeProbe::combat)std::fprintf(stderr,"[room] host combat enabled, positions v4\n");
        nativeProbe::loot=nativeProbe::combat || (candidate && request[7]>=2 && reply[0]==0xdb);
        if(nativeProbe::loot)std::fprintf(stderr,"[room] host item sync enabled\n");
        nativeProbe::gold=nativeProbe::loot || (candidate && request[7] && reply[0]==0xda);
        if(nativeProbe::gold)std::fprintf(stderr,"[room] host gold pickups enabled\n");
        nativeProbe::controllers=nativeProbe::gold || (candidate && request[6] && reply[0]==0xd9);
        if(nativeProbe::controllers)std::fprintf(stderr,"[room] native controller sync and roster enabled\n");
        nativeProbe::datagrams=nativeProbe::controllers || (candidate && request[5] && reply[0]==0xd8);
        if(nativeProbe::datagrams)std::fprintf(stderr,"[room] BD3F relay enabled\n");
        nativeProbe::hostEvents=nativeProbe::datagrams || (candidate && request[4] && reply[0]==0xd7);
        nativeProbe::drained=0;
        nativeProbe::extended=nativeProbe::hostEvents || (candidate && request[3]==1 && reply[0]==0xd6);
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
    if(pads){std::memcpy(pads,reply,32);return true;}
    if(reply[0]==1){state=connecting;return true;}
    if(reply[0]!=2 && reply[0]!=3)return false;
    seats=reply[1];localSeat=reply[2];occupied=reply[3];
    std::memcpy(&invitation,reply+4,4);
    if(seats<2||seats>4||localSeat>=seats||occupied>seats)return false;
    if(reply[0]==3){
        state=aligning;sequence=0;
        setupLocal(reply+9);
        std::fprintf(stderr,"[room] P%u of %u, %u direct connections at start\n",localSeat+1,seats,reply[8]);
    }else state=hosting && occupied>=2?approve:waiting;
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
void fail() {
    if (state == playing)
        disconnected = true;
    std::fprintf(stderr, "[room] connection ended at input %u (socket %d)\n", sequence, WSAGetLastError());
    close();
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
unsigned size(){return seats;}
unsigned seat(){return localSeat+1;}
bool exchangeCharacter(unsigned owner,std::string& record){
    if(state!=playing || !managed || owner>=seats || record.size()!=0x4c30)return false;
    if(callLauncher(8,owner,0,reinterpret_cast<unsigned char*>(record.data())))return true;
    fail();
    return false;
}
unsigned joined(){return occupied;}
unsigned code(){return invitation;}
void openRoom(unsigned players,unsigned code){
    close();
    hosting=code==0;managed=true;
    if(!callLauncher(1,players,code))fail();
}
std::string address() { return endpoint; }
// Called at the original command boundary before its local handler dispatch.
// Never take a target address, object reference or level name from the wire.
// Only the USA v2.00 catalog supplies a travel string to the handler.
// Reject paths, prefixes and unknown destinations even from the host.
static unsigned catalogLevel(const unsigned char *name,unsigned size){
    if(size<2 || size>9 || name[size-1] || std::memchr(name,0,size-1))return 0;
    for(unsigned at=0x53d6b8;at<0x53da70;at+=8)
        if(!std::memcmp(g_ram+at,name,size))return at;
    return 0;
}

// Resolve only complete local level names. The room supplies an area hash,
// never a command, pointer or string to execute on the host.
static bool travelRecord(unsigned key,unsigned char *packet){
    using namespace nativeProbe;
    const unsigned channel=ld32(usa.selector);
    if(!key || channel>=16 || ld32(usa.table+4*channel)!=usa.handler ||
       ld32(usa.cases+28)!=0x1d9004)return false;
    unsigned found=0,size=0;
    for(unsigned at=0x53d6b8;at<0x53da70;at+=8){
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
    unsigned list=0x866e78+group*4616;
    unsigned count=ld32(list+4608);
    if(count>64 || index>=count)return 0;
    unsigned address=list+72*index, definition=ld32(address);
    return definition>=0x100000 && definition<=0x1ffff80 ? address : 0;
}
static unsigned itemDigest(unsigned address){
    unsigned hash=2166136261u;
    for(unsigned i=0;i<72;++i)hash=(hash^ld8(address+i))*16777619u;
    return hash;
}
static bool encodeMerchant(unsigned char *packet,unsigned local){
    if(local<0x866e78)return false;
    const auto offset=local-0x866e78;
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
struct GroundItem { unsigned object, seen; };
static std::vector<GroundItem> ground;
struct Award { unsigned since; unsigned char bytes[55]; };
static std::vector<Award> awards;
static unsigned attemptedObject;
static unsigned char attempt[55]{};
constexpr unsigned rollEvent=32768, rollCommand=0x52;
constexpr unsigned rollSites[]={0x23c168,0x23c1bc,0x23c210};
static bool hostRecord(bool send,unsigned char *packet);
static void resetLoot(){
    ground.clear();
    awards.clear();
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
    unsigned name=ld32(0x3f7650+64*i);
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
bool directLoot(Cpu &cpu){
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
static unsigned itemKey(unsigned obj){
    if(obj<0x100000 || obj>0x2000000-580 || (obj&3))return 0;
    unsigned table=ld32(obj+72);
    if(table!=0x511ba8 && table!=0x511c38)return 0;
    unsigned offset=ld32(obj+328)-0x3f7650;
    if(offset>=607*64 || (offset&63))return 0;
    unsigned hash=(2166136261u^(offset/64))*16777619u;
    // Quantity, item flags and modifiers. Ignore padding and unused slots.
    for(unsigned i=4;i<34;++i){
        if(i==6 || i==7)continue;
        hash=(hash^ld8(obj+328+i))*16777619u;
    }
    return hash?hash:1;
}

void trackItem(unsigned obj){
    if(!nativeProbe::loot || !localSeat || !itemSync() || !itemKey(obj))return;
    for(auto &entry:ground)if(entry.object==obj){entry.seen=sequence;return;}
    for(auto &entry:ground)if(!entry.object || sequence-entry.seen>120){entry={obj,sequence};return;}
    if(ground.size()<1024)ground.push_back({obj,sequence});
}

static unsigned resolvePickup(const unsigned char *packet){
    unsigned key;
    std::memcpy(&key,packet+4,4);
    if(!key)return 0;
    unsigned found=0;
    bool ambiguous=false;
    float nearest=17;
    for(auto entry:ground){
        if(sequence-entry.seen>120 || itemKey(entry.object)!=key)continue;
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
        return nativeProbe::loot && length==18 && packet[3]<seats ? itemEvent : 0;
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
    const unsigned handler=ld32(nativeProbe::usa.table+4*channel);
    if(channel==ld32(0x866d18) && handler==0x1bfdb0 && packet[3]<seats){
        if(length==3 && (type==5 || type==9))return 64;
        if(length==4 && type==6 && packet[4]<8 && !packet[5])return 64;
    }
    if(channel==ld32(0x86a6a0) && handler==0x1c5d28 && type==0 && length==8 &&
       packet[3]<seats && resolveMerchant(packet))return 128;
    if(channel==ld32(0x8e2e94) && handler==0x22ee2c){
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
    if(channel==ld32(nativeProbe::usa.selector) && handler==nativeProbe::usa.handler &&
       type==7 && ld32(nativeProbe::usa.cases+28)==0x1d9004 &&
       catalogLevel(packet+3,length-1))return 8;
    return 0;
}

// Some original handlers call synchronous IOP services. They can yield
// across a scheduler boundary. Keep the continuation on this EE thread's
// own stack so the scheduler can resume the actual handler and its caller.
constexpr unsigned padEntry=0x174410, eventFrame=320, frameTag=0x52544145;
static bool finishHostEvent(Cpu &cpu){
    unsigned sp=cpu.r[29].w[0];
    if(cpu.r[31].w[0]!=padEntry || sp<0x100000 || sp>0x2000000-eventFrame ||
       ld32(sp+64)!=frameTag || ld32(sp+68)!=sp+eventFrame)return false;
    nativeEvents.fetch_or(ld32(sp+72)|2048);
    std::fprintf(stderr,"[room] applied host event input %u channel %u command %u\n",
                 sequence,ld8(sp+76),ld8(sp+77));
    if(ld32(sp+72)==rollEvent)std::memcpy(cpu.f+12,g_ram+sp+224,24);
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
    if(kind==rollEvent){
        std::memcpy(g_ram+sp+224,cpu.f+12,24);
        prepareRoll(cpu,packet,data);
        call(cpu,packet[2]==namedCommand?0x100ba0:0x100d54,0);
    }else if(kind==xpEvent){
        unsigned amount;
        std::memcpy(&amount,packet+4,4);
        set32(cpu.r[4],packet[3]);set32(cpu.r[5],amount);
        call(cpu,0x1d3150,0);
    }else if(kind==itemEvent){
        for(auto &entry:ground)if(entry.object==item)entry.object=0;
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
        call(cpu,0x1dc268,0);
    }else call(cpu,ld32(nativeProbe::usa.table+4*packet[0]),0);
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
    if(sequence%4)return;
    for(unsigned i=0;i<256;++i){
        unsigned id=cursor++ & 255;
        auto &a=actors[id];
        if(!a.object || sequence-a.seen>3 || sequence-a.sent<30 || a.state.hp<=0 || a.state.damage)continue;
        send(enemyCmd,id,&a.state,sizeof a.state);
        a.sent=sequence;
        break;
    }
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

bool combatExperience(Cpu &cpu){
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
        if(e.damage>0)++hits;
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
        a.target=host.target;
        a.targetTick=sequence;
        // Reconcile drift only for a nearby, unambiguously matched actor.
        float d=distance2(host.position,e.position);
        if(d>16 && d<=256*256){
            ++corrections;
            std::memcpy(g_ram+obj+16,host.position,12);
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
}

// 10E23C compares the selected target before unlinking the previous
// reference. Let the disc own both linked lists and the reference pool.
void enemyTarget(Cpu &cpu){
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
    using namespace battle;
    if(!localSeat || !active())return;
    unsigned obj=cpu.r[16].w[0];
    if(obj<0x100000 || obj>0x2000000-968)return;
    const auto &a=actors[ld8(obj+560)];
    // Keep the native hit reaction. The host supplies the HP and damage
    // accumulator at the next update, including when the guest missed.
    if(a.object==obj && sequence-a.seen<=30 && ld32(obj+72)==0x500000+4*(a.state.kind-1)){
        ++denied;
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
            send(healthCmd,id,&h,sizeof h);
            health[id]=h;healthTick[id]=sequence;
        }
    }else if(healthSeen[id] && sequence-healthSeen[id]<=60 && h.maximum==health[id].maximum){
        if(h.current!=health[id].current)++corrections;
        std::memcpy(g_ram+hp,&health[id].current,4);
        healthSeen[id]=0;
    }
}

bool itemPickup(Cpu &cpu){
    if(!itemSync() || cpu.r[31].w[0]==padEntry)return false;
    const unsigned obj=cpu.r[4].w[0], player=cpu.r[5].w[0], key=itemKey(obj);
    if(!key || player>=seats)return false;
    if(localSeat)return true;
    unsigned char packet[55]{goldChannel,18,itemCommand,static_cast<unsigned char>(player)};
    std::memcpy(packet+4,&key,4);
    std::memcpy(packet+8,g_ram+obj+16,12);
    // Capture the pre-grant key. Stacking can change the quantity.
    attemptedObject=obj;
    std::memcpy(attempt,packet,sizeof attempt);
    return false;
}

// The common inventory helper reaches 154FF4 only after adding the
// item. A shared item may grant to several seats but despawns once.
void pickupGranted(Cpu &cpu){
    if(!attemptedObject || localSeat || !itemSync() ||
       cpu.r[17].w[0]!=attemptedObject+328)return;
    attemptedObject=0;
    unsigned key;
    std::memcpy(&key,attempt+4,4);
    if(!hostRecord(true,attempt))fail();
    else std::fprintf(stderr,"[room] host item pickup input %u P%u key %08x\n",sequence,attempt[3]+1,key);
}

bool goldPickup(Cpu &cpu){
    using namespace nativeProbe;
    if(!gold || !managed || !sequence || state!=playing || loadingArea || ld8(usa.online))return false;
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

bool dispatchHostEvents(Cpu &cpu){
    if(finishHostEvent(cpu))return false;
    using namespace nativeProbe;
    if(!hostEvents || !sequence || drained==sequence || !managed ||
       state!=playing || loadingArea || privateSave.owner!=4 || importSignal.owner!=4 ||
       ld8(usa.online))return false;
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
                std::fprintf(stderr,"[room] unmatched pickup input %u P%u key %08x tracked %zu\n",
                             sequence,packet[3]+1,key,ground.size());
                nativeEvents.fetch_or(16);
                continue;
            }
        }else{
            if(!hostRecord(false,packet)){fail();return false;}
            if(hostCategory(packet)==itemEvent && (!awards.empty() || !resolvePickup(packet))){
                if(awards.size()>=64){fail();return false;}
                Award award{sequence,{}};
                std::memcpy(award.bytes,packet,sizeof packet);
                awards.push_back(award);
                continue;
            }
        }
        if(!packet[1])break;
        if(packet[0]==goldChannel && (packet[2]==battle::enemyCmd || packet[2]==battle::healthCmd || packet[2]==battle::hurtCmd || packet[2]==battle::motionCmd)){
            if(!battle::receive(packet)){
                nativeEvents.fetch_or(16);
                std::fprintf(stderr,"[room] invalid combat event input %u\n",sequence);
            }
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
    using namespace nativeProbe;
    if(!gameplay || !managed || state!=playing || loadingArea || ld8(usa.online) ||
       channel>=16 || !length || length>53 || address<0x100000 || address>0x02000000-64 ||
       privateSave.owner!=4 || importSignal.owner!=4)return false;
    const unsigned handler=ld32(usa.table+4*channel);
    const unsigned type=ld8(address);
    unsigned category=0;
    bool localReference=false;
    if(extended && handler==0x1bfdb0 && channel==ld32(0x866d18)){
        // Each entry is a verified return PC, subtype and record length.
        struct Inventory {unsigned pc,type,size;};
        constexpr Inventory producers[]={
            {0x1c0480,9,3},{0x1c181c,9,3},{0x1c33b8,1,8},
            {0x1c559c,5,3},{0x1c55d4,9,3},{0x1c5618,10,10},
            {0x1c5658,4,4},{0x1c5770,8,16},{0x1c57ac,6,4},
            {0x1c57f4,7,8},{0x1c5830,1,8},{0x1c5870,2,8},{0x1c5a0c,0,13}
        };
        for(auto entry:producers)
            if(caller==entry.pc && type==entry.type && length==entry.size)category=64;
        if(caller==0x1c5294 && type==9 && length==3)category=64;
        localReference=type==0 || type==1 || type==2 || type==7;
    }else if(extended && handler==0x1c5d28 && channel==ld32(0x86a6a0)){
        if((type==0 && length==8 && caller==0x1c603c) ||
           (type==1 && length==13 && (caller==0x1ce528 || caller==0x1d1370))){
            category=128;
            localReference=type==0;
        }
    }else if(extended && handler==usa.handler && channel==ld32(usa.selector) &&
             ((caller==0x1de098 && type==0 && length==4) ||
              (caller==0x1de0d0 && type==13 && length==3) ||
              (caller==0x1de160 && type==3 && length==2) ||
              (caller==0x1de194 && type==4 && length==2) ||
              (caller==0x1de248 && type==6 && length==2) ||
              (caller==0x1de280 && type==8 && length==1) ||
              (caller==0x1de460 && type==9 && length==1) ||
              (caller==0x1de610 && type==12 && length==1))){
        category=256;
    }else if(handler==0x22ee2c && channel==ld32(0x8e2e94)){
        if(caller==0x22fb9c && type==0)category=2;
        else if((caller==0x2303f8 && type==1 && length==1) ||
                ((caller==0x230398 || caller==0x2303cc) && type==2 && length==2 &&
                 (ld8(address+1)==1 || ld8(address+1)==255)) ||
                ((caller==0x230090 || caller==0x230304) && (type==3 || type==4) && length==1))
            category=4;
    }else if(handler==usa.handler && channel==ld32(usa.selector) &&
             caller==0x1de5dc && type==11 && length==4){
        // The local producer counts only its four-byte header. Include the
        // trailing destination through its terminator for comparison.
        while(length<53 && ld8(address+length))++length;
        if(length==53 || length==4)return false;
        // The online producer at 1D9250 uses subtype 7 and one header
        // byte instead of four. Only a local destination can authorize it.
        if(ld32(usa.cases+7*4)!=0x1d9004)return false;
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
    set32(cpu.r[21],usa.table);
    if(!interpretRoomSlice(cpu,0x13acc0,0x13ad24,0x20bf3a9d,0) ||
       cpu.r[3].w[0]!=handler || cpu.r[16].w[0]!=length ||
       std::memcmp(g_ram+data,packet+2,length)){
        nativeEvents.fetch_or(16);return false;
    }
    std::memcpy(g_ram+address,g_ram+data,length);
    // Local 18CB80 also clears this byte. The online handler at 1D9004
    // shares the other transition writes and reads a terminated string.
    if(category==8)st8(0x44f208,0);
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
    if(player>=seats || !privateSave.command[0] || ld8(usa.online))return;
    const unsigned record=usa.record+player*0x4c30;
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

void close() {
    resetLoot();
    battle::clear();
    nativeProbe::worldLoot=nativeProbe::drops=nativeProbe::combat=nativeProbe::loot=nativeProbe::gold=nativeProbe::controllers=nativeProbe::datagrams=nativeProbe::hostEvents=nativeProbe::live=nativeProbe::gameplay=nativeProbe::extended=false;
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
        saveAccess.enter(localSeat,seats);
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
void poll() {
    if(managed){
        if(state!=aligning && state!=playing && !callLauncher(2))fail();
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
        return fail();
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
void beginArea() {
    if(!managed || state!=playing || loadingArea || !destinationAddress || !ld8(destinationAddress))return;
    // Compare the locally resolved destination before committing travel.
    areaKey=2166136261u;
    for(unsigned i=0;i<64;++i){
        unsigned b=ld8(destinationAddress+i);
        if(!b)break;
        areaKey=(areaKey^b)*16777619u;
    }
    std::fprintf(stderr,"[room] input %u requesting area %08x\n",sequence,areaKey);
    if(!callLauncher(6,0,areaKey)){areaFailed=true;fail();return;}
    resetLoot();
    battle::clear();
    loadingArea=true;
}
void finishArea() {
    if(!loadingArea)return;
    loadingArea=false;
    std::fprintf(stderr,"[room] input %u ready for area %08x\n",sequence,areaKey);
    areaSamples=0;
    if(!callLauncher(7,0,areaKey) || (nativeProbe::controllers && !nativeProbe::session.begin())){areaFailed=true;fail();return;}
    localTick=0;
    std::fprintf(stderr,"[room] input %u resumed area %08x\n",sequence,areaKey);
}
// 1DE46C uses 1BDC98 on the active and saved player records. Only the
// active party is shared. Never compute or send a digest of local saves.
void checkCharacters(){
    unsigned char hashes[16]{};
    for(unsigned i=0;i<seats;++i){
        Cpu cpu{};
        cpu.budget=100000;
        set32(cpu.r[4],i);
        set32(cpu.r[5],nativeProbe::usa.record+0x4c30*i);
        set32(cpu.r[31],0x100000);
        call(cpu,0x1bdc98,0);
        if(cpu.pc!=0x100000)return;
        std::memcpy(hashes+4*i,&cpu.r[2].w[0],4);
    }
    if(callLauncher(10,0,0,hashes) && hashes[0]){
        if(hashes[0]>1)nativeEvents.fetch_or(512);
        else nativeEvents.fetch_and(~512u);
        std::fprintf(stderr,"[room] character check mismatch mask %u\n",hashes[0]>>1);
    }
}
bool sync(unsigned char (&pads)[4][8]) {
    auto one=pads[0],two=pads[1];
    if (state != playing)
        return false;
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
            bool encoded=stream.process(frames,one,true);
            if(encoded && !callLauncher(11,0,0,frames)){fail();return false;}
            if(!encoded || !stream.process(frames,&pads[0][0],false)){
                std::fprintf(stderr,"[room] native controller error sent %u played %u\n",stream.sent,stream.played);
                fail();return false;
            }
            if(stream.played && stream.played%300==0)
                std::fprintf(stderr,"[room] native frame %u ready for %u seats\n",stream.played,seats);
        }else if(!callLauncher(4,0,0,&pads[0][0])){fail();return false;}
        battle::refresh();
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
            const unsigned obj=localSeat?0x1ffbd00:0x1ffba00;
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
                if(localSeat){
                    unsigned char p[55]{};
                    if(take(p) && hostCategory(p)==rollEvent && p[2]==namedCommand){
                        prepareRoll(fixture,p,obj+400);
                        ok=ok && fixture.r[5].w[0]==catalogName(10);
                        p[21]=255;
                        ok=ok && !hostCategory(p);
                    }else ok=false;
                }
                for(unsigned site:{0x23bf88u,0x292f74u,0x28ea0cu}){
                    set32(fixture.r[31],site);
                    set32(fixture.r[20],obj);set32(fixture.r[19],obj);set32(fixture.r[16],obj);
                    set32(fixture.r[4],obj+328);
                    set32(fixture.r[5],localSeat?4:12);
                    set32(fixture.r[6],localSeat?1:2);
                    st32(dropSeed,localSeat?999:site);
                    ok=!directLoot(fixture) && ok && ld32(dropSeed)==site &&
                        fixture.r[4].w[0]==obj+328 && fixture.r[5].w[0]==12 && fixture.r[6].w[0]==2;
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
            set32(fixture.r[4],obj);set32(fixture.r[5],localSeat?0:1);
            trackItem(obj);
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
                resetLoot();
            }
            if(ok && nativeProbe::drops)std::fprintf(stderr,"[room] host roll replay verified\n");
            if(ok)std::fprintf(stderr,"[room] item roll and pickup verified\n");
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
        if(sequence%300==0)std::fprintf(stderr,"[room] synchronized %u inputs, %u players pads=%08x pause=%d\n",sequence,seats,digest,int(paused));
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
