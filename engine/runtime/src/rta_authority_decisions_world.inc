// One confirmed step, before actor placement, action selection, target
// binding or model construction. Process-local addresses never go on wire.
#include "rta_authority_order.inc"
namespace worldDecision {
enum Kind : unsigned { Spawn=1,Action,Target,Roll,Thrown,Placed,Map,Script };
struct Entry { unsigned kind,key,value,seed; };
struct Placement { float xyz[3],hp; };
struct Descriptor { unsigned char bytes[72]; };
static_assert(sizeof(Entry)==16 && sizeof(Placement)==16 && sizeof(Descriptor)==72);
constexpr unsigned plainLimit=896*1024-4;
static unsigned char data[2*1024*1024];
static DecisionOrder<sizeof(data)/sizeof(Entry)> order;
static unsigned used,cursor,seedEnd,spawns,npcKey;
static bool recording,live,failed,received,refresh;
static bool needsRefresh(){return refresh;}

bool begin(bool host){
    used=cursor=seedEnd=spawns=0;
    order.reset();
    recording=host;
    failed=received=refresh=false;
    live=true;
    return true;
}
static bool active(){
    return live && hostAuthority && loop.running && !loop.presenting && !failed;
}
static void reject(unsigned kind,unsigned key){
    if(!failed)std::fprintf(stderr,"[room] world decision rejected tick=%u kind=%u key=%08x cursor=%u used=%u\n",
        loop.tick,kind,key,cursor,used);
    failed=true;
}
static unsigned extra(const Entry& e){
    return e.kind==Spawn?sizeof(Placement):e.kind>=Thrown && e.value?sizeof(Descriptor):0;
}
static bool valid(const Entry& e,const unsigned char* payload){
    switch(e.kind){
    case Spawn:{
        Placement p{};
        std::memcpy(&p,payload,sizeof p);
        return e.value<=65535 && battle::validPosition(p.xyz) && p.hp>=-1e7f && p.hp<=1e7f;
    }
    case Target:return e.value<worldAuthority::count() || e.value==254 || e.value==255;
    case Action:return e.value<=255 || e.value==~0u;
    case Roll:return !e.value;
    case Thrown:case Placed:case Map:case Script:{
        if(!e.value)return true;
        Descriptor d{};
        std::memcpy(&d,payload,sizeof d);
        return e.value==1 && decodeItem(d.bytes);
    }
    default:return false;
    }
}
unsigned capture(unsigned char* out,unsigned capacity){
    live=false;
    if(!out || !recording || failed || capacity<4)return 0;
    if(used>plainLimit){
        unsigned size=decisionBurst::encode<4>(data,used,out+4,capacity-4);
        if(!size)return 0;
        unsigned marker=used|decisionBurst::packed;
        std::memcpy(out,&marker,4);
        return size+4;
    }
    if(capacity<used+4)return 0;
    std::memcpy(out,&used,4);
    std::memcpy(out+4,data,used);
    return used+4;
}
static unsigned placementKey(const void* payload){
    Placement p{};
    std::memcpy(&p,payload,sizeof p);
    unsigned hash=2166136261u;
    for(float v:p.xyz)hash=(hash^std::bit_cast<unsigned>(v))*16777619u;
    return hash;
}
bool receive(const unsigned char* src,unsigned length){
    if(!src || !live || recording || received || length<4 || length-4>plainLimit)return false;
    unsigned size;
    std::memcpy(&size,src,4);
    src+=4;
    if(size&decisionBurst::packed){
        size&=~decisionBurst::packed;
        if(size<=plainLimit || size>sizeof data ||
           !decisionBurst::decode<4>(src,length-4,data,size))return false;
        src=data;
    }else if(size!=length-4)return false;
    order.reset();
    spawns=0;
    for(unsigned pos=0;pos<size;){
        Entry e{};
        if(size-pos<sizeof e)return false;
        std::memcpy(&e,src+pos,sizeof e);
        auto offset=pos;
        pos+=sizeof e;
        if(size-pos<extra(e) || !valid(e,src+pos))return false;
        if(e.kind==Spawn)++spawns;
        if(e.kind==Target && e.value==255){
            // A target and its NPC lifetime are one atomic decision.
            // Never let a reordered query consume the second half.
            Entry npc{};
            if(size-pos<sizeof npc)return false;
            std::memcpy(&npc,src+pos,sizeof npc);
            if(npc.kind!=Target || npc.value!=255 || npc.seed!=e.seed)return false;
            pos+=sizeof npc;
        }
        order.add(e.kind,e.kind==Spawn?placementKey(src+pos):e.key,offset);
        pos+=extra(e);
    }
    // For a single constructor the existing host placement overrides a
    // different local coordinate. For groups match by the original marker.
    if(spawns==1)for(unsigned i=0;i<order.size;++i)if(order.rows[i].kind==Spawn)order.rows[i].key=0;
    if(src!=data)std::memcpy(data,src,size);
    used=size;
    received=true;
    return true;
}
bool finish(){
    live=false;
    if(!recording && !received)reject(0,0);
    if(!recording && cursor!=used){
        refresh=true;
        for(unsigned i=order.first;i<order.size;++i)if(!order.taken[i]){
            Entry e{};
            std::memcpy(&e,data+order.rows[i].offset,sizeof e);
            // Script grants and non-catalog props cannot be reconstructed
            // from the ground-drop page. Never guess their side effects.
            if(e.kind==Script || (e.kind>=Thrown && !e.value))reject(e.kind,e.key);
        }
    }
    return !failed;
}
static bool decide(Entry& e,void* payload=nullptr){
    if(recording){
        const unsigned bytes=extra(e);
        if(sizeof data-used<sizeof e+bytes || !valid(e,static_cast<unsigned char*>(payload))){
            reject(e.kind,e.key);
            return false;
        }
        std::memcpy(data+used,&e,sizeof e);
        used+=sizeof e;
        if(bytes)std::memcpy(data+used,payload,bytes);
        used+=bytes;
    }else{
        auto identity=e.kind==Spawn && spawns>1?placementKey(payload):e.key;
        auto at=order.claim(e.kind,identity);
        if(at==~0u){
            if(e.kind==Script || (e.kind>=Thrown && !e.value))reject(e.kind,e.key);
            refresh=true;
            return false;
        }
        refresh|=at!=cursor;
        cursor=order.first==order.size?used:order.rows[order.first].offset;
        std::memcpy(&e,data+at,sizeof e);
        at+=sizeof e;
        if(extra(e))std::memcpy(payload,data+at,extra(e));
        if(e.kind==Target && e.value==255){
            Entry npc{};
            std::memcpy(&npc,data+at,sizeof npc);
            npcKey=npc.key;
        }
        // A late callback must not rewind subsequent rolls.
        if(at>seedEnd){st32(discAddr::seed(),e.seed);seedEnd=at;}
    }
    return true;
}
static bool range(unsigned p,unsigned size){
    return p>=0x100000 && p<=0x2000000-size && !(p&3);
}
static unsigned key(unsigned actor){
    unsigned hash=ld8(actor+560)|(ld8(actor+784)<<8);
    for(unsigned i=948;i<=956;i+=4)hash=(hash^ld32(actor+i))*16777619u;
    return hash;
}
// The constructor has already reserved the local object and copied the
// source XYZ. Authorize its arguments before registration in the scene.
void spawn(Cpu& c){
    if(!active())return;
    unsigned pos=c.r[29].w[0];
    if(!range(pos,12)){reject(Spawn,0);return;}
    Placement p{};
    std::memcpy(p.xyz,g_ram+pos,12);
    p.hp=std::bit_cast<float>(c.f[20]);
    Entry e{Spawn,0,c.r[16].w[0]&65535,ld32(discAddr::seed())};
    if(!decide(e,&p) || recording)return;
    std::memcpy(g_ram+pos,p.xyz,12);
    set32(c.r[16],static_cast<short>(e.value));
    c.f[20]=std::bit_cast<unsigned>(p.hp);
}
// 10A9C0 receives a pointer to the caller's requested AI action. The
// native routine still performs transition checks and animation setup.
void action(Cpu& c){
    if(!active())return;
    unsigned actor=c.r[4].w[0],input=c.r[5].w[0];
    if(!range(actor,960) || !range(input,4)){reject(Action,0);return;}
    Entry e{Action,key(actor),ld32(input),ld32(discAddr::seed())};
    if(decide(e) && !recording)st32(input,e.value);
}
// Resolve the approved logical seat BEFORE 10E23C compares and rebinds
// references. NPC targets have no seat. Match their local lifetime key.
bool target(Cpu& c){
    if(!active())return false;
    unsigned obj=c.r[18].w[0],candidate=c.r[19].w[0];
    if(!range(obj,960)){reject(Target,0);return true;}
    if(recording && nativeProbe::extra.enabled)candidate=nativeBattle::target(obj,candidate);
    unsigned seat=254;
    if(candidate){
        seat=255;
        for(unsigned i=worldAuthority::count();i--;)if(worldAuthority::player(i)==candidate){seat=i;break;}
    }
    Entry e{Target,key(obj),seat,ld32(discAddr::seed())};
    if(!decide(e)){set32(c.r[19],0);return true;}
    if(e.value==254)candidate=0;
    else if(e.value==255){
        if(recording){
            if(!range(candidate,960)){reject(Target,e.key);return true;}
            Entry npc{Target,key(candidate),255,e.seed};
            decide(npc);
        }else if(seat!=255 || !range(candidate,960) || key(candidate)!=npcKey){
            candidate=0;
            refresh=true;
        }
    }else{
        candidate=worldAuthority::player(e.value);
        if(!range(candidate,960)){
            if(recording)reject(Target,e.key);
            else refresh=true;
            candidate=0;
        }
    }
    set32(c.r[19],candidate);
    return true;
}
// Install the roll seed before the first branch, including no-drop rolls.
// The host's actual catalog entry and modifiers are authoritative below.
void roll(Cpu&){
    if(!active())return;
    Entry e{Roll,0,0,ld32(discAddr::seed())};
    decide(e);
}
void item(Cpu& c,unsigned site){
    if(!active())return;
    unsigned desc;
    switch(site){
    case 1:if(c.r[10].w[0]!=1089)return;desc=c.r[11].w[0];break;
    case 2:desc=c.r[6].w[0];break;
    case 3:desc=c.r[21].w[0]+328;break;
    case 4:desc=c.r[17].w[0];break;
    default:reject(0,site);return;
    }
    if(!range(desc,72))return;
    Descriptor d{};
    bool supported=encodeItem(desc,d.bytes);
    if(supported){
        auto copy=d;
        supported=decodeItem(copy.bytes);
    }
    // Non-catalog props never accept a replacement descriptor.
    Entry e{Thrown+site-1,0,unsigned(supported),ld32(discAddr::seed())};
    const auto proposed=d;
    if(!decide(e,&d) || recording)return;
    if(e.value!=unsigned(supported)){reject(e.kind,0);return;}
    if(!e.value || !std::memcmp(proposed.bytes,d.bytes,sizeof d))return;
    if(!decodeItem(d.bytes)){reject(e.kind,0);return;}
    // Only catalog indices and initialized fields cross regions, with the
    // model pointer reconstructed from the local catalog before lookup.
    std::memcpy(g_ram+desc,d.bytes,sizeof d);
}
} // namespace worldDecision
