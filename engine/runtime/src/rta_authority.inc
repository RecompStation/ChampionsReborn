// One envelope per confirmed simulation step. The relay authenticates the
// sender and generation. Only local addresses resolved by the codecs may
// be used to update game objects. No card images or process snapshots.
struct AuthorityFrame {
    unsigned magic,serial,area,tick,roster,seed,speaker,closing;
    unsigned reserve,rescue[2],heroes,world,refresh,detail,lifetimes;
};
static_assert(sizeof(AuthorityFrame)==64);
static_assert(sizeof(AuthorityFrame)+authorityHeroes::fullBytes+32768+16384<=authorityLimit);

// Only invoked on read-only loopback fault replays. Verify that the native
// repair allocator and release do not award a second item to a character.
static bool probeDropRepair(unsigned actor){
    worldAuthority::Drop d{};
    std::memcpy(d.position,g_ram+actor+16,12);
    const unsigned gem=catalogWord(discAddr::testGem(),false);
    std::memcpy(d.descriptor,&gem,4);
    d.descriptor[4]=1;d.descriptor[33]=255;
    for(unsigned i=36;i<68;i+=8)d.descriptor[i]=d.descriptor[i+1]=255;
    nativeProbe::Preserve<4> seed(discAddr::seed());
    const unsigned before=worldAuthority::groundSet();
    authorityHeroes::Hero a{},b{};
    if(!authorityHeroes::inventory(0,a))return false;
    auto obj=dropRecovery::place(d);
    if(!obj || ld32(obj+328)!=discAddr::testGem() || !dropRecovery::retire(obj) ||
       before!=worldAuthority::groundSet() || !authorityHeroes::inventory(0,b) ||
       std::memcmp(&a,&b,sizeof a))return false;
    std::fprintf(stderr,"[room] native drop repair verified tick=%u\n",loop.tick);
    return true;
}

