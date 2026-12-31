// Included in ps2::room. Run only on a confirmed step with the resident
// fourth row restored. Never read the predicted clone or a private save.
namespace authorityHeroes {
using Byte=unsigned char;
constexpr unsigned groups=3, slots=64, itemSize=72, bagSize=0x1208;
constexpr unsigned noBag=0xff, noItem=0xff;
constexpr unsigned bound=1, fallen=2, gear=4;
struct Hero {
    unsigned identity,flags;
    float xyz[3];
    unsigned short heading,delay;
    float hp,maxHp,mana,maxMana;
    unsigned xp,gold,bagHash[groups];
    Byte count[groups],worn[17],level,earned;
    unsigned short direction;
    float damage;
    unsigned effects;
    unsigned reserved;
};
struct State {
    unsigned magic,roster,tick,detail;
    Hero heroes[8];
};
constexpr unsigned bytes=sizeof(State),fullBytes=bytes+slots*itemSize;
static_assert(sizeof(Hero)==96 && bytes==784 && fullBytes==5392);
static unsigned pendingMask=0,pendingBags=0;

static unsigned read(const Byte* p){
    unsigned value;
    std::memcpy(&value,p,4);
    return value;
}
static unsigned mix(unsigned hash,const Byte* p,unsigned n){
    for(unsigned i=0;i<n;++i)hash=(hash^p[i])*16777619u;
    return hash;
}
static unsigned roster(){
    return five::active && nativeProbe::extra.enabled?five::capacity:seats;
}
static unsigned row(unsigned seat){return discAddr::party()+std::min(seat,3u)*0x4c30;}
static unsigned timer(unsigned seat){return regional(0x4f84a8,0x4f9da8u)+seat*2;}
static Byte* hero(unsigned seat){
    return seat<4?g_ram+row(seat):nativeProbe::extras[seat-4].hero;
}
static unsigned actor(unsigned seat){
    if(seat<4 && !(activeSeats()&(1u<<seat)))return 0;
    // A gate script can yield while a borrowed row is live. Neither
    // side of that swap is authoritative until the owner returns it.
    if(seat>=3)for(const auto& x:nativeProbe::extras)
        if(x.enabled && (seat==3 || seat==x.index) &&
           (x.localView || x.stepping || x.gateBorrowed))return 0;
    if(seat>=4 && !nativeBattle::ready(nativeProbe::extras[seat-4]))return 0;
    const unsigned a=read(hero(seat)+0x43d8);
    return fifth::melee::valid(a) && ld32(a+968)==std::min(seat,3u)?a:0;
}
// Run after committing the host result and before swapping a local extra
// into the fourth row. A borrowed row keeps its previous confirmed sample.
static void presentParty(){
    if(!five::active || !nativeProbe::extra.enabled)return;
    for(unsigned i=0;i<roster();++i){
        const auto a=actor(i);
        if(!a)continue;
        const auto p=hero(i);
        five::Snapshot s{};
        std::memcpy(&s.x,g_ram+a+16,12);
        s.heading=ld16(a+56);
        s.action=p[88];
        std::memcpy(&s.hp,p+0xac,8);
        std::memcpy(&s.mana,p+0xc0,8);
        if(!(std::abs(s.hp)<=1e7f && std::abs(s.mana)<=1e7f &&
             s.maxHp>0 && s.maxMana>=0 && s.action && s.action<=80))continue;
        s.hp=std::clamp(s.hp,0.f,s.maxHp);
        s.mana=std::clamp(s.mana,0.f,s.maxMana);
        if(s.valid())five::presentation[i]=s;
    }
}
// A parked P4 sends no owner samples in the next map. Its resident
// actor is still created by the disc. Use only its position and facing.
static bool spawnAnchor(unsigned fourth,five::Snapshot& pos){
    if(!fourth || fourth!=actor(3))return false;
    pos=five::party[3];
    if(pos.valid())return true;
    std::memcpy(&pos.x,g_ram+fourth+16,12);
    pos.heading=ld16(fourth+56);
    return std::abs(pos.x)<1e6f && std::abs(pos.y)<1e6f && std::abs(pos.z)<1e6f;
}
static unsigned identity(const Byte* p){
    unsigned n=0;
    while(n<32 && p[n])++n;
    return mix(mix(2166136261u,p,n),p+80,8); // name, class and race
}
static bool valid(const Hero& h){
    for(auto v:h.xyz)if(!(std::abs(v)<1e6f))return false;
    return h.maxHp>0 && h.maxHp<=1e7f && h.hp>=-1e7f && h.hp<=1e7f &&
        h.maxMana>=0 && h.maxMana<=1e7f && h.mana>=-1e7f && h.mana<=1e7f &&
        h.level && h.level<=80 && h.earned<=80 && h.gold<=99999999 && h.xp<=0x7fffffff &&
        h.damage>=0 && h.damage<=1e7f && h.delay<=240 && !h.reserved && !(h.flags&~(bound|fallen|gear));
}

// Match writeItemFields on both the live EE rows and the parked hero
// buffers. Send catalogue ordinals, never guest pointers or scratch data.
static bool item(const Byte* src,Byte* dest,unsigned bag,unsigned index){
    const unsigned def=read(src),base=regional(0x3f7650,0x3f8f50);
    if(def<base-836*64 || def==base-64 || def>=base+items::count*64 ||
       ((def-base)&63) || ld8(def+29)!=bag ||
       src[34]!=index || src[35])return false;
    unsigned id=def<base?0u-(base-def)/64:(def-base)/64;
    std::memset(dest,0,itemSize);
    std::memcpy(dest,&id,4);
    std::memcpy(dest+4,src+4,2);
    std::memcpy(dest+8,src+8,26);
    for(unsigned i=36;i<68;i+=8)
        std::memcpy(dest+i,src+i,src[i]==255 && src[i+1]==255?2:8);
    return true;
}
static bool inventoryBag(unsigned seat,Hero& h,unsigned b,Byte* detail=nullptr){
    auto bag=hero(seat)+0x130+b*bagSize;
    unsigned count=read(bag+0x1200);
    if(count>slots)return false;
    h.count[b]=static_cast<Byte>(count);
    unsigned hash=2166136261u;
    for(unsigned j=0;j<count;++j){
        Byte fields[itemSize];
        if(!item(bag+j*itemSize,fields,b,j))return false;
        hash=mix(hash,fields,itemSize);
        if(detail)std::memcpy(detail+j*itemSize,fields,itemSize);
    }
    h.bagHash[b]=hash;
    return true;
}
// Local comparison only. Never send a stale equipped pointer or an invalid
// bag, but let a validated host correction replace either on the guest.
constexpr unsigned invalidSlot=0xfe;
static bool inventory(unsigned seat,Hero& h,Byte* detail=nullptr,unsigned group=noBag,bool comparing=false){
    const auto p=hero(seat);
    for(unsigned b=0;b<groups;++b){
        if(inventoryBag(seat,h,b,group==b?detail:nullptr))continue;
        if(!comparing)return false;
        h.count[b]=invalidSlot;
    }
    for(unsigned i=0;i<17;++i){
        unsigned address=read(p+0x43f0+4*i);
        h.worn[i]=noItem;
        if(!address || address==~0u)continue;
        unsigned offset=address-row(seat)-0x130,b=offset/bagSize,j=offset%bagSize/itemSize;
        if(b>=groups || h.count[b]==invalidSlot || j>=h.count[b] || offset%bagSize%itemSize){
            if(!comparing)return false;
            h.worn[i]=invalidSlot;
            continue;
        }
        h.worn[i]=static_cast<Byte>(b*slots+j);
    }
    return true;
}
static bool capture(Byte* dst,bool full=false,unsigned requested=noBag){
    pendingMask=pendingBags=0;
    const unsigned n=roster();
    if(!dst || n<2 || n>8 || !loop.running || loop.presenting)return false;
    if(requested!=noBag && (!full || requested>=n*groups))return false;
    State s{};
    s.magic=0x31485243;
    s.roster=n;
    s.tick=loop.tick;
    s.detail=noBag;
    if(full)std::memset(dst+bytes,0,fullBytes-bytes);
    for(unsigned i=0;i<n;++i){
        auto& h=s.heroes[i];
        auto p=hero(i);
        auto a=actor(i);
        if(!a)continue;
        h.identity=identity(p);
        h.flags=bound|(ld32(a+12)&8?fallen:0);
        std::memcpy(h.xyz,g_ram+a+16,12);
        h.heading=ld16(a+56);
        h.damage=fifth::melee::value(a+200);
        h.effects=ld32(a+732);
        h.direction=ld16(a+736);
        h.delay=i<4?ld16(timer(i)):nativeProbe::extras[i-4].reviveDelay;
        std::memcpy(&h.hp,p+0xac,8);
        std::memcpy(&h.mana,p+0xc0,8);
        h.level=p[88];h.earned=p[89];
        h.xp=read(p+92);h.gold=read(p+228);
        if(!valid(h)){h={};continue;}
        bool selected=full && (requested==noBag?(loop.tick/60)%n:requested/groups)==i;
        unsigned group=requested==noBag?(loop.tick/60/n)%groups:requested%groups;
        if(inventory(i,h,selected?dst+bytes:nullptr,group)){
            h.flags|=gear;
            if(selected)s.detail=i*groups+group;
        }else if(selected)std::memset(dst+bytes,0,fullBytes-bytes);
    }
    std::memcpy(dst,&s,bytes);
    return true;
}

// Named definitions precede the regular catalogue. Only signed ordinals
// -836..-2 are valid here, as in the original card and ground-item paths.
static bool decodeInventoryItem(Byte* p){
    unsigned id=read(p);
    if(id<items::count)return decodeItem(p);
    if(id<unsigned(-836) || id>unsigned(-2) || items::Collection::marked(p))return false;
    const unsigned def=regional(0x3f7650,0x3f8f50)-(0u-id)*64;
    const unsigned name=ld32(def);
    if(name<0x100000 || name>0x2000000-128 || !ld8(name) ||
       !std::memchr(g_ram+name,0,128))return false;
    unsigned model=ld16(def+52);
    if(p[12]&16)model+=(p[9]>>3)&31;
    if(model>=134 || !ld32(regional(0x3e9ce0,0x3eb5e0)+16*model))return false;
    std::memcpy(p,&def,4);
    return true;
}

// Decode only into local staging buffers. Reconstruct the slot number on
// this machine after checking the canonical fields and the bag category.
static bool unpack(const Byte* data,const Hero& h,unsigned group,Byte* result){
    const unsigned count=h.count[group];
    if(mix(2166136261u,data,count*itemSize)!=h.bagHash[group])return false;
    for(unsigned i=0;i<count;++i){
        auto at=result+i*itemSize;
        std::memcpy(at,data+i*itemSize,itemSize);
        if(!decodeInventoryItem(at) || ld8(read(at)+29)!=group)return false;
        for(unsigned j=36;j<68;j+=8){
            unsigned kind=at[j]+256u*at[j+1];
            if(kind!=65535 && kind>36)return false;
        }
        at[34]=static_cast<Byte>(i);
        Byte check[itemSize];
        if(!item(at,check,group,i) || std::memcmp(check,data+i*itemSize,itemSize))return false;
    }
    return true;
}
static bool reconcile(const Byte* src,bool apply,unsigned& corrected,bool full=false,unsigned requested=noBag){
    pendingMask=pendingBags=0;
    if(!src || !loop.running || loop.presenting)return false;
    State s;
    std::memcpy(&s,src,bytes);
    if(s.magic!=0x31485243 || s.roster!=roster() || s.roster<2 || s.roster>8 || s.tick!=loop.tick)return false;
    Hero local[8]{};
    Byte decoded[slots*itemSize];
    bool replace=false;
    if(requested!=noBag && (!full || requested>=s.roster*groups))return false;
    const unsigned expected=requested==noBag?(loop.tick/60)%s.roster*groups+(loop.tick/60/s.roster)%groups:requested;
    if(s.detail!=noBag && (!full || s.detail>=groups*s.roster || s.detail!=expected ||
       !(s.heroes[s.detail/groups].flags&gear)))return false;
    // Preflight the whole roster before writing even the first actor.
    for(unsigned i=0;i<s.roster;++i){
        const auto& h=s.heroes[i];
        unsigned a=actor(i);
        if(!h.flags){if(a)pendingMask|=1u<<i;continue;}
        if(!(h.flags&bound) || !valid(h))return false;
        if(h.flags&gear){
            for(unsigned c:h.count)if(c>slots)return false;
            for(unsigned ref:h.worn)if(ref!=noItem &&
                (ref/slots>=groups || ref%slots>=h.count[ref/slots]))return false;
        }
        if(!a){pendingMask|=1u<<i;continue;}
        if(h.identity!=identity(hero(i)))return false;
        auto& old=local[i];
        old.flags=bound;
        if(!(h.flags&gear) || !inventory(i,old,nullptr,noBag,true)){pendingMask|=1u<<i;continue;}
        old.flags|=gear;
        for(unsigned b=0;b<groups;++b){
            if(old.count[b]==h.count[b] && old.bagHash[b]==h.bagHash[b])continue;
            if(s.detail!=i*groups+b){
                pendingMask|=1u<<i;
                pendingBags|=1u<<(i*groups+b);
                continue;
            }
            if(!unpack(src+bytes,h,b,decoded))return false;
            replace=true;
        }
    }
    if(!apply)return true;
    for(unsigned i=0;i<s.roster;++i){
        const auto& h=s.heroes[i];
        const auto& old=local[i];
        if(!(old.flags&bound))continue;
        auto a=actor(i);
        auto p=hero(i);
        bool changed=false;
        auto update=[&](Byte* dst,const void* data,unsigned size){
            if(std::memcmp(dst,data,size)){
                std::memcpy(dst,data,size);
                changed=true;
            }
        };
        update(g_ram+a+16,h.xyz,12);
        update(g_ram+a+56,&h.heading,2);
        // Feed pending hits into the normal reaction and death handlers,
        // independently of whether the local predicted actor took a hit.
        update(g_ram+a+200,&h.damage,4);
        update(g_ram+a+732,&h.effects,4);
        update(g_ram+a+736,&h.direction,2);
        if(bool(ld32(a+12)&8)!=bool(h.flags&fallen)){
            st32(a+12,(ld32(a+12)&~8u)|(h.flags&fallen?8u:0u));
            changed=true;
        }
        if(i<4){
            if(ld16(timer(i))!=h.delay){st16(timer(i),h.delay);changed=true;}
        }else{
            auto& delay=nativeProbe::extras[i-4].reviveDelay;
            if(delay!=h.delay){delay=h.delay;changed=true;}
        }
        update(p+0xac,&h.hp,8);
        update(p+0xc0,&h.mana,8);
        update(p+88,&h.level,2);
        update(p+92,&h.xp,4);
        update(p+228,&h.gold,4);
        if(old.flags&gear){
            if(replace && s.detail/groups==i){
                unsigned b=s.detail%groups,count=h.count[b];
                auto bag=p+0x130+b*bagSize;
                std::memcpy(bag,decoded,count*itemSize);
                std::memcpy(bag+0x1200,&count,4);
                changed=true;
            }
            for(unsigned j=0;j<17;++j){
                unsigned ref=h.worn[j],was=old.worn[j];
                if(ref==was)continue;
                unsigned b=ref/slots;
                if(ref!=noItem && s.detail!=i*groups+b &&
                   (old.count[b]!=h.count[b] || old.bagHash[b]!=h.bagHash[b])){
                    // Never leave an equipped pointer to a removed slot.
                    if(was==invalidSlot || (was!=noItem && replace && s.detail==i*groups+was/slots && was%slots>=h.count[was/slots])){
                        unsigned empty=0;
                        update(p+0x43f0+4*j,&empty,4);
                    }
                    continue;
                }
                unsigned address=ref==noItem?0:row(i)+0x130+b*bagSize+(ref%slots)*itemSize;
                update(p+0x43f0+4*j,&address,4);
            }
        }
        if(changed)++corrected;
    }
    return true;
}
} // namespace authorityHeroes
