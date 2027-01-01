// One host-ordered transcript of the confirmed step. The guest consumes
// operands before native hit reactions and death branches. Animation,
// scripts, allocator side effects and level-up logic still run locally.
#include "rta_authority_order.inc"
namespace combatDecision {
enum Kind : unsigned { Strike=1, EnemyInput, EnemyLife, Credit, PlayerInput, PlayerLife, Regen, Potion, XP };
struct Decision {
    unsigned kind, key, value, delta, effects, direction;
};
static_assert(sizeof(Decision)==24);
// A single confirmed step can batch many native AI updates after travel.
constexpr unsigned plainLimit=38000;
static Decision records[131072];
// Scripted grants and direct healing can bypass the attack routines.
// Commit final totals at the same step boundary, before presentation.
struct Totals {
    unsigned identity,xp;
    float hp,maxHp,mana,maxMana;
    unsigned char level,earned;
    unsigned short reserved;
};
static Totals totals[8];
static_assert(sizeof(Totals)==28 && plainLimit*sizeof(Decision)+sizeof(totals)+4<=896*1024);
constexpr unsigned prefix=4+sizeof(totals);
static unsigned used, cursor, missedStrikes, extraStrikes;
static DecisionOrder<std::size(records)> order;
static bool recording, live, failed, received, refresh;
static bool needsRefresh(){return refresh;}

bool begin(bool host){
    used=cursor=missedStrikes=extraStrikes=0;
    order.reset();
    received=refresh=failed=false;
    recording=host;
    live=true;
    return true;
}
static bool active(){
    return live && hostAuthority && loop.running && !loop.presenting;
}
static void reject(unsigned kind,unsigned key){
    if(!failed)std::fprintf(stderr,
        "[room] invalid combat decision tick=%u index=%u count=%u expected=%u/%x received=%u/%x\n",
        loop.tick,cursor,used,kind,key,cursor<used?records[cursor].kind:0,cursor<used?records[cursor].key:0);
    failed=true;
}
static bool bounded(unsigned value){
    float f=std::bit_cast<float>(value);
    return f>=-1e7f && f<=1e7f;
}
static bool valid(const Decision& d){
    if(d.kind<PlayerInput){
        if(!d.kind)return false;
    }else if(d.key>=authorityHeroes::roster())return false;
    switch(d.kind){
        case Credit:return d.value==~0u || d.value<authorityHeroes::roster();
        case XP:return d.value<=9999999;
        case Strike:return bounded(d.value) && bounded(d.delta) && bounded(d.effects);
        case PlayerInput:case EnemyInput:
            return bounded(d.value) && bounded(d.delta) && d.direction<=65535;
        case Potion:return bounded(d.value) && bounded(d.delta) && bounded(d.effects) && bounded(d.direction);
        case Regen:case PlayerLife:case EnemyLife:return bounded(d.value);
        default:return false;
    }
}
static bool validTotals(const Totals& t){
    return !t.reserved && t.xp<=0x7fffffff && t.level && t.level<=80 && t.earned<=80 &&
           t.maxHp>0 && t.maxHp<=1e7f && t.hp>=-1e7f && t.hp<=1e7f &&
           t.maxMana>=0 && t.maxMana<=1e7f && t.mana>=-1e7f && t.mana<=1e7f;
}
unsigned capture(unsigned char* dst,unsigned capacity){
    const unsigned bytes=prefix+used*sizeof(Decision);
    live=false;
    if(!dst || !recording || failed || capacity<prefix)return 0;
    std::memset(totals,0,sizeof totals);
    for(unsigned i=0;i<authorityHeroes::roster();++i){
        if(!authorityHeroes::actor(i))continue;
        auto p=authorityHeroes::hero(i);
        auto& t=totals[i];
        t.identity=authorityHeroes::identity(p);
        t.xp=authorityHeroes::read(p+92);
        t.level=p[88];t.earned=p[89];
        std::memcpy(&t.hp,p+172,8);
        std::memcpy(&t.mana,p+192,8);
        if(!validTotals(t))t={};
    }
    std::memcpy(dst,&used,4);
    std::memcpy(dst+4,totals,sizeof totals);
    if(used>plainLimit){
        unsigned size=decisionBurst::encode<6>(records,bytes-prefix,dst+prefix,capacity-prefix);
        if(!size)return 0;
        unsigned marker=used|decisionBurst::packed;
        std::memcpy(dst,&marker,4);
        return prefix+size;
    }
    if(capacity<bytes)return 0;
    std::memcpy(dst+prefix,records,bytes-prefix);
    return bytes;
}
bool receive(const unsigned char* src,unsigned length){
    if(!src || !live || recording || length<prefix || received)return false;
    unsigned n;
    std::memcpy(&n,src,4);
    const bool packed=n&decisionBurst::packed;
    n&=~decisionBurst::packed;
    if(n>std::size(records) || packed!=(n>plainLimit))return false;
    std::memcpy(totals,src+4,sizeof totals);
    for(unsigned i=0;i<8;++i)if(totals[i].level &&
        (i>=authorityHeroes::roster() || !validTotals(totals[i])))return false;
    if(packed){
        if(!decisionBurst::decode<6>(src+prefix,length-prefix,records,n*sizeof(Decision)))return false;
    }else{
        if(length!=prefix+n*sizeof(Decision))return false;
        std::memcpy(records,src+prefix,length-prefix);
    }
    for(unsigned i=0;i<n;++i)if(!valid(records[i]))return false;
    for(unsigned i=0;i<n;++i)order.add(records[i].kind,records[i].key,i);
    received=true;
    used=n;
    return true;
}
static bool decide(Decision& d);
bool finish(){
    live=false;
    if(!recording && !received)return false;
    if(!recording && loop.tick==490 && authorityFaultTest() && os::env("RTA_TEST_EVENT_REPAIR")=="1"){
        // Pick a key absent from the transcript, even in a busy fight.
        static bool keys[std::size(records)+1];
        std::memset(keys,0,sizeof keys);
        for(unsigned i=0;i<used;++i)if(records[i].kind==Strike && records[i].key<=used)keys[records[i].key]=true;
        unsigned key=0;
        while(keys[key])++key;
        Decision probe{Strike,key};
        bool suppressed=!decide(probe) && !failed && refresh;
        std::fprintf(stderr,"[room] combat recovery probe tick=%u suppressed=%u\n",loop.tick,unsigned(suppressed));
        if(!suppressed)return false;
    }
    if(!recording && cursor!=used){
        // A missing credit is safe only alongside a host-confirmed death.
        // Never replay a kill or grant. The end-of-step totals and the
        // host's world refresh carry the resulting state instead.
        refresh=true;
        std::vector<unsigned> deaths;
        for(unsigned i=0;i<used;++i){
            const auto& d=records[i];
            if(d.kind==EnemyLife && std::bit_cast<float>(d.value)<=0)deaths.push_back(d.key);
        }
        std::sort(deaths.begin(),deaths.end());
        for(unsigned i=cursor;i<used;++i)if(!order.taken[i]){
            const auto& d=records[i];
            if(d.kind==Strike)++missedStrikes;
            if(d.kind==Credit && !std::binary_search(deaths.begin(),deaths.end(),d.key))reject(d.kind,d.key);
        }
    }
    if(missedStrikes || extraStrikes)
        std::fprintf(stderr,"[room] reconciled strike callbacks tick=%u host-only=%u guest-only=%u\n",
                     loop.tick,missedStrikes,extraStrikes);
    if(!failed && !recording)for(bool apply:{false,true}){
        for(unsigned i=0;i<authorityHeroes::roster();++i){
            const auto& t=totals[i];
            if(!t.level || !authorityHeroes::actor(i))continue;
            auto p=authorityHeroes::hero(i);
            if(t.identity!=authorityHeroes::identity(p))return false;
            if(!apply)continue;
            p[88]=t.level;p[89]=t.earned;
            std::memcpy(p+92,&t.xp,4);
            std::memcpy(p+172,&t.hp,8);
            std::memcpy(p+192,&t.mana,8);
        }
    }
    return !failed;
}
static bool decide(Decision& d){
    if(recording){
        if(used==std::size(records) || !valid(d)){reject(d.kind,d.key);return false;}
        records[used++]=d;
    }else{
        const auto i=order.claim(d.kind,d.key);
        if(i==~0u){
            if(d.kind==Strike)++extraStrikes;
            // An extra hero may be borrowing the fourth native row right
            // now. Resolve identity only after the row is returned. An
            // unbound owner stays under the normal hero refresh/save gate.
            if(d.kind>=PlayerInput && d.key>=authorityHeroes::roster())reject(d.kind,d.key);
            refresh=true;
            return false;
        }
        refresh|=i!=cursor;
        cursor=order.first;
        d=records[i];
    }
    return true;
}
// Identify a creature by its allocation number, type and original spawn,
// never by a process address. Repeated attacks consume separate records.
static unsigned enemyKey(unsigned obj){
    unsigned hash=ld8(obj+560)|(ld8(obj+784)<<8);
    for(unsigned i=948;i<=956;i+=4)hash=(hash^ld32(obj+i))*16777619u;
    return hash;
}
static unsigned seat(unsigned row){
    const unsigned id=(row-discAddr::party())/0x4c30;
    if(id>=seats || row!=discAddr::party()+id*0x4c30)return ~0u;
    if(id==3)if(auto x=nativeBattle::owner(ld32(row+0x43d8)))return x->index;
    return id;
}
static unsigned playerRow(unsigned obj){
    if(!fifth::melee::valid(obj))return 0;
    unsigned id=ld32(obj+968);
    if(id>=seats)return 0;
    auto row=discAddr::party()+id*0x4c30;
    return ld32(row+0x43d8)==obj?row:0;
}
// The stock 116750 subtraction and addition are fed the host's exact
// pre-hit health, pending hit total and effective attack after modifiers.
void strike(Cpu& cpu){
    if(!active())return;
    Decision d{Strike,enemyKey(cpu.r[16].w[0]),cpu.f[1],cpu.f[0],cpu.f[20]};
    if(!decide(d)){cpu.f[20]=0;return;}
    cpu.f[1]=d.value;
    cpu.f[0]=d.delta;
    cpu.f[20]=d.effects;
}
static void reaction(unsigned kind,unsigned key,unsigned obj,unsigned hp){
    Decision d{kind,key,ld32(hp),ld32(obj+200),ld32(obj+732),ld16(obj+736)};
    if(!decide(d) || recording)return;
    st32(hp,d.value);
    st32(obj+200,d.delta);
    st32(obj+732,d.effects);
    st16(obj+736,d.direction);
}
void enemy(unsigned obj){
    if(active())reaction(EnemyInput,enemyKey(obj),obj,obj+552);
}
void player(unsigned obj){
    if(active())if(auto row=playerRow(obj))reaction(PlayerInput,seat(row),obj,row+172);
}
unsigned killer(unsigned enemy,unsigned nativeIndex){
    if(!active())return nativeIndex;
    Decision d{Credit,enemyKey(enemy),nativeIndex};
    return decide(d)?d.value:~0u;
}
void experience(Cpu& cpu){
    if(!active())return;
    unsigned id=cpu.r[4].w[0];
    if(id>=seats)return;
    Decision d{XP,seat(discAddr::party()+id*0x4c30),cpu.r[5].w[0]};
    set32(cpu.r[5],decide(d)?d.value:0);
}
}