static bool authorityStep(){
    static unsigned char packet[authorityLimit+4];
    const unsigned count=authorityHeroes::roster();
    auto rows=packet+sizeof(AuthorityFrame);
    if(!++authoritySerial || count<2 || count>8)return false;
    AuthorityFrame frame{0x32415243,authoritySerial,areaKey,loop.tick,count,
                         ld32(discAddr::seed()),loop.speaker,loop.closingSeats,0,{},0,0,0,authorityHeroes::noBag};
    const bool host=localSeat==0;
    unsigned bytes=1;
    if(host){
        frame.refresh=authorityRecovery::publish(count,frame.detail);
        bool full=loop.tick%60==0 || frame.detail!=authorityHeroes::noBag;
        frame.heroes=full?authorityHeroes::fullBytes:authorityHeroes::bytes;
        if(!authorityHeroes::capture(rows,full,frame.detail))return false;
        frame.world=worldAuthority::capture(rows+frame.heroes,32768);
        if(!frame.world)return false;
        frame.lifetimes=lifecycle::capture(rows+frame.heroes+frame.world,16384);
        if(!frame.lifetimes || frame.lifetimes>16384)return false;
        stepCheckpointRevival(frame.rescue);
        if(loop.rescueSeat && !reservedRevival && !loop.reset && !loop.ending && !loadingArea){
            unsigned seat=loop.rescueSeat-1;
            if(seat<count && (loop.active&(1u<<seat)) && resolveCheckpoint(loop.rescueKey,false) &&
               fifth::melee::value(discAddr::party()+seat*0x4c30+0xac)<=0){
                frame.rescue[0]=loop.rescueSeat;
                frame.rescue[1]=loop.rescueKey;
                reservedRevival=true;
            }
        }
        loop.rescueSeat=loop.rescueKey=0;
        frame.reserve=reservedRevival;
        std::memcpy(packet,&frame,sizeof frame);
        bytes=sizeof frame+frame.heroes+frame.world+frame.lifetimes;
    }else bytes=authorityRecovery::request(packet);
    if(!callLauncher(22,bytes,areaKey,packet))return false;
    std::memcpy(&bytes,packet+authorityLimit,4);
    if(bytes<sizeof frame)return false;
    std::memcpy(&frame,packet,sizeof frame);
    const bool full=loop.tick%60==0 || frame.detail!=authorityHeroes::noBag;
    const unsigned heroes=full?authorityHeroes::fullBytes:authorityHeroes::bytes;
    auto world=rows+heroes;
    if(frame.magic!=0x32415243 || frame.serial!=authoritySerial ||
       frame.refresh>authorityRecovery::all ||
       (frame.detail!=authorityHeroes::noBag && (!(frame.refresh&authorityRecovery::heroes) ||
        frame.detail>=authorityHeroes::groups*count)) ||
       frame.area!=areaKey || frame.tick!=loop.tick || frame.roster!=count ||
       frame.heroes!=heroes || frame.world>32768 || !frame.lifetimes || frame.lifetimes>16384 ||
       bytes!=sizeof frame+heroes+frame.world+frame.lifetimes ||
       frame.reserve>1 || frame.speaker>five::limit || (frame.closing>>count) ||
       (!!frame.rescue[0]!=!!frame.rescue[1]))return false;
    unsigned point=0;
    if(frame.rescue[0]){
        if(!frame.reserve || frame.rescue[0]>count)return false;
        point=host?resolveCheckpoint(frame.rescue[1],false):rescueCheckpoint(frame.rescue[1]);
        if(!point)return false;
    }
    unsigned changes=0;
    const bool recoverDrops=(frame.refresh&(authorityRecovery::world|authorityRecovery::resumed|authorityRecovery::checks))!=0;
    if(recoverDrops && !dropRecovery::exchange(host))return false;
    if(!host){
        const bool drift=authorityFaultTest() && loop.tick==600;
        unsigned missing=256,registered=0;
        const bool enemy=authorityFaultTest() && loop.tick>=300 && !loop.recovery.enemyTested &&
                         worldAuthority::injectDrift(world,frame.world,&missing);
        if(enemy && lifecycle::pool[missing].object==worldAuthority::actors[missing].object){
            registered=worldAuthority::actors[missing].object;
            worldAuthority::actors[missing]={};
        }
        unsigned original=0,actor=0;
        if(drift){
            actor=authorityHeroes::actor(0);
            if(!actor)return false;
            if(os::env("RTA_TEST_DROP_REPAIR")=="1" && !probeDropRepair(actor))return false;
            original=ld32(actor+16);
            st32(actor+16,std::bit_cast<unsigned>(std::bit_cast<float>(original)+16.f));
            st32(discAddr::seed(),frame.seed^1);
        }
        // Validate both sections before changing either. Never accept a
        // guest-selected seat, item address or checkpoint address.
        for(bool apply:{false,true}){
            if(!authorityHeroes::reconcile(rows,apply,changes,full,frame.detail)){
                std::fprintf(stderr,"[room] invalid host hero state tick=%u\n",loop.tick);
                return false;
            }
            if(!lifecycle::reconcile(world+frame.world,frame.lifetimes,apply,changes))return false;
            if(apply && recoverDrops && !dropRecovery::restore(changes))return false;
            if(!worldAuthority::reconcile(world,frame.world,apply,changes)){
                std::fprintf(stderr,"[room] invalid host world state tick=%u\n",loop.tick);
                return false;
            }
        }
        if(ld32(discAddr::seed())!=frame.seed){
            st32(discAddr::seed(),frame.seed);
            ++changes;
        }
        if(drift){
            if(changes<2 || ld32(actor+16)!=original)return false;
            std::fprintf(stderr,"[room] host corrected position and RNG tick=%u\n",loop.tick);
        }
        if(enemy){
            if(!changes)return false;
            if(registered){
                if(worldAuthority::actors[missing].object!=registered)return false;
                std::fprintf(stderr,"[room] host restored enemy registration tick=%u\n",loop.tick);
            }
            loop.recovery.enemyTested=true;
            std::fprintf(stderr,"[room] host corrected enemy tick=%u\n",loop.tick);
        }
        loop.speaker=frame.speaker;
        loop.closingSeats=frame.closing;
        if(!loop.reset && !loop.ending && !loadingArea)extraReviveTimers();
        reservedRevival=frame.reserve!=0;
    }
    if(point){
        const unsigned seat=frame.rescue[0]-1;
        if(seat<4){
            if(!(loop.active&(1u<<seat)) || ld16(authorityHeroes::timer(seat)) ||
               !(fifth::melee::value(discAddr::party()+seat*0x4c30+0xac)<=0) ||
               !reviveNativeAt(seat,point))return false;
        }else{
            auto& actor=nativeProbe::extras[seat-4];
            if(!nativeBattle::ready(actor) || !extraDown(actor))return false;
            if(!reviveExtraAt(actor,point))return false;
        }
        std::fprintf(stderr,"[room] shared rescue tick=%u checkpoint=%08x P%u\n",
                     loop.tick,frame.rescue[1],frame.rescue[0]);
    }
    const unsigned pending=authorityHeroes::pendingMask;
    if(loop.tick==1 || loop.tick%600==0 || pending!=loop.recovery.pending ||
       (changes && (loop.tick<10 || loop.tick%60==0)))
        std::fprintf(stderr,"[room] authority serial=%u tick=%u bytes=%u corrections=%u pending=%x\n",
                     authoritySerial,loop.tick,bytes,changes,pending);
    loop.recovery.pending=pending;
    worldAuthority::unresolved|=lifecycle::unresolved;
    const bool unstable=pending || loop.recovery.unconfirmed || worldAuthority::unresolved ||
                        scriptDecision::pending() || questDecision::pending();
    const bool waiting=!host && authorityRecovery::waiting(frame.refresh,unstable);
    saveAccess.setRecovering(waiting || unstable);
    return true;
}
