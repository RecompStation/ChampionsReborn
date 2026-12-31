// P1 finishes a confirmed scheduler step before guests enter that step.
// Unlike a repair snapshot, this message supplies the operands and branch
// decisions of the current step. Presentation never records or consumes it.
namespace transaction {
using namespace authorityHeroes;
struct Pickup {unsigned kind,seat,key;};
struct Header {
    unsigned magic,area,tick,count,combat,world,quests,pickups,inventory;
    unsigned speaker,closing,scripts;
    unsigned char destination[9],routeClear,padding[2];
};
struct BagResult {
    unsigned seat,identity,gold,mask;
    unsigned hashes[groups];
    Byte counts[groups],worn[17];
};
static_assert(sizeof(BagResult)==48 && sizeof(Header)==60);
// Eight seats entering Lost Battleground produce 506052 combat bytes
// and 262708 world bytes in one step. Leave room for larger encounters
// while keeping a whole step inside the relay's 32-message replay window.
constexpr unsigned section=896*1024, questLimit=16*1024, maxPickups=256;
constexpr unsigned inventoryLimit=8*(sizeof(BagResult)+groups*slots*itemSize);
constexpr unsigned scriptLimit=4096;
static Byte data[sizeof(Header)+section*2+questLimit+scriptLimit+maxPickups*sizeof(Pickup)+inventoryLimit];
static Header result;
static Pickup attempts[maxPickups];
static unsigned cursor,inventoryAt;
static bool live,failed;
static Hero before[8];
static bool consumed[maxPickups],refresh;
static unsigned denied;
bool needsRefresh(){return refresh;}
static void resetPickups(){
    cursor=denied=0;
    refresh=false;
    std::memset(consumed,0,sizeof consumed);
}
static bool validPickups(){
    if(result.pickups>maxPickups)return false;
    for(unsigned i=0;i<result.pickups;++i){
        const auto& p=attempts[i];
        if(p.seat>=roster() || (p.kind!=1 && p.kind!=2) || (p.kind==2 && p.key>99999999))return false;
    }
    return true;
}
static void finishPickups(){
    if(cursor!=result.pickups)refresh=true;
    if(refresh)std::fprintf(stderr,"[room] pickup repair tick=%u matched=%u/%u denied=%u\n",
                            loop.tick,cursor,result.pickups,denied);
}

void beforeActions(){
    live=false;
    if(localSeat)return;
    for(unsigned i=0;i<roster();++i){
        auto& h=before[i];
        h={};
        if(!inventory(i,h))continue;
        h.flags=gear;
        h.gold=read(hero(i)+228);
    }
}
bool pickup(unsigned kind,unsigned seat,unsigned key){
    if(!live || loop.presenting)return true;
    if(seat==3)for(auto& x:nativeProbe::extras)if(x.enabled && x.stepping)seat=x.index;
    Pickup p{kind,seat,key};
    if(!localSeat){
        if(result.pickups==maxPickups){failed=true;return false;}
        attempts[result.pickups++]=p;
    }else{
        // Physical overlaps need not run in the host's order. Consume each
        // matching permission once, including repeated identical awards.
        for(unsigned i=0;i<result.pickups;++i){
            if(consumed[i] || std::memcmp(&attempts[i],&p,sizeof p))continue;
            if(i!=cursor)refresh=true;
            consumed[i]=true;
            ++cursor;
            return true;
        }
        ++denied;
        refresh=true;
        return false;
    }
    return true;
}

// The host resolves changes to bags, purchases, equipped references and gold
// in one transaction. Only changed bags travel, always with their final count.
// Regional catalogue pointers and unused item bytes never cross the wire.
static unsigned collectBags(Byte* out){
    unsigned size=0;
    for(unsigned i=0;i<roster();++i){
        if(!actor(i))continue;
        const auto& prior=before[i];
        Hero h{};
        if(!inventory(i,h))continue;
        const auto p=hero(i);
        unsigned gold=read(p+228),mask=0;
        for(unsigned b=0;b<groups;++b)
            if(!prior.flags || prior.count[b]!=h.count[b] || prior.bagHash[b]!=h.bagHash[b])mask|=1u<<b;
        // A newly equipped slot may be in an otherwise unchanged bag.
        for(unsigned j=0;j<17;++j)
            if(h.worn[j]!=noItem && prior.worn[j]!=h.worn[j])mask|=1u<<(h.worn[j]/slots);
        if(!mask && gold==prior.gold && !std::memcmp(prior.worn,h.worn,sizeof h.worn))continue;
        BagResult bres{i,identity(p),gold,mask,{}, {}, {}};
        std::memcpy(bres.counts,h.count,sizeof h.count);
        std::memcpy(bres.hashes,h.bagHash,sizeof h.bagHash);
        std::memcpy(bres.worn,h.worn,sizeof h.worn);
        std::memcpy(out+size,&bres,sizeof bres);
        size+=sizeof bres;
        for(unsigned b=0;b<groups;++b)if(mask&(1u<<b)){
            for(unsigned j=0;j<h.count[b];++j){
                if(!item(p+0x130+b*bagSize+j*itemSize,out+size,b,j))return ~0u;
                size+=itemSize;
            }
        }
    }
    return size;
}
static bool bags(bool write,bool validateSeats=false){
    const auto src=data+inventoryAt;
    unsigned size=0,next=0;
    while(size<result.inventory){
        if(result.inventory-size<sizeof(BagResult))return false;
        BagResult r;
        std::memcpy(&r,src+size,sizeof r);
        size+=sizeof r;
        if(r.seat<next || r.seat>=roster() || r.gold>99999999 || r.mask>>groups)return false;
        next=r.seat+1;
        Hero h{};
        std::memcpy(h.count,r.counts,sizeof h.count);
        std::memcpy(h.bagHash,r.hashes,sizeof h.bagHash);
        for(auto count:h.count)if(count>slots)return false;
        for(auto ref:r.worn)if(ref!=noItem && (ref/slots>=groups || ref%slots>=h.count[ref/slots]))return false;
        auto p=hero(r.seat);
        // A gate can temporarily park this seat or leave a borrowed row
        // in its place. Validate the payload but defer all writes until a
        // fresh snapshot can bind the right hero. Never bypass identity.
        const bool available=(write || validateSeats) && actor(r.seat);
        if(available && identity(p)!=r.identity)return false;
        const bool install=write && available;
        if(write && !available){
            pendingMask|=1u<<r.seat;
            pendingBags|=r.mask<<(r.seat*groups);
            refresh=true;
        }
        unsigned missing=0;
        if(install)for(unsigned b=0;b<groups;++b){
            if(r.mask&(1u<<b))continue;
            Hero local{};
            if(inventoryBag(r.seat,local,b) && local.count[b]==h.count[b] && local.bagHash[b]==h.bagHash[b])continue;
            // Don't equip a different item at the same slot while waiting
            // for this bag's verified contents.
            missing|=1u<<b;
            pendingMask|=1u<<r.seat;
            pendingBags|=1u<<(r.seat*groups+b);
            refresh=true;
        }
        for(unsigned b=0;b<groups;++b)if(r.mask&(1u<<b)){
            unsigned count=h.count[b],n=count*itemSize;
            Byte decoded[slots*itemSize];
            if(n>result.inventory-size || !unpack(src+size,h,b,decoded))return false;
            if(install){
                auto dest=p+0x130+b*bagSize;
                // Leave equivalent locally created items alone. The native
                // renderer keeps additional private fields in those records.
                for(unsigned j=0;j<count;++j){
                    Byte local[itemSize];
                    auto target=dest+j*itemSize;
                    if(!item(target,local,b,j) || std::memcmp(local,src+size+j*itemSize,itemSize))
                        std::memcpy(target,decoded+j*itemSize,itemSize);
                }
                std::memcpy(dest+0x1200,&count,4);
            }
            size+=n;
        }
        if(install){
            std::memcpy(p+228,&r.gold,4);
            for(unsigned j=0;j<17;++j){
                unsigned ref=r.worn[j];
                if(ref!=noItem && (missing&(1u<<(ref/slots))))ref=noItem;
                auto dest=p+0x43f0+4*j;
                if(ref==noItem && read(dest)==~0u)continue;
                const unsigned ptr=ref==noItem?0:row(r.seat)+0x130+(ref/slots)*bagSize+ref%slots*itemSize;
                if(ref!=noItem && read(p+0x130+(ref/slots)*bagSize+0x1200)<=ref%slots)return false;
                std::memcpy(dest,&ptr,4);
            }
        }
    }
    return true;
}

// Large simultaneous purchases can exceed a single relay frame. Segment
// by deterministic byte offset, keeping one ordered serial for each piece.
static bool exchange(){
    static_assert(sizeof data<=32*authorityLimit);
    static Byte wire[authorityLimit+4];
    unsigned total=sizeof result;
    for(unsigned at=0;at<total;){
        if(!++authoritySerial)return false;
        if(!localSeat && !at)total+=result.combat+result.world+result.quests+result.scripts+
            result.pickups*sizeof(Pickup)+result.inventory;
        unsigned n=std::min(total-at,authorityLimit);
        if(!localSeat)std::memcpy(wire,data+at,n);
        else wire[0]=0;
        if(!callLauncher(22,localSeat?1:n,areaKey,wire))return false;
        unsigned got=read(wire+authorityLimit);
        if(!at && localSeat){
            if(got<sizeof result)return false;
            std::memcpy(&result,wire,sizeof result);
            if(result.magic!=0x32585443 || result.tick!=loop.tick || result.area!=areaKey ||
               result.count!=roster() || result.combat>section || result.world>section ||
               result.quests>questLimit || result.scripts>scriptLimit || result.inventory>inventoryLimit ||
               result.pickups>maxPickups || result.speaker>five::limit ||
               result.closing>>roster())return false;
            total+=result.combat+result.world+result.quests+result.scripts+result.pickups*sizeof(Pickup)+result.inventory;
            n=std::min(total,authorityLimit);
        }
        if(n!=got || total>sizeof data)return false;
        if(localSeat)std::memcpy(data+at,wire,n);
        at+=n;
    }
    return true;
}
static bool start(){
    live=failed=false;
    resetPickups();
    result={};
    result.magic=0x32585443;result.area=areaKey;result.tick=loop.tick;result.count=roster();
    if(!combatDecision::begin(!localSeat) || !worldDecision::begin(!localSeat))return false;
    scriptDecision::begin(!localSeat);
    if(localSeat){
        if(!exchange())return false;
        auto p=data+sizeof result;
        if(!combatDecision::receive(p,result.combat))return false;
        p+=result.combat;
        if(!worldDecision::receive(p,result.world))return false;
        p+=result.world;
        if(!questDecision::apply(p,result.quests,false))return false;
        p+=result.quests;
        if(!scriptDecision::receive(p,result.scripts))return false;
        p+=result.scripts;
        std::memcpy(attempts,p,result.pickups*sizeof(Pickup));
        inventoryAt=unsigned(p-data)+result.pickups*sizeof(Pickup);
        if(!validPickups() || !bags(false))return false;
    }
    live=true;
    return true;
}
// The presentation pass may let a local input callback change the route
// after commit. Reapply only this step's validated P1 outcome before the
// loader hashes the destination. No dialogue callback or reward is replayed.
static bool confirmRoute(){
    if(!localSeat || loop.reset || loadingArea || result.area!=areaKey ||
       result.tick!=loop.tick)return true;
    const bool probe=loop.tick==620 && authorityFaultTest();
    if(!probe && !loop.presenting)return true;
    if(!probe && loop.speaker==result.speaker && loop.closingSeats==result.closing &&
       ((!result.destination[0] && !result.routeClear) || (destinationAddress &&
        !std::memcmp(g_ram+destinationAddress,result.destination,questDecision::routeSize(result.destination)))))
        return true;
    if(probe){
        loop.speaker=result.speaker?0:five::limit;
        if(!destinationAddress || (!result.destination[0] && !result.routeClear))return false;
        if(result.destination[0])st8(destinationAddress,0);
        else{
            bool found=false;
            for(unsigned at=discAddr::levels();at<discAddr::levelsEnd();at+=8){
                const auto* local=g_ram+at;
                const unsigned size=questDecision::routeSize(local);
                if(!catalogLevel(local,size) || !std::memcmp(local,"intro",6))continue;
                std::memcpy(g_ram+destinationAddress,local,size);
                found=true;
                break;
            }
            if(!found)return false;
        }
    }
    const bool prior=questDecision::corrected;
    questDecision::corrected=false;
    if(!questDecision::applyRoute(result.speaker,result.closing,result.destination,result.routeClear))return false;
    if(questDecision::corrected){
        authorityRecovery::corrected(authorityRecovery::checks);
        saveAccess.setRecovering(true);
        std::fprintf(stderr,"[room] host corrected dialogue and travel tick=%u\n",loop.tick);
    }
    questDecision::corrected|=prior;
    return !probe || (loop.speaker==result.speaker && loop.closingSeats==result.closing &&
        !std::memcmp(g_ram+destinationAddress,result.destination,questDecision::routeSize(result.destination)));
}
static bool commit(){
    if(!live || failed)return false;
    if(loop.tick==630 && authorityFaultTest() && os::env("RTA_TEST_EVENT_REPAIR")=="1"){
        if(pickup(2,localSeat,~0u) || !needsRefresh())return false;
        std::fprintf(stderr,"[room] pickup miss verified tick=630\n");
    }
    live=false;
    if(!scriptDecision::finish())return false;
    if(localSeat){
        const bool combatOk=combatDecision::finish(), worldOk=worldDecision::finish();
        const bool seatsOk=bags(false,true);
        finishPickups();
        if(!combatOk || !worldOk || !seatsOk){
            std::fprintf(stderr,"[room] outcome validation tick=%u combat=%u world=%u seats=%u pickups=%u/%u\n",
                         loop.tick,unsigned(combatOk),unsigned(worldOk),unsigned(seatsOk),unsigned(cursor),unsigned(result.pickups));
            return false;
        }
        BagResult test{};
        if(result.inventory)std::memcpy(&test,data+inventoryAt,sizeof test);
        const bool probe=result.inventory && authorityFaultTest() && actor(test.seat);
        if(probe){
            unsigned wrong=test.gold^1;
            std::memcpy(hero(test.seat)+228,&wrong,4);
        }
        if(!bags(true) || !questDecision::apply(data+sizeof result+result.combat+result.world,result.quests,true))
            return false;
        if(probe){
            if(read(hero(test.seat)+228)!=test.gold)return false;
            std::fprintf(stderr,"[room] host transaction verified P%u tick=%u\n",test.seat+1,loop.tick);
        }
        if(!questDecision::applyRoute(result.speaker,result.closing,result.destination,result.routeClear))return false;
    }else{
        auto p=data+sizeof result;
        result.combat=combatDecision::capture(p,section);
        if(!result.combat || result.combat>section)return false;
        p+=result.combat;
        result.world=worldDecision::capture(p,section);
        if(!result.world || result.world>section)return false;
        p+=result.world;
        result.quests=questDecision::capture(p,questLimit);
        if(!result.quests || result.quests>questLimit)return false;
        p+=result.quests;
        static_assert(sizeof scriptDecision::events<=scriptLimit);
        result.scripts=scriptDecision::used*sizeof(scriptDecision::Event);
        std::memcpy(p,scriptDecision::events,result.scripts);
        p+=result.scripts;
        std::memcpy(p,attempts,result.pickups*sizeof(Pickup));
        p+=result.pickups*sizeof(Pickup);
        result.inventory=collectBags(p);
        if(result.inventory>inventoryLimit)return false;
        questDecision::captureRoute(result.speaker,result.closing,result.destination,result.routeClear);
        std::memcpy(data,&result,sizeof result);
        if(!exchange())return false;
    }
    if(loop.tick==1 || loop.tick%600==0 || result.inventory || result.pickups || result.combat+result.world>48000)
        std::fprintf(stderr,"[room] host outcomes tick=%u combat=%u world=%u quests=%u pickups=%u inventory=%u\n",
                     loop.tick,result.combat,result.world,result.quests,result.pickups,result.inventory);
    return true;
}
} // namespace transaction
