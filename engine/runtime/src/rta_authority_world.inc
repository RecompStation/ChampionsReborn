// Included in ps2::room after the native scheduler and the disc item codecs.
// Observation is confined to the confirmed simulation pass. Actor pointers,
// intrusive references, resource tables and allocator metadata stay local.
namespace worldAuthority {
struct Header {
    unsigned area,tick,living,ground;
    unsigned short enemies,items;
};
struct Enemy {
    unsigned char id,kind,target,terminal;
    float spawn[3],position[3],hp,maximum,damage;
    unsigned effects;
    unsigned short heading,direction;
};
struct Drop {
    unsigned serial,anchor;
    float position[3];
    unsigned char descriptor[72];
};
static_assert(sizeof(Header)==20 && sizeof(Enemy)==48 && sizeof(Drop)==92);
struct Actor {
    unsigned object,seen,sent,correctAt;
    unsigned char aim;
    Enemy previous;
};
struct Item {
    unsigned object,serial,anchor,sent;
    Drop previous;
};
static Actor actors[256]{};
// Lifetime reconciliation runs before delta application. The same eight-bit
// ID, type and marker can belong to a new allocation on one side only.
static bool blocked[256]{};
static Item drops[512]{};
static unsigned serial,actorCursor,itemCursor;
// Gates saves on this client only when an active lifetime cannot be
// reconciled safely. Never synthesize an object or a kill by writing HP.
static bool unresolved;

void reset(){
    for(auto& a:actors)a={};
    std::memset(blocked,0,sizeof blocked);
    for(auto& d:drops)d={};
    serial=actorCursor=itemCursor=0;
    unresolved=false;
}

static unsigned count(){
    return nativeProbe::extra.enabled ? five::capacity : seats;
}
static unsigned player(unsigned seat){
    if(seat>=count())return 0;
    // A borrowed fourth row holds the extra actor. P4's binding travels
    // with the displaced hero, including across a yielding gate script.
    if(seat==3 && nativeProbe::extra.enabled){
        for(const auto& x:nativeProbe::extras){
            if(!x.enabled || !(x.stepping || x.localView || x.gateBorrowed))continue;
            unsigned fourth;
            std::memcpy(&fourth,x.hero+0x43d8,sizeof fourth);
            // Another extra can step while the gate still owns the row.
            if(!nativeBattle::owner(fourth))return fourth;
        }
    }
    if(seat<4)return ld32(discAddr::party()+seat*0x4c30+0x43d8);
    const auto& x=nativeProbe::extras[seat-4];
    return x.enabled ? x.actor : 0;
}
static unsigned char targetSeat(unsigned reference){
    if(!reference)return 254;
    if(reference>=0x100000 && reference<=0x2000000-16 && !(reference&3)){
        unsigned owner=ld32(reference+12);
        if(owner)for(unsigned i=0;i<count();++i)if(player(i)==owner)return static_cast<unsigned char>(i);
    }
    return 255; // NPC or environmental target. Never export the reference.
}
static bool valid(const Enemy& e){
    return e.terminal<=1 && (e.target<count() || e.target>=254) &&
        battle::validPosition(e.spawn) && battle::validPosition(e.position) &&
        e.maximum>0 && e.maximum<=1e7f && e.hp>=-1e7f && e.hp<=e.maximum &&
        e.damage>=0 && e.damage<=1e7f;
}
static bool sample(unsigned obj,Enemy& e){
    projection::Enemy current{};
    if(!projection::sample(obj,current) || nativeBattle::owner(obj))return false;
    e.id=current.id;
    e.kind=current.kind;
    e.terminal=(ld32(obj+12)&8)!=0;
    e.heading=current.heading;
    std::memcpy(e.spawn,current.spawn,12);
    std::memcpy(e.position,current.position,12);
    e.hp=current.hp;
    e.maximum=current.maximum;
    e.damage=std::bit_cast<float>(ld32(obj+200));
    e.effects=ld32(obj+732);
    e.direction=ld16(obj+736);
    e.target=targetSeat(ld32(obj+564));
    return valid(e);
}
void observeEnemy(unsigned obj){
    if(loop.presenting || loop.reset || !obj)return;
    Enemy e{};
    if(!sample(obj,e))return;
    auto& a=actors[e.id];
    if(a.object!=obj)a={};
    a.object=obj;
    a.seen=loop.tick;
}

// An AI target is an intrusive reference. Let the game's original binding
// routine unlink/relink it. Never insert a host pointer into either list.
bool target(Cpu& cpu){
    unsigned obj=cpu.r[18].w[0];
    if(!loop.tick || loop.presenting || !fifth::melee::valid(obj))return false;
    auto& a=actors[ld8(obj+560)];
    if(a.object!=obj || blocked[ld8(obj+560)] || a.correctAt!=loop.tick)return false;
    a.correctAt=0;
    unsigned actor=player(a.aim);
    if(a.aim!=254 && (!fifth::melee::valid(actor) || (ld32(actor+12)&8)))return false;
    set32(cpu.r[19],actor);
    return true;
}

void forgetLoot(unsigned obj){
    if(obj)for(auto& d:drops)if(d.object==obj){d={};return;}
}
void observeLoot(unsigned obj){
    if(loop.presenting || loop.reset || !itemKey(obj) || !dropPosition(g_ram+obj+16))return;
    Item* vacant=nullptr;
    for(auto& d:drops){
        if(d.object==obj)return;
        if(!d.object && !vacant)vacant=&d;
    }
    if(!vacant)return;
    // The same coordinates may hold several drops. Pair each observed
    // lifetime with its placement, distinguishing moving and placed items.
    unsigned anchor=ld32(obj+72)==regional(0x511ba8,0x513de8)?1:2;
    for(unsigned offset=16;offset<28;offset+=4)anchor=(anchor^ld32(obj+offset))*16777619u;
    if(!++serial)++serial;
    *vacant={obj,serial,anchor,0,{}};
}
static bool sample(const Item& item,Drop& d){
    unsigned obj=item.object;
    if(!itemKey(obj) || !dropPosition(g_ram+obj+16))return false;
    d.serial=item.serial;
    d.anchor=item.anchor;
    std::memcpy(d.position,g_ram+obj+16,12);
    if(!encodeItem(obj+328,d.descriptor))return false;
    // Some story props reference entries without a usable item model.
    // Do not publish a record a stock client cannot deserialize safely.
    Drop check=d;
    return decodeItem(check.descriptor);
}

// Verify even when no changed records are due. Only active, live enemies
// participate, not invisible scenery, pooled storage or death animations.
// Current logical drops count, not their process-local destruction history.
static unsigned livingSet(){
    unsigned hash=2166136261u;
    for(const auto& a:actors){
        Enemy e{};
        if(!a.object || loop.tick-a.seen>2 || !sample(a.object,e) ||
           e.hp<=0 || e.terminal)continue;
        hash=(hash^e.id^(unsigned(e.kind)<<8))*16777619u;
        for(float v:e.spawn)hash=(hash^std::bit_cast<unsigned>(v))*16777619u;
    }
    return hash;
}
static unsigned groundSet(){
    unsigned hash=0;
    for(const auto& d:drops){
        if(!d.object || !itemKey(d.object))continue;
        // Check initialized values even on frames with no item deltas.
        // Ignore process-local pointers and unused socket bytes.
        unsigned char fields[72];
        unsigned index=(ld32(d.object+328)-regional(0x3f7650,0x3f8f50))/64;
        writeItemFields(d.object+328,index,fields);
        unsigned piece=d.anchor;
        for(auto byte:fields)piece=(piece^byte)*16777619u;
        // Sum rather than XOR to retain repeated drops at the same spot.
        hash+=piece^(piece>>16);
    }
    return hash;
}
// Reset the per-object refresh clocks, retaining the round-robin cursors
// so requests also cover maps with more than 32 items.
void refresh(){
    for(auto& a:actors)a.sent=0;
    for(auto& d:drops)d.sent=0;
}
unsigned capture(unsigned char *out,unsigned capacity){
    if(!out || capacity<sizeof(Header))return 0;
    Header h{areaKey,loop.tick,livingSet(),groundSet(),0,0};
    unsigned used=sizeof h;
    auto append=[&](const auto& record){
        if(capacity-used<sizeof record)return false;
        std::memcpy(out+used,&record,sizeof record);
        used+=sizeof record;
        return true;
    };
    // Periodically include unchanged records too, so a guest-only fault
    // heals even if its host is idle.
    for(unsigned i=0;i<256;++i){
        auto& a=actors[actorCursor++%256];
        if(!a.object || loop.tick-a.seen>2)continue;
        Enemy e{};
        if(!sample(a.object,e) || e.id!=(actorCursor-1)%256)continue;
        if(a.sent && loop.tick-a.sent<30 && !std::memcmp(&e,&a.previous,sizeof e))continue;
        if(!append(e))break;
        ++h.enemies;
        a.previous=e;
        a.sent=loop.tick;
    }
    for(unsigned i=0;i<512 && h.items<32;++i){
        auto& item=drops[itemCursor++%512];
        if(!item.object)continue;
        Drop d{};
        if(!sample(item,d))continue;
        if(item.sent && loop.tick-item.sent<60 && !std::memcmp(&d,&item.previous,sizeof d))continue;
        if(!append(d))break;
        ++h.items;
        item.previous=d;
        item.sent=loop.tick;
    }
    std::memcpy(out,&h,sizeof h);
    return used;
}

struct ActorChange { Actor *slot; Enemy value; bool retarget; };
struct DropChange { unsigned object; Drop value; };
static void updateDrop(unsigned object,const Drop& d){
    std::memcpy(g_ram+object+16,d.position,12);
    auto desc=g_ram+object+328;
    std::memcpy(desc+4,d.descriptor+4,2);
    std::memcpy(desc+8,d.descriptor+8,26);
    for(unsigned i=36;i<68;i+=8){
        const auto slot=d.descriptor+i;
        std::memcpy(desc+i,slot,slot[0]==255 && slot[1]==255?2:8);
    }
}
// 116750 updates HP and the unconsumed hit accumulator together. A
// discrepancy across zero is repairable only *before* the native reaction,
// for a matching pre-hit health total. Never revive a corpse, synthesize a
// death script or reapply an already consumed hit.
static bool pendingHit(const Enemy& here,const Enemy& host){
    const auto& down=here.hp<=0?here:host;
    const float before=down.hp+down.damage;
    return down.damage>0 && before>0 && before<=down.maximum && here.maximum==host.maximum &&
           std::abs((here.hp+here.damage)-(host.hp+host.damage))<0.001f;
}
static unsigned variant(const unsigned char *descriptor){
    return descriptor[12]&16 ? (descriptor[9]>>3)&31 : 0;
}
bool reconcile(const unsigned char *data,unsigned bytes,bool apply,unsigned& corrections){
    Header h{};
    if(!data || bytes<sizeof h)return false;
    std::memcpy(&h,data,sizeof h);
    if(h.area!=areaKey || h.tick!=loop.tick || h.enemies>256 || h.items>32 ||
       bytes!=sizeof h+h.enemies*sizeof(Enemy)+h.items*sizeof(Drop))return false;
    data+=sizeof h;
    bool seen[256]{};
    unsigned ids[32]{};
    std::vector<ActorChange> changes;
    std::vector<DropChange> loot;
    unsigned deaths=0,deferred=0;
    for(unsigned i=0;i<h.enemies;++i){
        Enemy e{},here{};
        std::memcpy(&e,data,sizeof e);data+=sizeof e;
        if(!valid(e) || seen[e.id])return false;
        seen[e.id]=true;
        if(blocked[e.id]){++deferred;continue;}
        auto& a=actors[e.id];
        // The allocation counter wraps. A stale id cannot write a
        // replacement object, a hero, or a creature on another map.
        if(!a.object || loop.tick-a.seen>2 || !sample(a.object,here) ||
           here.id!=e.id || here.kind!=e.kind || std::memcmp(here.spawn,e.spawn,12))continue;
        if(!std::memcmp(&here,&e,sizeof e))continue;
        if(here.terminal || e.terminal){
            if(here.terminal!=e.terminal)++deaths;
            continue;
        }
        if((here.hp>0)!=(e.hp>0) && !pendingHit(here,e)){++deaths;continue;}
        if(here.hp<=0 && e.hp<=0 && (!here.damage || !e.damage))continue;
        if(battle::distance2(here.position,e.position)>512.f*512.f){++deferred;continue;}
        changes.push_back({&a,e,e.target!=here.target && e.target!=255 && here.target!=255});
    }
    for(unsigned i=0;i<h.items;++i){
        Drop d{};
        std::memcpy(&d,data,sizeof d);data+=sizeof d;
        if(!d.serial || !battle::validPosition(d.position))return false;
        for(unsigned j=0;j<i;++j)if(ids[j]==d.serial)return false;
        ids[i]=d.serial;
        const auto wire=d;
        if(!decodeItem(d.descriptor))return false;
        bool matched=false;
        for(const auto& item:drops)if(item.serial==d.serial && item.anchor==d.anchor){
            Drop here{};
            if(!sample(item,here))continue;
            matched=true;
            if(!std::memcmp(&here,&wire,sizeof here))break;
            // Never transplant a model into an already constructed object.
            if(std::memcmp(here.descriptor,wire.descriptor,4) ||
               variant(here.descriptor)!=variant(wire.descriptor))break;
            if(battle::distance2(here.position,d.position)>512.f*512.f){++deferred;break;}
            loot.push_back({item.object,d});
            break;
        }
        // Serial numbers reflect local observation order and are deliberately
        // absent from the shared checksum. Ask the full drop page to rebind
        // shifted lifetimes instead of applying this delta to a nearby pile.
        if(!matched)++deferred;
    }
    if(!apply)return true;
    for(const auto& change:changes){
        auto& a=*change.slot;
        const auto& e=change.value;
        std::memcpy(g_ram+a.object+16,e.position,12);
        st16(a.object+56,e.heading);
        st32(a.object+552,std::bit_cast<unsigned>(e.hp));
        st32(a.object+556,std::bit_cast<unsigned>(e.maximum));
        st32(a.object+200,std::bit_cast<unsigned>(e.damage));
        st32(a.object+732,e.effects);
        st16(a.object+736,e.direction);
        if(change.retarget){a.aim=e.target;a.correctAt=loop.tick;}
        ++corrections;
    }
    for(const auto& change:loot){
        updateDrop(change.object,change.value);
        ++corrections;
    }
    const unsigned living=livingSet(),ground=groundSet();
    const bool pending=deferred || deaths || living!=h.living || ground!=h.ground;
    if(pending!=unresolved || (pending && loop.tick%300==0))
        std::fprintf(stderr,"[room] authority world tick=%u pending=%u living=%08x/%08x ground=%08x/%08x deaths=%u deferred=%u\n",
                     loop.tick,unsigned(pending),living,h.living,ground,h.ground,deaths,deferred);
    unresolved=pending;
    return true;
}

// The caller restricts this probe to disposable read-only loopback replays.
// Change a matching guest actor after reception, before applying the frame.
bool injectDrift(const unsigned char* world,unsigned bytes,unsigned* missing=nullptr){
    unsigned ignored=0;
    if(!reconcile(world,bytes,false,ignored))return false;
    Header h{};
    std::memcpy(&h,world,sizeof h);
    for(unsigned i=0;i<h.enemies;++i){
        Enemy e{},here{};
        std::memcpy(&e,world+sizeof h+i*sizeof e,sizeof e);
        const auto& a=actors[e.id];
        if(!a.object || loop.tick-a.seen>2 || !sample(a.object,here) ||
           here.hp<=0 || here.id!=e.id || here.kind!=e.kind ||
           std::memcmp(here.spawn,e.spawn,12) || std::memcmp(here.position,e.position,12))continue;
        float shifted=here.position[0]+(here.position[0]>0?-1.f:1.f);
        st32(a.object+16,std::bit_cast<unsigned>(shifted));
        if(missing)*missing=e.id;
        return true;
    }
    return false;
}
} // namespace worldAuthority