void enemyVerdict(Cpu& cpu){
    using namespace combatDecision;
    if(!active())return;
    unsigned obj=cpu.r[18].w[0];
    Decision d{EnemyLife,enemyKey(obj),cpu.f[1]};
    if(!decide(d)){
        // A duplicate guest-only death branch must not run a second
        // death script. Leave actual HP to the host/world reconciliation.
        if(!recording && !(std::bit_cast<float>(cpu.f[1])>0))cpu.f[1]=std::bit_cast<unsigned>(1.f);
    }else if(!recording){
        cpu.f[1]=d.value;
        st32(obj+552,d.value);
    }
}
void playerVerdict(Cpu& cpu){
    using namespace combatDecision;
    if(!active())return;
    auto row=playerRow(cpu.r[16].w[0]);
    if(!row)return;
    Decision d{PlayerLife,seat(row),ld32(row+172)};
    if(decide(d) && !recording)st32(row+172,d.value);
}
void playerHealing(Cpu& cpu,bool potion){
    using namespace combatDecision;
    if(!active())return;
    unsigned row=cpu.r[16].w[0],id=seat(row);
    if(id==~0u)return;
    Decision d{potion?Potion:Regen,id,ld32(row+172)};
    if(potion){
        d.delta=ld32(row+180);
        d.effects=cpu.f[2];
        d.direction=cpu.f[4];
    }
    if(!decide(d) || recording)return;
    st32(row+172,d.value);
    if(potion){
        st32(row+180,d.delta);
        cpu.f[2]=d.effects;
        cpu.f[4]=d.direction;
    }
}
