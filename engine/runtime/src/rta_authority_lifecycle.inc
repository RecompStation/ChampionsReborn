// The native actor serial is only eight bits. Give each observed allocation
// a host generation, and bind it to a separate local generation on guests.
// Sleeping actors are omitted. Only the native destructor retires a binding.
namespace lifecycle {
using worldAuthority::Enemy;
using nativeProbe::Preserve;
struct Header { unsigned area,tick,count; };
struct Lifetime { unsigned generation,retired; Enemy state; };
static_assert(sizeof(Header)+256*sizeof(Lifetime)<=16384);
struct Recipe {
    unsigned name,properties,yaw,seed;
    char label[32];
    float xyz[3];
};
struct Native {
    unsigned object,token,table;
    Recipe recipe;
    bool loaded;
};
struct Binding {
    Lifetime host;
    unsigned object,token;
    bool gone,attempted,retiring;
};
static Native pool[256];
static Binding bindings[256];
static unsigned token,generation;
static bool unresolved,repairing;
struct Pending { unsigned frame;Recipe recipe; };
static Pending pending[8];
static unsigned depth;

void reset(){
    for(auto& b:bindings)b={};
    for(auto& n:pool){
        if(n.loaded)n.loaded=false; // constructed between beginArea and finishArea
        else n={};
    }
    generation=depth=0;
    unresolved=repairing=false;
}
static bool address(unsigned p,unsigned size){return p>=0x100000 && p<=0x2000000-size;}
static unsigned next(unsigned& value){if(!++value)++value;return value;}
// Entry to the registered scene factory. Retain only local, area-bound
// arguments. No name pointer, properties pointer or call target is on wire.
void beginFactory(Cpu& c){
    if(!hostAuthority || repairing || loop.presenting)return;
    if(++depth>8)return;
    auto& f=pending[depth-1];
    f={};
    f.frame=c.r[29].w[0]-96;
    auto name=c.r[4].w[0],xyz=c.r[5].w[0];
    if(!address(name,32) || !address(xyz,12) || !ld8(name) ||
       !std::memchr(g_ram+name,0,32))return;
    auto& r=f.recipe;
    r.properties=c.r[7].w[0];
    // Reject caller-private pointers. Map records store the property
    // reference just before the name. Standalone summons often have none.
    if(r.properties && (!address(r.properties,4) || (r.properties&3) ||
                        (name&3) || ld32(name-4)!=r.properties))return;
    r.name=name;r.yaw=c.r[6].w[0]&65535;r.seed=ld32(discAddr::seed());
    std::memcpy(r.label,g_ram+name,32);
    std::memcpy(r.xyz,g_ram+xyz,12);
}
void endFactory(Cpu& c){
    if(!hostAuthority || repairing || !depth)return;
    if(--depth>=8)return;
    auto& f=pending[depth];
    auto obj=c.r[2].w[0];
    if(!f.recipe.name || f.frame!=c.r[29].w[0] || !address(obj,960))return;
    auto& n=pool[ld8(obj+560)];
    if(n.object==obj){
        n.recipe=f.recipe;
        n.table=ld32(obj+72);
    }
}
void created(unsigned obj){
    if(!hostAuthority || repairing || loop.presenting || !address(obj,960) || (obj&3))return;
    auto id=ld8(obj+560);
    pool[id]={obj,next(token),0,{},loadingArea};
    auto& a=worldAuthority::actors[id];
    if(a.object==obj)a={};
}
void destroyed(unsigned obj){
    if(!hostAuthority || repairing || !address(obj,960) || (obj&3))return;
    auto id=ld8(obj+560);
    auto& n=pool[id];
    auto& b=bindings[id];
    if(n.object==obj){
        if(b.object==obj && b.token==n.token){
            b.gone=true;
            // Do not rerun a death script or issue duplicate rewards if
            // the guest has already processed a terminal health transition.
            if((ld32(obj+12)&8) || !(std::bit_cast<float>(ld32(obj+552))>0))
                n.recipe={};
        }
        n.object=0;
    }
    auto& a=worldAuthority::actors[id];
    if(a.object==obj)a={};
}
static bool same(const Enemy& a,const Enemy& b){
    return a.id==b.id && a.kind==b.kind && !std::memcmp(a.spawn,b.spawn,12);
}
static unsigned capture(unsigned char* out,unsigned capacity){
    if(!out || capacity<sizeof(Header))return 0;
    Header h{areaKey,loop.tick,0};
    unsigned size=sizeof h;
    for(unsigned i=0;i<256;++i){
        auto& b=bindings[i];
        auto& a=worldAuthority::actors[i];
        Enemy e{};
        if(a.object && loop.tick-a.seen<=2 && worldAuthority::sample(a.object,e) && e.id==i){
            auto& n=pool[i];
            if(n.object!=a.object)n={a.object,next(token),ld32(a.object+72),{},false};
            if(b.gone || n.token!=b.token || !same(e,b.host.state))
                b={{next(generation),0,e},a.object,n.token};
            b.host.state=e;
        }else if(b.gone){
            b.host.retired=1;
        }else continue;
        if(capacity-size<sizeof b.host)return 0;
        std::memcpy(out+size,&b.host,sizeof b.host);
        ++h.count;size+=sizeof b.host;
    }
    std::memcpy(out,&h,sizeof h);
    return size;
}

// Apply a host retirement through the same virtual destructor used by the
// scene, only for a previously matched, still allocated native actor.
static bool retire(Native& n,Binding& b){
    unsigned obj=n.object;
    Enemy e{};
    if(!obj || b.token!=n.token || b.object!=obj || !worldAuthority::sample(obj,e) ||
       !same(e,b.host.state) || !n.table || ld32(obj+72)!=n.table || ld16(n.table+8))return false;
    unsigned entry=ld32(n.table+12);
    if(entry<0x100000 || entry>=0x3e9000 || (entry&3))return false;
    constexpr unsigned top=0x1fff000;
    Preserve<0x8800> stack(top-0x8000);
    Cpu c{};c.budget=4000000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],obj);set32(c.r[5],3);
    call(c,entry,0);
    return c.pc==0x100000 && b.gone;
}
// Restore a prematurely destroyed actor only if its original local recipe
// still names the same resources. Never resurrect an already resolved kill.
static bool restore(Native& n,Binding& b,const Enemy& e){
    const auto& r=n.recipe;
    if(!r.name || n.object || !b.gone || b.token!=n.token || b.attempted ||
       e.terminal || e.hp<=0 || b.host.state.terminal || b.host.state.hp<=0 ||
       !same(e,b.host.state) || !battle::validPosition(r.xyz) ||
       std::memcmp(g_ram+r.name,r.label,32) || (r.properties && ld32(r.name-4)!=r.properties) ||
       ld32(regional(0x5f76f4,0x5fa114))!=regional(0x159c94,0x159c88))return false;
    b.attempted=true;
    constexpr unsigned top=0x1fff000;
    Preserve<0x8800> stack(top-0x8000);
    Preserve<4> seed(discAddr::seed());
    unsigned counter=regional(0x4f85c4,0x4f9ec4);
    Preserve<1> serial(counter);
    st32(discAddr::seed(),r.seed);st8(counter,e.id);
    std::memcpy(g_ram+top,r.xyz,12);
    Cpu c{};c.budget=4000000;
    set32(c.r[29],top);set32(c.r[31],0x100000);
    set32(c.r[4],r.name);set32(c.r[5],top);set32(c.r[6],r.yaw);set32(c.r[7],r.properties);
    repairing=true;
    call(c,regional(0x14f6c8,0x14f6b8),0);
    repairing=false;
    Enemy here{};
    unsigned obj=c.r[2].w[0];
    if(c.pc!=0x100000 || !worldAuthority::sample(obj,here) ||
       ld32(obj+72)!=n.table || !same(e,here))return false;
    std::memcpy(g_ram+obj+16,e.position,12);
    n.object=b.object=obj;
    b.gone=false;
    return true;
}
static bool reconcile(const unsigned char* src,unsigned bytes,bool apply,unsigned& corrections){
    Header h{};
    if(!src || bytes<sizeof h)return false;
    std::memcpy(&h,src,sizeof h);
    if(h.area!=areaKey || h.tick!=loop.tick || h.count>256 ||
       bytes!=sizeof h+h.count*sizeof(Lifetime))return false;
    Lifetime rows[256];
    std::memcpy(rows,src+sizeof h,bytes-sizeof h);
    for(unsigned i=0;i<h.count;++i){
        const auto& r=rows[i];
        auto id=r.state.id;
        const auto& old=bindings[id].host;
        if(!r.generation || r.retired>1 || !worldAuthority::valid(r.state) ||
           (i && rows[i-1].state.id>=id) || r.generation<old.generation ||
           (r.generation==old.generation && (!same(r.state,old.state) || old.retired>r.retired)))return false;
    }
    if(!apply)return true;
    unresolved=false;
    for(unsigned i=0;i<h.count;++i){
        const auto& r=rows[i];
        const auto& e=r.state;
        auto& b=bindings[e.id];
        auto& n=pool[e.id];
        auto& a=worldAuthority::actors[e.id];
        worldAuthority::blocked[e.id]=true;
        if(r.generation!=b.host.generation){
            // An identical enemy can appear again at the exact same marker.
            // The old local allocation cannot stand in for the next one.
            if(b.token && b.token==n.token && same(e,b.host.state)){
                unresolved=true;
                continue;
            }
            b={r};
        }
        if(r.retired){
            if(b.object && !b.gone && n.token==b.token && !b.retiring){
                b.retiring=true;
                if(retire(n,b))++corrections;
            }
            if(b.object && !b.gone && n.token==b.token)unresolved=true;
            b.host=r;
            continue;
        }
        if(b.gone && restore(n,b,e))++corrections;
        Enemy here{};
        unsigned obj=a.object;
        if(!obj || !worldAuthority::sample(obj,here) || !same(e,here)){
            obj=n.object;
            if(!obj || !worldAuthority::sample(obj,here) || !same(e,here)){
                unresolved=true;
                continue;
            }
        }
        if(n.object!=obj && !b.token)n={obj,next(token),ld32(obj+72),{},false};
        if(n.object!=obj || (b.token && b.token!=n.token) || b.gone){
            unresolved=true;
            continue;
        }
        if(!n.table)n.table=ld32(obj+72);
        b.object=obj;b.token=n.token;b.host=r;
        worldAuthority::blocked[e.id]=false;
        if(a.object!=obj || loop.tick-a.seen>2){
            a={};a.object=obj;a.seen=loop.tick;
            ++corrections;
        }
    }
    return true;
}
}
