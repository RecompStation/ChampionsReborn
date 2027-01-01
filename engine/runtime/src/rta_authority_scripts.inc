// Native cinematic callbacks can yield, run more than once in a confirmed
// step or drain an entire clip on a skip. Never copy interpreter pointers.
namespace scriptDecision {
enum Kind : unsigned { Start=1, Advance, Skip, Finish };
struct Event { unsigned kind, value, flags; };
static Event events[256];
static unsigned used,cursor;
static unsigned held,pressed,votes;
static bool scanned,approved;
static bool recording,live,failed;
static bool refreshed,received;
static unsigned delayed,delayTick,delayArea,age,lastStart;
// Clients can reach a cue boundary several frames apart. Bound the time
// spent on the same unresolved cue, rather than the duration of the clip.
static constexpr unsigned cueWindow=36;
bool pending(){return delayed!=0;}
static bool needsRefresh(){return refreshed || pending();}
void reset(){
    votes=0;scanned=approved=false;
    refreshed=received=recording=live=failed=false;
    delayed=delayTick=delayArea=age=lastStart=used=cursor=held=pressed=0;
}
static unsigned clockAddress(){return regional(0x44fce0,0x4515e0u);}
static unsigned skipAddress(){return clockAddress()+12;}
// Before the first area barrier the local title sequence can still be
// closing on some clients. Its cue list is not part of the shared map.
static bool active(){return areaKey && live && hostAuthority && loop.running && !loop.presenting;}
static bool valid(const Event& e){
    switch(e.kind){
    case Start:return !e.flags;
    case Advance:return e.flags<4 && e.value<=0x7fffffffu;
    case Skip:return !e.flags && e.value<=1;
    case Finish:return !e.flags && !e.value;
    default:return false;
    }
}
static void begin(bool host){
    scanned=false;
    if(host || areaKey!=delayArea || loop.tick!=delayTick+1){
        delayed=age=lastStart=0;
    }
    refreshed=pending();
    live=true;failed=received=false;recording=host;cursor=0;used=delayed;
    // Extra actors may sleep during a cinematic, so their borrowed pad
    // structures can be stale. Sample their canonical confirmed reports.
    unsigned down=0;
    if(host){
        for(unsigned i=0;i<seats && i<4;++i)
            if(loop.input[i][1]&8)down|=1u<<i;
        if(five::active)for(const auto& x:nativeProbe::extras)
            if(x.enabled && (x.pad[1]&8))down|=1u<<x.index;
        down&=dialogueSeats();
    }
    pressed=loop.tick>1 ? down&~held : 0;
    held=down;
}
static bool receive(const unsigned char* data,unsigned bytes){
    if(!live || recording || received || bytes>sizeof events-delayed*sizeof(Event) || bytes%sizeof(Event))return false;
    received=true;
    used=delayed+bytes/sizeof(Event);
    if(bytes)std::memcpy(events+delayed,data,bytes);
    for(unsigned i=delayed;i<used;++i)if(!valid(events[i]))return false;
    return true;
}
// Polls may run at different rates. Only a matching native callback may
// consume a clip start, positive skip (drains rewards), or teardown.
static void passPolls(unsigned wanted){
    while(cursor<used){
        const Event& next=events[cursor];
        if(next.kind==wanted || (next.kind!=Advance && !(next.kind==Skip && !next.value)))break;
        if(next.kind==Advance)st32(clockAddress(),next.value);
        ++cursor;
        refreshed=true;
    }
}
static bool reject(unsigned kind){
    if(!failed)std::fprintf(stderr,"[room] scene mismatch tick=%u event=%u cursor=%u count=%u\n",
                            loop.tick,kind,cursor,used);
    failed=true;
    return false;
}
static bool consume(Event& e){
    if(failed)return false;
    if(recording){
        if(used>=std::size(events) || !valid(e))return reject(e.kind);
        events[used++]=e;
    }else{
        if(cursor>=used || events[cursor].kind!=e.kind)return reject(e.kind);
        e=events[cursor++];
    }
    if(e.kind==Start || e.kind==Finish || (e.kind==Skip && e.value))
        std::fprintf(stderr,"[room] host scene tick=%u event=%u value=%x\n",loop.tick,e.kind,e.value);
    return true;
}
static bool finish(){
    live=false;
    if(!recording && !failed){
        const unsigned first=cursor;
        passPolls(0);
        // If the last clock poll was missed before a natural ending,
        // let the next native pass run those cues before it tears down.
        if(cursor<used && events[cursor].kind==Finish){
            for(unsigned i=cursor;i>first;--i)if(events[i-1].kind==Advance){
                cursor=i-1;
                break;
            }
        }
        delayed=used-cursor;
        delayTick=loop.tick;
        delayArea=areaKey;
        if(delayed){
            // A clip can open or close one confirmed step later on a
            // guest. Never synthesize calls or retain guest pointers.
            if(cursor)age=0;
            if(++age>cueWindow)return reject(events[cursor].kind);
            std::memmove(events,events+cursor,delayed*sizeof(Event));
        }else age=0;
    }
    return !failed;
}
// 143F84 supplies the local CUT data and a terminated clip name. Require
// the same named entry on P1 before registering callbacks on a guest.
bool open(Cpu& c){
    if(!active())return false;
    unsigned name=c.r[5].w[0], hash=2166136261u;
    if(name>=0x100000 && name<=0x2000000-80){
        unsigned i=0;
        for(;i<80 && ld8(name+i);++i)hash=(hash^ld8(name+i))*16777619u;
        Event e{Start,hash,0};
        // A local trigger may run one step early or fire again just after
        // teardown. Without P1 authorization return the native "not opened"
        // result and request a refresh. Never consume a different Start.
        if(!recording && lastStart!=hash)passPolls(Start);
        if(!recording && i && i<80 && (cursor==used ||
           (lastStart==hash && events[cursor].kind!=Start))){
            refreshed=true;
            set32(c.r[2],0);
            c.pc=c.r[31].w[0];
            return true;
        }
        if(i && i<80 && consume(e) && e.value==hash){
            lastStart=hash;
            votes=pressed=0;scanned=approved=false;
            return false;
        }
    }
    reject(Start);
    set32(c.r[2],0);
    c.pc=c.r[31].w[0];
    return true;
}
// 199BC0 computes time from the integer frame counter. r30 suppresses
// script advancement on a paused pass. Keep audio and camera state local.
void advance(Cpu& c){
    if(!active())return;
    if(!recording){
        passPolls(Advance);
        if(cursor==used || events[cursor].kind!=Advance){
            set32(c.r[30],1);
            st8(skipAddress(),0);
            refreshed=true;
            return;
        }
    }
    Event e{Advance,ld32(clockAddress()),unsigned(c.r[30].w[0]!=0) | (unsigned(ld8(skipAddress())!=0)<<1)};
    if(!consume(e) || recording)return;
    st32(clockAddress(),e.value);
    set32(c.r[30],e.flags&1);
    st8(skipAddress(),e.flags>>1);
}
// Only visit this site when the original game permits skipping. Match
// the one-shot 0x800 test and the input debounce in 174410.
void extraSkip(){
    if(!active() || !recording)return;
    scanned=true;
    const unsigned required=dialogueSeats();
    votes&=required;
    if(!ld32(regional(0x41bfc0,0x41d8c0u)))votes|=pressed&required;
    pressed=0;
    approved|=required && votes==required;
}
// 199E24 follows the native pad scan. The host picks the branch before
// 199EB0 consumes the remaining cue list, including scripted rewards.
void skip(){
    if(!active())return;
    // Override the original any-controller result only at a skippable
    // poll. Preserve scripted endings. Guests use only the host event.
    if(recording && scanned)st8(skipAddress(),approved);
    scanned=false;
    if(!recording){
        // A repeated pad scan must not consume the next clock or skip.
        if(cursor==used || events[cursor].kind!=Skip){
            st8(skipAddress(),0);
            refreshed=true;
            return;
        }
    }
    Event e{Skip,unsigned(ld8(skipAddress())!=0),0};
    if(consume(e) && !recording)st8(skipAddress(),e.value);
}
bool finishScene(){
    if(!active())return true;
    // An earlier local end-of-clip poll must wait for the host. Leave the
    // callback registered without consuming another decision or cue.
    if(!recording){
        if(cursor<delayed)passPolls(Finish);
        if(cursor==used || events[cursor].kind!=Finish)return false;
        lastStart=0;
    }
    Event e{Finish,0,0};
    votes=pressed=0;scanned=approved=false;
    return consume(e);
}
}
