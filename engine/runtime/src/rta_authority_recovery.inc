// Included before rta_authority.inc. A repair is a fresh canonical update,
// never a guest's memory image. The transport separately replays any missing
// ordered actions before letting this step run.
namespace authorityRecovery {
constexpr unsigned checks=1,heroes=2,world=4,resumed=8,all=15;
struct Requests {
    unsigned area=0,tick=0,serial=0;
    unsigned reasons=0,bags=0,waiting=0,sentAt=0;
    unsigned queued=0,settle=0,nextBag=0,disputed=0;
    bool sent=false;
};
static Requests state;
void reset(){state={};}
static void epoch(){
    if(state.area!=areaKey || state.tick>loop.tick || state.serial>authoritySerial)
        state={};
    state.area=areaKey;
    state.tick=loop.tick;
    state.serial=authoritySerial;
}
// The host may learn of a request on any bridge reply, including a
// command or combat decision. Consume it only in the state publisher.
void receive(unsigned reasons,unsigned bags){
    epoch();
    state.reasons|=reasons&all;
    state.bags|=bags&0xffffffu;
}
// A locally repaired callback is still provisional. Ask for the next
// canonical frame and keep saving locked through three clean frames.
// Never send guest memory or retry a side-effecting callback here.
static void corrected(unsigned reasons){
    epoch();
    state.queued|=reasons&(checks|heroes|world);
    state.settle=3;
}
static unsigned request(unsigned char* packet){
    epoch();
    unsigned reasons=(loop.recovery.unconfirmed?checks:0) |
                     (loop.recovery.pending?heroes:0) |
                     (worldAuthority::unresolved?world:0);
    // A failed or delayed request cannot silently lift save protection.
    reasons|=state.waiting|state.queued;
    state.queued=0;
    if(!reasons || (state.sent && loop.tick-state.sentAt<12 && !(reasons&~state.waiting))){
        packet[0]=0;
        return 1;
    }
    state.sentAt=loop.tick;
    state.sent=true;
    state.waiting=reasons;
    unsigned message[]={0x32515243,reasons,authorityHeroes::pendingBags};
    std::memcpy(packet,message,sizeof message);
    std::fprintf(stderr,"[room] requested host refresh tick=%u flags=%x bags=%x\n",loop.tick,reasons,message[2]);
    return sizeof message;
}
static unsigned publish(unsigned count,unsigned& detail){
    epoch();
    unsigned reasons=state.reasons;
    state.reasons=0;
    // A damaged report alone cannot identify the divergent owner/bag.
    // On the first dispute send a complete rotation as well as a fresh
    // world. Coalesce simultaneous reports without restarting the cursor.
    // Guests compare canonical item hashes and keep equal local items.
    const unsigned newlyDisputed=loop.recovery.unconfirmed&~state.disputed;
    state.disputed=loop.recovery.unconfirmed;
    if(newlyDisputed){
        state.bags|=(1u<<(count*authorityHeroes::groups))-1;
        reasons|=checks;
        std::fprintf(stderr,"[room] host state sweep tick=%u peers=%x bags=%u\n",
                     loop.tick,newlyDisputed,count*authorityHeroes::groups);
    }
    if(loop.recovery.unconfirmed && (!state.sent || loop.tick-state.sentAt>=12)){
        reasons|=checks;
        state.sentAt=loop.tick;
        state.sent=true;
    }
    if(reasons&(checks|world|resumed))worldAuthority::refresh();
    // Send one requested bag per step so even a full eight-player inventory
    // never crowds out the world, control data or the original 64 KiB limit.
    state.bags&=(1u<<(count*authorityHeroes::groups))-1;
    if(state.bags){
        // A recurring low-slot request must not starve another hero.
        const unsigned remaining=state.bags & (~0u<<state.nextBag);
        detail=std::countr_zero(remaining?remaining:state.bags);
        state.bags&=~(1u<<detail);
        state.nextBag=(detail+1)%(count*authorityHeroes::groups);
        reasons|=heroes;
    }
    if(reasons)
        std::fprintf(stderr,"[room] host refresh tick=%u flags=%x detail=%u\n",loop.tick,reasons,detail);
    return reasons;
}
static bool waiting(unsigned received,bool unstable=false){
    state.waiting&=~received;
    if(!state.waiting)state.sent=false;
    if(state.queued || state.waiting)return true;
    if(state.settle){
        if(unstable)state.settle=3;
        else if(!--state.settle)
            std::fprintf(stderr,"[room] event recovery confirmed tick=%u\n",loop.tick);
    }
    return state.settle!=0;
}
} // namespace authorityRecovery
