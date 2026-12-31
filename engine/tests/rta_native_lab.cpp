// Standalone diagnostic. Only executes against private copies of synthetic
// room-test fixtures. No game process, device handlers or save APIs linked.
#define RTA_ISOLATED_CPU_TEST
#include "../runtime/src/interp.cpp"
#include <fstream>
#include <filesystem>
#include <iostream>
#include <map>
#include <vector>
namespace ps2 {
alignas(16) uint8_t g_ram[kRamSize+16],g_spr[kScratchpadSize+16];
bool g_watch_on=false;
uint8_t* vu0_data(){static uint8_t memory[4096]{};return memory;}
unsigned g_watch_base{},g_watch_end{};
void watch_hit(unsigned,unsigned,const char*){throw "watch";}
#define REJECT(ret,fn,...) ret fn(Cpu&,##__VA_ARGS__){throw #fn;}
REJECT(void,stop,unsigned,const char*)
REJECT(void,trap,unsigned)
REJECT(void,breakpoint,unsigned)
unsigned mfc0(Cpu&,unsigned reg,unsigned){if(reg!=12)throw "mfc0";return 0;} // No interrupts in the isolated replay.
REJECT(void,mtc0,unsigned,unsigned)
REJECT(unsigned,mfperf,unsigned)
REJECT(void,mtperf,unsigned,unsigned)
static bool interrupts;
void set_interrupts(Cpu&,bool value){interrupts=value;}
REJECT(bool,cpcond0)
REJECT(unsigned,cfc2,unsigned)
REJECT(void,ctc2,unsigned,unsigned)
REJECT(bool,vu0_busy)
REJECT(void,vu0_wait)
REJECT(void,vcallms,unsigned)
#undef REJECT
unsigned cfc1(Cpu& c,unsigned n){if(n!=31)throw "cfc1";return c.fcr31;}
void ctc1(Cpu& c,unsigned n,unsigned v){if(n!=31)throw "ctc1";c.fcr31=v;}

constexpr unsigned party=0x4d8af0,stride=0x4c30,base=0x3000000,slots=8;
alignas(16) uint8_t heroes[slots*stride];
constexpr unsigned heap=0x4000000;
static std::vector<uint8_t> storage(32u<<20);
static unsigned used=0;
static std::map<std::string,std::pair<uint64_t,unsigned>> archives;
static unsigned refreshMask;
unsigned pc;
static void* extra(unsigned a,unsigned size){
    if(size<=sizeof heroes && a-base<=sizeof heroes-size)return heroes+(a-base);
    if(size<=used && a-heap<=used-size)return storage.data()+(a-heap);
    if(size<=kScratchpadSize && a-kScratchpadBase<=kScratchpadSize-size)return g_spr+(a-kScratchpadBase);
    std::printf("unmapped address=%x size=%u\n",a,size);
    throw "outside isolated data";
}
#define MEMORY(N,T) T slow_ld##N(unsigned a){return load<T>(extra(a,sizeof(T)));} \
    void st##N##_other(unsigned a,T v){store(extra(a,sizeof(T)),v);}
MEMORY(8,uint8_t)
MEMORY(16,uint16_t)
MEMORY(32,uint32_t)
MEMORY(64,uint64_t)
#undef MEMORY
void slow_ld128(unsigned a,Reg128& v){v=load<Reg128>(extra(a,16));}
void st128_other(unsigned a,const Reg128& v){store(extra(a,16),v);}

static Insn instruction(unsigned at){
    if(at<0x100000 || at>=0x400000 || (at&3))throw "outside EE code";
    return recomp::decode(ld32(at),at);
}
static void execute(Cpu& c,Insn i){
    if(i.op==Invalid || recomp::flow(i.op)!=Flow::None)throw "unexpected instruction";
    unsigned rs=i.rs(),rt=i.rt(),old=w(c,rs);
    const unsigned rhs=w(c,rt);
    if(!simple(c,i))throw "unsupported instruction";
    // Rebase materialized hero pointers, never the globals immediately
    // following P4. The shadow range cannot alias any emulated device.
    switch(i.pc){
    case 0x1a1d94: case 0x1a1fe0: case 0x1a20a0: case 0x1a2160:
    case 0x1a2464: case 0x1a24a8: case 0x1b2484: case 0x1b57b4:
    case 0x1b5830: case 0x1b5844: case 0x1b64a0: case 0x1be218:
    case 0x1be244: case 0x1bed70: case 0x1bf340: case 0x1e736c:
    case 0x216ed0: case 0x1a5274: break;
    default:return;
    }
    if(i.pc==0x1b64a0){
        if(w(c,17)>=5)throw "stat index";
        refreshMask|=1u<<w(c,17);
    }
    if(i.op==Addiu && old==0x4e0000 && w(c,rt)-party<stride){
        set32(c.r[rt],base+(w(c,rt)-party));
    }else if(i.op==Addu && (old==0x4e0000 || rhs==0x4e0000)){
        auto offset=w(c,i.rd())-0x4e0000;
        if(offset>=slots*stride || offset%stride)throw "unexpected seat offset";
        set32(c.r[i.rd()],base+offset+0x4e0000-party);
    }else throw "unexpected party instruction";
}
static unsigned invoke(unsigned entry,unsigned a=0,unsigned b=0,unsigned arg=0,unsigned seat=0){
    Cpu c{};
    constexpr unsigned ret=0x100000;
    set32(c.r[29],0x1fff000);set32(c.r[31],ret);
    set32(c.r[4],a);set32(c.r[5],b);set32(c.r[6],arg);set32(c.r[7],seat);
    pc=entry;
    for(unsigned step=0;step<3000000;step++){
        if(pc==ret){
            std::printf("returned entry=%x instructions=%u v0=%x\n",entry,step,w(c,2));
            return w(c,2);
        }
        auto i=instruction(pc);
        if(pc==0x14fe80 && w(c,4)-heap<used){
            if(w(c,5)>used-(w(c,4)-heap))throw "archive resize";
            set32(c.r[2],w(c,4));pc=w(c,31);continue;
        }
        if(pc==0x14ff88 && w(c,31)==0x1735d4){
            unsigned n=w(c,4);
            if(!n || n>storage.size()-used)throw "archive allocation";
            set32(c.r[2],heap+used);used+=n;pc=w(c,31);continue;
        }
        if(pc==0x355490){
            if(w(c,4)<kRamSize-128 && !std::memcmp(g_ram+w(c,4),"memAlloc",8))
                std::printf("heap exhausted ra=%x size=%u\n",w(c,5),w(c,6));
            pc=w(c,31);continue;
        }
        if(pc==0x172ad0){
            unsigned name=w(c,4),dest=w(c,5);
            if(name>=kRamSize-32 || w(c,31)!=0x1735ec)throw "unsupported disc request";
            std::printf("load %.32s dest=%x\n",(char*)g_ram+name,dest);
            if(!std::memchr(g_ram+name,0,32))throw "bad archive name";
            auto found=archives.find((char*)g_ram+name);
            if(found==archives.end())throw "unsupported archive";
            auto [offset,count]=found->second;
            if(dest-heap>=used || !count || count>used-(dest-heap))throw "archive bounds";
            std::ifstream iso("engine/games/rta/disc.iso",std::ios::binary);
            if(!iso.seekg(offset).read((char*)extra(dest,count),count))throw "disc read";
            pc=w(c,31);continue;
        }
        if(i.op==Syscall && (w(c,3)==0x45 || w(c,3)==0x42)){
            set32(c.r[2],w(c,4));pc+=4;continue; // single-thread semaphore
        }
        if(i.op==Syscall && w(c,3)==0x7c){ // kernel.cpp: retail Deci2Call
            set32(c.r[2],w(c,4)>=1 && w(c,4)<=6?~0u:0);pc+=4;continue;
        }
        auto flow=recomp::flow(i.op);
        if(flow==Flow::None){execute(c,i);pc+=4;continue;}
        unsigned next=pc+8;
        if(i.op==Jr || i.op==Jalr){
            next=w(c,i.rs());
            if(i.op==Jalr)link(c,i.rd(),pc+8);
        }else if(i.op==J || i.op==Jal){
            if(i.op==Jal)link(c,31,next);
            next=i.jump_target();
        }else if(flow==Flow::Branch || flow==Flow::BranchLikely){
            if(condition(c,i))next=i.branch_target();
            else if(flow==Flow::BranchLikely){pc+=8;continue;}
        }else throw "unsupported control flow";
        execute(c,instruction(pc+4));
        pc=next;
    }
    throw "instruction budget";
}
static void read(const std::filesystem::path& p,void* dest,size_t bytes){
    std::ifstream in(p,std::ios::binary);
    if(!in.read(static_cast<char*>(dest),bytes))throw "missing capture";
}
static void run(const std::filesystem::path& path){
    std::string name;
    uint64_t offset;
    unsigned size;
    while(std::cin>>name>>offset>>size)archives[name]={offset,size};
    read(path/"host.ram",g_ram,kRamSize);
    if(ld32(party-16)!=4 || ld32(0x216ea8)!=0x27bdffc0)throw "expected US four-native host capture";
    std::vector<uint8_t> packet(5*stride);
    read(path/"party.bin",packet.data(),packet.size());
    std::memcpy(heroes,g_ram+party,4*stride);
    auto globals=std::vector<uint8_t>(g_ram+party,g_ram+party+5*stride);
    constexpr unsigned fifth=base+4*stride;
    for(unsigned pos=4*stride+4,out=4*stride;out<5*stride;){
        if(pos>=packet.size())throw "short hero";
        auto v=packet[pos++];
        heroes[out++]=v;
        if(!v){
            if(pos>=packet.size() || out+packet[pos]>5*stride)throw "invalid zero run";
            out+=packet[pos++];
        }
    }
    std::printf("Lobby P5 class=%u race=%u level=%u\n",ld32(fifth+80),ld32(fifth+84),ld8(fifth+88));
    invoke(0x216ea8,4);
    st8(fifth+0x4c24,0);
    invoke(0x1be1d8,4);
    if(std::memcmp(globals.data(),g_ram+party,globals.size()))throw "initialization wrote old banks";
    unsigned actor=invoke(0x14fdb8,0x590);
    if(actor<0x100000 || actor>kRamSize-0x590)throw "allocator failed";
    st32(party-16,5);
    unsigned p4=ld32(base+3*stride+0x43d8);
    invoke(0x1a1d28,actor,p4+16,ld16(p4+56),4);
    refreshMask=0;
    invoke(0x1b6458);
    if(refreshMask!=31)throw "missing refresh";
    if(std::memcmp(globals.data(),g_ram+party,4*stride))throw "old records changed";
    for(unsigned j=4*stride;j<globals.size();j+=4){
        unsigned addr=party+j;
        if(!std::memcmp(globals.data()+j,g_ram+addr,4))continue;
        // Permit the Vah Shir resource cache in the synthetic US fixture.
        if(addr==0x4eec24 && ld32(addr)==12)continue;
        if(addr>=0x4eec2c && addr<=0x4eef9c && (addr&7)==4 && ld32(addr)-heap<used)continue;
        std::printf("unexpected global %x\n",addr);
        throw "unexpected global write";
    }
    for(unsigned i=0;i<5;i++){
        auto p=ld32(base+stride*i+0x43d8);
        std::printf("P%u actor=%x owner=%u\n",i+1,p,ld32(p+968));
        if(p<0x100000 || p>kRamSize-0x590 || ld32(p+968)!=i || (i==4 && actor!=p))throw "broken actor link";
        Cpu c{};
        set32(c.r[30],p);
        for(pc=0x1a525c;pc<=0x1a5280;pc+=4)execute(c,instruction(pc));
        if(w(c,23)!=base+i*stride || ld32(p+0x228)!=ld32(base+i*stride+0xac))throw "health lookup";
    }
}
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    try{ps2::run(argv[1]);}
    catch(const char* error){std::printf("stopped pc=%x: %s\n",ps2::pc,error);return 1;}
}
