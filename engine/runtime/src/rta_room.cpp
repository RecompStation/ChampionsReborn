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
unsigned sequence = 0;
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
bool live=false;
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
    if(candidate)request[1]=0xd4;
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
       (op==8 && !transfer(true,pads,0x4c30)) ||
       !transfer(false,reply,sizeof(reply)) ||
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
    if(first){
        nativeProbe::live=candidate && reply[0]==0xd4;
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
    if(op==5 || op==6 || op==7 || op==8)return true;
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
    nativeProbe::live=false;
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
    // Only compare the locally selected destination. Network data
    // must never be used as a path or written into the game's level buffer.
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
    if(!callLauncher(7,0,areaKey)){areaFailed=true;fail();return;}
    localTick=0;
    std::fprintf(stderr,"[room] input %u resumed area %08x\n",sequence,areaKey);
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
        if(!callLauncher(4,0,0,&pads[0][0])){fail();return false;}
        for(unsigned i=0;i<seats;++i){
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
