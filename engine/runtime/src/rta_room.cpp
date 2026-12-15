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
namespace ps2 { bool interpretRoomSlice(Cpu&, unsigned, unsigned, unsigned, unsigned); }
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
       (op==10 && !transfer(true,pads,16)) ||
       (op==9 && !transfer(true,pads,55)) ||
       (op==8 && !transfer(true,pads,0x4c30)) ||
       !transfer(false,reply,sizeof(reply)) ||
       (op==9 && !reply[32] && !transfer(false,pads,55)) ||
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
    if(op==10){pads[0]=reply[0];return true;}
    if(first){
        nativeProbe::observedCount=0;
        nativeProbe::hostEvents=candidate && request[4] && reply[0]==0xd7;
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
static unsigned hostCategory(const unsigned char *packet){
    const unsigned channel=packet[0], length=packet[1], type=packet[2];
    if(channel>=16 || !length || length>50)return 0;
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
constexpr unsigned padEntry=0x174410, eventFrame=288, frameTag=0x52544145;
static bool finishHostEvent(Cpu &cpu){
    unsigned sp=cpu.r[29].w[0];
    if(cpu.r[31].w[0]!=padEntry || sp<0x100000 || sp>0x2000000-eventFrame ||
       ld32(sp+64)!=frameTag || ld32(sp+68)!=sp+eventFrame)return false;
    nativeEvents.fetch_or(ld32(sp+72)|2048);
    std::fprintf(stderr,"[room] applied host event input %u channel %u command %u\n",
                 sequence,ld8(sp+76),ld8(sp+77));
    st32(sp+64,0);
    std::memcpy(cpu.r+4,g_ram+sp+80,8*sizeof(Reg128));
    std::memcpy(cpu.r+31,g_ram+sp+208,sizeof(Reg128));
    set32(cpu.r[29],sp+eventFrame);
    return true;
}

static bool applyHostEvent(Cpu &cpu,const unsigned char *packet){
    unsigned kind=hostCategory(packet);
    if(!kind)return false;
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
    call(cpu,ld32(nativeProbe::usa.table+4*packet[0]),0);
    return true;
}

bool dispatchHostEvents(Cpu &cpu){
    if(finishHostEvent(cpu))return false;
    using namespace nativeProbe;
    if(!hostEvents || !localSeat || !sequence || drained==sequence || !managed ||
       state!=playing || loadingArea || privateSave.owner!=4 || importSignal.owner!=4 ||
       ld8(usa.online))return false;
    drained=sequence;
    for(unsigned i=0;i<16;++i){
        unsigned char packet[55]{};
        if(!callLauncher(9,2,0,packet)){fail();return false;}
        if(!packet[1])break;
        if(!applyHostEvent(cpu,packet)){
            nativeEvents.fetch_or(16);
            std::fprintf(stderr,"[room] rejected host event channel %u command %u\n",packet[0],packet[2]);
        }
        else if(cpu.pc!=padEntry || !finishHostEvent(cpu))return true;
        if(loadingArea || state!=playing)break;
    }
    return false;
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
        if(!callLauncher(9,1,0,packet))nativeEvents.fetch_or(16);
        else nativeEvents.fetch_or(128);
        // The original local record already contains the correct reference.
        return false;
    }
    bool publish=sequence && hostEvents && category!=128 && hostCategory(packet)==category;
    if(publish && localSeat)return true;
    if(sequence && !publish)traceLocalProducer(caller,handler,type,length);
    if(!callLauncher(9,publish?1:0,0,packet) || packet[0]!=channel || packet[1]!=length || packet[2]!=wireType){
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
    nativeProbe::hostEvents=nativeProbe::live=nativeProbe::gameplay=nativeProbe::extended=false;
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
    loadingArea=true;
}
void finishArea() {
    if(!loadingArea)return;
    loadingArea=false;
    std::fprintf(stderr,"[room] input %u ready for area %08x\n",sequence,areaKey);
    areaSamples=0;
    if(!callLauncher(7,0,areaKey)){areaFailed=true;fail();return;}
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
        if(!callLauncher(4,0,0,&pads[0][0])){fail();return false;}
        // Exercise delivery through the actual pad hook after negotiation,
        // without a guest producer. Send the current byte so this is idempotent.
        if(sequence==32 && nativeProbe::hostEvents && !localSeat &&
           os::env("RTA_EVENT_FIXTURE")=="1"){
            constexpr unsigned temp=0x1ffdf00;
            nativeProbe::Preserve<4> keep(temp);
            st8(temp,9);st8(temp+1,0);st8(temp+2,ld8(0x4d8b48));
            nativeCommand(ld32(0x866d18),temp,3,0x1c55d4);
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
                unsigned char choice[55]={static_cast<unsigned char>(dialog),2,2,1};
                st32(menu,1);st32(menu+4,0);st32(menu+16,1);st32(menu+20,1);
                st32(0x8e2d18,3);
                set32(fixture.r[29],stack);
                if(!localSeat)callLauncher(9,1,0,choice);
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
