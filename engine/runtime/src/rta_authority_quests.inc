// Confirmed campaign progress only. Room-local SCR heaps contain addresses
// and interpreter state, and must never be copied between discs.
namespace questDecision {
using namespace authorityHeroes;
struct Mission {unsigned identity, bits;};
struct Snapshot {unsigned difficulty,count,mask; Mission players[8];};
constexpr unsigned limit=8192;
static Byte* story(){return g_ram+regional(0x86da80,0x870480);}
static bool corrected;
static unsigned deferred,waiting,waitingArea;
void reset(){corrected=false;deferred=waiting=waitingArea=0;}
bool pending(){return deferred!=0;}
static bool needsRefresh(){return corrected || pending();}

// The host publishes the complete dialogue state and the catalogue name
// each step. Resolve names locally, even for a same-region room.
static unsigned routeSize(const Byte* name){
    auto end=static_cast<const Byte*>(std::memchr(name,0,9));
    return end?unsigned(end-name)+1:0;
}
static void captureRoute(unsigned& speaker,unsigned& closing,Byte (&name)[9],Byte& clear){
    speaker=loop.speaker;
    closing=loop.closingSeats;
    std::memset(name,0,sizeof name);
    clear=areaKey && !loadingArea && destinationAddress && !ld8(destinationAddress);
    if(!destinationAddress || !ld8(destinationAddress))return;
    const Byte* local=g_ram+destinationAddress;
    unsigned size=routeSize(local);
    if(catalogLevel(local,size) && std::memcmp(local,"intro",6))
        std::memcpy(name,local,size);
}
static bool applyRoute(unsigned speaker,unsigned closing,const Byte (&name)[9],Byte clear){
    if(clear>1 || (clear && name[0]))return false;
    if((speaker!=five::limit && speaker>=roster()) || (closing>>roster()))return false;
    unsigned size=routeSize(name);
    unsigned at=catalogLevel(name,size);
    if(name[0] && (!at || !destinationAddress || !std::memcmp(name,"intro",6)))return false;
    for(unsigned i=size;i<sizeof name;++i)if(name[i])return false;
    corrected|=loop.speaker!=speaker || loop.closingSeats!=closing;
    loop.speaker=speaker;
    loop.closingSeats=closing;
    if(!destinationAddress || loadingArea)return true;
    Byte* local=g_ram+destinationAddress;
    // Exit Multiplayer and non-catalogue script transitions are local.
    if(!std::memcmp(local,"intro",6))return true;
    if(at){
        if(std::memcmp(local,g_ram+at,size)){
            std::memcpy(local,g_ram+at,size);
            corrected=true;
        }
    }else if(clear && areaKey && *local && catalogLevel(local,routeSize(local))){
        *local=0; // stale guest travel must not start a different barrier
        corrected=true;
    }
    return true;
}

// clearStoryFlags/getv/setv store name, NUL, signed byte, ..., empty name.
// The save encoder expands each record to a 32-byte name and a word.
static unsigned length(const Byte* p,unsigned size){
    unsigned at=0,rows=0;
    while(at<size){
        if(!p[at])return at+1;
        const unsigned start=at;
        while(at<size && p[at])++at;
        if(at-start>=32 || at+1>=size || ++rows>=320)return 0;
        at+=2;
    }
    return 0;
}
static unsigned mode(){
    const unsigned d=ld32(discAddr::difficulty());
    return !ld32(discAddr::arena()) && d<=3?d:0;
}
static unsigned capture(Byte* dst,unsigned capacity){
    Snapshot s{};
    s.difficulty=mode();
    s.count=roster();
    if(s.count>8)return 0;
    const unsigned n=length(story(),limit);
    if(!n || sizeof s+n>capacity)return 0;
    if(s.difficulty)for(unsigned i=0;i<s.count;++i)if(actor(i)){
        s.mask|=1u<<i;
        const auto* h=hero(i);
        auto& row=s.players[i];
        row.identity=identity(h);
        for(unsigned j=0;j<13;++j)
            row.bits|=(h[0x4bbf+13*s.difficulty+j]&3u)<<(2*j);
        for(unsigned j=0;j<2;++j)
            row.bits|=((h[0x4c1a+j]>>s.difficulty)&1u)<<(26+j);
    }
    std::memcpy(dst,&s,sizeof s);
    std::memcpy(dst+sizeof s,story(),n);
    return sizeof s+n;
}
static bool apply(const Byte* src,unsigned bytes,bool write){
    Snapshot s;
    if(bytes<=sizeof s || bytes>sizeof s+limit)return false;
    std::memcpy(&s,src,sizeof s);
    const unsigned n=bytes-sizeof s;
    if(s.count>8 || s.count!=roster() || s.difficulty>3 || (write && s.difficulty!=mode()) ||
       (s.mask>>s.count) || (!s.difficulty && s.mask) ||
       length(src+sizeof s,n)!=n)return false;
    unsigned unavailable=0;
    for(unsigned i=0;i<8;++i){
        const auto& row=s.players[i];
        if(s.mask&(1u<<i)){
            if(row.bits>>28)return false;
            // During a gate the resident row can still belong to an
            // extra seat. Wait for the next complete host snapshot.
            if(write && !actor(i))unavailable|=1u<<i;
            else if(write && row.identity!=identity(hero(i)))return false;
        }else if(row.bits || row.identity)return false;
    }
    if(!write)return true;
    if(waitingArea!=areaKey)reset();
    waitingArea=areaKey;
    corrected=deferred!=0;
    deferred=unavailable;
    if(!deferred)waiting=0;
    else if(++waiting>120)return false;
    // setv appends into an already-cleared buffer without writing a new
    // sentinel. Remove stale guest rows when replacing a longer table.
    if(std::memcmp(story(),src+sizeof s,n)){
        corrected=true;
        std::memcpy(story(),src+sizeof s,n);
        std::memset(story()+n,0,limit-n);
    }
    for(unsigned i=0;i<s.count;++i)if((s.mask&~unavailable)&(1u<<i)){
        auto* h=hero(i);
        const unsigned bits=s.players[i].bits;
        for(unsigned j=0;j<13;++j){
            auto& flags=h[0x4bbf+13*s.difficulty+j];
            corrected|=(flags&3u)!=((bits>>(2*j))&3u);
            flags=Byte((flags&~3u)|((bits>>(2*j))&3u));
        }
        for(unsigned j=0;j<2;++j){
            auto& flags=h[0x4c1a+j];
            corrected|=((flags>>s.difficulty)&1u)!=((bits>>(26+j))&1u);
            flags=Byte((flags&~(1u<<s.difficulty))|(((bits>>(26+j))&1u)<<s.difficulty));
        }
    }
    return true;
}
}
